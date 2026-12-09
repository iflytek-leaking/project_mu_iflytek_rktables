## @file
#  SU30 Pro 板级模块（进 FV.FvMain）
#
#  对应 edk2-rockchip 里各板的 <Board>.Modules.fdf.inc，
#  由 Rk3588Pkg.dsc 的 RK_PLATFORM_FVMAIN_MODULES 指向本文件。
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

  # ACPI 表（Dsdt + 公共 aslc）
  INF RuleOverride = ACPITABLE $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/AcpiTables/AcpiTables.inf

  # ADC 按键（SARADC ch1 音量键）→ EFI_SIMPLE_TEXT_INPUT_PROTOCOL → ConsoleIn
  INF $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/Drivers/AdcKeysDxe/AdcKeysDxe.inf

  # 背光（KTZ8868 @ I2C8 + PWM6 + BL_EN）→ IFLYTEK_BACKLIGHT_PROTOCOL
  INF $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/Drivers/BacklightDxe/BacklightDxe.inf

  # DSI 面板（NT36532E）→ ROCKCHIP_DSI_PANEL_PROTOCOL
  INF $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/Drivers/Su30ProPanel/Su30ProPanelDxe.inf

  # USB gadget：DWC3(usbdrd3_0) CDC-ACM 虚拟串口 + UEFI 日志流（/dev/ttyACM0）
  INF Silicon/Rockchip/Drivers/Dwc3GadgetDxe/Dwc3GadgetDxe.inf
  INF Silicon/Rockchip/Drivers/UsbLogDxe/UsbLogDxe.inf

  # TODO(M2): DeviceTree/Vendor.inf —— D5 已定纯 ACPI，暂不引入
  # TODO(M3): 板级 LogoDxe

