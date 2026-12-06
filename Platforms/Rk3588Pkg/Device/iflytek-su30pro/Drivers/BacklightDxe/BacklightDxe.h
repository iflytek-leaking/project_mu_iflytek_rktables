/** @file
  Backlight control protocol for the iFlytek SU30 Pro (RK3588S, board v11).

  This protocol is produced by BacklightDxe once the KTZ8868 boost converter,
  the panel rails (VSP/VSN) and the PWM dimming input are up.  It is the only
  sanctioned way for other UEFI components (setup UI, boot splash, diagnostic
  shell) to change the panel brightness.

  The protocol is intentionally board-local: the GUID is not declared in any
  package DEC yet.  Consumers that need it can include this header directly
  (or promote the GUID into Rk3588Pkg.dec later).

  Brightness is expressed in whole percent of the PWM duty cycle
  (0 = off, 100 = 25000 ns / 25000 ns).  It is a *linear duty* control, not a
  perceptual one: the KTZ8868 dims linearly with duty, while the eye is
  roughly logarithmic, so low percentages look "darker than expected".
  See work/REPORT_backlight.md for the conversion and the vendor brightness
  table comparison.

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef IFLYTEK_BACKLIGHT_PROTOCOL_H_
#define IFLYTEK_BACKLIGHT_PROTOCOL_H_

#include <Uefi/UefiBaseType.h>

#define IFLYTEK_BACKLIGHT_PROTOCOL_GUID \
  { 0x6f0d3c1a, 0x2b8e, 0x4c57, { 0x9a, 0x41, 0x5e, 0xd2, 0x1c, 0x7b, 0x03, 0x8f } }

#define IFLYTEK_BACKLIGHT_PROTOCOL_REVISION  0x00010000

#define IFLYTEK_BACKLIGHT_MAX_PERCENT  100

typedef struct _IFLYTEK_BACKLIGHT_PROTOCOL IFLYTEK_BACKLIGHT_PROTOCOL;

/**
  Set the panel backlight brightness.

  The driver converts the percentage into a PWM duty cycle over the fixed
  25 us period (40 kHz) and reprograms PWM6 channel 2.  The backlight stays
  enabled; a percentage of 0 produces a permanent low level on the dimming
  input, which turns the LEDs off without touching the KTZ8868 enable
  registers.

  @param[in] This     Protocol instance pointer.
  @param[in] Percent  Brightness, 0..100 (100 = full duty).

  @retval EFI_SUCCESS            Brightness applied.
  @retval EFI_INVALID_PARAMETER  Percent is greater than 100.
  @retval EFI_DEVICE_ERROR       The PWM controller rejected the update.
**/
typedef
EFI_STATUS
(EFIAPI *IFLYTEK_BACKLIGHT_SET_BRIGHTNESS)(
  IN CONST IFLYTEK_BACKLIGHT_PROTOCOL  *This,
  IN UINT8                             Percent
  );

/**
  Read back the brightness last programmed by SetBrightness (or the 50 %
  default applied during driver initialisation).

  @param[in]  This     Protocol instance pointer.
  @param[out] Percent  Receives the current brightness, 0..100.

  @retval EFI_SUCCESS            Brightness returned.
  @retval EFI_INVALID_PARAMETER  Percent is NULL.
**/
typedef
EFI_STATUS
(EFIAPI *IFLYTEK_BACKLIGHT_GET_BRIGHTNESS)(
  IN CONST IFLYTEK_BACKLIGHT_PROTOCOL  *This,
  OUT UINT8                            *Percent
  );

struct _IFLYTEK_BACKLIGHT_PROTOCOL {
  UINT32                             Revision;
  IFLYTEK_BACKLIGHT_SET_BRIGHTNESS   SetBrightness;
  IFLYTEK_BACKLIGHT_GET_BRIGHTNESS   GetBrightness;
};

extern EFI_GUID  gIflytekBacklightProtocolGuid;

#endif // IFLYTEK_BACKLIGHT_PROTOCOL_H_
