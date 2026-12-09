# SU30 Pro 板级驱动（对应 Aloha 的 DXE.dsc.inc）
#
# 与 Aloha 的根本差异：Aloha 从设备 XBL 里提取 Qualcomm 预编译的 DXE 驱动并二进制打补丁；
# RK3588 没有 XBL，也没有可复用的厂商 UEFI 驱动，所以这里必须从 edk2-rockchip 源码移植。

[Components.common]
  #
  # ACPI 表：Dsdt.asl + 公共 aslc（Madt/Fadt/Gtdt/Spcr/Mcfg/Dbg2/Pptt）
  #
  $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/AcpiTables/AcpiTables.inf

  #
  # ADC 按键（SARADC ch1 音量键）：没有触摸屏时，这是启动菜单/Setup 唯一的
  # 物理导航输入。依赖 gRockchipPlatformConfigAppliedProtocolGuid（SARADC 时钟
  # 由 RK3588Dxe 配置），depex 已写在该 INF 里。
  #
  $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/Drivers/AdcKeysDxe/AdcKeysDxe.inf

  #
  # 背光：KTZ8868（I2C8/0x11）+ PWM6 调光 + BL_EN GPIO1_A1。
  # 依赖 gRockchipPlatformConfigAppliedProtocolGuid（RK3588Dxe 已应用平台配置）。
  # I2C8（GPIO1_D6/D7 func9）和 PWM6（GPIO4_C1 func11）的 pinmux 由驱动自己补：
  # Rk3588PlatformLib::I2cIomux() 没有 bus 8 的 case，DXE 里也没有人配 pwm6m1。
  # I2C master 用 protocol notify 等 I2cDxe（其 depex 是 TRUE，可能后派发）。
  # 注意：I2C8 必须出现在 PcdI2cSlaveBuses 里，否则 I2cDxe 不会实例化该总线
  # （见 PcdsFixedAtBuild.dsc.inc 中 0x11 @ bus 8 的条目）。
  #
  $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/Drivers/BacklightDxe/BacklightDxe.inf

  #
  # DSI 面板（NT36532E TDDI）：实现 ROCKCHIP_DSI_PANEL_PROTOCOL，
  # 由 DwMipiDsi2Lib 的 DsiPanelRegistrationEventHandler 消费。
  # 参数见 docs/PANEL_SPEC.md；429 条初始化命令由 tools/gen_panel_seq.py 从 DTS 生成。
  #
  $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/Drivers/Su30ProPanel/Su30ProPanelDxe.inf

  #
  # USB gadget（RK_USB_GADGET_ENABLE，dec 默认 TRUE）：
  #   - Dwc3GadgetDxe：DWC3(usbdrd3_0 @ 0xFC000000) 设备模式，实现
  #     EFI_USB_DEVICE_PROTOCOL（EP0 控制传输状态机 + bulk-EP TRB）。
  #     若 PcdUsbGadgetEnable=FALSE 则入口直接 EFI_ABORTED 退出，
  #     该口由 UsbHcdInitDxe 继续注册成 XHCI host。
  #   - UsbLogDxe：消费上面的协议，产出 ROCKCHIP_USB_LOG_PROTOCOL，
  #     每秒一行 "UEFI USB log N" 心跳 + 环形缓冲日志泵（未枚举时不阻塞）。
  #
  Silicon/Rockchip/Drivers/Dwc3GadgetDxe/Dwc3GadgetDxe.inf
  Silicon/Rockchip/Drivers/UsbLogDxe/UsbLogDxe.inf

  # TODO(M2): $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/DeviceTree/Vendor.inf

