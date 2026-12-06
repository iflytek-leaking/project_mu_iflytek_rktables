/** @file
  KTZ8868 backlight driver for the iFlytek SU30 Pro (RK3588S, board v11).

  Hardware, from rk3588s-tablet-su30pro-v11.dtsi:

    - KTZ8868 boost/backlight converter on I2C8, slave address 0x11
    - PWM dimming on PWM6, i.e. controller block 1 / channel 2 (0xfebd0020),
      period 25000 ns (40 kHz)
    - backlight enable GPIO1_A1, active high
    - converter supply enable GPIO3_PC5 ("vcc3v3_ktz8868"), active high
    - panel rails VSP_EN = GPIO0_PC3, VSN_EN = GPIO3_PC6, active high

  Power-on order (do not reorder):

    1. GPIO3_PC5 = 1, wait at least 10 ms for the rail to settle
    2. KTZ8868 ten-register init sequence, 0x01 (backlight enable) last
    3. VSP_EN = 1, VSN_EN = 1
    4. PWM6 = 25000 ns period, 50 % duty, started
    5. BL_EN (GPIO1_A1) = 1

  The register sequence is copied verbatim from the vendor driver
  drivers/regulator/ktz8868-regulator.c (ktz8868_en_default_reg).  Each
  register is written with its own two-byte I2C transaction: the register
  addresses are not consecutive, and 0x01 must be the final write.

  Bus selection: the Rockchip I2C driver installs one EFI_I2C_MASTER_PROTOCOL
  per bus and tags the same handle with ROCKCHIP_I2C_MASTER_PROTOCOL, whose
  Bus field is the DTS bus number.  Bus 8 is matched on that field; there is
  no device-path parsing or PCD guessing.

  Ordering with I2cDxe: the depex only guarantees that RK3588Dxe has applied
  the platform configuration.  I2cDxe has an empty depex and may be
  dispatched after this driver, so the I2C master is consumed from a protocol
  notify callback (the same pattern as Rtc8563PlatformDxe) instead of being
  looked up once in the entry point.

  Pin muxing: Rk3588PlatformLib::I2cIomux() has no case for bus 8, and
  nothing in DXE muxes PWM6, so this driver programs both muxes itself before
  using them:

    - i2c8_scl_m2 / i2c8_sda_m2 = GPIO1_D6 / GPIO1_D7, function 9
    - pwm6_m1 = GPIO4_C1, function 11

  Both are idempotent with respect to the pinctrl state left behind by
  U-Boot (which uses the same DTS nodes).

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>

#include <Library/DebugLib.h>
#include <Library/GpioLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PWMLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include <Protocol/I2cMaster.h>
#include <Protocol/RockchipI2cMasterProtocol.h>

#include "BacklightDxe.h"

//
// KTZ8868 wiring.
//
#define KTZ8868_I2C_BUS      8
#define KTZ8868_I2C_ADDRESS  0x11

//
// vcc3v3_ktz8868 enable: GPIO3_PC5, active high.  The rail must be stable for
// at least 10 ms before the first I2C access; 15 ms leaves margin for the
// load switch ramp.
//
#define KTZ8868_VCC_GPIO_BANK  3
#define KTZ8868_VCC_GPIO_PIN   GPIO_PIN_PC5
#define KTZ8868_VCC_SETTLE_US  15000

//
// Panel rails: VSP_EN = GPIO0_PC3, VSN_EN = GPIO3_PC6, both active high.
//
#define PANEL_VSP_EN_GPIO_BANK  0
#define PANEL_VSP_EN_GPIO_PIN   GPIO_PIN_PC3
#define PANEL_VSN_EN_GPIO_BANK  3
#define PANEL_VSN_EN_GPIO_PIN   GPIO_PIN_PC6

//
// Backlight enable: GPIO1_A1, active high.  Kept low until the converter is
// programmed and the PWM is running.
//
#define BACKLIGHT_EN_GPIO_BANK  1
#define BACKLIGHT_EN_GPIO_PIN   GPIO_PIN_PA1

//
// PWM dimming input: DTS <&pwm6 0 25000 0>.
//
// ControllerID is the register block, not the DTS controller number: pwm6 is
// in the 0xfebd0000 block (controller 1), channel 2 -> 0xfebd0020.
//
// Polarity FALSE mirrors DTS flag 0 (PWM_POLARITY_NORMAL) and selects
// RkPwmSetConfig's PWM_DUTY_POSTIVE | PWM_INACTIVE_NEGATIVE setting, i.e.
// the output is high for DutyNs out of the 25000 ns period.
//
#define BACKLIGHT_PWM_CONTROLLER   1
#define BACKLIGHT_PWM_CHANNEL      2
#define BACKLIGHT_PWM_PERIOD_NS    25000
#define BACKLIGHT_PWM_DEFAULT_PCT  50

//
// Pin muxes this driver programs itself (see the file header).
//
#define I2C8_SCL_GPIO_BANK   1
#define I2C8_SCL_GPIO_PIN    GPIO_PIN_PD6
#define I2C8_SDA_GPIO_BANK   1
#define I2C8_SDA_GPIO_PIN    GPIO_PIN_PD7
#define I2C8_PIN_FUNCTION    9

#define PWM6_GPIO_BANK       4
#define PWM6_GPIO_PIN        GPIO_PIN_PC1
#define PWM6_PIN_FUNCTION    11

typedef struct {
  UINT8    Register;
  UINT8    Value;
} KTZ8868_REGISTER_VALUE;

//
// ktz8868_en_default_reg[] from the vendor kernel driver.  0x01
// (BACKLIGHT_ENABLE) must remain the last entry.
//
STATIC CONST KTZ8868_REGISTER_VALUE  mKtz8868InitSequence[] = {
  { 0x0C, 0x32 },   // LCD_BOOST_CFG
  { 0x0D, 0x28 },   // OUT_CFG_VPOS
  { 0x0E, 0x28 },   // OUT_CFG_VNEG
  { 0x09, 0x99 },   // LCD_BIAS_CFG1
  { 0x02, 0xBB },   // BL_CFG1
  { 0x03, 0x8D },   // BL_CFG2
  { 0x08, 0x3F },   // BL_EN
  { 0x11, 0x77 },   // BL_OPTION2
  { 0x15, 0x58 },   // PWM_UP_DOWN_RAMP_AND_IFS
  { 0x01, 0x01 }    // BACKLIGHT_ENABLE - must stay last
};

EFI_GUID  gIflytekBacklightProtocolGuid = IFLYTEK_BACKLIGHT_PROTOCOL_GUID;

STATIC PWM_DATA  mBacklightPwm = {
  .ControllerID = BACKLIGHT_PWM_CONTROLLER,
  .ChannelID    = BACKLIGHT_PWM_CHANNEL,
  .PeriodNs     = BACKLIGHT_PWM_PERIOD_NS,
  .DutyNs       = 0,        // programmed during initialisation
  .Polarity     = FALSE     // normal polarity, see the PWM comment above
};

STATIC IFLYTEK_BACKLIGHT_PROTOCOL  mBacklightProtocol;
STATIC EFI_HANDLE                  mBacklightHandle       = NULL;
STATIC UINT8                       mCurrentPercent        = 0;
STATIC BOOLEAN                     mBacklightReady        = FALSE;
STATIC BOOLEAN                     mBacklightFailed       = FALSE;
STATIC VOID                       *mI2cNotifyRegistration = NULL;

/**
  Program the PWM duty cycle of the dimming input.

  Disabling is deliberately not implemented: a duty of 0 drives the dimming
  input low for the whole period, which switches the LED current off without
  touching any KTZ8868 register.

  @param[in] DutyNs  High time in nanoseconds, 0..BACKLIGHT_PWM_PERIOD_NS.

  @retval EFI_SUCCESS       Duty programmed.
  @retval EFI_DEVICE_ERROR  RkPwmSetConfig() failed.
**/
STATIC
EFI_STATUS
BacklightSetDuty (
  IN UINT32  DutyNs
  )
{
  RETURN_STATUS  Status;

  if (DutyNs > BACKLIGHT_PWM_PERIOD_NS) {
    DutyNs = BACKLIGHT_PWM_PERIOD_NS;
  }

  mBacklightPwm.DutyNs = DutyNs;
  Status               = RkPwmSetConfig (&mBacklightPwm);
  if (RETURN_ERROR (Status)) {
    DEBUG ((
      DEBUG_ERROR,
      "%a: RkPwmSetConfig (duty %d ns) failed: %r\n",
      __func__,
      DutyNs,
      Status
      ));
    return EFI_DEVICE_ERROR;
  }

  return EFI_SUCCESS;
}

