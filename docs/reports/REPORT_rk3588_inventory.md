# RK3588 代码清点与 Project Mu 迁移分类报告

> 仓库：`/root/gift/edk2-rk3588`（sparse/shallow，含 `edk2-rockchip/`），HEAD `2f3f826`。  
> 范围：`edk2-rockchip/Silicon/Rockchip/RK3588/**/*.inf`（SoC 层）与 `edk2-rockchip/Platform/**/*.inf`（板级）。  
> 性质：只读清点，未修改仓库任何文件。

---

## 1. 统计结论

| 分类 | 含义 | 模块数 | 占比 | 源码行数(.c/.S) | 行数占比 |
|---|---|---:|---:|---:|---:|
| **A** | 纯 SoC 通用，可基本原样复用 | 6 | 5.5% | 2,843 | 12.3% |
| **B** | 需要适配/重构 | 11 | 10.1% | 7,886 | 34.2% |
| **C** | 板级专用，必须重写 | 92 | 84.4% | 12,363 | 53.5% |
| 合计 | | **109** | 100% | **23,092** | 100% |

补充口径：

* Silicon 层 17 个 .inf 共 10,729 行代码，其中 B 类占 **73.5%**（7,886 行）——SoC 层真正要动的是这部分。
* C 类 92 个 .inf 的 12,363 行中：23 份板级 `RockchipPlatformLib` 占 9,962 行，12 份 `LogoDxe` 占 2,052 行，`KhadasMcuDxe` 349 行；`AcpiTables`（.asl）与 `DeviceTree`（.dts/.dtb）为数据文件，未计行数。
* **迁移主线 = 11 个 B 类模块（7,886 行）+ 22 套板级库重写**；A 类仅 6 个，C 类属于“每板重写一遍”的重复劳动。

---

## 2. 判定标准与数据来源

### 2.1 A/B/C 判定规则

| 分类 | 判定条件（命中即归入） |
|---|---|
| **A** | ① 不依赖板级提供的库实例（`RockchipPlatformLib` 等由 `Platform/*/Library` 供给）；② 不依赖 `ArmPlatformPkg` 的 PrePi/PeilessSec/ArmPlatformLib 生命周期；③ 不读板级配置 PCD/变量；④ 只用 MdePkg/MdeModulePkg(+ArmPkg) 标准接口。 |
| **B** | 至少命中一条：依赖板级 `RockchipPlatformLib`；依赖 `ArmPlatformPkg`(PrePi/PeilessSec/PlatformPeiLib/ArmPlatformLib/ArmMmuLib)；大量读写 `gRK3588TokenSpaceGuid` 板级配置 PCD；含 U-Boot 移植残留或 edk2 专有框架（HII/VFR、NonDiscoverableDevice、FdtLib）；单模块承载多职责需拆分。 |
| **C** | 板级实体：每板一份的电源轨/GPIO/PWM/面板/Logo/ACPI DSDT/设备树/MCU 驱动。 |

### 2.2 Rockchip 私有 DEC

| 私有 DEC | 作用 | 规模 |
|---|---|---|
| `Silicon/Rockchip/RK3588/RK3588.dec` | SoC token 空间 `gRK3588TokenSpaceGuid` + 设置界面 GUID `gRK3588DxeFormSetGuid` | 79 个 PCD、2 个 GUID |
| `Silicon/Rockchip/RockchipPkg.dec` | 家族级公共 PCD/Protocol/GUID（I2C、RK860x、SD/SPI、DWC3、网络栈开关等） | 51 个 PCD、7 个 GUID、18 个 Protocol |
| `Silicon/Rockchip/Library/Pcf8563RealTimeClockLib/Pcf8563RealTimeClockLib.dec` | RTC 库自带 DEC（板级使用） | 小 |

所有 17 个 Silicon 模块都引用 `RockchipPkg.dec` 和/或 `RK3588.dec`（用于 include 路径或 token）；其中 **7 个模块真正消费了 `gRK3588TokenSpaceGuid` 的 PCD**（合计 112 处声明），这 7 个全部落在 B 类。

### 2.3 数据来源

* `.inf` 的 `[Defines]/[Packages]/[LibraryClasses]/[Protocols]/[Guids]/[Pcd]/[Sources]/[Binaries]` 直接解析；
* 真实头文件耦合由源码 `#include` 扫描得出；
* 包/库归属由 `Rockchip.dsc.inc`、`RK3588Base.dsc.inc`、`RK3588Platform.dsc.inc` 的 `[LibraryClasses]` 映射确认；
* 行数按 `.c` + `.S` 统计。

---

## 3. RK3588 SoC 层清单（17 个 .inf）

`Packages` 列简写对应：MdePkg / MdeModulePkg / EmbeddedPkg / ArmPkg / ArmPlatformPkg / CryptoPkg / NetworkPkg / UefiCpuPkg / DesignWarePkg / RockchipPkg / RK3588.dec / KhadasPkg。`私有 DEC 依赖` 列标注是否真正消费 token。

