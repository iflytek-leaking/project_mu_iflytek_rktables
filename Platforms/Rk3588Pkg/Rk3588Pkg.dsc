## @file
# Rk3588Pkg.dsc — RK3588 参考平台（BL33 only）
#
# 启动路径：BootROM -> rkbin DDR -> BL31(ATF, NOR 中既有) -> BL33 = 本固件
# BL33 由 U-Boot 的 `boot_fit` 加载到 kernel_addr_r = 0x00400000 后 bootm 跳入。
# 参见 docs/BL33_HANDOFF.md。
#
# SPDX-License-Identifier: BSD-2-Clause-Patent
##

[Defines]
  PLATFORM_NAME                  = Rk3588Pkg
  PLATFORM_GUID                  = c2f0a6b4-1d3e-4a77-8b90-5e6c7d2a9f14
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010019
  OUTPUT_DIRECTORY               = Build/Rk3588Pkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE|NOOPT
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = Rk3588Pkg/Rk3588Pkg.fdf

  # 本平台不构建 TF-A（BL31 沿用 NOR 中既有固件）
  DEFINE RK3588_GMAC_ENABLE      = FALSE
  DEFINE RK_RTC8563_ENABLE       = FALSE

  #
  # D10: SU30 Pro 没有 SD 卡槽（原厂 DTS 里 &sdmmc 从未 enable）。
  # 而且 RkSdmmcDxe 的卡检测固定绑在 GPIO0_A4 —— 本板那是霍尔传感器中断。
  # 关掉这个宏即可让 RkSdmmcDxe / DwMmcHcDxe 都不进 FV，无需改动共享的 .inc 文件。
  #
  DEFINE RK_SD_ENABLE            = FALSE

!include Silicon/Rockchip/RK3588/RK3588Platform.dsc.inc

[LibraryClasses.common]
  RockchipPlatformLib|Platforms/Rk3588Pkg/Library/Rk3588PlatformLib/RockchipPlatformLib.inf

[PcdsFixedAtBuild.common]
  # SMBIOS 平台标识
  gRockchipTokenSpaceGuid.PcdPlatformName|"RK3588 Reference"
  gRockchipTokenSpaceGuid.PcdPlatformVendorName|"iFlytek"
  gRockchipTokenSpaceGuid.PcdFamilyName|"RK3588"
  gRockchipTokenSpaceGuid.PcdDeviceTreeName|"rk3588s-su30pro"

  #
  # eMMC：原厂 DTS 只启用 HS200@200MHz，没有 hs400 节点。
  # edk2-rockchip 默认打开 HS400，本板必须先关掉才能验证。
  #
  gRockchipTokenSpaceGuid.PcdDwcSdhciDisableHs400|TRUE

  #
  # 关键地址（与 U-Boot boot_fit 对齐）
  #   FV  : 0x00400000 (= kernel_addr_r)
  #   NV  : 0x00900000..0x00930000（RAM，易失）
  # 由 Rk3588Pkg.fdf 的 [FD] 区段赋值，勿在此重复定义。
  #

[Components.common]
  #
  # M0/M1：只到 SEC + 串口，暂不引入 DeviceTree / ACPI。
  #
  # TODO(M2): Platforms/Rk3588Pkg/DeviceTree/Vendor.inf   (嵌入 SU30 Pro DTB)
  # TODO(M3): Platforms/Rk3588Pkg/AcpiTables/AcpiTables.inf
  #