/**
  IFLYTEK_BACKLIGHT_PROTOCOL.SetBrightness().

  @param[in] This     Protocol instance pointer.
  @param[in] Percent  Brightness, 0..100.

  @retval EFI_SUCCESS            Brightness applied.
  @retval EFI_INVALID_PARAMETER  Percent is greater than 100.
  @retval EFI_DEVICE_ERROR       The PWM controller rejected the update.
**/
STATIC
EFI_STATUS
EFIAPI
BacklightSetBrightness (
  IN CONST IFLYTEK_BACKLIGHT_PROTOCOL  *This,
  IN UINT8                             Percent
  )
{
  EFI_STATUS  Status;
  UINT32      DutyNs;

  if (Percent > IFLYTEK_BACKLIGHT_MAX_PERCENT) {
    return EFI_INVALID_PARAMETER;
  }

  //
  // 25000 * 100 = 2.5e6, well inside UINT32.
  //
  DutyNs = (UINT32)Percent * BACKLIGHT_PWM_PERIOD_NS / 100;
  Status = BacklightSetDuty (DutyNs);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  mCurrentPercent = Percent;
  DEBUG ((DEBUG_INFO, "%a: brightness %d%%, duty %d ns\n", __func__, Percent, DutyNs));

  return EFI_SUCCESS;
}

