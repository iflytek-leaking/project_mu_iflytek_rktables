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
  # 显示连接器集合 —— **必须设置**。
  # RK3588Dxe/Display.c 会把本数组 OR 成 PcdDisplayConnectorsMask；
  # 若 mask 为 0，所有显示驱动都会直接返回 EFI_UNSUPPORTED（屏幕永不点亮）。
  # 默认值是 { 0x0 }，所以板级必须显式声明。
  #
  # SU30 Pro 只有 MIPI DSI 输出（NT36532E），双通道需要 MIPI0 + MIPI1 同时存在。
  #
  gRK3588TokenSpaceGuid.PcdDisplayConnectors|{CODE({
    VOP_OUTPUT_IF_MIPI0,
    VOP_OUTPUT_IF_MIPI1
  })}

  # 面板分辨率（供 GOP / 启动画面使用）
  # 3024 x 2016 @ 60Hz，DSC 1.2，slice 756x24
  # 具体 PCD 名称取决于 DisplayLib 的实现，待 M2 确认

