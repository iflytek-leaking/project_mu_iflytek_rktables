# T20Pro 板级组件

[Components.common]
  #
  # ACPI 表（暂复用 SU30 Pro 的 Dsdt——ACPI 板差异迭代后拆分）
  #
  $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/AcpiTables/AcpiTables.inf

  #
  # ADC 按键（SARADC ch1；阈值与 SU30 完全相同 17000/417000 µV——两板同设计）
  # 零改动复用 SU30 Pro 驱动（合并时移至共享位置）
  #
  $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/Drivers/AdcKeysDxe/AdcKeysDxe.inf

  #
  # PWM 背光（PWM12 = Controller3/Ch0，25µs；面板电源 GPIO1_B1）
  # T20Pro 专属（SU30 是 KTZ8868 I2C 背光）
  #
  $(PLATFORM_DIRECTORY)/Device/t20pro/Drivers/PwmBacklightDxe/PwmBacklightDxe.inf

  #
  # USB gadget 日志（/dev/ttyACM0）
  #
  Silicon/Rockchip/Drivers/Dwc3GadgetDxe/Dwc3GadgetDxe.inf
  Silicon/Rockchip/Drivers/UsbLogDxe/UsbLogDxe.inf