/**
  IFLYTEK_BACKLIGHT_PROTOCOL.GetBrightness().

  @param[in]  This     Protocol instance pointer.
  @param[out] Percent  Receives the current brightness, 0..100.

  @retval EFI_SUCCESS            Brightness returned.
  @retval EFI_INVALID_PARAMETER  Percent is NULL.
**/
STATIC
EFI_STATUS
EFIAPI
BacklightGetBrightness (
  IN CONST IFLYTEK_BACKLIGHT_PROTOCOL  *This,
  OUT UINT8                            *Percent
  )
{
  if (Percent == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Percent = mCurrentPercent;
  return EFI_SUCCESS;
}

/**
  Write one KTZ8868 register: a single two-byte I2C transaction
  (register address, then value).

  @param[in] I2cMaster  I2C master of bus 8.
  @param[in] Register   KTZ8868 register offset.
  @param[in] Value      Value to write.

  @retval EFI_SUCCESS  The transaction completed.
  @retval Others       I2C transfer failed; the error is also logged.
**/
STATIC
EFI_STATUS
Ktz8868WriteRegister (
  IN EFI_I2C_MASTER_PROTOCOL  *I2cMaster,
  IN UINT8                    Register,
  IN UINT8                    Value
  )
{
  UINT8                   Buffer[2];
  EFI_I2C_REQUEST_PACKET  Packet;
  EFI_STATUS              Status;

  Buffer[0] = Register;
  Buffer[1] = Value;

  //
  // One write operation, no repeated start.  Operation[1] is part of the
  // packet type; only the entries below OperationCount are meaningful.
  //
  Packet.OperationCount             = 1;
  Packet.Operation[0].Flags         = 0;
  Packet.Operation[0].LengthInBytes = (UINT32)sizeof (Buffer);
  Packet.Operation[0].Buffer        = Buffer;

  Status = I2cMaster->StartRequest (
                        I2cMaster,
                        KTZ8868_I2C_ADDRESS,
                        &Packet,
                        NULL,
                        NULL
                        );
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_ERROR,
      "%a: I2C write reg 0x%02x = 0x%02x failed: %r\n",
      __func__,
      Register,
      Value,
      Status
      ));
  }

  return Status;
}

