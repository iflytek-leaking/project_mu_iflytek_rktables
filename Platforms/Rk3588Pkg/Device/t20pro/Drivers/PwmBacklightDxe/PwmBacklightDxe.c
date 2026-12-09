/** @file
  T20Pro PWM 背光驱动（PWM12 = Controller3/Channel0，25us 周期）

  面板电源：vcc3v3_lcd_edp = GPIO1_B1（高有效，regulator-boot-on）
  DTS 时序：prepare-delay 120ms → enable-delay 120ms
  背光 DTS：pwms = <&pwm12 0 25000 0>（正常极性），亮度表 0-255 渐变

  PWMLib 的 Controller 编号是寄存器组而非 DTS pwmN：
    Controller3 = 0xfebf0000（pwm12-15），PWM12 = Controller3 + Channel0
  （见 docs/VENDOR_FINDINGS.md 的编号陷阱章节）

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/DebugLib.h>
#include <Library/TimerLib.h>
#include <Library/GpioLib.h>
#include <Library/PWMLib.h>

//
// 面板电源：vcc3v3_lcd_edp（ctg3.dtsi:206-213，GPIO1_B1 高有效）
//
#define PANEL_POWER_BANK     1
#define PANEL_POWER_PIN      GPIO_PIN_PB1

//
// 背光 PWM：pwm12m0（ctg3.dtsi:1739 pinctrl；rk3588s.dtsi:5594 pwm12 @ 0xFEBF0000）
//
#define BL_PWM_CONTROLLER    3
#define BL_PWM_CHANNEL       0
#define BL_PERIOD_NS         25000U
#define BL_DEFAULT_PERCENT   70

#define PANEL_PREPARE_DELAY_US  (120 * 1000U)
#define PANEL_ENABLE_DELAY_US   (120 * 1000U)

STATIC PWM_DATA  mBacklightPwm;

/**
  设置背光亮度（百分比）。
**/
STATIC
VOID
BacklightSetBrightness (
  IN UINT32  Percent
  )
{
  if (Percent > 100) {
    Percent = 100;
  }

  mBacklightPwm.DutyNs = mBacklightPwm.PeriodNs * Percent / 100;
  RkPwmSetConfig (&mBacklightPwm);
  RkPwmEnable (&mBacklightPwm);
}

/**
  T20Pro PWM 背光初始化：
    1. 面板电源轨 GPIO1_B1 拉高（regulator-boot-on 的固件侧保证）
    2. 等 prepare-delay（120ms）
    3. PWM12 配置 + 使能（默认 70%）
    4. 等 enable-delay（120ms）
**/
EFI_STATUS
EFIAPI
PwmBacklightDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  mBacklightPwm.ControllerID = BL_PWM_CONTROLLER;
  mBacklightPwm.ChannelID    = BL_PWM_CHANNEL;
  mBacklightPwm.PeriodNs     = BL_PERIOD_NS;
  mBacklightPwm.Polarity     = TRUE;

  //
  // 1. 面板电源轨（vcc3v3_lcd_edp，GPIO1_B1 高有效，ctg3.dtsi:206-213）
  //
  GpioPinSetDirection (PANEL_POWER_BANK, PANEL_POWER_PIN, GPIO_PIN_OUTPUT);
  GpioPinWrite (PANEL_POWER_BANK, PANEL_POWER_PIN, TRUE);
  MicroSecondDelay (PANEL_PREPARE_DELAY_US);

  //
  // 2. PWM 背光（DTS pwms = <&pwm12 0 25000 0>：正常极性）
  //
  BacklightSetBrightness (BL_DEFAULT_PERCENT);
  MicroSecondDelay (PANEL_ENABLE_DELAY_US);

  DEBUG ((
    DEBUG_INFO,
    "PwmBacklightDxe: PWM12 backlight enabled (70%%)\n"
    ));

  return EFI_SUCCESS;
}
