/** @file

  DWC3 gadget driver: implements EFI_USB_DEVICE_PROTOCOL on top of the
  Synopsys DWC3 core found on RK3588 (usbdrd3_0 @ 0xFC000000).

  The controller owns USB enumeration: it answers GET_DESCRIPTOR /
  SET_ADDRESS / SET_CONFIGURATION from the descriptor table supplied
  through Start(), and streams data over a bulk-IN endpoint.
  All USB transfers are processed from a polling timer event; no
  GIC interrupt is required.

  Register sequence follows the Linux DWC3 driver as reference:
    - core.c   dwc3_core_init / dwc3_set_mode
    - gadget.c __dwc3_gadget_start / dwc3_prepare_one_trb
    - ep0.c    dwc3_ep0 state machine

  Copyright (c) 2025, mu-rk3588 project

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Base.h>
#include <Uefi.h>
#include <IndustryStandard/Usb.h>

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>

#include <Protocol/UsbDevice.h>

#include "Dwc3GadgetDxe.h"

//
// CDC class requests handled on EP0 (bmRequestType bits carry the interface).
//
#define USB_REQ_CDC_SET_LINE_CODING       0x20
#define USB_REQ_CDC_GET_LINE_CODING       0x21
#define USB_REQ_CDC_SET_CONTROL_LINE_STATE 0x22

//
// bmRequestType 的 Type 域掩码。MdePkg 只给了 STANDARD=0 / CLASS=0x20 的值，
// STANDARD 是 0 不能直接当掩码用（x & 0 == 0 恒真），否则 class 请求
// （GET_LINE_CODING 等）会被误判成 standard 而错误 stall。
//
#define USB_REQ_TYPE_TYPE_MASK  0x60

//
// DWC3 core revision check (Dwc3CoreInit)
//
#define DWC3_GSNPSID_MASK  0xFFFF0000U
#define DWC3_SYNOPSYS_ID   0x55330000U

//
// Polling cadence: fast enough for enumeration, cheap on CPU.
//
#define DWC3_POLL_PERIOD_US  1000

STATIC DWC3_GADGET_DEV  mDev;

STATIC
UINT32
Dwc3Read (
  IN UINTN  Offset
  )
{
  return MmioRead32 (mDev.Base + Offset);
}

STATIC
VOID
Dwc3Write (
  IN UINTN   Offset,
  IN UINT32  Value
  )
{
  MmioWrite32 (mDev.Base + Offset, Value);
}

STATIC
VOID
Dwc3AndThenOr (
  IN UINTN   Offset,
  IN UINT32  AndValue,
  IN UINT32  OrValue
  )
{
  MmioAndThenOr32 (mDev.Base + Offset, AndValue, OrValue);
}

//
// Issue an endpoint command and wait for completion by polling CmdAct
// (DWC3 clears it when the command finishes).
//
STATIC
EFI_STATUS
Dwc3SendEpCmd (
  IN UINT8   PhysEp,
  IN UINT32  Cmd,
  IN UINT32  Param0,
  IN UINT32  Param1,
  IN UINT32  Param2
  )
{
  UINT32   Reg;
  UINT32   Retry;
  EFI_STATUS  Status;

  Dwc3Write (DWC3_DEPCMDPAR0 (PhysEp), Param0);
  Dwc3Write (DWC3_DEPCMDPAR1 (PhysEp), Param1);
  Dwc3Write (DWC3_DEPCMDPAR2 (PhysEp), Param2);
  Dwc3Write (DWC3_DEPCMD (PhysEp), Cmd | DWC3_DEPCMD_CMDACT);

  Status = EFI_SUCCESS;
  for (Retry = 0; Retry < 100000; Retry++) {
    Reg = Dwc3Read (DWC3_DEPCMD (PhysEp));
    if ((Reg & DWC3_DEPCMD_CMDACT) == 0) {
      if (DWC3_DEPCMD_STATUS (Reg) == DEPEVT_TRANSFER_NO_RESOURCE) {
        DEBUG ((
          DEBUG_ERROR,
          "Dwc3Gadget: DEPCMD 0x%x ep%u no resource\n",
          Cmd,
          PhysEp
          ));
        Status = EFI_OUT_OF_RESOURCES;
      }
      return Status;
    }
  }

  DEBUG ((
    DEBUG_ERROR,
    "Dwc3Gadget: DEPCMD 0x%x ep%u timeout\n",
    Cmd,
    PhysEp
    ));
  return EFI_TIMEOUT;
}

//
// Program DEPCFG for one physical endpoint.
//
STATIC
EFI_STATUS
Dwc3SetEpConfig (
  IN UINT8   PhysEp,
  IN UINT8   EpType,
  IN UINT32  MaxPacket,
  IN UINT32  FifoNumber,   // only meaningful for IN endpoints
  IN UINT32  Action
  )
{
  UINT32  Param0;
  UINT32  Param1;

  Param0 = DWC3_DEPCFG_EP_TYPE (EpType)
           | DWC3_DEPCFG_MAX_PACKET_SIZE (MaxPacket)
           | DWC3_DEPCFG_IGN_SEQ_NUM
           | Action;

  Param1 = DWC3_DEPCFG_XFER_COMPLETE_EN
           | DWC3_DEPCFG_EP_NUMBER (PhysEp);

  if (PhysEp <= DWC3_PHY_EP0_IN) {
    //
    // EP0 needs XferNotReady to drive the STATUS phase.
    //
    Param1 |= DWC3_DEPCFG_XFER_NOT_READY_EN;
  } else {
    Param1 |= DWC3_DEPCFG_XFER_IN_PROGRESS_EN;
    if (PhysEp == DWC3_PHY_BULK_IN) {
      Param0 |= DWC3_DEPCFG_FIFO_NUMBER (FifoNumber);
    }
  }

  return Dwc3SendEpCmd (
           PhysEp,
           DWC3_DEPCMD_SETEPCONFIG,
           Param0,
           Param1,
           0
           );
}

STATIC
VOID
Dwc3EnablePhyEp (
  IN UINT8  PhysEp
  )
{
  Dwc3AndThenOr (
    DWC3_DALEPENA,
    0xFFFFFFFF,
    DWC3_DALEPENA_EP (PhysEp)
    );
}

//
// Write a single TRB and start the transfer on the endpoint.
// Buffer must be cache-clean before this call.
//
STATIC
EFI_STATUS
Dwc3StartTransfer (
  IN UINT8     PhysEp,
  IN DWC3_TRB  *Trb
  )
{
  EFI_STATUS       Status;
  EFI_PHYSICAL_ADDRESS  TrbAddr;

  TrbAddr = (EFI_PHYSICAL_ADDRESS)(UINTN)Trb;

  //
  // TRB 由 CPU 写、DMA 读：启动传输前必须 WriteBack+Invalidate，
  // 否则控制器可能读到 HWO=0 的旧值，传输永远不启动。
  //
  WriteBackInvalidateDataCacheRange ((VOID *)Trb, sizeof (DWC3_TRB));

  Status = Dwc3SendEpCmd (
             PhysEp,
             DWC3_DEPCMD_STARTTRANSFER,
             (UINT32)(TrbAddr >> 32),
             (UINT32)TrbAddr,
             0
             );
  return Status;
}

//
// Common TRB fields for the non-chained transfers used here.
//
STATIC
VOID
Dwc3FillTrb (
  IN OUT DWC3_TRB         *Trb,
  IN     EFI_PHYSICAL_ADDRESS  Buffer,
  IN     UINT32               Length,
  IN     UINT32               CtrlType
  )
{
  Trb->Bpl  = (UINT32)Buffer;
  Trb->Bph  = (UINT32)(Buffer >> 32);
  Trb->Size = DWC3_TRB_SIZE_LENGTH (Length);
  Trb->Ctrl = CtrlType
              | DWC3_TRB_CTRL_HWO
              | DWC3_TRB_CTRL_LST
              | DWC3_TRB_CTRL_IOC
              | DWC3_TRB_CTRL_ISP_IMI;
}

//
// Queue the SETUP-phase TRB on EP0 OUT.
//
STATIC
EFI_STATUS
Dwc3Ep0QueueSetup (
  VOID
  )
{
  EFI_PHYSICAL_ADDRESS  SetupAddr;
  EFI_STATUS            Status;
  UINT8                 Retry;

  mDev.Ep0State        = Ep0SetupPhase;
  mDev.Ep0NextEvent    = Ep0NextNone;
  mDev.Ep0TransferActive = FALSE;

  SetupAddr = (EFI_PHYSICAL_ADDRESS)(UINTN)mDev.SetupBuffer;
  Dwc3FillTrb (
    &mDev.Ep0Trb[0],
    SetupAddr,
    sizeof (USB_DEVICE_REQUEST),
    DWC3_TRBCTL_CONTROL_SETUP
    );
  WriteBackInvalidateDataCacheRange (
    (VOID *)(UINTN)SetupAddr,
    sizeof (USB_DEVICE_REQUEST)
    );

  //
  // 控制器若仍持有未取走的 SETUP（TRBSTS_SETUP_PENDING），STARTTRANSFER
  // 会失败；有限重试，仍失败则等待下一次 reset / conndone 事件恢复。
  //
  for (Retry = 0; Retry < 3; Retry++) {
    Status = Dwc3StartTransfer (DWC3_PHY_EP0_OUT, &mDev.Ep0Trb[0]);
    if (!EFI_ERROR (Status)) {
      return EFI_SUCCESS;
    }

    MicroSecondDelay (100);
  }

  return Status;
}

//
// Start the STATUS phase (direction decided by the XferNotReady event).
//
STATIC
EFI_STATUS
Dwc3Ep0QueueStatus (
  IN UINT8  PhysEp
  )
{
  EFI_STATUS            Status;
  EFI_PHYSICAL_ADDRESS  TrbAddr;

  mDev.Ep0State          = Ep0StatusPhase;
  mDev.Ep0TransferActive = TRUE;

  TrbAddr = (EFI_PHYSICAL_ADDRESS)(UINTN)&mDev.Ep0Trb[0];
  Dwc3FillTrb (
    &mDev.Ep0Trb[0],
    TrbAddr,
    0,
    mDev.Ep0ThreeStage ? DWC3_TRBCTL_CONTROL_STATUS3
                       : DWC3_TRBCTL_CONTROL_STATUS2
    );

  Status = Dwc3StartTransfer (PhysEp, &mDev.Ep0Trb[0]);
  if (EFI_ERROR (Status)) {
    mDev.Ep0TransferActive = FALSE;
  }

  return Status;
}

//
// Stall EP0 and go back to the SETUP phase.
// (Kernel: dwc3_ep0_stall_and_restart)
//
STATIC
VOID
Dwc3Ep0StallAndRestart (
  VOID
  )
{
  //
  // 内核 dwc3_ep0_stall_and_restart：IN / OUT 两个物理端点都要 stall，
  // 然后重新挂 SETUP TRB。
  //
  Dwc3SendEpCmd (DWC3_PHY_EP0_IN, DWC3_DEPCMD_SETSTALL, 0, 0, 0);
  Dwc3SendEpCmd (DWC3_PHY_EP0_OUT, DWC3_DEPCMD_SETSTALL, 0, 0, 0);
  Dwc3Ep0QueueSetup ();
}

//
// Data-phase helpers.
//
STATIC
EFI_STATUS
Dwc3Ep0QueueDataIn (
  IN CONST VOID  *Buffer,
  IN UINT32      Length
  )
{
  EFI_STATUS            Status;
  EFI_PHYSICAL_ADDRESS  BufAddr;

  mDev.Ep0State          = Ep0DataPhase;
  mDev.Ep0NextEvent      = Ep0NextNrdyStatus;
  mDev.Ep0TransferActive = TRUE;

  BufAddr = (EFI_PHYSICAL_ADDRESS)(UINTN)Buffer;
  WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)BufAddr, Length);

  Dwc3FillTrb (
    &mDev.Ep0Trb[0],
    BufAddr,
    Length,
    DWC3_TRBCTL_CONTROL_DATA
    );

  Status = Dwc3StartTransfer (DWC3_PHY_EP0_IN, &mDev.Ep0Trb[0]);
  if (EFI_ERROR (Status)) {
    mDev.Ep0TransferActive = FALSE;
  }

  return Status;
}

STATIC
EFI_STATUS
Dwc3Ep0QueueDataOut (
  IN UINT32  Length
  )
{
  EFI_STATUS            Status;
  EFI_PHYSICAL_ADDRESS  BufAddr;

  mDev.Ep0State          = Ep0DataPhase;
  mDev.Ep0NextEvent      = Ep0NextNrdyStatus;
  mDev.Ep0TransferActive = TRUE;

  BufAddr = (EFI_PHYSICAL_ADDRESS)(UINTN)mDev.Ep0OutBuffer;

  Dwc3FillTrb (
    &mDev.Ep0Trb[0],
    BufAddr,
    Length,
    DWC3_TRBCTL_CONTROL_DATA
    );

  Status = Dwc3StartTransfer (DWC3_PHY_EP0_OUT, &mDev.Ep0Trb[0]);
  if (EFI_ERROR (Status)) {
    mDev.Ep0TransferActive = FALSE;
  }

  return Status;
}

//
// Internal minimal string / BOS descriptors.
//
STATIC CONST UINT8  mLangIdDescriptor[4] = {
  0x04, USB_DESC_TYPE_STRING, 0x09, 0x04       // English (United States)
};

STATIC CONST CHAR8  *mUsbStrings[] = {
  "RK3588 UEFI",        // string 1
  "UEFI USB CDC",       // string 2
  "UEFILOG01",          // string 3 (serial)
};

#define DWC3_USB_STRING_COUNT  (sizeof (mUsbStrings) / sizeof (mUsbStrings[0]))
#define DWC3_USB_STRING_MAX    32

STATIC
UINTN
Dwc3BuildStringDescriptor (
  IN  UINT8   Index,
  OUT VOID    *Buffer,
  IN  UINTN   BufferSize
  )
{
  EFI_USB_STRING_DESCRIPTOR  *Desc;
  CONST CHAR8                *Ascii;
  UINTN                      Count;
  UINTN                      Idx;

  if (Index == 0) {
    //
    // 字符串索引 0 = LANGID 描述符（主机枚举时通常会请求）。
    //
    CopyMem (Buffer, mLangIdDescriptor, sizeof (mLangIdDescriptor));
    return MIN (sizeof (mLangIdDescriptor), BufferSize);
  }

  if (Index > DWC3_USB_STRING_COUNT) {
    return 0;
  }

  Ascii  = mUsbStrings[Index - 1];
  Count  = AsciiStrLen (Ascii);
  if (Count > DWC3_USB_STRING_MAX) {
    Count = DWC3_USB_STRING_MAX;
  }

  Desc = (EFI_USB_STRING_DESCRIPTOR *)Buffer;
  Desc->Length         = (UINT8)(sizeof (EFI_USB_STRING_DESCRIPTOR) + Count * 2 - sizeof (CHAR16));
  Desc->DescriptorType = USB_DESC_TYPE_STRING;
  for (Idx = 0; Idx < Count; Idx++) {
    Desc->String[Idx] = (CHAR16)Ascii[Idx];
  }

  return MIN ((UINTN)Desc->Length, BufferSize);
}

//
// Handle one SETUP request received on EP0.
// Returns EFI_SUCCESS when the request is consumed (data/status queued),
// EFI_INVALID_PARAMETER to stall the request.
//
STATIC
EFI_STATUS
Dwc3Ep0HandleSetup (
  VOID
  )
{
  USB_DEVICE_REQUEST  *Ctrl;
  VOID                *Data;
  UINTN               DataLength;
  UINT32              Reg;

  InvalidateDataCacheRange (mDev.SetupBuffer, sizeof (USB_DEVICE_REQUEST));

  Ctrl = mDev.SetupBuffer;
  Data       = NULL;
  DataLength = 0;

  mDev.Ep0ThreeStage = (Ctrl->Length != 0);
  mDev.Ep0ExpectIn   = ((Ctrl->RequestType & BIT7) != 0);

  if ((Ctrl->RequestType & USB_REQ_TYPE_TYPE_MASK) == USB_REQ_TYPE_STANDARD) {
    switch (Ctrl->Request) {
    case USB_REQ_GET_DESCRIPTOR:
      switch (Ctrl->Value >> 8) {
      case USB_DESC_TYPE_DEVICE:
        Data       = mDev.DeviceDescriptor;
        DataLength = sizeof (USB_DEVICE_DESCRIPTOR);
        break;

      case USB_DESC_TYPE_CONFIG:
        if ((Ctrl->Value & 0xFF) >= mDev.DeviceDescriptor->NumConfigurations) {
          return EFI_INVALID_PARAMETER;
        }
        Data       = mDev.ConfigDescriptors[Ctrl->Value & 0xFF];
        DataLength = ((USB_CONFIG_DESCRIPTOR *)Data)->TotalLength;
        break;

      case USB_DESC_TYPE_STRING:
        DataLength = Dwc3BuildStringDescriptor (
                       Ctrl->Value & 0xFF,
                       mDev.Ep0OutBuffer,
                       SIZE_4KB
                       );
        if (DataLength == 0) {
          return EFI_INVALID_PARAMETER;
        }
        Data = mDev.Ep0OutBuffer;
        break;

      case USB_DESC_TYPE_BOS:
        //
        // Minimal BOS: no device capabilities (LPM absent).
        //
        ((UINT8 *)mDev.Ep0OutBuffer)[0] = 0x05;
        ((UINT8 *)mDev.Ep0OutBuffer)[1] = USB_DESC_TYPE_BOS;
        ((UINT8 *)mDev.Ep0OutBuffer)[2] = 0x05;
        ((UINT8 *)mDev.Ep0OutBuffer)[3] = 0x00;
        ((UINT8 *)mDev.Ep0OutBuffer)[4] = 0x00;
        Data       = mDev.Ep0OutBuffer;
        DataLength = 5;
        break;

      default:
        DEBUG ((
          DEBUG_WARN,
          "Dwc3Gadget: GET_DESCRIPTOR type 0x%x not supported\n",
          Ctrl->Value >> 8
          ));
        return EFI_INVALID_PARAMETER;
      }

      DataLength = MIN (DataLength, (UINTN)Ctrl->Length);
      return Dwc3Ep0QueueDataIn (Data, (UINT32)DataLength);

    case USB_REQ_SET_ADDRESS:
      if (mDev.Configured) {
        return EFI_INVALID_PARAMETER;
      }
      Reg  = Dwc3Read (DWC3_DCFG);
      Reg &= ~DWC3_DCFG_DEVADDR_MASK;
      Reg |= DWC3_DCFG_DEVADDR (Ctrl->Value & 0x7F);
      Dwc3Write (DWC3_DCFG, Reg);
      DEBUG ((DEBUG_INFO, "Dwc3Gadget: SET_ADDRESS %u\n", Ctrl->Value & 0x7F));
      break;

    case USB_REQ_SET_CONFIG:
      mDev.Configured = (Ctrl->Value != 0);
      DEBUG ((
        DEBUG_INFO,
        "Dwc3Gadget: SET_CONFIGURATION %u (%a)\n",
        Ctrl->Value,
        mDev.Configured ? "configured" : "unconfigured"
        ));
      break;

    case USB_REQ_GET_STATUS:
      ((UINT8 *)mDev.Ep0OutBuffer)[0] = 0x00;
      ((UINT8 *)mDev.Ep0OutBuffer)[1] = 0x00;
      Data       = mDev.Ep0OutBuffer;
      DataLength = 2;
      DataLength = MIN (DataLength, (UINTN)Ctrl->Length);
      return Dwc3Ep0QueueDataIn (Data, (UINT32)DataLength);

    case USB_REQ_SET_FEATURE:
    case USB_REQ_CLEAR_FEATURE:
      //
      // Accepted and ignored: endpoint halt handling is not needed for
      // a one-shot logging gadget (host retries resolve stalls).
      //
      break;

    case USB_REQ_SET_INTERFACE:
    case USB_REQ_GET_INTERFACE:
      break;

    default:
      DEBUG ((
        DEBUG_WARN,
        "Dwc3Gadget: unsupported standard request 0x%x\n",
        Ctrl->Request
        ));
      return EFI_INVALID_PARAMETER;
    }
  } else if ((Ctrl->RequestType & USB_REQ_TYPE_TYPE_MASK) == USB_REQ_TYPE_CLASS) {
    switch (Ctrl->Request) {
    case USB_REQ_CDC_GET_LINE_CODING:
      Data       = mDev.LineCoding;
      DataLength = MIN (sizeof (mDev.LineCoding), (UINTN)Ctrl->Length);
      return Dwc3Ep0QueueDataIn (Data, (UINT32)DataLength);

    case USB_REQ_CDC_SET_LINE_CODING:
      return Dwc3Ep0QueueDataOut (Ctrl->Length);

    case USB_REQ_CDC_SET_CONTROL_LINE_STATE:
      //
      // DTR/RTC state is irrelevant for one-way logging: just accept.
      //
      break;

    default:
      DEBUG ((
        DEBUG_WARN,
        "Dwc3Gadget: unsupported class request 0x%x\n",
        Ctrl->Request
        ));
      return EFI_INVALID_PARAMETER;
    }
  } else {
    return EFI_INVALID_PARAMETER;
  }

  //
  // Two-stage or OUT-data request with no data to send now: wait for
  // XferNotReady(STATUS) to start the status stage.
  //
  mDev.Ep0NextEvent = mDev.Ep0ThreeStage ? Ep0NextNrdyData : Ep0NextNrdyStatus;
  return EFI_SUCCESS;
}

//
// XferComplete on EP0 (either direction).
//
STATIC
VOID
Dwc3Ep0XferComplete (
  IN UINT8  PhysEp
  )
{
  mDev.Ep0TransferActive = FALSE;

  switch (mDev.Ep0State) {
  case Ep0SetupPhase:
    if (Dwc3Ep0HandleSetup () != EFI_SUCCESS) {
      Dwc3Ep0StallAndRestart ();
    }
    break;

  case Ep0DataPhase:
    //
    // Control data stage finished. For OUT data (SET_LINE_CODING) the
    // content is discarded: the log link does not reconfigure.
    //
    mDev.Ep0NextEvent = Ep0NextNrdyStatus;
    break;

  case Ep0StatusPhase:
    //
    // Transfer complete: go back to listening for SETUP packets.
    //
    Dwc3Ep0QueueSetup ();
    break;

  default:
    break;
  }
}

//
// XferNotReady on EP0: the controller asks for the next phase.
//
STATIC
VOID
Dwc3Ep0XferNotReady (
  IN UINT8  PhysEp,
  IN UINT8  Status
  )
{
  if ((Status == DEPEVT_STATUS_CONTROL_STATUS) &&
      (mDev.Ep0NextEvent == Ep0NextNrdyStatus))
  {
    mDev.Ep0NextEvent = Ep0NextNone;
    Dwc3Ep0QueueStatus (PhysEp);
  }
}

//
// Prepare and start one bulk-IN transfer from the consumer's buffer.
//
STATIC
EFI_STATUS
Dwc3BulkInSend (
  IN CONST VOID  *Buffer,
  IN UINTN       Size
  )
{
  EFI_STATUS            Status;
  EFI_PHYSICAL_ADDRESS  BufAddr;
  DWC3_TRB              *Trb;

  if (!mDev.Configured || !mDev.Started) {
    //
    // Host not enumerating / interface closed: drop safely, never block.
    //
    return EFI_NOT_READY;
  }

  if (mDev.BulkInActive) {
    return EFI_NOT_READY;
  }

  if (Size == 0) {
    return EFI_INVALID_PARAMETER;
  }

  BufAddr = (EFI_PHYSICAL_ADDRESS)(UINTN)Buffer;
  WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)BufAddr, Size);

  Trb = &mDev.BulkInTrb[mDev.BulkInEnqueue];
  Dwc3FillTrb (
    Trb,
    BufAddr,
    (UINT32)Size,
    DWC3_TRBCTL_NORMAL
    );

  Status = Dwc3StartTransfer (DWC3_PHY_BULK_IN, Trb);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  mDev.BulkInActive = TRUE;
  mDev.BulkInEnqueue = (mDev.BulkInEnqueue + 1) % (DWC3_TRB_RING_COUNT - 1);

  return EFI_SUCCESS;
}

//
// Re-arm the bulk OUT endpoint so host writes are received.
//
STATIC
EFI_STATUS
Dwc3BulkOutQueue (
  VOID
  )
{
  EFI_PHYSICAL_ADDRESS  BufAddr;

  BufAddr = (EFI_PHYSICAL_ADDRESS)(UINTN)mDev.BulkOutBuffer;

  Dwc3FillTrb (
    &mDev.Ep0Trb[1],
    BufAddr,
    SIZE_2KB,
    DWC3_TRBCTL_NORMAL
    );

  return Dwc3StartTransfer (DWC3_PHY_BULK_OUT, &mDev.Ep0Trb[1]);
}

//
// Handle one endpoint event word.
//
STATIC
VOID
Dwc3HandleEpEvent (
  IN UINT32  Event
  )
{
  UINT8  PhysEp;
  UINT8  EpEvent;
  UINT8  EpStatus;

  PhysEp  = DWC3_DEPEVT_EPNUM (Event);
  EpEvent = DWC3_DEPEVT_TYPE (Event);
  EpStatus = DWC3_DEPEVT_STATUS (Event);

  if ((PhysEp == DWC3_PHY_EP0_OUT) || (PhysEp == DWC3_PHY_EP0_IN)) {
    switch (EpEvent) {
    case DWC3_DEPEVT_XFERCOMPLETE:
      Dwc3Ep0XferComplete (PhysEp);
      break;

    case DWC3_DEPEVT_XFERNOTREADY:
      Dwc3Ep0XferNotReady (PhysEp, EpStatus);
      break;

    default:
      break;
    }

    return;
  }

  if (PhysEp == DWC3_PHY_BULK_IN) {
    if (EpEvent == DWC3_DEPEVT_XFERCOMPLETE) {
      mDev.BulkInActive = FALSE;
      if (mDev.TxCallback != NULL) {
        mDev.TxCallback (USB_EP_INDEX_BULK);
      }
    }
    return;
  }

  if (PhysEp == DWC3_PHY_BULK_OUT) {
    if (EpEvent == DWC3_DEPEVT_XFERCOMPLETE) {
      if (mDev.RxCallback != NULL) {
        UINTN   Received;
        VOID    *Copy;

        InvalidateDataCacheRange (mDev.BulkOutBuffer, SIZE_2KB);
        InvalidateDataCacheRange (&mDev.Ep0Trb[1], sizeof (DWC3_TRB));
        Received = SIZE_2KB - DWC3_TRB_SIZE_LENGTH (mDev.Ep0Trb[1].Size);

        Copy = AllocatePool (Received);
        if (Copy != NULL) {
          CopyMem (Copy, mDev.BulkOutBuffer, Received);
          mDev.RxCallback (Received, Copy);
        }
      }

      Dwc3BulkOutQueue ();
    }
    return;
  }
}

//
// Handle one device event word.
//
STATIC
VOID
Dwc3HandleDevEvent (
  IN UINT32  Event
  )
{
  UINT8  Type;
  UINT32 Reg;
  UINT32 Speed;

  Type = DWC3_DEVT_TYPE (Event);

  switch (Type) {
  case DWC3_DEVICE_EVENT_RESET:
    DEBUG ((DEBUG_INFO, "Dwc3Gadget: USB reset\n"));
    mDev.Configured   = FALSE;
    mDev.BulkInActive = FALSE;

    //
    // Reset device address (kernel dwc3_gadget_reset_interrupt)
    //
    Reg  = Dwc3Read (DWC3_DCFG);
    Reg &= ~DWC3_DCFG_DEVADDR_MASK;
    Dwc3Write (DWC3_DCFG, Reg);

    Dwc3Ep0QueueSetup ();
    break;

  case DWC3_DEVICE_EVENT_CONNECT_DONE:
    Reg   = Dwc3Read (DWC3_DSTS);
    Speed = Reg & DWC3_DSTS_CONNECTSPD;
    DEBUG ((
      DEBUG_INFO,
      "Dwc3Gadget: ConnectDone speed 0x%x (%a)\n",
      Speed,
      Speed == DWC3_DSTS_SUPERSPEED ? "SuperSpeed" : "High/FullSpeed"
      ));

    //
    // EP0 maxpacket: 512 at SuperSpeed, 64 otherwise (kernel conndone).
    //
    Reg = (Speed == DWC3_DSTS_SUPERSPEED) ? 512 : 64;
    Dwc3SetEpConfig (DWC3_PHY_EP0_OUT, DWC3_EP_TYPE_CONTROL, Reg, 0, DWC3_DEPCFG_ACTION_MODIFY);
    Dwc3SetEpConfig (DWC3_PHY_EP0_IN, DWC3_EP_TYPE_CONTROL, Reg, 0, DWC3_DEPCFG_ACTION_MODIFY);

    Dwc3Ep0QueueSetup ();
    break;

  case DWC3_DEVICE_EVENT_DISCONNECT:
    DEBUG ((DEBUG_INFO, "Dwc3Gadget: disconnect\n"));
    mDev.Configured   = FALSE;
    mDev.BulkInActive = FALSE;
    break;

  case DWC3_DEVICE_EVENT_LINK_STATUS_CHANGE:
  case DWC3_DEVICE_EVENT_SOF:
    break;

  case DWC3_DEVICE_EVENT_OVERFLOW:
    DEBUG ((DEBUG_WARN, "Dwc3Gadget: event buffer overflow\n"));
    break;

  default:
    DEBUG ((DEBUG_VERBOSE, "Dwc3Gadget: dev event %u\n", Type));
    break;
  }
}

//
// Drain the DWC3 event buffer (kernel dwc3_interrupt / dwc3_thread_interrupt).
//
STATIC
VOID
Dwc3ProcessEvents (
  VOID
  )
{
  UINT32   Count;
  UINT32   Event;
  UINT32  *Buffer;
  UINT32   Guard;

  Guard = 0;
  while (Guard++ < 256) {
    Count = Dwc3Read (DWC3_GEVNTCOUNT (0)) & 0xFFFC;
    if (Count < sizeof (UINT32)) {
      break;
    }

    Buffer = (UINT32 *)mDev.EventBuffer;
    InvalidateDataCacheRange (
      &Buffer[mDev.EventIndex],
      sizeof (UINT32)
      );

    Event = Buffer[mDev.EventIndex];
    mDev.EventIndex = (mDev.EventIndex + 1) % (DWC3_EVENT_BUFFER_SIZE / sizeof (UINT32));

    //
    // Acknowledge one event.
    //
    Dwc3Write (DWC3_GEVNTCOUNT (0), sizeof (UINT32));

    if ((Event & DWC3_EVENT_IS_DEV_EVT) == 0) {
      Dwc3HandleEpEvent (Event);
    } else {
      Dwc3HandleDevEvent (Event);
    }
  }
}

//
// Poll timer: process pending DWC3 events.
//
STATIC
VOID
EFIAPI
Dwc3PollHandler (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  //
  // Start() 之前事件缓冲还没配置，控制器寄存器也可能被时钟门控，
  // 这时读 GEvntCount 没有意义，直接跳过。
  //
  if (!mDev.Started) {
    return;
  }

  Dwc3ProcessEvents ();
}

//
// Stop the gadget cleanly before the OS takes over the controller.
//
STATIC
VOID
EFIAPI
Dwc3ExitBootHandler (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (mDev.PollEvent != NULL) {
    gBS->SetTimer (mDev.PollEvent, TimerCancel, 0);
  }

  if (!mDev.Started) {
    return;
  }

  Dwc3Write (DWC3_DEVTEN, 0);
  Dwc3AndThenOr (DWC3_DCTL, ~DWC3_DCTL_RUN_STOP, 0);
}

//
// Core soft reset (UsbHcd.c Dwc3CoreSoftReset, same as kernel).
//
STATIC
VOID
Dwc3CoreSoftReset (
  VOID
  )
{
  UINTN  Index;
  UINT32 Reg;

  //
  // 寄存器审计 ❌-3 修复：PHY/核心软复位位由硬件在复位完成后自清零。
  // 旧实现盲等 100us 后强制清位——上一级（U-Boot fastboot）留下运行态时
  // 复位未完成即继续，控制器卡死（枚举失败）。改为轮询自清零，100ms 超时，
  // 与 vendor dwc3 core（dwc3_core_soft_reset/dwc3_phy_reset）一致。
  //
  Dwc3AndThenOr (DWC3_GCTL, 0xFFFFFFFF, DWC3_GCTL_CORESOFTRESET);

  Dwc3AndThenOr (DWC3_GUSB3PIPECTL (0), 0xFFFFFFFF, DWC3_GUSB3PIPECTL_PHYSOFTRST);
  Dwc3AndThenOr (DWC3_GUSB2PHYCFG (0), 0xFFFFFFFF, DWC3_GUSB2PHYCFG_PHYSOFTRST);

  MemoryFence ();

  //
  // 等 PHYSOFTRST 自清零（两个 PHY 都清完才继续）
  //
  for (Index = 0; Index < 1000; Index++) {
    Reg  = Dwc3Read (DWC3_GUSB3PIPECTL (0));
    Reg |= Dwc3Read (DWC3_GUSB2PHYCFG (0));

    if ((Reg & (DWC3_GUSB3PIPECTL_PHYSOFTRST | DWC3_GUSB2PHYCFG_PHYSOFTRST)) == 0) {
      break;
    }

    MicroSecondDelay (100);
  }

  if (Index == 1000) {
    DEBUG ((
      DEBUG_ERROR,
      "Dwc3Gadget: PHY soft reset timeout (PIPECTL=0x%x CFG=0x%x)\n",
      Dwc3Read (DWC3_GUSB3PIPECTL (0)),
      Dwc3Read (DWC3_GUSB2PHYCFG (0))
      ));
  }

  Dwc3AndThenOr (DWC3_GUSB3PIPECTL (0), ~DWC3_GUSB3PIPECTL_PHYSOFTRST, 0);
  Dwc3AndThenOr (DWC3_GUSB2PHYCFG (0), ~DWC3_GUSB2PHYCFG_PHYSOFTRST, 0);

  //
  // 清 CSFTRST 并等自清零（部分 DWC3 版本硬件自清，双保险）
  //
  Dwc3AndThenOr (DWC3_GCTL, ~DWC3_GCTL_CORESOFTRESET, 0);
  MemoryFence ();

  for (Index = 0; Index < 1000; Index++) {
    Reg = Dwc3Read (DWC3_GCTL);

    if ((Reg & DWC3_GCTL_CORESOFTRESET) == 0) {
      break;
    }

    MicroSecondDelay (100);
  }

  if (Index == 1000) {
    DEBUG ((DEBUG_ERROR, "Dwc3Gadget: core soft reset timeout (GCTL=0x%x)\n", Reg));
  }
}

//
// CRU gate status debug dump. Gate id encoding: con = id / 16,
// shift = id % 16, register = CRU base + 0x800 + con * 4.
//
STATIC
VOID
Dwc3DebugCruGates (
  VOID
  )
{
  UINT64  CruBase;
  UINTN   Offset;
  UINT32  Reg;
  UINT32  GateIds[3];
  UINT32  Index;
  STATIC CONST CHAR8 *mGateNames[3] = {
    "ACLK_USB3OTG0", "SUSPEND_CLK_USB3OTG0", "REF_CLK_USB3OTG0"
  };

  CruBase = PcdGet64 (CruBaseAddr);
  if (CruBase == 0) {
    return;
  }

  GateIds[0] = 676;   // ACLK_USB3OTG0_GATE
  GateIds[1] = 677;   // SUSPEND_CLK_USB3OTG0_GATE
  GateIds[2] = 678;   // REF_CLK_USB3OTG0_GATE

  for (Index = 0; Index < 3; Index++) {
    Offset = 0x800 + (GateIds[Index] / 16) * 4;
    Reg    = MmioRead32 (CruBase + Offset);
    DEBUG ((
      DEBUG_INFO,
      "Dwc3Gadget: CRU %a gate %a (GATE_CON%u[bit%u]=%u)\n",
      mGateNames[Index],
      ((Reg >> (GateIds[Index] % 16)) & 1) ? "OFF" : "on",
      GateIds[Index] / 16,
      GateIds[Index] % 16,
      (Reg >> (GateIds[Index] % 16)) & 1
      ));
  }
}

//
// Full controller (re-)initialization for device mode.
//
STATIC
EFI_STATUS
Dwc3CoreInitDevice (
  VOID
  )
{
  UINT32  Revision;
  UINT32  Reg;
  UINT32  HwParams1;
  EFI_STATUS  Status;

  Revision = Dwc3Read (DWC3_GSNPSID);
  if ((Revision & DWC3_GSNPSID_MASK) != DWC3_SYNOPSYS_ID) {
    DEBUG ((
      DEBUG_ERROR,
      "Dwc3Gadget: no DWC3 core at 0x%lx (ID=0x%08x) - clocks gated?\n",
      mDev.Base,
      Revision
      ));
    return EFI_NOT_FOUND;
  }

  DEBUG ((
    DEBUG_INFO,
    "Dwc3Gadget: DWC3 ID 0x%08x release %04x\n",
    Revision,
    Revision & 0xFFFF
    ));

  Dwc3DebugCruGates ();

  //
  // Stop the controller before reconfiguring (U-Boot may have left it
  // running as fastboot gadget on this port).
  //
  Dwc3AndThenOr (DWC3_DCTL, ~DWC3_DCTL_RUN_STOP, 0);
  Dwc3Write (DWC3_DEVTEN, 0);
  MicroSecondDelay (10);

  Dwc3CoreSoftReset ();

  //
  // Core configuration (kernel dwc3_core_init).
  //
  Reg  = Dwc3Read (DWC3_GCTL);
  Reg &= ~DWC3_GCTL_SCALEDOWN_MASK;
  Reg &= ~DWC3_GCTL_DISSCRAMBLE;

  HwParams1 = Dwc3Read (DWC3_GHWPARAMS1);
  if (DWC3_GHWPARAMS1_EN_PWROPT (HwParams1) == DWC3_GHWPARAMS1_EN_PWROPT_CLK) {
    Reg &= ~DWC3_GCTL_DSBLCLKGTNG;
  }

  if ((Revision & 0xFFFF) < 0x190A) {
    Reg |= DWC3_GCTL_U2RSTECN;
  }

  Dwc3Write (DWC3_GCTL, Reg);

  //
  // Device role (kernel drd.c: drd_set_role / dwc3_set_prtcap).
  //
  Dwc3AndThenOr (
    DWC3_GCTL,
    ~DWC3_GCTL_PRTCAP_MASK,
    DWC3_GCTL_PRTCAPDIR (DWC3_GCTL_PRTCAP_DEVICE)
    );

  //
  // PHY quirks from rk3588s.dtsi usbdrd_dwc3_0 (same set as Linux):
  // dis_enblslpm, dis-u2-freeclk-exists, suspend phy off.
  //
  Dwc3AndThenOr (DWC3_GUSB2PHYCFG (0), ~DWC3_GUSB2PHYCFG_ENBLSLPM, 0);
  Dwc3AndThenOr (DWC3_GUSB2PHYCFG (0), ~DWC3_GUSB2PHYCFG_U2_FREECLK_EXISTS, 0);
  Dwc3AndThenOr (DWC3_GUSB2PHYCFG (0), ~DWC3_GUSB2PHYCFG_SUSPHY, 0);

  //
  // GUCTL1 quirks: dis-tx-ipgap-linecheck, parkmode-disable-ss/hs.
  //
  Dwc3AndThenOr (DWC3_GUCTL1, 0xFFFFFFFF, DWC3_GUCTL1_TX_IPGAP_LINECHECK_DIS);
  Dwc3AndThenOr (DWC3_GUCTL1, 0xFFFFFFFF, DWC3_GUCTL1_PARKMODE_DISABLE_SS);
  Dwc3AndThenOr (DWC3_GUCTL1, 0xFFFFFFFF, DWC3_GUCTL1_PARKMODE_DISABLE_HS);

  //
  // Frame length adjustment (same default as UsbHcd.c / kernel).
  //
  Reg = Dwc3Read (DWC3_GFLADJ);
  Reg |= DWC3_GFLADJ_30MHZ_REG_SEL | DWC3_GFLADJ_30MHZ (DWC3_GFLADJ_30MHZ_DEFAULT);
  Dwc3Write (DWC3_GFLADJ, Reg);

  //
  // Event buffer (kernel dwc3_event_buffers_setup).
  //
  ZeroMem (mDev.EventBuffer, DWC3_EVENT_BUFFER_SIZE);
  WriteBackInvalidateDataCacheRange (mDev.EventBuffer, DWC3_EVENT_BUFFER_SIZE);
  mDev.EventIndex = 0;

  Dwc3Write (
    DWC3_GEVNTADRLO (0),
    (UINT32)(UINTN)mDev.EventBuffer
    );
  Dwc3Write (
    DWC3_GEVNTADRHI (0),
    (UINT32)((UINTN)mDev.EventBuffer >> 32)
    );
  Dwc3Write (DWC3_GEVNTSIZ (0), DWC3_EVENT_BUFFER_SIZE & 0xFFFF);
  Dwc3Write (DWC3_GEVNTCOUNT (0), 0);

  //
  // Device configuration.
  //
  Reg  = Dwc3Read (DWC3_DCFG);
  Reg &= ~DWC3_DCFG_DEVADDR_MASK;
  //
  // 强制 High-Speed（DEVSPD=0）：bulk 描述符声明 512 字节包，SuperSpeed
  // 规范要求 bulk mps=1024，锁在 HS 与描述符一致，枚举最稳。
  //
  Reg &= ~DWC3_DCFG_SPEED_MASK;
  Reg |= DWC3_DCFG_IGNSTRMPP;
  Dwc3Write (DWC3_DCFG, Reg);

  DEBUG ((
    DEBUG_INFO,
    "Dwc3Gadget: GTxFifoSiz[0]=0x%08x [1]=0x%08x GRxFifoSiz[0]=0x%08x\n",
    Dwc3Read (DWC3_GTXFIFOSIZ (0)),
    Dwc3Read (DWC3_GTXFIFOSIZ (1)),
    Dwc3Read (DWC3_GRXFIFOSIZ (0))
    ));

  //
  // Allocate transfer resources (kernel dwc3_gadget_start_config +
  // dwc3_gadget_set_xfer_resource).
  //
  Status = Dwc3SendEpCmd (DWC3_PHY_EP0_OUT, DWC3_DEPCMD_DEPSTARTCFG, 0, 0, 0);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = Dwc3SendEpCmd (
             DWC3_PHY_EP0_OUT,
             DWC3_DEPCMD_SETTRANSFRESOURCE,
             0,
             0,
             0
             );
  if (EFI_ERROR (Status)) {
    return Status;
  }
  Status = Dwc3SendEpCmd (
             DWC3_PHY_EP0_IN,
             DWC3_DEPCMD_SETTRANSFRESOURCE,
             DWC3_DEPCMD_PARAM (DWC3_PHY_EP0_IN),
             0,
             0
             );
  if (EFI_ERROR (Status)) {
    return Status;
  }
  Status = Dwc3SendEpCmd (
             DWC3_PHY_BULK_OUT,
             DWC3_DEPCMD_SETTRANSFRESOURCE,
             DWC3_DEPCMD_PARAM (DWC3_PHY_BULK_OUT),
             0,
             0
             );
  if (EFI_ERROR (Status)) {
    return Status;
  }
  Status = Dwc3SendEpCmd (
             DWC3_PHY_BULK_IN,
             DWC3_DEPCMD_SETTRANSFRESOURCE,
             DWC3_DEPCMD_PARAM (DWC3_PHY_BULK_IN),
             0,
             0
             );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Configure endpoints: EP0 control pair + one bulk pair.
  //
  Status = Dwc3SetEpConfig (DWC3_PHY_EP0_OUT, DWC3_EP_TYPE_CONTROL, 512, 0, DWC3_DEPCFG_ACTION_INIT);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  Status = Dwc3SetEpConfig (DWC3_PHY_EP0_IN, DWC3_EP_TYPE_CONTROL, 512, 0, DWC3_DEPCFG_ACTION_INIT);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  Status = Dwc3SetEpConfig (DWC3_PHY_BULK_OUT, DWC3_EP_TYPE_BULK, 512, 0, DWC3_DEPCFG_ACTION_INIT);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  Status = Dwc3SetEpConfig (DWC3_PHY_BULK_IN, DWC3_EP_TYPE_BULK, 512, 1, DWC3_DEPCFG_ACTION_INIT);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Dwc3EnablePhyEp (DWC3_PHY_EP0_OUT);
  Dwc3EnablePhyEp (DWC3_PHY_EP0_IN);
  Dwc3EnablePhyEp (DWC3_PHY_BULK_OUT);
  Dwc3EnablePhyEp (DWC3_PHY_BULK_IN);

  //
  // TRB rings.
  //
  ZeroMem (mDev.Ep0Trb, 2 * sizeof (DWC3_TRB));
  ZeroMem (mDev.BulkInTrb, DWC3_TRB_RING_COUNT * sizeof (DWC3_TRB));
  WriteBackInvalidateDataCacheRange (mDev.Ep0Trb, 2 * sizeof (DWC3_TRB));
  WriteBackInvalidateDataCacheRange (mDev.BulkInTrb, DWC3_TRB_RING_COUNT * sizeof (DWC3_TRB));

  //
  // Link TRB closes the bulk-IN ring.
  //
  Reg = (UINT32)(UINTN)&mDev.BulkInTrb[0];
  mDev.BulkInTrb[DWC3_TRB_RING_COUNT - 1].Bpl  = Reg;
  mDev.BulkInTrb[DWC3_TRB_RING_COUNT - 1].Bph  = 0;
  mDev.BulkInTrb[DWC3_TRB_RING_COUNT - 1].Ctrl = DWC3_TRBCTL_LINK_TRB | DWC3_TRB_CTRL_HWO;
  WriteBackInvalidateDataCacheRange (
    &mDev.BulkInTrb[DWC3_TRB_RING_COUNT - 1],
    sizeof (DWC3_TRB)
    );

  mDev.BulkInEnqueue = 0;
  mDev.BulkInActive  = FALSE;

  //
  // Arm the bulk OUT endpoint (host writes) and the EP0 SETUP listener.
  //
  Status = Dwc3BulkOutQueue ();
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = Dwc3Ep0QueueSetup ();
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Enable device events and pull up D+/D- (kernel dwc3_gadget_enable_irq
  // + DCTL.RunStop).
  //
  Dwc3Write (
    DWC3_DEVTEN,
    DWC3_DEVTEN_EVNTOVERFLOWEN |
    DWC3_DEVTEN_CMDCMPLTEN     |
    DWC3_DEVTEN_ERRTICERREN    |
    DWC3_DEVTEN_WKUPEVTEN      |
    DWC3_DEVTEN_CONNECTDONEEN  |
    DWC3_DEVTEN_USBRSTEN       |
    DWC3_DEVTEN_DISCONNEVTEN
    );

  Dwc3AndThenOr (DWC3_DCTL, 0xFFFFFFFF, DWC3_DCTL_RUN_STOP);

  DEBUG ((DEBUG_INFO, "Dwc3Gadget: controller started in device mode\n"));
  return EFI_SUCCESS;
}

//
// EFI_USB_DEVICE_PROTOCOL.Start
//
STATIC
EFI_STATUS
EFIAPI
Dwc3GadgetStart (
  IN USB_DEVICE_DESCRIPTOR   *DeviceDescriptor,
  IN VOID                    **Descriptors,
  IN USB_DEVICE_RX_CALLBACK  RxCallback,
  IN USB_DEVICE_TX_CALLBACK  TxCallback
  )
{
  EFI_STATUS  Status;

  if ((DeviceDescriptor == NULL) || (Descriptors == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  if (mDev.Started) {
    return EFI_ALREADY_STARTED;
  }

  mDev.DeviceDescriptor = DeviceDescriptor;
  mDev.ConfigDescriptors = Descriptors;
  mDev.RxCallback       = RxCallback;
  mDev.TxCallback       = TxCallback;

  Status = Dwc3CoreInitDevice ();
  if (EFI_ERROR (Status)) {
    return Status;
  }

  mDev.Started = TRUE;
  return EFI_SUCCESS;
}

//
// EFI_USB_DEVICE_PROTOCOL.Send
//
STATIC
EFI_STATUS
EFIAPI
Dwc3GadgetSend (
  IN UINT8      EndpointIndex,
  IN UINTN      Size,
  IN CONST VOID *Buffer
  )
{
  if ((Buffer == NULL) || (Size == 0)) {
    return EFI_INVALID_PARAMETER;
  }

  if (EndpointIndex != USB_EP_INDEX_BULK) {
    return EFI_UNSUPPORTED;
  }

  return Dwc3BulkInSend (Buffer, Size);
}

STATIC USB_DEVICE_PROTOCOL  mUsbDeviceProtocol = {
  Dwc3GadgetStart,
  Dwc3GadgetSend
};

//
// Entry point: allocate DMA memory and expose the protocol. The
// controller itself starts when a consumer calls Start().
//
EFI_STATUS
EFIAPI
Dwc3GadgetDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  EFI_HANDLE  Handle;

  if (!PcdGetBool (PcdUsbGadgetEnable)) {
    DEBUG ((
      DEBUG_INFO,
      "Dwc3Gadget: disabled (PcdUsbGadgetEnable=FALSE), port stays host mode\n"
      ));
    return EFI_ABORTED;
  }

  ZeroMem (&mDev, sizeof (mDev));
  mDev.Base = (UINTN)PcdGet64 (PcdDwc3GadgetBaseAddress);
  if (mDev.Base == 0) {
    DEBUG ((DEBUG_ERROR, "Dwc3Gadget: PcdDwc3GadgetBaseAddress is not set\n"));
    return EFI_ABORTED;
  }

  //
  // CRU 时钟门控显式开启（寄存器审计 ❌-2：boot 链路无人开 USB3OTG0 门控）。
  // Rockchip 门控位写 1 到高 16 位 = 清门控 = 开时钟。
  // GATE_CON42[4:6]（CRU+0x8A8）= ACLK/SUSPEND/REF_CLK_USB3OTG0（id 676-678）
  // GATE_CON72[2]（CRU+0x920）= PCLK_USBDPPHY0（id 1154）
  //
  {
    UINT64  CruBase = PcdGet64 (CruBaseAddr);

    if (CruBase != 0) {
      MmioWrite32 (
        CruBase + 0x8A8,
        (BIT4 | BIT5 | BIT6) << 16
        );
      MmioWrite32 (
        CruBase + 0x920,
        BIT2 << 16
        );
      DEBUG ((DEBUG_INFO, "Dwc3Gadget: CRU gates enabled (GATE_CON42[4:6], GATE_CON72[2])\n"));
    }
  }

  //
  // 115200 8N1 line coding for GET_LINE_CODING.
  //
  mDev.LineCoding[0] = 0x00; // LSB of dwDTERate (115200)
  mDev.LineCoding[1] = 0xC2;
  mDev.LineCoding[2] = 0x01;
  mDev.LineCoding[3] = 0x00; // MSB
  mDev.LineCoding[4] = 0x00; // 1 stop bit
  mDev.LineCoding[5] = 0x00; // no parity
  mDev.LineCoding[6] = 0x08; // 8 data bits

  mDev.EventBuffer = AllocateAlignedPages (
                       EFI_SIZE_TO_PAGES (DWC3_EVENT_BUFFER_SIZE),
                       SIZE_4KB
                       );
  mDev.Ep0Trb      = AllocateAlignedPages (1, SIZE_4KB);
  mDev.SetupBuffer = AllocateAlignedPages (1, SIZE_4KB);
  mDev.Ep0OutBuffer = AllocateAlignedPages (1, SIZE_4KB);
  mDev.BulkInTrb   = AllocateAlignedPages (1, SIZE_4KB);
  mDev.BulkOutBuffer = AllocateAlignedPages (1, SIZE_4KB);

  if ((mDev.EventBuffer == NULL) || (mDev.Ep0Trb == NULL) ||
      (mDev.SetupBuffer == NULL) || (mDev.Ep0OutBuffer == NULL) ||
      (mDev.BulkInTrb == NULL) || (mDev.BulkOutBuffer == NULL))
  {
    DEBUG ((DEBUG_ERROR, "Dwc3Gadget: failed to allocate DMA buffers\n"));
    return EFI_OUT_OF_RESOURCES;
  }

  DEBUG ((
    DEBUG_INFO,
    "Dwc3Gadget: init, controller @ 0x%lx\n",
    mDev.Base
    ));

  Status = gBS->CreateEvent (
                  EVT_TIMER | EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  Dwc3PollHandler,
                  NULL,
                  &mDev.PollEvent
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gBS->SetTimer (
                  mDev.PollEvent,
                  TimerPeriodic,
                  DWC3_POLL_PERIOD_US * 10   // 100ns units
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  Dwc3ExitBootHandler,
                  NULL,
                  &gEfiEventExitBootServicesGuid,
                  &mDev.ExitBootEvent
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Handle = NULL;
  Status = gBS->InstallProtocolInterface (
                  &Handle,
                  &gUsbDeviceProtocolGuid,
                  EFI_NATIVE_INTERFACE,
                  &mUsbDeviceProtocol
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_ERROR,
      "Dwc3Gadget: InstallProtocolInterface failed: %r\n",
      Status
      ));
    return Status;
  }

  return EFI_SUCCESS;
}
