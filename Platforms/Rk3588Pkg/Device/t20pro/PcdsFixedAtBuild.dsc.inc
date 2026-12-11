# T20Pro 板级 PCD（对照 Mu-Silicium 的 SiliciumPkg.dsc.inc 模式）

[PcdsFixedAtBuild.common]
  gRockchipTokenSpaceGuid.PcdPlatformName|"T20Pro"
  gRockchipTokenSpaceGuid.PcdPlatformVendorName|"iFlytek"
  gRockchipTokenSpaceGuid.PcdFamilyName|"RK3588"
  gRockchipTokenSpaceGuid.PcdBoardName|"bestservice-ctg3"
  gRockchipTokenSpaceGuid.PcdDeviceTreeName|"ctg3-v1"

  #
  # USB gadget：usbdp0 的 DWC3 @ 0xFC000000（ctg3.dtsi:1184 usbdp_phy0 okay）
  # → Dwc3GadgetDxe 跑 CDC-ACM 日志串口（/dev/ttyACM0）
  #
  gRockchipTokenSpaceGuid.PcdDwc3GadgetBaseAddress|0x00000000FC000000

  #
  # USBDP PHY0（ctg3.dtsi:1184-1210：orientation/altmode/usbdp_phy0_dp/_u3 同款）
  #
  gRK3588TokenSpaceGuid.PcdUsbDpPhy0Supported|TRUE
  gRK3588TokenSpaceGuid.PcdDp0LaneMux|{ 0x2, 0x3 }

  #
  # RTC：HYM8563 @ I2C2 / 0x51（ctg3.dtsi:374；SU30 在 I2C6）
  #
  gRockchipTokenSpaceGuid.PcdRtc8563Bus|2

  #
  # I2C 从机：仅 RTC 0x51（ctg3 无 KTZ8868——背光走 PWM12）
  #
  gRockchipTokenSpaceGuid.PcdI2cSlaveAddresses|{ 0x51 }
  gRockchipTokenSpaceGuid.PcdI2cSlaveBuses|{ 2 }
  gRockchipTokenSpaceGuid.PcdI2cSlaveBusesRuntimeSupport|{ TRUE }

  #
  # 显示连接器：仅 eDP0（0x80；ctg3.dtsi:320 &edp0 okay + force-hpd）
  # 优先级由 RK3588Dxe/Display.c 运行时从本数组自动填充
  # （P0 修复后为掩码比较；无串口 TTL 的屏显调试后续走 mu_plus ColorBar）
  #
  gRK3588TokenSpaceGuid.PcdDisplayConnectors|{CODE({
    VOP_OUTPUT_IF_EDP0
  })}

  #
  # 配置表模式：纯 ACPI（D5）
  #
  gRK3588TokenSpaceGuid.PcdConfigTableModeDefault|1

  #
  # ComboPhy：仅 combphy0_ps → pcie2x1l2（WiFi，seg4；ctg3.dtsi:293/855）
  # 无 SSD（pcie2x1l1 不存在于 ctg3）→ ComboPhy2 保持默认关
  #
  gRK3588TokenSpaceGuid.PcdComboPhy0Switchable|FALSE
  gRK3588TokenSpaceGuid.PcdComboPhy0ModeDefault|$(COMBO_PHY_MODE_PCIE)

  #
  # SimpleInit（图形启动 UI）：
  #   - DPI（=LVGL 字体缩放基准）先与 SU30 Pro 同配 300（rk35xx 高分屏同款），
  #     真机按 InnoLux P120ZDG-BF4 (2160x1440 eDP) 实际观感再调。
  #   - 横屏面板不旋转；无触摸，鼠标相关 PCD 保持默认。
  #
  gSimpleInitTokenSpaceGuid.PcdGuiDefaultDPI|300
  gSimpleInitTokenSpaceGuid.PcdGuiDefaultRotate|0
