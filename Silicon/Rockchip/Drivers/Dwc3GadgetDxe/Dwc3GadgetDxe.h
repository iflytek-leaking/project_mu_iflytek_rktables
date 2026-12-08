/** @file

  DWC3 gadget driver internal definitions.

  Copyright (c) 2025, mu-rk3588 project

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef DWC3_GADGET_DXE_H_
#define DWC3_GADGET_DXE_H_

#include <Uefi/UefiBaseType.h>

#include "Dwc3Hw.h"

//
// Physical endpoint numbers (direction bit included, like Linux dwc3)
//
#define DWC3_PHY_EP0_OUT   0
#define DWC3_PHY_EP0_IN    1
#define DWC3_PHY_BULK_OUT  2   // USB endpoint 0x01
#define DWC3_PHY_BULK_IN   3   // USB endpoint 0x81

//
// Endpoint index reported through the USB_DEVICE_PROTOCOL callbacks,
// as specified in the endpoint descriptors (endpoint number only).
//
#define USB_EP_INDEX_BULK  1

//
// EP0 state machine phases
//
typedef enum {
  Ep0SetupPhase,
  Ep0DataPhase,
  Ep0StatusPhase,
} DWC3_EP0_STATE;

typedef enum {
  Ep0NextNone,
  Ep0NextNrdyData,
  Ep0NextNrdyStatus,
} DWC3_EP0_NEXT_EVENT;

#define DWC3_EVENT_BUFFER_SIZE  SIZE_4KB
#define DWC3_TRB_RING_COUNT     8    // 7 usable + 1 link TRB

typedef struct {
  UINTN     Base;                    // Controller register base
  //
  // Consumer-provided descriptors and callbacks (EFI_USB_DEVICE_PROTOCOL)
  //
  USB_DEVICE_DESCRIPTOR    *DeviceDescriptor;
  VOID                     **ConfigDescriptors;
  USB_DEVICE_RX_CALLBACK   RxCallback;
  USB_DEVICE_TX_CALLBACK   TxCallback;

  BOOLEAN    Started;
  BOOLEAN    Configured;             // Host sent SET_CONFIGURATION(nz)

  //
  // DMA memory (dedicated aligned pages)
  //
  VOID      *EventBuffer;
  UINT32    EventIndex;
  DWC3_TRB  *Ep0Trb;                 // one TRB slot, reused per phase
  VOID      *SetupBuffer;            // 8-byte SETUP packet target
  VOID      *Ep0OutBuffer;           // control OUT data (line coding...)
  DWC3_TRB  *BulkInTrb;              // TRB ring for the log stream
  UINT32    BulkInEnqueue;
  VOID      *BulkOutBuffer;          // RX scratch for bulk OUT

  //
  // EP0 state machine
  //
  DWC3_EP0_STATE       Ep0State;
  DWC3_EP0_NEXT_EVENT  Ep0NextEvent;
  BOOLEAN              Ep0ThreeStage;
  BOOLEAN              Ep0ExpectIn;
  BOOLEAN              Ep0TransferActive;

  //
  // Bulk IN transfer state
  //
  BOOLEAN  BulkInActive;

  //
  // CDC line coding reported over GET_LINE_CODING
  //
  UINT8    LineCoding[7];

  EFI_EVENT  PollEvent;
  EFI_EVENT  ExitBootEvent;
} DWC3_GADGET_DEV;

#endif // DWC3_GADGET_DXE_H_
