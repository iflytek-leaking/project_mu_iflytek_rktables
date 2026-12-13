/** @file

  USB CDC-ACM log stream for the RK3588 UEFI firmware.

  - Owns the CDC-ACM descriptor table and drives the DWC3 gadget
    controller through EFI_USB_DEVICE_PROTOCOL.
  - Pumps a ring buffer of ASCII log lines to the PC over the bulk-IN
    endpoint; the PC sees a standard /dev/ttyACM0 modem device.
  - Emits a heartbeat line every second so the link can be verified
    without any further integration.
  - Produces ROCKCHIP_USB_LOG_PROTOCOL so other code (SerialPortWrite
    hook, debug prints) can append to the same stream later.

  Copyright (c) 2025, mu-rk3588 project

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Base.h>
#include <Uefi.h>

#include <IndustryStandard/Usb.h>
#include <Protocol/UsbDevice.h>
#include <Protocol/UsbLog.h>

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <PiDxe.h>
#include <AdvancedLoggerInternal.h>
#include <Protocol/AdvancedLogger.h>
#include <AdvancedLoggerInternalProtocol.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/AdvancedLoggerAccessLib.h>
#include <Library/IoLib.h>
#include <Guid/EventGroup.h>

//
// Configuration attributes: bit 7 reserved (1), bit 6 self-powered.
//
#define CONFIG_DESC_ATTRIBUTES  (BIT7 | BIT6)

#define MAX_PACKET_SIZE_BULK    512
#define MAX_PACKET_SIZE_NOTIFY  16

//
// Ring / staging sizes. The ring must be a power of two.
//
#define USB_LOG_RING_SIZE    SIZE_64KB
#define USB_LOG_RING_MASK    (USB_LOG_RING_SIZE - 1)
#define USB_LOG_STAGING_SIZE SIZE_16KB

//
// Pump cadence: try to flush pending log data every 200 ms, and emit
// one heartbeat line every second.
//
#define USB_LOG_TICK_PERIOD_MS  200
#define USB_LOG_TICKS_PER_LINE  5

//
// ------------------------------------------------------------------
// CDC-ACM descriptor table
// ------------------------------------------------------------------
//

// String descriptor indexes resolved inside Dwc3GadgetDxe:
// 1 = manufacturer, 2 = product, 3 = serial.

STATIC USB_DEVICE_DESCRIPTOR  mDeviceDescriptor = {
  sizeof (USB_DEVICE_DESCRIPTOR),    // Length
  USB_DESC_TYPE_DEVICE,              // DescriptorType
  0x0210,                            // BcdUSB (2.10, minimal BOS supported)
  0xEF,                              // DeviceClass (misc, IAD capable)
  0x02,                              // DeviceSubClass
  0x01,                              // DeviceProtocol
  64,                                // MaxPacketSize0
  0x1D6B,                            // IdVendor ("Linux Foundation")
  0x0102,                            // IdProduct ("Multifunction Composite Gadget")
  0x0100,                            // BcdDevice
  1,                                 // StrManufacturer
  2,                                 // StrProduct
  3,                                 // StrSerialNumber
  1                                  // NumConfigurations
};

#pragma pack (1)

//
// Configuration descriptor blob: CDC control interface (with IAD) +
// CDC data interface. GET_DESCRIPTOR(CONFIG) returns this whole table.
//
typedef struct {
  USB_CONFIG_DESCRIPTOR                    Config;
  USB_INTERFACE_ASSOCIATION_DESCRIPTOR     Iad;
  USB_INTERFACE_DESCRIPTOR                 CommInterface;
  UINT8                                    CdcHeader[5];
  UINT8                                    CdcAcm[4];
  UINT8                                    CdcUnion[5];
  UINT8                                    CdcCallMgmt[5];
  USB_ENDPOINT_DESCRIPTOR                  NotifyEndpoint;
  USB_INTERFACE_DESCRIPTOR                 DataInterface;
  USB_ENDPOINT_DESCRIPTOR                  InEndpoint;
  USB_ENDPOINT_DESCRIPTOR                  OutEndpoint;
} USB_LOG_CONFIG_DESCRIPTOR;

#pragma pack ()

STATIC USB_LOG_CONFIG_DESCRIPTOR  mConfigDescriptor = {
  {                                     // USB_CONFIG_DESCRIPTOR
    sizeof (USB_CONFIG_DESCRIPTOR),     // Length
    USB_DESC_TYPE_CONFIG,               // DescriptorType
    sizeof (USB_LOG_CONFIG_DESCRIPTOR), // TotalLength (filled below)
    2,                                  // NumInterfaces
    1,                                  // ConfigurationValue
    0,                                  // Configuration (string)
    CONFIG_DESC_ATTRIBUTES,             // Attributes
    0                                   // MaxPower (self-powered)
  },
  {                                     // IAD: CDC-ACM function
    sizeof (USB_INTERFACE_ASSOCIATION_DESCRIPTOR),
    USB_DESC_TYPE_INTERFACE_ASSOCIATION,
    0,                                  // FirstInterface
    2,                                  // InterfaceCount
    0x02,                               // FunctionClass (CDC)
    0x02,                               // FunctionSubClass (ACM)
    0x01,                               // FunctionProtocol (AT commands)
    0                                   // iFunction
  },
  {                                     // Communication interface
    sizeof (USB_INTERFACE_DESCRIPTOR),
    USB_DESC_TYPE_INTERFACE,
    0,                                  // InterfaceNumber
    0,                                  // AlternateSetting
    1,                                  // NumEndpoints (notification)
    0x02,                               // InterfaceClass (CDC)
    0x02,                               // InterfaceSubClass (ACM)
    0x01,                               // InterfaceProtocol (AT)
    0                                   // Interface (string)
  },
  {                                     // CDC header functional descriptor
    0x05, 0x24, 0x00, 0x10, 0x01        // bcdCDC 1.10
  },
  {                                     // CDC ACM functional descriptor
    0x04, 0x24, 0x02, 0x02              // SET/GET_LINE_CODING +
  },                                    // SET_CONTROL_LINE_STATE supported
  {                                     // CDC union functional descriptor
    0x05, 0x24, 0x06, 0x00, 0x01        // master 0, slave 1
  },
  {                                     // CDC call management descriptor
    0x05, 0x24, 0x01, 0x00, 0x01        // no call mgmt, data if 1
  },
  {                                     // Notification endpoint (INTR IN)
    sizeof (USB_ENDPOINT_DESCRIPTOR),
    USB_DESC_TYPE_ENDPOINT,
    0x83,                               // EndpointAddress (EP3 IN)
    0x03,                               // Attributes (interrupt)
    MAX_PACKET_SIZE_NOTIFY,             // MaxPacketSize
    2                                   // Interval
  },
  {                                     // CDC data interface
    sizeof (USB_INTERFACE_DESCRIPTOR),
    USB_DESC_TYPE_INTERFACE,
    1,                                  // InterfaceNumber
    0,                                  // AlternateSetting
    2,                                  // NumEndpoints
    0x0A,                               // InterfaceClass (CDC data)
    0x00,                               // InterfaceSubClass
    0x00,                               // InterfaceProtocol
    0                                   // Interface (string)
  },
  {                                     // Bulk IN (log stream)
    sizeof (USB_ENDPOINT_DESCRIPTOR),
    USB_DESC_TYPE_ENDPOINT,
    0x81,                               // EndpointAddress (EP1 IN)
    0x02,                               // Attributes (bulk)
    MAX_PACKET_SIZE_BULK,               // MaxPacketSize
    0                                   // Interval (N/A for bulk)
  },
  {                                     // Bulk OUT (host -> device)
    sizeof (USB_ENDPOINT_DESCRIPTOR),
    USB_DESC_TYPE_ENDPOINT,
    0x01,                               // EndpointAddress (EP1 OUT)
    0x02,                               // Attributes (bulk)
    MAX_PACKET_SIZE_BULK,               // MaxPacketSize
    0                                   // Interval (N/A for bulk)
  }
};

//
// ------------------------------------------------------------------
// Log ring buffer and pump
// ------------------------------------------------------------------
//

STATIC USB_DEVICE_PROTOCOL       *mUsbDevice;
STATIC ROCKCHIP_USB_LOG_PROTOCOL  mUsbLogProtocol;

STATIC UINT8   *mRing;
STATIC UINT64   mRingHead;             // monotonic write index
STATIC UINT64   mRingTail;             // monotonic consumed index
STATIC UINT8   *mStaging;
STATIC UINTN    mInFlight;             // bytes handed to Send(), not acked
STATIC BOOLEAN  mSending;
STATIC UINT32   mTick;
STATIC UINT64   mLineCounter;
STATIC EFI_EVENT mPumpEvent;
// AdvLogger 格式化行游标（Message=NULL 起，逐行推进）
STATIC ADVANCED_LOGGER_ACCESS_MESSAGE_LINE_ENTRY  mAdvLineEntry;

//
// ramoops 镜像（vendor U-Boot persistent_ram_buffer 格式，Android pstore 可读）：
// 把 UEFI 日志追加进 U-Boot 在 ramoops@110000 写的控制台缓冲——
// 无串口设备的诊断回路：固件挂死后重启进 Android，/sys/fs/pstore 里就是日志。
// 格式参照 vendor arch/arm/mach-rockchip/pstore.c（sig=DBGC, start/size 游标）。
//
typedef struct {
  UINT32 Sig;    // 0x43474244
  UINT32 Start;  // 写游标
  UINT32 Size;   // 有效长度
  UINT8 Data[1]; // 柔性数组
} RAMOOPS_BUF;

#define RAMOOPS_SIG          0x43474244U
#define RAMOOPS_SCAN_BASE    0x00110000U
#define RAMOOPS_SCAN_SIZE    0x000E0000U
STATIC RAMOOPS_BUF *mRamoosBuf;
STATIC UINTN        mRamoosCap;   // data 容量（保守：到下一个 sig 或区尾）

//
// RX callback: the log link does not consume host data. Freeing the
// buffer fulfils the EFI_USB_DEVICE_PROTOCOL contract.
//
STATIC
VOID
UsbLogDataReceived (
  IN UINTN  Size,
  IN VOID   *Buffer
  )
{
  if (Buffer != NULL) {
    FreePool (Buffer);
  }
}

STATIC
VOID
UsbLogPump (
  VOID
  );

//
// TX callback: previous bulk-IN transfer completed, pump more data.
//
STATIC
VOID
UsbLogDataSent (
  IN UINT8  EndpointIndex
  )
{
  mSending  = FALSE;
  mRingTail += mInFlight;
  mInFlight = 0;

  UsbLogPump ();
}

//
// Copy as much contiguous pending data as possible into the staging
// buffer and hand it to the gadget driver.
//
STATIC
VOID
UsbLogPump (
  VOID
  )
{
  UINTN  Used;
  UINTN  Chunk;
  UINTN  Index;

  if (mSending || (mUsbDevice == NULL)) {
    return;
  }

  Used = (UINTN)(mRingHead - mRingTail);
  if (Used == 0) {
    return;
  }

  Chunk = MIN (Used, USB_LOG_STAGING_SIZE);

  for (Index = 0; Index < Chunk; Index++) {
    mStaging[Index] = mRing[(mRingTail + Index) & USB_LOG_RING_MASK];
  }

  if (EFI_ERROR (mUsbDevice->Send (1, Chunk, mStaging))) {
    //
    // Controller busy or unconfigured: retry on the next tick.
    //
    return;
  }

  mSending  = TRUE;
  mInFlight = Chunk;
}

//
// ROCKCHIP_USB_LOG_PROTOCOL.Write
//
STATIC
EFI_STATUS
EFIAPI
UsbLogWrite (
  IN ROCKCHIP_USB_LOG_PROTOCOL  *This,
  IN CONST VOID                 *Buffer,
  IN UINTN                      Size
  )
{
  UINTN   Index;
  UINT64  Overflow;

  if ((Buffer == NULL) || (Size == 0)) {
    return EFI_INVALID_PARAMETER;
  }

  if (mRing == NULL) {
    return EFI_NOT_READY;
  }

  for (Index = 0; Index < Size; Index++) {
    mRing[mRingHead & USB_LOG_RING_MASK] = ((CONST UINT8 *)Buffer)[Index];
    mRingHead++;
  }

  //
  // Drop the oldest bytes when the writer got ahead of the link.
  //
  if ((mRingHead - mRingTail) > USB_LOG_RING_SIZE) {
    Overflow = (mRingHead - mRingTail) - USB_LOG_RING_SIZE;
    mRingTail += Overflow;
    This->Dropped += Overflow;
  }

  //
  // Opportunistic flush; the periodic tick also pumps.
  //
  UsbLogPump ();

  return EFI_SUCCESS;
}

//
// Heartbeat + pump tick.
//
// ramoops：扫描 ramoops@110000 区找 U-Boot 写的 persistent_ram_buffer
// （sig=DBGC）。容量保守取「到下一个 sig 或扫描区尾」距离的一半。
//
STATIC
VOID
RamoopsInit (
  VOID
  )
{
  UINTN  Addr;
  UINTN  Next;
  UINTN  RegionEnd;

  mRamoosBuf = NULL;
  RegionEnd  = RAMOOPS_SCAN_BASE + RAMOOPS_SCAN_SIZE;

  for (Addr = RAMOOPS_SCAN_BASE; Addr + 12 <= RegionEnd; Addr += 4) {
    if (MmioRead32 (Addr) == RAMOOPS_SIG) {
      mRamoosBuf = (RAMOOPS_BUF *)Addr;
      Next = RegionEnd;
      UINTN  Scan;
      for (Scan = Addr + 12; Scan + 4 <= RegionEnd; Scan += 4) {
        if (MmioRead32 (Scan) == RAMOOPS_SIG) {
          Next = Scan;
          break;
        }
      }
      mRamoosCap = (Next - Addr - 12) / 2;
      //
      // 区容量含 12 字节头：data 可用 = 区大小-12。boot-log 区 0x8000
      // → data 上限 0x7FF4，再留 12 字节余量防越界写进下一区头。
      //
      if (mRamoosCap > 0x7F00) {
        mRamoosCap = 0x7F00;
      }
      DEBUG ((DEBUG_INFO, "UsbLog: ramoops @0x%lx start=%u size=%u cap=%u\n", (UINT64)(UINTN)mRamoosBuf, mRamoosBuf->Start, mRamoosBuf->Size, mRamoosCap));
      break;
    }
  }
}

STATIC
VOID
RamoopsAppend (
  IN CONST CHAR8  *Line,
  IN UINTN         Len
  )
{
  UINTN  Index;

  if ((mRamoosBuf == NULL) || (mRamoosCap == 0) || (Line == NULL) || (Len == 0)) {
    return;
  }

  for (Index = 0; Index < Len; Index++) {
    UINT32  Pos;

    if (mRamoosBuf->Start >= mRamoosCap) {
      mRamoosBuf->Start = 0;
    }

    Pos                   = mRamoosBuf->Start;
    mRamoosBuf->Data[Pos] = Line[Index];
    mRamoosBuf->Start     = Pos + 1;

    if (mRamoosBuf->Size < mRamoosCap) {
      mRamoosBuf->Size++;
    }
  }
}

STATIC
VOID
UsbLogTick (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  CHAR8  Line[48];
  UINTN  Length;

  mTick++;

  if ((mTick % USB_LOG_TICKS_PER_LINE) == 0) {
    mLineCounter++;
    Length = AsciiSPrint (
               Line,
               sizeof (Line),
               "UEFI USB log %lu\r\n",
               mLineCounter
               );
    mUsbLogProtocol.Write (&mUsbLogProtocol, Line, Length);
  }

  //
//

  // AdvLogger 排空：DEBUG() 全量流（内存缓冲，BaseDebugLibAdvancedLogger 写入）
  // 逐行经 CDC-ACM 发往 PC。游标指向物理缓冲内，跨 tick 保持。
  //
  {
    EFI_STATUS  DrainStatus;

    do {
      DrainStatus = AdvancedLoggerAccessLibGetNextFormattedLine (&mAdvLineEntry);

      if (EFI_ERROR (DrainStatus) ||
          (mAdvLineEntry.Message == NULL) || (mAdvLineEntry.MessageLen == 0)) {
        break;
      }

      mUsbLogProtocol.Write (&mUsbLogProtocol, mAdvLineEntry.Message, mAdvLineEntry.MessageLen);
      RamoopsAppend (mAdvLineEntry.Message, mAdvLineEntry.MessageLen);
      mUsbLogProtocol.Write (&mUsbLogProtocol, "\r\n", 2);
    } while (TRUE);
  }

  UsbLogPump ();
}

//
// 启动进度事件（DXE 调度 / EndOfDxe / ReadyToBoot）。
// 让 ttyACM0 输出真实的启动阶段时间线——M2 定位刚需。
//
STATIC UINTN  mProgressSeq = 0;

STATIC
VOID
EFIAPI
UsbLogProgressEvent (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  CHAR8  Line[64];
  UINTN  Length;

  mProgressSeq++;

  Length = AsciiSPrint (
             Line,
             sizeof (Line),
             "USBL: %a #%u\r\n",
             (CONST CHAR8 *)Context,
             (UINT32)mProgressSeq
             );

  mUsbLogProtocol.Write (&mUsbLogProtocol, Line, Length);
}

//
// ------------------------------------------------------------------
// Driver entry
// ------------------------------------------------------------------
//

EFI_STATUS
EFIAPI
UsbLogDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  VOID        *ConfigResponse;

  Status = gBS->LocateProtocol (
                  &gUsbDeviceProtocolGuid,
                  NULL,
                  (VOID **)&mUsbDevice
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "UsbLogDxe: no USB_DEVICE_PROTOCOL: %r\n", Status));
    return Status;
  }

  mRing    = AllocatePool (USB_LOG_RING_SIZE);
  mStaging = AllocatePool (USB_LOG_STAGING_SIZE);
  if ((mRing == NULL) || (mStaging == NULL)) {
    DEBUG ((DEBUG_ERROR, "UsbLogDxe: ring allocation failed\n"));
    return EFI_OUT_OF_RESOURCES;
  }
  ZeroMem (mRing, USB_LOG_RING_SIZE);

  //
  // ramoops 缓冲定位（U-Boot 写的控制台区，Android pstore 可读）
  //
  RamoopsInit ();

  mUsbLogProtocol.Revision = ROCKCHIP_USB_LOG_PROTOCOL_REVISION;
  mUsbLogProtocol.Write    = UsbLogWrite;
  mUsbLogProtocol.Dropped  = 0;

  mConfigDescriptor.Config.TotalLength = sizeof (USB_LOG_CONFIG_DESCRIPTOR);
  ConfigResponse                       = &mConfigDescriptor;

  //
  // Bring up the gadget controller: the PC enumerates a CDC-ACM modem
  // and the log stream starts flowing once it opens the port.
  //
  Status = mUsbDevice->Start (
                         &mDeviceDescriptor,
                         &ConfigResponse,
                         UsbLogDataReceived,
                         UsbLogDataSent
                         );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "UsbLogDxe: gadget Start failed: %r\n", Status));
    return Status;
  }

  DEBUG ((
    DEBUG_INFO,
    "UsbLogDxe: CDC-ACM log gadget started (VID 0x1d6b PID 0x0102)\n"
    ));

  Status = gBS->CreateEvent (
                  EVT_TIMER | EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  UsbLogTick,
                  NULL,
                  &mPumpEvent
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gBS->SetTimer (
                  mPumpEvent,
                  TimerPeriodic,
                  USB_LOG_TICK_PERIOD_MS * 10000
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // 启动进度事件：DXE 调度 / EndOfDxe / ReadyToBoot。
  // ttyACM0 上会依次打出 "USBL: <阶段> #n"——M2 判定"固件走到哪了"的时间线。
  //
  {
    struct {
      EFI_GUID    *Group;
      CONST CHAR8  *Label;
    } ProgressGroups[] = {
      { &gEfiEventDxeDispatchGuid,   "DXE dispatch" },
      { &gEfiEndOfDxeEventGroupGuid, "EndOfDxe"     },
      { &gEfiEventReadyToBootGuid,   "ReadyToBoot"  },
    };
    UINTN  Pg;

    for (Pg = 0; Pg < sizeof (ProgressGroups) / sizeof (ProgressGroups[0]); Pg++) {
      EFI_EVENT  ProgressEvent;

      Status = gBS->CreateEventEx (
                      EVT_NOTIFY_SIGNAL,
                      TPL_CALLBACK,
                      UsbLogProgressEvent,
                      (VOID *)ProgressGroups[Pg].Label,
                      ProgressGroups[Pg].Group,
                      &ProgressEvent
                      );
      if (EFI_ERROR (Status)) {
        DEBUG ((
          DEBUG_ERROR,
          "UsbLogDxe: progress event %u failed: %r\n",
          Pg,
          Status
          ));
      }
    }
  }

  Status = gBS->InstallProtocolInterface (
                  &ImageHandle,
                  &gRockchipUsbLogProtocolGuid,
                  EFI_NATIVE_INTERFACE,
                  &mUsbLogProtocol
                  );

  return Status;
}
