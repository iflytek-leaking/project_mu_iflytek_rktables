## @file
# T20Pro.dsc — BestService CTG3.0 / 讯飞 T20Pro（RK3588 非 S，BL33 only）
#
# 与 Rk3588Pkg.dsc（SU30 Pro）的差异：
#   - 平台基线：RK3588 非 S（RK3588Platform.dsc.inc）
#   - 显示：eDP（InnoLux 2160x1440，经 edp0 + hdptxphy0），非 MIPI DSI + DSC
#   - 背光：PWM12（无 KTZ8868）
#   - 无 SSD（pcie2x1l1 不存在）
#
# SPDX-License-Identifier: BSD-2-Clause-Patent
##

[Defines]
  PLATFORM_NAME                  = Rk3588Pkg
  PLATFORM_GUID                  = 4b8e1d6c-3f92-4a75-b1e8-7d0c2f5a93e6
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010019
  OUTPUT_DIRECTORY               = Build/Rk3588T20Pro
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE|NOOPT
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = Rk3588Pkg/T20Pro.fdf
  PLATFORM_DIRECTORY             = Platforms/Rk3588Pkg
  RK_PLATFORM_FVMAIN_MODULES     = $(PLATFORM_DIRECTORY)/Device/t20pro/Board.fdf.inc

  DEFINE RK3588_GMAC_ENABLE      = FALSE
  DEFINE RK_RTC8563_ENABLE       = TRUE
  DEFINE RK_DW_HDMI_QP_ENABLE    = FALSE
  DEFINE RK_PCA95XX_ENABLE       = FALSE
  DEFINE RK_SD_ENABLE            = FALSE
  DEFINE RK_AMD_GOP_ENABLE       = FALSE
  DEFINE RK_X86_EMULATOR_ENABLE  = FALSE

  #
  # 板级宏（T20Pro）
  #
!include Rk3588Pkg/Device/t20pro/Defines.dsc.inc

  #
  # RK3588 非 S 基线（多出 PCIe3 控制器与第四路 USB——DTS 未接线的保持关闭）
  #
!include Silicon/Rockchip/RK3588/RK3588Platform.dsc.inc

  #
  # SimpleInit（图形 UEFI 启动 UI，LVGL）—— git submodule + PACKAGES_PATH 接线。
  # 必须放在 RK3588Platform.dsc.inc 之后：subset 不映射 FdtLib，
  # 保持 Rockchip.dsc.inc 里 MdePkg BaseFdtLib 的映射不被覆盖。
  #
!include Silicon/Rockchip/RK3588/SimpleInitSubset.inc

[LibraryClasses.common]
  RockchipPlatformLib|Platforms/Rk3588Pkg/Library/Rk3588PlatformLib/RockchipPlatformLib.inf

[PcdsFixedAtBuild.common]
!include Rk3588Pkg/Device/t20pro/PcdsFixedAtBuild.dsc.inc

  gRockchipTokenSpaceGuid.PcdDwcSdhciDisableHs400|TRUE

[Components.common]
!include Rk3588Pkg/Device/t20pro/DXE.dsc.inc

#
# 显示模式（寄存器审计 §16c：eDP 内嵌屏 + Detect 恒在位后需 CUSTOM 时序）
# InnoLux P120ZDG-BF4 2160x1440@206MHz（ctg3.dtsi panel-timing）
#
[PcdsFixedAtBuild]
  gRK3588TokenSpaceGuid.PcdDisplayModePresetDefault|{CODE({
    DISPLAY_MODE_CUSTOM
  })}
  gRK3588TokenSpaceGuid.PcdDisplayModeCustomDefault|{CODE({
    .OscFreq     = 206000,
    .HActive     = 2160,
    .HFrontPorch = 48,
    .HSync       = 32,
    .HBackPorch  = 80,
    .HSyncActive = 0,
    .VActive     = 1440,
    .VFrontPorch = 3,
    .VSync       = 10,
    .VBackPorch  = 27,
    .VSyncActive = 0,
  })}

[PcdsDynamicHii.common.DEFAULT]
  gRK3588TokenSpaceGuid.PcdDisplayModePreset|L"DisplayModePreset"|gRK3588DxeFormSetGuid|0x0|{CODE({
    DISPLAY_MODE_CUSTOM
  })}
  gRK3588TokenSpaceGuid.PcdDisplayModeCustom|L"DisplayModeCustom"|gRK3588DxeFormSetGuid|0x0|{CODE({
    .OscFreq     = 206000,
    .HActive     = 2160,
    .HFrontPorch = 48,
    .HSync       = 32,
    .HBackPorch  = 80,
    .HSyncActive = 0,
    .VActive     = 1440,
    .VFrontPorch = 3,
    .VSync       = 10,
    .VBackPorch  = 27,
    .VSyncActive = 0,
  })}
