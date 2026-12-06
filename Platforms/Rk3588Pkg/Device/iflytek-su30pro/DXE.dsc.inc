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

  # TODO(M2): $(PLATFORM_DIRECTORY)/Device/iflytek-su30pro/DeviceTree/Vendor.inf
  # TODO(M3): 背光 ktz8868 / 面板 DSI 初始化

