# SU30 Pro 板级 PCD（对应 Aloha 的 PcdsFixedAtBuild.dsc.inc）
#
# TODO: 由 Rk3588Pkg.dsc !include 引入

[PcdsFixedAtBuild.common]
  gRockchipTokenSpaceGuid.PcdPlatformName|"SU30 Pro"
  gRockchipTokenSpaceGuid.PcdPlatformVendorName|"iFlytek"
  gRockchipTokenSpaceGuid.PcdFamilyName|"RK3588S"
  gRockchipTokenSpaceGuid.PcdBoardName|"iflytek-su30pro"
  gRockchipTokenSpaceGuid.PcdDeviceTreeName|"rk3588s-su30pro"

  #
  # USB gadget（RK_USB_GADGET_ENABLE，dec 默认 TRUE）：
  #   usbdrd3_0 @ 0xFC000000 交给 Dwc3GadgetDxe 跑 CDC-ACM 日志串口（/dev/ttyACM0），
  #   UsbHcdInitDxe 按同一 PCD 跳过该口的 XHCI host 注册。置 FALSE 可整体回退 host。
  #
  gRockchipTokenSpaceGuid.PcdDwc3GadgetBaseAddress|0x00000000FC000000

  #
  #
  # USB3/DP Combo PHY 0 —— DTS 里 usbdp_phy0 / _u3 / _dp 全部 okay（v11.dtsi:1871-1900）。
  # UsbDpPhyDxe 若本 PCD 为 FALSE 会整段跳过 → Type-C 掉到 USB2、DP altmode 全哑。
  # 22 块参考板全部设 TRUE。
  #
  gRK3588TokenSpaceGuid.PcdUsbDpPhy0Supported|TRUE
  gRK3588TokenSpaceGuid.PcdDp0LaneMux|{ 0x2, 0x3 }

  #
  # RTC：HYM8563 在 I2C6 / 0x51（v11.dtsi:1128-1140）。
  # PcdRtc8563Bus 默认 0，不改则驱动永远匹配不到总线。
  #
  gRockchipTokenSpaceGuid.PcdRtc8563Bus|6

  #
  # DCPHY 板级 BIAS 调参（原厂 CONFIG_LCM_NT36532E_SU30PRO 分支）
  #   U-Boot drivers/video/drm/samsung_mipi_dcphy.c:1271-1288
  #   通用板 0x3223；本板 0x3243，且 I_MUX_SEL(2) 无条件设置。
  #
  gRK3588TokenSpaceGuid.PcdDcphyBiasCon2Default|0x3243
  gRK3588TokenSpaceGuid.PcdDcphyForceIMuxSelDefault|TRUE

  #
  # I2C 从机声明：默认 { 0x0 } 会枚举出一个地址 0 的假设备。
  #   - 0x51 @ I2C6：HYM8563 RTC，需要 runtime 支持
  #   - 0x11 @ I2C8：KTZ8868 背光升压（BacklightDxe），只在 Boot Services 用
  # I2cDxe 只初始化本表里出现过的总线；漏掉 bus 8 会导致背光驱动永远等不到
  # EFI_I2C_MASTER_PROTOCOL（I2cIomux 里的 bus 8 也由 BacklightDxe 自己配）。
  #
  gRockchipTokenSpaceGuid.PcdI2cSlaveAddresses|{ 0x51, 0x11 }
  gRockchipTokenSpaceGuid.PcdI2cSlaveBuses|{ 6, 8 }
  gRockchipTokenSpaceGuid.PcdI2cSlaveBusesRuntimeSupport|{ TRUE, FALSE }

  # 显示连接器集合 —— **必须设置**。
  # RK3588Dxe/Display.c 会把本数组 OR 成 PcdDisplayConnectorsMask；
  # 若 mask 为 0，所有显示驱动都会直接返回 EFI_UNSUPPORTED（屏幕永不点亮）。
  # 默认值是 { 0x0 }，所以板级必须显式声明。
  #
  # SU30 Pro 只有 MIPI DSI 输出（NT36532E），双通道需要 MIPI0 + MIPI1 同时存在。
  #
  # 说明：MIPI1 这一位目前不被任何 mask 检查消费——slave 是在
  # DsiPanelRegistrationEventHandler 里按实例直接链上的（见 DW_MIPI_DSI2_LIB）。
  # 保留它是为了"连接器集合"语义完整；四处使用
  # （DwMipiDsi2Lib / DwDpLib / AnalogixDpLib / DwHdmiQpLib）都只是查自己那一位，
  # 多一位不会导致去找不存在的 connector。
  #
  gRK3588TokenSpaceGuid.PcdDisplayConnectors|{CODE({
    VOP_OUTPUT_IF_MIPI0,
    VOP_OUTPUT_IF_MIPI1
  })}

  #
  # 配置表模式 —— **必须设置**（默认 0 = 既不装 ACPI 也不装 FDT）。
  # AcpiPlatformDxe.c:578:
  #     if ((PcdGet32 (PcdConfigTableMode) & CONFIG_TABLE_MODE_ACPI) == 0) {
  #         DEBUG("ACPI support is disabled by the settings");
  #         return EFI_UNSUPPORTED;
  #     }
  # 本平台按 D5 走纯 ACPI，故取 CONFIG_TABLE_MODE_ACPI = 1。
  #
  gRK3588TokenSpaceGuid.PcdConfigTableModeDefault|1

  #
  # PCIe 组合 PHY 模式 —— **必须设置**。
  # RK3588Dxe/ComboPhy.c:213/239 的逻辑：Switchable=FALSE 时强制使用 ModeDefault；
  # 而 ModeDefault 默认是 0（既非 PCIe 也非 SATA/USB3），PCIe 会起不来。
  #
  # 本板映射（来自 rk3588s.dtsi）：
  #   combphy0_ps  → pcie2x1l2（WiFi，seg4）
  #   combphy2_psu → pcie2x1l1（SSD，seg3）
  #
  gRK3588TokenSpaceGuid.PcdComboPhy0Switchable|FALSE
  gRK3588TokenSpaceGuid.PcdComboPhy0ModeDefault|$(COMBO_PHY_MODE_PCIE)
  gRK3588TokenSpaceGuid.PcdComboPhy2Switchable|FALSE
  gRK3588TokenSpaceGuid.PcdComboPhy2ModeDefault|$(COMBO_PHY_MODE_PCIE)

  # 面板分辨率（供 GOP / 启动画面使用）
  # 3024 x 2016 @ **120Hz**（DTS 注释写的 60 是过期注释；按 4532x2184 时序反算得 120.000Hz），
  # DSC 1.2，slice 756x24
  # 具体 PCD 名称取决于 DisplayLib 的实现，待 M2 确认

  #
  # SimpleInit（图形启动 UI）：
  #   - DPI（=LVGL 字体缩放基准）先与 T20Pro 同配 300（rk35xx 高分屏同款），
  #     真机按 NT36532E 实际观感再调。
  #   - 横屏面板不旋转；无触摸，鼠标相关 PCD 保持默认。
  #
  gSimpleInitTokenSpaceGuid.PcdGuiDefaultDPI|300
  gSimpleInitTokenSpaceGuid.PcdGuiDefaultRotate|0

