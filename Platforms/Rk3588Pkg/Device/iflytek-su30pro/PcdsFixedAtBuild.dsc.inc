# SU30 Pro 板级 PCD（对应 Aloha 的 PcdsFixedAtBuild.dsc.inc）
#
# TODO: 由 Rk3588Pkg.dsc !include 引入

[PcdsFixedAtBuild.common]
  gRockchipTokenSpaceGuid.PcdPlatformName|"SU30 Pro"
  gRockchipTokenSpaceGuid.PcdPlatformVendorName|"iFlytek"
  gRockchipTokenSpaceGuid.PcdFamilyName|"RK3588S"
  gRockchipTokenSpaceGuid.PcdBoardName|"iflytek-su30pro"
  gRockchipTokenSpaceGuid.PcdDeviceTreeName|"rk3588s-su30pro"

  # 面板分辨率（供 GOP / 启动画面使用）
  # 3024 x 2016 @ 60Hz，DSC 1.2，slice 756x24
  # 具体 PCD 名称取决于 DisplayLib 的实现，待 M2 确认

