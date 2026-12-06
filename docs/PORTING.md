```
# 迁移清单（edk2-rockchip 到 mu-rk3588）

## 已复制（Silicon 层，65 个 .inf，3.6 MB）

| 目录 | 内容 |
|---|---|
| Silicon/Rockchip/RK3588/Library/ | GpioLib、Rk3588CruLib、OtpLib、SaradcLib、PciSegmentLib、PciHostBridgeLib、Pcie30PhyLib、ResetSystemLib、DwcSdhciPlatformLib、RkSdmmcPlatformLib、MemoryInitPeiLib、PlatformLib |
| Silicon/Rockchip/RK3588/Drivers/ | RK3588Dxe、AcpiPlatformDxe、FdtPlatformDxe、GmacPlatformDxe、UsbDpPhyDxe |
| Silicon/Rockchip/Library/ | DisplayLib、Dw8250SerialPortLib、CruLib、SdramLib、SpiLib、PWMLib、PlatformBootManagerLib 等 |
| Silicon/Rockchip/Drivers/ | LcdGraphicsOutputDxe、Vop2Dxe、RkSdmmcDxe、DwcSdhciDxe、NorFlashDxe 等 |

全部为**原样复制，未编译验证**。

## 分类

- **A（可直接复用）**：GpioLib、CruLib、OtpLib、SaradcLib、PciSegmentLib
- **B（需适配）**：PlatformLib、MemoryInitPeiLib、DwcSdhci/RkSdmmc PlatformLib、DisplayLib
- **C（必须重写）**：Rk3588PlatformLib（电源轨、面板、GPIO）

> 精确数量待 REPORT_rk3588_inventory.md 确认。

## 未搬入

- Platform/* 下所有板级包 — 不需要
- devicetree/mainline/upstream 子模块 — RockchipPkg.dec 的 [Includes] 引用，构建时需补齐

## 新建的平台包

| 文件 | 说明 |
|---|---|
| Rk3588Pkg.dec | 包声明 |
| Rk3588Pkg.dsc | 平台 DSC，!include RK3588Platform.dsc.inc |
| Rk3588Pkg.fdf | 由 RK3588.fdf 改写：FV@0x400000、NV@0x900000 |
| PlatformBuild.py | stuart 骨架，PlatformPostBuild 留 FIT 打包 TODO |
| Library/Rk3588PlatformLib/ | 占位，来自 Firefly ROC-RK3588S-PC，非 SU30 Pro 的电源轨 |

## TODO

1. PlatformPostBuild：FV 转 FIT（mkimage），load/entry = 0x00400000
2. 解决 devicetree/mainline/upstream 依赖
3. SU30 Pro 的 Rk3588PlatformLib（RK806 rail、ktz8868 背光、DSI 面板）
4. 恢复 DwMipiDsi2Lib.c 里 #if 0 的双通道 DSI
5. ACPI/DSDT（Windows 阶段）

## 外部仓库依赖（迁移时必须解决）

静态校验发现 `Silicon/Rockchip` 里的 dsc/fdf/inf 引用了 **edk2-platforms / 其它仓库**的内容，
在 edk2-rk3588 里这些是 git submodule，本仓库尚未引入：

| 引用 | 来源 | 处理建议 |
|---|---|---|
| `Silicon/Synopsys/DesignWare/...`（DwMmcHcDxe、DwcEqosSnpDxe、DesignWarePkg.dec） | edk2-platforms | 从 MU_BASECORE 或 edk2-platforms 引入；若不用 GMAC/SD，可在 DSC 里关掉 |
| `Drivers/AMD/Gop/*` | edk2-platforms（AMD GOP） | 与 RK3588 无关，建议从 FvMainModules 里删除 |
| `Drivers/Realtek/Bus/...`（RtkUndiDxe、RtkUsbUndiDxe） | edk2-platforms | 按需，SU30 Pro 无 Realtek 网卡可删 |
| `Features/Ext4Pkg/Ext4.dsc.inc` / `.fdf.inc` | edk2-platforms | 需要文件系统就用，否则删 |
| `Emulator/X86EmulatorDxe` | edk2-platforms | 与 ARM 无关，删 |
| `OvmfPkg/Library/PlatformSecureLib` | edk2 | 换 MU 的 `MsSecureBootPkg` 或 SecurityPkg 等价物 |
| `SignedCapsulePkg/SignedCapsulePkg.dec` | edk2 | `PlatformFlashAccessLib` 用；本方案不做 capsule，可删该 lib |

**结论：`Silicon/Rockchip/Rockchip.dsc.inc` 和 `FvMainModules.fdf.inc` 需要做一次"裁剪"**，
把与 RK3588 无关的模块去掉，否则 MU 构建会缺包。

> 逐项数量见 `docs/PORTING.md` 的分类表。


## 精确工作量（来自 REPORT_rk3588_inventory.md）

| 分类 | 模块数 | 源码行数 | 说明 |
|---|---:|---:|---|
| **A**（可原样复用） | 6 | 2,843 | GpioLib、OtpLib、ResetSystemLib、Rk3588CruLib、Rk3588PciSegmentLib、SaradcLib |
| **B**（需适配） | 11 | 7,886 | AcpiPlatformDxe、FdtPlatformDxe、GmacPlatformDxe、RK3588Dxe、UsbDpPhyDxe、DwcSdhciPlatformLib、MemoryInitPeiLib、Pcie30PhyLib、PlatformLib、Rk3588PciHostBridgeLib、RkSdmmcPlatformLib |
| **C**（必须重写） | 92 | 12,363 | 23 套板级 RockchipPlatformLib（9,962 行）+ 22 ACPI + 34 DT + 12 Logo + 1 MCU |

要点：

- **SoC 层真正要动的是 11 个 B 类模块（7,886 行）**，A 类只有 6 个；
- B 类里最重的三个：RK3588Dxe（2,075 行 / 69 个 PCD）、FdtPlatformDxe（1,479 行）、UsbDpPhyDxe（1,253 行）；
- 板级库每块板 350~570 行，SU30 Pro 属于"再写一套"；
- 7 个模块真正消费 `gRK3588TokenSpaceGuid`（112 处），全在 B 类。

