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
  PLATFORM_DIRECTORY             = Platforms/Rk3588Pkg
  RK_PLATFORM_FVMAIN_MODULES     = $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/Board.fdf.inc

  # 本平台不构建 TF-A（BL31 沿用 NOR 中既有固件）
  DEFINE RK3588_GMAC_ENABLE      = FALSE
  DEFINE RK_RTC8563_ENABLE       = TRUE

  #
  # 本板无 HDMI 输出（DTS 无 &hdmi0/hdmi1 覆写），且没有 PCA9555 扩展器。
  # RK_PCA95XX_ENABLE 在 Rockchip.dsc.inc:618 / FvMainModules.fdf.inc:112 被引用，
  # 但全仓库没有 !ifndef 默认值 —— 不定义就是一个必炸的构建错误。
  #
  DEFINE RK_DW_HDMI_QP_ENABLE    = FALSE
  DEFINE RK_PCA95XX_ENABLE       = FALSE

  #
  # D10: SU30 Pro 没有 SD 卡槽（原厂 DTS 里 &sdmmc 从未 enable）。
  # 而且 RkSdmmcDxe 的卡检测固定绑在 GPIO0_A4 —— 本板那是霍尔传感器中断。
  # 关掉这个宏即可让 RkSdmmcDxe / DwMmcHcDxe 都不进 FV，无需改动共享的 .inc 文件。
  #
  DEFINE RK_SD_ENABLE            = FALSE

  #
  # D8: 裁掉与本平台无关的外部仓库依赖
  #   - AMD GOP（edk2-platforms/Drivers/AMD）
  #   - x64 模拟器（edk2-platforms/Emulator）
  #
  DEFINE RK_AMD_GOP_ENABLE       = FALSE
  DEFINE RK_X86_EMULATOR_ENABLE  = FALSE

  #
  # 板级宏（对齐 Project Aloha 的 Defines.dsc.inc 约定）
  #
!include Rk3588Pkg/Device/iflytek-su30pro/Defines.dsc.inc

  #
  # D13: SU30 Pro 是 RK3588**S**，必须用 RK3588S 基线。
  # 用 RK3588 的全功能版会带来：PcdPcie30Supported=TRUE（S 无 PCIe3 PHY）、
  # PcdDwc3BaseAddresses 多一个不存在的 0xfc400000、ProcessorName 错成 RK3588。
  #
!include Silicon/Rockchip/RK3588/RK3588SPlatform.dsc.inc

  #
  # SimpleInit（图形 UEFI 启动 UI，LVGL）—— git submodule + PACKAGES_PATH 接线。
  # 必须放在 RK3588SPlatform.dsc.inc 之后：subset 不映射 FdtLib，
  # 保持 Rockchip.dsc.inc 里 MdePkg BaseFdtLib 的映射不被覆盖。
  #
!include Silicon/Rockchip/RK3588/SimpleInitSubset.inc

[LibraryClasses.common]
  RockchipPlatformLib|Platforms/Rk3588Pkg/Library/Rk3588PlatformLib/RockchipPlatformLib.inf

[PcdsFixedAtBuild.common]
  #
  # 板级身份 PCD 由设备包提供（对齐 Project Aloha 的 PcdsFixedAtBuild.dsc.inc 约定）
  #
!include Rk3588Pkg/Device/iflytek-su30pro/PcdsFixedAtBuild.dsc.inc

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
  # 板级组件（当前为空，待 M2 加入 DeviceTree / ACPI）
  #
!include Rk3588Pkg/Device/iflytek-su30pro/DXE.dsc.inc

  #
  # M0/M1：只到 SEC + 串口，暂不引入 DeviceTree / ACPI。
  #
  # TODO(M2): Platforms/Rk3588Pkg/DeviceTree/Vendor.inf   (嵌入 SU30 Pro DTB)
  # TODO(M3): Platforms/Rk3588Pkg/AcpiTables/AcpiTables.inf
  #
