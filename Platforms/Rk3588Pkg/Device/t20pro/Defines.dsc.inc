# T20Pro（BestService CTG3.0，RK3588 非 S）板级宏定义
#
# device_config.txt: ctg3 | T20Pro，基于RK3588硬件平台

# 显示：eDP（InnoLux P120ZDG-BF4，2160x1440@206MHz，
#       经 edp0@0xFDEC0000 + hdptxphy0，force-hpd，接 VP2）
# 无 MIPI DSI / DSC / 双通道（与 SU30 Pro 的最大差异）

# 触摸：UEFI 阶段不启用，交给 OS 驱动
!ifndef T20PRO_TOUCH_IN_UEFI
  DEFINE T20PRO_TOUCH_IN_UEFI = FALSE
!endif