| 类 | 模块 | 路径（相对 edk2-rockchip/） | 类型 | Packages | 私有 DEC 依赖 | 行数 | 一句话说明 |
|---|---|---|---|---|---:|---:|---|
| **A** | GpioLib | `Silicon/Rockchip/RK3588/Library/GpioLib/GpioLib.inf` | BASE | ArmPkg + MdePkg + EmbeddedPkg + RK3588.dec | 仅 include 路径 | 356 | RK3588 GPIO（5 个 bank）读写、IOMUX/驱动强度配置；仅依赖 BaseLib/IoLib/DebugLib，无 PCD、无板级库。 |
| **A** | OtpLib | `Silicon/Rockchip/RK3588/Library/OtpLib/OtpLib.inf` | BASE | ArmPkg + CryptoPkg + MdePkg + NetworkPkg + EmbeddedPkg + RK3588.dec | 仅 include 路径 | 125 | eFuse/OTP 读取与 MAC 派生（哈希/CRC），供网络驱动复用；无板级依赖。 |
| **A** | ResetSystemLib | `Silicon/Rockchip/RK3588/Library/ResetSystemLib/ResetSystemLib.inf` | BASE | ArmPkg + MdeModulePkg + MdePkg + RockchipPkg | 无 RK3588.dec | 206 | 基于 PSCI/ArmMonitorLib 的 ResetSystem 实现，附带 Rockchip Maskrom 复位类型扩展。 |
| **A** | Rk3588CruLib | `Silicon/Rockchip/RK3588/Library/Rk3588CruLib/Rk3588CruLib.inf` | BASE | MdePkg + MdeModulePkg + RK3588.dec + RockchipPkg | 仅 include 路径 | 604 | 实现 PlatformCruLib：把 RK3588 CRU 的时钟/复位 ID 适配到 CruLib 通用接口；无 PCD。 |
| **A** | Rk3588PciSegmentLib | `Silicon/Rockchip/RK3588/Library/Rk3588PciSegmentLib/Rk3588PciSegmentLib.inf` | BASE | MdePkg + RockchipPkg + RK3588.dec | 仅 include 路径 | 1,422 | PciSegmentLib 的 RK3588 实现：多 ECAM segment 与配置空间映射；无 PCD、无板级库。 |
| **A** | SaradcLib | `Silicon/Rockchip/RK3588/Library/SaradcLib/SaradcLib.inf` | BASE | MdePkg + RK3588.dec | 仅 include 路径 | 130 | SARADC 采样（通道/参考电压），供板级 ADC 检测调用；本身与板子无关。 |
| **B** | AcpiPlatformDxe | `Silicon/Rockchip/RK3588/Drivers/AcpiPlatformDxe/AcpiPlatformDxe.inf` | DXE_DRIVER | EmbeddedPkg + MdePkg + MdeModulePkg + RockchipPkg + RK3588.dec | 9 token | 618 | 按 PCD 与板级 DSDT 生成/安装 ACPI 表：MCFG 的 ECAM 兼容模式、PPTT；为 XHCI/EHCI/OHCI 注册 NonDiscoverable 描述符；9 个 RK3588 token。 |
| **B** | FdtPlatformDxe | `Silicon/Rockchip/RK3588/Drivers/FdtPlatformDxe/FdtPlatformDxe.inf` | DXE_DRIVER | CryptoPkg + EmbeddedPkg + MdePkg + MdeModulePkg + NetworkPkg + RockchipPkg + RK3588.dec | 14 token | 1,479 | 安装 gFdtTableGuid；按 PcdFdtCompatMode 选择 vendor/mainline DT，支持 overlay/fixup 与强制 GOP；从 OTP 派生网卡 MAC；14 个 token。 |
| **B** | GmacPlatformDxe | `Silicon/Rockchip/RK3588/Drivers/GmacPlatformDxe/GmacPlatformDxe.inf` | DXE_DRIVER | CryptoPkg + MdePkg + MdeModulePkg + NetworkPkg + RockchipPkg + RK3588.dec + DesignWarePkg | 6 token | 671 | 初始化 GMAC（时钟/IO 域/PHY 复位/延时），注册 gDwcEqosPlatformDeviceProtocolGuid 给 DesignWare EQOS 驱动；含 Realtek/Motorcomm PHY。 |
| **B** | RK3588Dxe | `Silicon/Rockchip/RK3588/Drivers/RK3588Dxe/RK3588Dxe.inf` | DXE_DRIVER | ArmPkg + ArmPlatformPkg + EmbeddedPkg + MdeModulePkg + MdePkg + RK3588.dec + RockchipPkg | 69 token | 2,075 | 平台配置主驱动（2075 行/69 token）：HII+VFR 设置界面、CPU 性能档位(SCMI)、ComboPHY/PCIe3.0/USBDP、风扇、显示、ConfigTable 模式、调试串口。 |
| **B** | UsbDpPhyDxe | `Silicon/Rockchip/RK3588/Drivers/UsbDpPhyDxe/UsbDpPhyDxe.inf` | DXE_DRIVER | MdePkg + MdeModulePkg + RockchipPkg + RK3588.dec | 6 token | 1,253 | USBDP Combo PHY（Samsung IP）驱动，自 U-Boot 移植；产出 gDpPhyProtocolGuid；内含 uboot-env.h/errno.h 等 U-Boot 残留。 |
| **B** | DwcSdhciPlatformLib | `Silicon/Rockchip/RK3588/Library/DwcSdhciPlatformLib/DwcSdhciPlatformLib.inf` | BASE | MdePkg + RockchipPkg | 无 RK3588.dec | 67 | DwcSdhciDxe 的 SoC glue：控制器基址、时钟、卡检测；直接调用板级 RockchipPlatformLib。 |
| **B** | MemoryInitPeiLib | `Silicon/Rockchip/RK3588/Library/MemoryInitPeiLib/MemoryInitPeiLib.inf` | BASE | MdePkg + MdeModulePkg + EmbeddedPkg + ArmPkg + ArmPlatformPkg + RK3588.dec + UefiCpuPkg | 仅 include 路径 | 169 | SEC/PrePi 阶段构建内存 HOB，用 ArmMmuLib 建初始页表；生命周期绑定 ArmPlatformPkg PrePi/PeilessSec。 |
| **B** | Pcie30PhyLib | `Silicon/Rockchip/RK3588/Library/Pcie30PhyLib/Pcie30PhyLib.inf` | BASE | ArmPkg + MdePkg + EmbeddedPkg + RK3588.dec | 1 token | 103 | PCIe 3.0 PHY 上电/复位序列，按 PcdPcie30PhyMode（aggregation/NANBNB…）配置；依赖私有 CruLib 与 VarStoreData.h。 |
| **B** | PlatformLib | `Silicon/Rockchip/RK3588/Library/PlatformLib/PlatformLib.inf` | BASE | MdePkg + MdeModulePkg + EmbeddedPkg + ArmPkg + ArmPlatformPkg + RK3588.dec + RockchipPkg + UefiCpuPkg | 仅 include 路径 | 348 | 实现 ArmPlatformLib（SEC PEIM）：内存节点、MP core 表、PSCI、串口基址、SDRAM 初始化、Maskrom 复位类型；ArmPlatformPkg 绑定最紧。 |
| **B** | Rk3588PciHostBridgeLib | `Silicon/Rockchip/RK3588/Library/Rk3588PciHostBridgeLib/Rk3588PciHostBridgeLib.inf` | BASE | MdePkg + MdeModulePkg + ArmPkg + RockchipPkg + RK3588.dec | 7 token | 1,035 | PciHostBridgeLib：枚举 RK3588 PCIe 控制器、分配 ECAM/IO/MEM 窗口、经板级 GPIO 控制 PERST#；7 个 token。 |
| **B** | RkSdmmcPlatformLib | `Silicon/Rockchip/RK3588/Library/RkSdmmcPlatformLib/RkSdmmcPlatformLib.inf` | BASE | ArmPkg + MdePkg + RockchipPkg + RK3588.dec | 仅 include 路径 | 68 | RkSdmmcDxe glue：GPIO 卡检测/电源、经 ArmScmiClockProtocol 切换时钟档位；依赖 RockchipPlatformLib。 |