/**
  Program the I2C8 and PWM6 pin muxes (see the file header).

  This is not part of the power-on sequence; it only has to happen before the
  first I2C transaction and before the PWM is started.
**/
STATIC
VOID
BacklightSetPinMux (
  VOID
  )
{
  //
  // i2c8_scl_m2 / i2c8_sda_m2: v11.dtsi uses pinctrl-0 = <&i2c8m2_xfer>,
  // which maps to GPIO1_D6 / GPIO1_D7, function 9.
  //
  GpioPinSetFunction (I2C8_SCL_GPIO_BANK, I2C8_SCL_GPIO_PIN, I2C8_PIN_FUNCTION);
  GpioPinSetFunction (I2C8_SDA_GPIO_BANK, I2C8_SDA_GPIO_PIN, I2C8_PIN_FUNCTION);

  //
  // DTS 用的是 pcfg_pull_none_smt。GpioLib 没有 SMT（施密特触发）位的接口，
  // 这里只能设上下拉；SMT 若确有必要需直接写 IOC 寄存器（未验证是否需要）。
  //
  GpioPinSetPull (I2C8_SCL_GPIO_BANK, I2C8_SCL_GPIO_PIN, GPIO_PIN_PULL_NONE);
  GpioPinSetPull (I2C8_SDA_GPIO_BANK, I2C8_SDA_GPIO_PIN, GPIO_PIN_PULL_NONE);

  //
  // pwm6_m1: v11.dtsi uses pinctrl-0 = <&pwm6m1_pins>, which maps to
  // GPIO4_C1, function 11.
  //
  GpioPinSetFunction (PWM6_GPIO_BANK, PWM6_GPIO_PIN, PWM6_PIN_FUNCTION);
  GpioPinSetPull (PWM6_GPIO_BANK, PWM6_GPIO_PIN, GPIO_PIN_PULL_NONE);
}

/**
  Drive an active-high enable pad high and turn it into an output.

  The data latch is written first so that switching the pad from input to
  output never emits a low glitch.

  @param[in] Bank  GPIO bank.
  @param[in] Pin   Pin number within the bank (GPIO_PIN_Pxy).
**/
STATIC
VOID
BacklightAssertEnable (
  IN UINT8  Bank,
  IN UINT8  Pin
  )
{
  GpioPinWrite (Bank, Pin, TRUE);
  GpioPinSetDirection (Bank, Pin, GPIO_PIN_OUTPUT);
}

