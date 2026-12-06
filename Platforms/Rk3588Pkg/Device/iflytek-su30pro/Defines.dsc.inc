# SU30 Pro 板级宏定义（对应 Aloha 的 Defines.dsc.inc 概念）
#
# 用法：由 Rk3588Pkg.dsc 通过 !include 引入（当前未接入，见 TODO）

# 是否有独立 SSD（SU30 Pro 有 ssd-v11/v12 变体，走 pcie2x1l1）
!ifndef SU30PRO_HAS_SSD
  DEFINE SU30PRO_HAS_SSD = FALSE
!endif

# 屏幕：3024x2016 @120Hz（DTS 注释写的 60 不可信，按 htotal 4532 × vtotal 2184 反算），
#       DSC 1.2，双通道 DSI（dsi0 + dsi1，各 4 lane）
!ifndef SU30PRO_PANEL_DSI
  DEFINE SU30PRO_PANEL_DSI = TRUE
!endif

# 触摸：Novatek NVT-ts-spi（SPI + IRQ），UEFI 阶段不启用，交给 OS 驱动
!ifndef SU30PRO_TOUCH_IN_UEFI
  DEFINE SU30PRO_TOUCH_IN_UEFI = FALSE
!endif