---

## 4. Platform 板级层清单（92 个 .inf，全部 C 类）

92 个 .inf 覆盖 **22 块板 + 1 个复用变体**（共 23 个 `.dsc`；`StationM3` 无自己的 .inf，直接复用 `Firefly/ROC-RK3588S-PC` 的板级库）。构成：23 板级库 + 22 ACPI 表 + 34 设备树 + 12 Logo + 1 MCU 驱动。

### 4.1 板级 RockchipPlatformLib（23 个 .inf，共 9,962 行）

这是每块板的“电源/引脚/启动策略”总库：RK806 I2C 电源轨电压表、GPIO 与 IOMUX、启动/复位策略、PCIe PERST#、SD 卡检测、背光 PWM、面板时序。MU 迁移时必须逐板重写（每板 350~570 行）。

| 厂商 | 板 | 路径 | 行数 | 额外内容 |
|---|---|---|---:|---|
| Ameridroid | IndiedroidNova | `Platform/Ameridroid/IndiedroidNova/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 348 | PWM 背光 |
| BuzzTV | PowerStation6 | `Platform/BuzzTV/PowerStation6/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 414 | — |
| Firefly | AIO-3588Q | `Platform/Firefly/AIO-3588Q/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 512 | PWM 背光、PCA95xx GPIO 扩展 |
| Firefly | AIO-3588Q | `Platform/Firefly/AIO-3588Q/Library/RockchipPlatformLib/RockchipPlatformLibPcaDepex.inf` | 512 | PWM 背光、PCA95xx GPIO 扩展、DEPEX 变体（依赖 PCA95xx 协议） |
| Firefly | ITX-3588J | `Platform/Firefly/ITX-3588J/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 573 | PWM 背光、PCA95xx GPIO 扩展 |
| Firefly | ROC-RK3588S-PC | `Platform/Firefly/ROC-RK3588S-PC/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 416 | PWM 背光 |
| FriendlyElec | NanoPC-CM3588-NAS | `Platform/FriendlyElec/NanoPC-CM3588-NAS/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 439 | PWM 背光 |
| FriendlyElec | NanoPC-T6 | `Platform/FriendlyElec/NanoPC-T6/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 420 | — |
| FriendlyElec | NanoPi-M6 | `Platform/FriendlyElec/NanoPi-M6/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 387 | — |
| FriendlyElec | NanoPi-R6C | `Platform/FriendlyElec/NanoPi-R6C/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 393 | — |
| FriendlyElec | NanoPi-R6S | `Platform/FriendlyElec/NanoPi-R6S/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 380 | — |
| FydeInnovations | FydetabDuo | `Platform/FydeInnovations/FydetabDuo/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 500 | PWM 背光、DSI 面板(CsotDsiPanel) |
| Hinlink | H88K | `Platform/Hinlink/H88K/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 443 | — |
| Khadas | Edge2 | `Platform/Khadas/Edge2/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 446 | Khadas MCU |
| Mekotronics | R58-Mini | `Platform/Mekotronics/R58-Mini/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 398 | — |
| Mekotronics | R58X | `Platform/Mekotronics/R58X/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 431 | — |
| Mixtile | Blade3 | `Platform/Mixtile/Blade3/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 392 | PWM 背光 |
| OrangePi | OrangePi5 | `Platform/OrangePi/OrangePi5/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 385 | PWM 背光 |
| OrangePi | OrangePi5Plus | `Platform/OrangePi/OrangePi5Plus/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 449 | PWM 背光 |
| Radxa | ROCK5A | `Platform/Radxa/ROCK5A/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 381 | PWM 背光 |
| Radxa | ROCK5B | `Platform/Radxa/ROCK5B/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 446 | PWM 背光 |
| Radxa | ROCK5BPlus | `Platform/Radxa/ROCK5BPlus/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 451 | PWM 背光 |
| Radxa | ROCK5ITX | `Platform/Radxa/ROCK5ITX/Library/RockchipPlatformLib/RockchipPlatformLib.inf` | 446 | PWM 背光 |

### 4.2 AcpiTables（22 个 .inf）

每板一份 `Dsdt.asl` + 7 张 RK3588 公共表（MADT/FADT/GTDT/SPCR/MCFG/DBG2/PPTT，来自 `Silicon/Rockchip/RK3588/AcpiTables`），每份 13 个 FixedPcd（GIC/定时器/串口/I2S/Mailbox/SD 卡检测）。表内容与板级 DSDT 全部需要按 MU 的 ACPI 生成方式重写。

| 板 | 路径 | ASL 数 | FixedPcd |
|---|---|---:|---:|
| Ameridroid/IndiedroidNova | `Platform/Ameridroid/IndiedroidNova/AcpiTables/AcpiTables.inf` | 8 | 13 |
| BuzzTV/PowerStation6 | `Platform/BuzzTV/PowerStation6/AcpiTables/AcpiTables.inf` | 8 | 13 |
| Firefly/AIO-3588Q | `Platform/Firefly/AIO-3588Q/AcpiTables/AcpiTables.inf` | 8 | 13 |
| Firefly/ITX-3588J | `Platform/Firefly/ITX-3588J/AcpiTables/AcpiTables.inf` | 8 | 13 |
| Firefly/ROC-RK3588S-PC | `Platform/Firefly/ROC-RK3588S-PC/AcpiTables/AcpiTables.inf` | 8 | 13 |
| FriendlyElec/NanoPC-CM3588-NAS | `Platform/FriendlyElec/NanoPC-CM3588-NAS/AcpiTables/AcpiTables.inf` | 8 | 13 |
| FriendlyElec/NanoPC-T6 | `Platform/FriendlyElec/NanoPC-T6/AcpiTables/AcpiTables.inf` | 8 | 13 |
| FriendlyElec/NanoPi-M6 | `Platform/FriendlyElec/NanoPi-M6/AcpiTables/AcpiTables.inf` | 8 | 13 |
| FriendlyElec/NanoPi-R6C | `Platform/FriendlyElec/NanoPi-R6C/AcpiTables/AcpiTables.inf` | 8 | 13 |
| FriendlyElec/NanoPi-R6S | `Platform/FriendlyElec/NanoPi-R6S/AcpiTables/AcpiTables.inf` | 8 | 13 |
| FydeInnovations/FydetabDuo | `Platform/FydeInnovations/FydetabDuo/AcpiTables/AcpiTables.inf` | 8 | 13 |
| Hinlink/H88K | `Platform/Hinlink/H88K/AcpiTables/AcpiTables.inf` | 8 | 13 |
| Khadas/Edge2 | `Platform/Khadas/Edge2/AcpiTables/AcpiTables.inf` | 8 | 13 |
| Mekotronics/R58-Mini | `Platform/Mekotronics/R58-Mini/AcpiTables/AcpiTables.inf` | 8 | 13 |
| Mekotronics/R58X | `Platform/Mekotronics/R58X/AcpiTables/AcpiTables.inf` | 8 | 13 |
| Mixtile/Blade3 | `Platform/Mixtile/Blade3/AcpiTables/AcpiTables.inf` | 8 | 13 |
| OrangePi/OrangePi5 | `Platform/OrangePi/OrangePi5/AcpiTables/AcpiTables.inf` | 8 | 13 |
| OrangePi/OrangePi5Plus | `Platform/OrangePi/OrangePi5Plus/AcpiTables/AcpiTables.inf` | 8 | 13 |
| Radxa/ROCK5A | `Platform/Radxa/ROCK5A/AcpiTables/AcpiTables.inf` | 8 | 13 |
| Radxa/ROCK5B | `Platform/Radxa/ROCK5B/AcpiTables/AcpiTables.inf` | 8 | 13 |
| Radxa/ROCK5BPlus | `Platform/Radxa/ROCK5BPlus/AcpiTables/AcpiTables.inf` | 8 | 13 |
| Radxa/ROCK5ITX | `Platform/Radxa/ROCK5ITX/AcpiTables/AcpiTables.inf` | 8 | 13 |

### 4.3 DeviceTree（34 个 .inf：12 Mainline DTS + 22 Vendor DTB）

两套 DT 对应 `PcdFdtCompatMode` 的 mainline/vendor 双模。Mainline 是 `.dts` 源码（build 时编译），Vendor 是预编译 `.dtb` 二进制。属于纯数据，不含代码，但必须随板维护。

| 板 | Mainline DTS 源 | Vendor DTB |
|---|---|---|
| Ameridroid/IndiedroidNova | `devicetree/mainline/upstream/src/arm64/rockchip/rk3588s-indiedroid-nova.dts` | `devicetree/vendor/rk3588s-9tripod-linux.dtb` |
| BuzzTV/PowerStation6 | `devicetree/mainline/rk3588-buzztv-p6.dts` | `devicetree/vendor/rk3588-buzztv-p6-android.dtb` |
| FriendlyElec/NanoPC-CM3588-NAS | `devicetree/mainline/rk3588-friendlyelec-cm3588-nas-fixup.dts` | `devicetree/vendor/rk3588-nanopc-cm3588-nas.dtb` |
| FriendlyElec/NanoPC-T6 | `devicetree/mainline/upstream/src/arm64/rockchip/rk3588-nanopc-t6.dts` | `devicetree/vendor/rk3588-nanopc-t6.dtb` |
| FriendlyElec/NanoPi-R6C | `devicetree/mainline/rk3588s-nanopi-r6c-fixup.dts` | `devicetree/vendor/rk3588s-nanopi-r6c.dtb` |
| FriendlyElec/NanoPi-R6S | `devicetree/mainline/rk3588s-nanopi-r6s-fixup.dts` | `devicetree/vendor/rk3588s-nanopi-r6s.dtb` |
| Khadas/Edge2 | `devicetree/mainline/rk3588s-khadas-edge2-fixup.dts` | `devicetree/vendor/rk3588s-khadas-edge2.dtb` |
| OrangePi/OrangePi5 | `devicetree/mainline/upstream/src/arm64/rockchip/rk3588s-orangepi-5.dts` | `devicetree/vendor/rk3588s-orangepi-5.dtb` |
| OrangePi/OrangePi5Plus | `devicetree/mainline/upstream/src/arm64/rockchip/rk3588-orangepi-5-plus.dts` | `devicetree/vendor/rk3588-orangepi-5-plus.dtb` |
| Radxa/ROCK5A | `devicetree/mainline/rk3588s-rock-5a-fixup.dts` | `devicetree/vendor/rk3588s-rock-5a.dtb` |
| Radxa/ROCK5B | `devicetree/mainline/upstream/src/arm64/rockchip/rk3588-rock-5b.dts` | `devicetree/vendor/rk3588-rock-5b.dtb` |
| Radxa/ROCK5ITX | `devicetree/mainline/rk3588-rock-5-itx-fixup.dts` | `devicetree/vendor/rk3588-rock-5-itx.dtb` |
| Firefly/AIO-3588Q | —（仅 vendor） | `devicetree/vendor/rk3588-firefly-aio-3588q.dtb` |
| Firefly/ITX-3588J | —（仅 vendor） | `devicetree/vendor/itx-3588j.dtb` |
| Firefly/ROC-RK3588S-PC | —（仅 vendor） | `devicetree/vendor/roc-rk3588s-pc.dtb` |
| FriendlyElec/NanoPi-M6 | —（仅 vendor） | `devicetree/vendor/rk3588-nanopi-m6.dtb` |
| FydeInnovations/FydetabDuo | —（仅 vendor） | `devicetree/vendor/rk3588s-fydetab-duo.dtb` |
| Hinlink/H88K | —（仅 vendor） | `devicetree/vendor/rk3588-hinlink-h88k.dtb` |
| Mekotronics/R58-Mini | —（仅 vendor） | `devicetree/vendor/rk3588-blueberry-minipc-linux.dtb` |
| Mekotronics/R58X | —（仅 vendor） | `devicetree/vendor/rk3588-blueberry-edge-v12-linux.dtb` |
| Mixtile/Blade3 | —（仅 vendor） | `devicetree/vendor/rk3588-blade3-v101-linux.dtb` |
| Radxa/ROCK5BPlus | —（仅 vendor） | `devicetree/vendor/rk3588-rock-5b-plus.dtb` |

### 4.4 LogoDxe（12 个 .inf，2,052 行）

各厂商共用同一份 171 行的样板驱动（BMP + `Logo.idf` 编成 HII package，产出 `gEdkiiPlatformLogoProtocolGuid`），只有位图不同。MU 侧通常改用 Mu 的 boot logo 机制，12 份可合并为 1 个通用实现 + 12 张图。

| 厂商 | 路径 | 行数 |
|---|---|---:|
| Ameridroid | `Platform/Ameridroid/Drivers/LogoDxe/LogoDxe.inf` | 171 |
| BuzzTV | `Platform/BuzzTV/Drivers/LogoDxe/LogoDxe.inf` | 171 |
| Firefly | `Platform/Firefly/Drivers/LogoDxe/LogoDxe.inf` | 171 |
| FriendlyElec | `Platform/FriendlyElec/Drivers/LogoDxe/LogoDxe.inf` | 171 |
| FydeInnovations | `Platform/FydeInnovations/FydetabDuo/Drivers/LogoDxe/LogoDxe.inf` | 171 |
| Hinlink | `Platform/Hinlink/Drivers/LogoDxe/LogoDxe.inf` | 171 |
| Khadas | `Platform/Khadas/Drivers/LogoDxe/LogoDxe.inf` | 171 |
| Mekotronics | `Platform/Mekotronics/Drivers/LogoDxe/LogoDxe.inf` | 171 |
| Mixtile | `Platform/Mixtile/Drivers/LogoDxe/LogoDxe.inf` | 171 |
| OrangePi | `Platform/OrangePi/Drivers/LogoDxe/LogoDxe.inf` | 171 |
| Radxa | `Platform/Radxa/Drivers/LogoDxe/LogoDxe.inf` | 171 |
| StationPC | `Platform/StationPC/Drivers/LogoDxe/LogoDxe.inf` | 171 |

### 4.5 板级专用驱动：KhadasMcuDxe（1 个 .inf，349 行）

| 路径 | 类型 | Packages | 说明 |
|---|---|---|---|
| `Platform/Khadas/Drivers/KhadasMcuDxe/KhadasMcuDxe.inf` | DXE_DRIVER | MdePkg + MdeModulePkg + KhadasPkg + RockchipPkg | Khadas Edge2 板载 MCU 的 I2C 驱动（风扇/电源/指示灯），产出 `gKhadasMcuProtocolGuid`，被该板 RockchipPlatformLib 消费。 |

---

## 5. B 类清单（11 个，迁移主工作量）

B 类共 7,886 行，占 SoC 层代码的 73.5%。下表按“卡点 → MU 侧要做什么”给出逐模块结论；工作量为人日粗估（1 人、熟悉 edk2 与 RK3588）。

| # | 模块 | 类型 | 行数 | 卡点（私有 / 将被 MU 替换的部分） | MU 侧改造要点 | 量级 |
|---|---|---|---:|---|---|---:|
| 1 | `PlatformLib` | BASE / ArmPlatformLib | 348 | 实现 `ArmPlatformPkg` 的 ArmPlatformLib 接口（`Ppi/ArmMpCoreInfo.h`、`Pi/PiBootMode.h`、`Library/ArmPlatformLib.h`），依赖 `SdramLib`/`BaseVariableLib`/`SaradcLib`，由 `ArmPlatformPkg/PeilessSec` 直接消费 | ArmPlatformLib 接口在 MU 启动链里不存在，需改写为 MU 的 SEC/PEI 内存与 MP-Core 提供者；SDRAM 训练表保留、接口层重写 | **大（8-12）** |
| 2 | `MemoryInitPeiLib` | BASE\|SEC PEIM | 169 | 用 `ArmMmuLib` 建初页表 + `HobLib` 产出内存 HOB，生命周期绑定 PrePi/PeilessSec | HOB 生产逻辑可复用，库 API 与调用时机需按 MU 的 PEI 阶段重接 | 中（3-5） |
| 3 | `RK3588Dxe` | DXE_DRIVER | 2,075 | 单模块承载 7 类职责；69 个 `gRK3588TokenSpaceGuid` 配置 PCD + `gRK3588DxeFormSetGuid` 的 HII/VFR 界面；依赖 `RK806`(SPI)、`CruLib`、`SpiLib`、`ArmLib`、`NonDiscoverableDeviceRegistrationLib`、ArmScmi/I2C | 必须拆分：①配置策略（VFR/UNI → MU config policy）②CPU 性能/SCMI ③ComboPhy+PCIe3.0 ④风扇（→C）⑤显示（→C）⑥调试串口；69 个 token 逐项决定「留 PCD / 转 config policy / 删」 | **特大（15-25）** |
| 4 | `FdtPlatformDxe` | DXE_DRIVER | 1,479 | 14 token；`MdePkg/BaseFdtLib`(libfdt) + `gFdtTableGuid`；DT fixup 回调走板级 `RockchipPlatformLib`；overlay 与 vendor/mainline 切换 | MU 没有 FDT/DTB 支持体系，需自建独立组件或整体放弃改走 ACPI；板级 fixup 回调接口须重新设计 | **大（10-15）** |
| 5 | `AcpiPlatformDxe` | DXE_DRIVER | 618 | 9 token；`EmbeddedPkg/Library/AcpiLib`；`gEdkiiNonDiscoverableDeviceProtocolGuid`（XHCI/EHCI/OHCI）；板级 DSDT 由 `AcpiTables.inf` 供给 | MU 有自有 ACPI 表机制，安装路径需合并；NonDiscoverable 描述符需替换为 MU 的设备枚举路径 | 中（4-6） |
| 6 | `UsbDpPhyDxe` | DXE_DRIVER | 1,253 | U-Boot 移植代码（`uboot-env.h`、`errno.h`、`VarStoreData.h`）；私有协议 `gDpPhyProtocolGuid`；板级 `PcdUsbDpPhy*` | 去 U-Boot 依赖、换 edk2 错误码；PHY 时序与 lane mux 保留，协议与 PCD 需在 MU 侧定去留 | 中（4-6） |
| 7 | `Rk3588PciHostBridgeLib` | BASE | 1,035 | 7 token；依赖板级 `RockchipPlatformLib` + `GpioLib`（PERST#）+ `Pcie30PhyLib` | PciHostBridgeLib 接口 MU 仍保留（MdeModulePkg），主要改私有库/PCD 调用与板级 hook | 中（3-5） |
| 8 | `GmacPlatformDxe` | DXE_DRIVER | 671 | 依赖 edk2-platforms `DesignWarePkg` 的 `gDwcEqosPlatformDeviceProtocolGuid`；`OtpLib` 取 MAC；板级 PHY 延时 PCD | 若 MU 不带 DesignWare EQOS 驱动需移植协议消费者；PHY/延时配置应下沉到板级 | 中（3-5） |
| 9 | `Pcie30PhyLib` | BASE | 103 | 读板级 `PcdPcie30PhyMode`；私有 `CruLib` + `VarStoreData.h` | 代码少，但耦合 CruLib 与 PCD 变量，随 PCIe 整体改造 | 小（1-2） |
| 10 | `RkSdmmcPlatformLib` | BASE | 68 | 板级 `RockchipPlatformLib` + `GpioLib` + `ArmScmiClockProtocol` | 抽出 board hook 后可降为 A | 小（0.5-1） |
| 11 | `DwcSdhciPlatformLib` | BASE | 67 | 板级 `RockchipPlatformLib`（基址/时钟/卡检测） | 同上，抽出 board hook | 小（0.5-1） |

> 第 10、11 项虽然只依赖板级库、代码极薄，但正因如此，**只要把板级配置从 RockchipPlatformLib 抽成显式参数/接口，它们就能降级为 A**——性价比最高的两个改造点。

---

## 6. C 类清单（92 个，必须重写）

| 分组 | 数量 | 代码行 | 重写性质 | 工作量 |
|---|---:|---:|---|---:|
| 板级 `RockchipPlatformLib`（§4.1） | 23 | 9,962 | 重写：电源轨/RK806 电压表、GPIO 与 IOMUX、PCIe PERST#、SD 卡检测、PWM 背光、面板时序、启动复位策略 | 2-4 人日/板 |
| `AcpiTables`（§4.2） | 22 | —（.asl） | 重写：Dsdt.asl 与 7 张公共表按 MU 的 ACPI 生成方式重组 | 1-2 人日/板 |
| `DeviceTree`（§4.3） | 34 | —（.dts/.dtb） | 数据迁移：12 份 mainline DTS + 22 份 vendor DTB；若 MU 侧放弃 FDT（见 B-4）则整组作废 | 0.5 人日/板 |
| `LogoDxe`（§4.4） | 12 | 2,052 | 合并为 1 个通用实现 + 12 张位图 | 合计 2-3 人日 |
| `KhadasMcuDxe`（§4.5） | 1 | 349 | 保留重写：I2C MCU 协议驱动 | 1-2 人日 |
| **合计** | **92** | **12,363** | | **约 40-70 人日（22 板）** |

逐板明细见 §4.1–§4.5 的 5 张表（共 92 行，一行一个 .inf）。

---

## 7. 迁移影响面与建议顺序

### 7.1 会被 MU 替换的 edk2 依赖（实测出处）

| 依赖 | 出现位置 | 影响 |
|---|---|---|
| `ArmPlatformPkg/PeilessSec/PeilessSec.inf`、`PlatformPei/PlatformPeiLib.inf`、`PrePiHobListPointerLib` | `Silicon/Rockchip/Rockchip.dsc.inc` 第 260 / 292 / 481 行；`PlatformLib`、`MemoryInitPeiLib` 的 .inf | MU 用自己的 SEC/PEI 流程，这一段整链要换 |
| `EmbeddedPkg` PrePi 系列（`PrePiLib`/`PrePiHobLib`/`PrePiMemoryAllocationLib`） | `Rockchip.dsc.inc` 第 256-259 行 | 同上，HOB 生产/消费 API 需重接 |
| `MdePkg/BaseFdtLib` + `gFdtTableGuid` | `FdtPlatformDxe.inf`；`Rockchip.dsc.inc` 第 206 行 | MU 无 FDT 支持 |
| `EmbeddedPkg/Library/AcpiLib` + NonDiscoverableDevice | `AcpiPlatformDxe.inf`、`RK3588Dxe.inf` | ACPI 安装与设备枚举路径不同 |
| HII/VFR + `gRK3588DxeFormSetGuid` | `RK3588Dxe`（.vfr/.uni；71 个 PCD，其中 69 个 RK3588 token） | MU 用 config policy，VFR 界面需重做 |
| `ArmPkg`（ArmMonitorLib/ArmLib/ArmScmi/I2C） | 多个 .inf | MU 侧版本需核对，接口可能有差异 |

### 7.2 建议迁移顺序

1. **A 类直接搬（6 个，2,843 行）**：`GpioLib`、`OtpLib`、`SaradcLib`、`Rk3588CruLib`、`Rk3588PciSegmentLib`、`ResetSystemLib` —— 只需改 DEC 引用与 INF 头，作为第一个跑通的基线。
2. **先迁私有库地基**：`CruLib`、`SpiLib`、`SdramLib`、`PWMLib`、`BaseVariableLib`（在 `Silicon/Rockchip/Library` 下，不在 RK3588 目录但被 B 类依赖），否则 B 类无法编译。
3. **拆 `RK3588Dxe`**：先按 ①配置 ②CPU/SCMI ③PHY ④风扇 ⑤显示 ⑥串口 切成 6 个模块，再逐个决定 PCD 去留。
4. **处理启动链**（`PlatformLib` + `MemoryInitPeiLib`）：与 MU SEC/PEI 冲突最深，建议做完 1-3 后单独立项。
5. **C 类按板重写**：先做 1-2 块参考板（推荐 ROCK5B + NanoPC-T6，分别代表带/不带 PWM 背光两类），验证板级库模板后再批量套用。

### 7.3 主要风险

* **112 处私有 token**：`gRK3588TokenSpaceGuid` 的 79 个 PCD 决定 RK3588Dxe/Acpi/Fdt 的行为，MU 的 config policy 与 PCD 语义不一致，逐项映射是最大不确定项。
* **ACPI/FDT 双模**是 MU 没有的能力（`PcdConfigTableMode`）；若放弃 FDT，则 34 个 DeviceTree .inf 与 FdtPlatformDxe（1,479 行）整体作废，反而减少工作量。
* **板级库接口不统一**：22 块板的 `RockchipPlatformLib` 调用面（电源轨名字、GPIO 编号）各不相同，应先在 MU 侧定一套 board interface 再逐板填。

---

## 8. 附录

### 8.1 复现命令

```sh
find edk2-rockchip/Silicon/Rockchip/RK3588 -name "*.inf" | sort   # 17
find edk2-rockchip/Platform -name "*.inf" | sort                  # 92
grep -c gRK3588TokenSpaceGuid edk2-rockchip/Silicon/Rockchip/RK3588/RK3588.dec   # 79
```

### 8.2 口径与限制

* 行数 = `.c` + `.S` 有效行；`.asl` / `.dts` / `.dtb` 不计。
* 该 clone 的 `edk2/`、`edk2-platforms/` 子模块目录为空，因此「MU/edk2 侧是否有等价实现」的结论来自 .inf/.dsc 中的引用路径与接口名推断，未逐文件核对 MU 源码；涉及 MU 具体包名的条目已在 §5/§7 标注。
* 未修改仓库任何文件；本报告位于 `/root/gift/work`，中间数据在 `/tmp`。