/**
  Run the KTZ8868/panel power-on sequence.

  On any I2C failure the sequence stops before the panel rails, the PWM and
  the backlight enable are turned on, and the error is propagated.  The 3.3 V
  rail is left enabled: it may already have been powered by U-Boot and
  removing it would also reset the converter state for no benefit.

  @param[in] I2cMaster  I2C master of bus 8.

  @retval EFI_SUCCESS  Backlight is on at 50 %.
  @retval Others       Sequence aborted, backlight stays off.
**/
STATIC
EFI_STATUS
BacklightHardwareInit (
  IN EFI_I2C_MASTER_PROTOCOL  *I2cMaster
  )
{
  EFI_STATUS  Status;
  UINTN       Index;

  BacklightSetPinMux ();

  //
  // Step 1: 3.3 V converter supply, then let it settle.
  //
  BacklightAssertEnable (KTZ8868_VCC_GPIO_BANK, KTZ8868_VCC_GPIO_PIN);
  MicroSecondDelay (KTZ8868_VCC_SETTLE_US);

  //
  // Step 2: KTZ8868 init sequence.  Abort on the first failure: enabling the
  // panel or the backlight with a half-programmed converter can leave
  // VPOS/VNEG at an undefined voltage.
  //
  for (Index = 0; Index < ARRAY_SIZE (mKtz8868InitSequence); Index++) {
    Status = Ktz8868WriteRegister (
               I2cMaster,
               mKtz8868InitSequence[Index].Register,
               mKtz8868InitSequence[Index].Value
               );
    if (EFI_ERROR (Status)) {
      DEBUG ((
        DEBUG_ERROR,
        "%a: KTZ8868 init aborted at step %d/%d (reg 0x%02x), backlight stays off\n",
        __func__,
        Index + 1,
        ARRAY_SIZE (mKtz8868InitSequence),
        mKtz8868InitSequence[Index].Register
        ));
      return Status;
    }
  }

  //
  // Step 3: panel rails.
  //
  BacklightAssertEnable (PANEL_VSP_EN_GPIO_BANK, PANEL_VSP_EN_GPIO_PIN);
  BacklightAssertEnable (PANEL_VSN_EN_GPIO_BANK, PANEL_VSN_EN_GPIO_PIN);

  //
  // Step 4: PWM at 50 %, then start it.
  //
  Status = BacklightSetDuty (BACKLIGHT_PWM_PERIOD_NS * BACKLIGHT_PWM_DEFAULT_PCT / 100);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = RkPwmEnable (&mBacklightPwm);
  if (RETURN_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "%a: RkPwmEnable failed: %r\n", __func__, Status));
    return EFI_DEVICE_ERROR;
  }

  mCurrentPercent = BACKLIGHT_PWM_DEFAULT_PCT;

  //
  // Step 5: backlight enable, last.
  //
  BacklightAssertEnable (BACKLIGHT_EN_GPIO_BANK, BACKLIGHT_EN_GPIO_PIN);

  DEBUG ((
    DEBUG_INFO,
    "%a: KTZ8868 up on I2C%d/0x%02x, PWM controller %d channel %d, %d ns / %d ns, brightness %d%%\n",
    __func__,
    KTZ8868_I2C_BUS,
    KTZ8868_I2C_ADDRESS,
    BACKLIGHT_PWM_CONTROLLER,
    BACKLIGHT_PWM_CHANNEL,
    BACKLIGHT_PWM_PERIOD_NS,
    mBacklightPwm.DutyNs,
    mCurrentPercent
    ));

  return EFI_SUCCESS;
}

