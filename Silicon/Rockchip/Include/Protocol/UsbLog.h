/** @file

  Rockchip USB gadget log protocol.

  Produced by UsbLogDxe: appends text to the CDC-ACM log stream that
  the PC reads from /dev/ttyACM0 once the Type-C port is enumerated.

  Copyright (c) 2025, mu-rk3588 project

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef _ROCKCHIP_USB_LOG_PROTOCOL_H_
#define _ROCKCHIP_USB_LOG_PROTOCOL_H_

#include <Uefi/UefiBaseType.h>

#define ROCKCHIP_USB_LOG_PROTOCOL_GUID \
  { 0x5b8f2a1c, 0x9d3e, 0x4c47, { 0xa1, 0x6b, 0x2f, 0x08, 0xd3, 0x9e, 0x74, 0x55 } }

#define ROCKCHIP_USB_LOG_PROTOCOL_REVISION  0x00000001

/**
  Append ASCII text to the USB log ring buffer.

  The call never blocks: when the host is not listening the data is
  buffered, and dropped (oldest first) once the ring is full.

  @param[in] This      Protocol instance.
  @param[in] Buffer    ASCII text (need not be NUL terminated).
  @param[in] Size      Size of Buffer in bytes.

  @retval EFI_SUCCESS            Data buffered.
  @retval EFI_INVALID_PARAMETER  Buffer was NULL.
**/
//
// 先前置声明：直接在参数表里写 struct _ROCKCHIP_... 会产生一个
// "原型作用域"的独立类型，与后面定义的结构体不同，赋值时会报
// incompatible pointer type。
//
typedef struct _ROCKCHIP_USB_LOG_PROTOCOL  ROCKCHIP_USB_LOG_PROTOCOL;

typedef
EFI_STATUS
(EFIAPI *ROCKCHIP_USB_LOG_WRITE) (
  IN ROCKCHIP_USB_LOG_PROTOCOL  *This,
  IN CONST VOID                 *Buffer,
  IN UINTN                      Size
  );

typedef struct _ROCKCHIP_USB_LOG_PROTOCOL {
  //
  // Protocol revision (ROCKCHIP_USB_LOG_PROTOCOL_REVISION)
  //
  UINT64                    Revision;
  //
  // Append text to the log stream.
  //
  ROCKCHIP_USB_LOG_WRITE    Write;
  //
  // Number of bytes dropped because the ring was full.
  //
  UINT64                    Dropped;
} ROCKCHIP_USB_LOG_PROTOCOL;

extern EFI_GUID  gRockchipUsbLogProtocolGuid;

#endif // _ROCKCHIP_USB_LOG_PROTOCOL_H_
