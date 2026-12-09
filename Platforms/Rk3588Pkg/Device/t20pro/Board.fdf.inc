# T20Pro 板级模块（进 FV.FvMain）

  # ACPI 表（暂复用 SU30 Pro 的 Dsdt）
  INF RuleOverride = ACPITABLE $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/AcpiTables/AcpiTables.inf

  # ADC 按键
  INF $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/Drivers/AdcKeysDxe/AdcKeysDxe.inf

  # PWM 背光（T20Pro 专属）
  INF $(PLATFORM_DIRECTORY)/Device/t20pro/Drivers/PwmBacklightDxe/PwmBacklightDxe.inf

  # USB gadget 日志
  INF Silicon/Rockchip/Drivers/Dwc3GadgetDxe/Dwc3GadgetDxe.inf
  INF Silicon/Rockchip/Drivers/UsbLogDxe/UsbLogDxe.inf