/**
  Protocol notify callback: wait for the I2C master of bus 8, bring the
  backlight up once and publish IFLYTEK_BACKLIGHT_PROTOCOL.

  The event is left registered until bus 8 shows up, so a late I2cDxe is
  handled.  Once initialisation has been attempted the event is closed, even
  on failure, to avoid re-running a destructive power sequence.

  @param[in] Event    The protocol notify event.
  @param[in] Context  Not used.
**/
STATIC
VOID
EFIAPI
BacklightI2cMasterNotify (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS                    Status;
  EFI_HANDLE                    *Handles;
  UINTN                         HandleCount;
  UINTN                         Index;
  BOOLEAN                       Found;
  ROCKCHIP_I2C_MASTER_PROTOCOL  *RockchipI2cMaster;
  EFI_I2C_MASTER_PROTOCOL       *I2cMaster;

  //
  // A stale notification can still be queued after the event was closed in a
  // previous invocation; do not touch the event a second time from here.
  //
  if (mBacklightReady || mBacklightFailed) {
    return;
  }

  Handles     = NULL;
  HandleCount = 0;
  Found       = FALSE;
  Status      = gBS->LocateHandleBuffer (
                      ByProtocol,
                      &gRockchipI2cMasterProtocolGuid,
                      NULL,
                      &HandleCount,
                      &Handles
                      );
  if (EFI_ERROR (Status)) {
    //
    // No I2C master yet: this callback runs again when I2cDxe installs one.
    //
    return;
  }

  for (Index = 0; Index < HandleCount; Index++) {
    Status = gBS->HandleProtocol (
                    Handles[Index],
                    &gRockchipI2cMasterProtocolGuid,
                    (VOID **)&RockchipI2cMaster
                    );
    if (EFI_ERROR (Status)) {
      continue;
    }

    if (RockchipI2cMaster->Bus != KTZ8868_I2C_BUS) {
      continue;
    }

    Status = gBS->HandleProtocol (
                    Handles[Index],
                    &gEfiI2cMasterProtocolGuid,
                    (VOID **)&I2cMaster
                    );
    if (EFI_ERROR (Status)) {
      DEBUG ((
        DEBUG_ERROR,
        "%a: bus %d has no EFI_I2C_MASTER_PROTOCOL: %r\n",
        __func__,
        RockchipI2cMaster->Bus,
        Status
        ));
      continue;
    }

    Found = TRUE;
    DEBUG ((
      DEBUG_INFO,
      "%a: found I2C master for bus %d\n",
      __func__,
      RockchipI2cMaster->Bus
      ));

    Status = BacklightHardwareInit (I2cMaster);
    if (EFI_ERROR (Status)) {
      mBacklightFailed = TRUE;
      DEBUG ((
        DEBUG_ERROR,
        "%a: backlight initialisation failed, giving up: %r\n",
        __func__,
        Status
        ));
      gBS->CloseEvent (Event);
      break;
    }

    mBacklightProtocol.Revision      = IFLYTEK_BACKLIGHT_PROTOCOL_REVISION;
    mBacklightProtocol.SetBrightness = BacklightSetBrightness;
    mBacklightProtocol.GetBrightness = BacklightGetBrightness;

    Status = gBS->InstallMultipleProtocolInterfaces (
                    &mBacklightHandle,
                    &gIflytekBacklightProtocolGuid,
                    &mBacklightProtocol,
                    NULL
                    );
    if (EFI_ERROR (Status)) {
      mBacklightFailed = TRUE;
      DEBUG ((
        DEBUG_ERROR,
        "%a: InstallMultipleProtocolInterfaces failed: %r\n",
        __func__,
        Status
        ));
      gBS->CloseEvent (Event);
      break;
    }

    mBacklightReady = TRUE;
    gBS->CloseEvent (Event);
    break;
  }

  if (!Found) {
    //
    // Bus 8 is only instantiated when it is listed in PcdI2cSlaveBuses; this
    // message is the first thing to check when the panel stays dark.
    //
    DEBUG ((
      DEBUG_WARN,
      "%a: no I2C master for bus %d (check PcdI2cSlaveAddresses/PcdI2cSlaveBuses)\n",
      __func__,
      KTZ8868_I2C_BUS
      ));
  }

  FreePool (Handles);
}

/**
  Driver entry point.

  The backlight itself is brought up from BacklightI2cMasterNotify(), because
  I2cDxe may be dispatched after this driver; the entry point only registers
  that notification.

  @param[in] ImageHandle  Image handle of this driver.
  @param[in] SystemTable  Pointer to the EFI system table.

  @retval EFI_SUCCESS  Notification registered.
  @retval Others       Event creation or registration failed.
**/
EFI_STATUS
EFIAPI
BacklightDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  EFI_EVENT   Event;

  mBacklightProtocol.Revision      = IFLYTEK_BACKLIGHT_PROTOCOL_REVISION;
  mBacklightProtocol.SetBrightness = BacklightSetBrightness;
  mBacklightProtocol.GetBrightness = BacklightGetBrightness;

  Event  = NULL;
  Status = gBS->CreateEvent (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  BacklightI2cMasterNotify,
                  NULL,
                  &Event
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "%a: CreateEvent failed: %r\n", __func__, Status));
    return Status;
  }

  Status = gBS->RegisterProtocolNotify (
                  &gRockchipI2cMasterProtocolGuid,
                  Event,
                  &mI2cNotifyRegistration
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "%a: RegisterProtocolNotify failed: %r\n", __func__, Status));
    gBS->CloseEvent (Event);
    return Status;
  }

  DEBUG ((
    DEBUG_INFO,
    "%a: waiting for I2C%d master (KTZ8868 @ 0x%02x)\n",
    __func__,
    KTZ8868_I2C_BUS,
    KTZ8868_I2C_ADDRESS
    ));

  return EFI_SUCCESS;
}
