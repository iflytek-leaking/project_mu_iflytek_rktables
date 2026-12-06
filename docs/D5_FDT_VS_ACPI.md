# D5 决策分析：FDT 还是纯 ACPI

## 背景

edk2-rk3588 同时支持两条设备描述路线：

| 路线 | 组件 | 规模 |
|---|---|---|
| FDT（设备树） | `FdtPlatformDxe` + 每板 `DeviceTree/{Vendor,Mainline}.inf` | 1,479 行 + 34 个 .inf + `devicetree` 子模块 |
| ACPI | `AcpiPlatformDxe` + 每板 `AcpiTables/Dsdt.asl` | 618 行 + 22 个 .inf |

Project Mu 是**纯 ACPI** 路线（QEMU 平台没有任何 FDT 模块）。

## 两条路线的取舍

| 维度 | 保留 FDT | 只做 ACPI |
|---|---|---|
| Windows 支持 | 与 ACPI 无关（Windows 只认 ACPI） | ✅ 必需 |
| Linux（mainline） | ✅ DT 模式最稳 | ⚠️ 依赖 ACPI 表质量；ARM64 Linux 支持 ACPI 但生态弱 |
| Rockchip 厂商内核（5.10/6.1） | ✅ 直接用 vendor DT | ❌ vendor 内核基本只走 DT |
| 迁移工作量 | +1,479 行（B 类最大项之一）+ 34 个 .inf | **省掉这一整块** |
| 外部依赖 | 需要 `devicetree/mainline/upstream` 子模块（RockchipPkg.dec 的 [Includes] 已引用） | 可整块删除 |
| 与 MU 的一致性 | 需要自己维护 FDT 栈 | ✅ 与 MU 完全一致 |

## 关键事实

- `RockchipPkg.dec` 的 `[Includes]` 里就有 `devicetree/mainline/upstream/include`，**即使不用 FDT 也得处理这个依赖**（删引用或补子模块）。
- `FdtPlatformDxe` 还负责：`gFdtTableGuid` 安装、`PcdFdtCompatMode` 切换、overlay/fixup、从 OTP 派生 MAC —— 其中 **MAC 派生被 GMAC 驱动依赖**，砍掉会连带影响网络。
- 22 套板子的 ACPI 表（`Dsdt.asl`）是另一笔账：只做 ACPI 不等于省事，**每个设备的 ASL 都要写**。

## 建议（阶段性）

**阶段 1（M1–M3）：不引入 FDT，也不引入 ACPI。**
先把 SEC/串口/DXE Core/eMMC/GOP 打通——这些都不需要设备描述文件。

**阶段 2（M4）：只做 ACPI。**
目标是 Windows。写 SU30 Pro 的 `Dsdt.asl`（eMMC、USB、PCIe、按键、显示）。

**阶段 3（可选）：再决定要不要 FDT。**
如果之后要跑 Rockchip 厂商内核，再补 `FdtPlatformDxe`。

**理由**：`FdtPlatformDxe` 是 B 类里第二大项（1,479 行），且它服务的场景（Linux DT）**不是当前目标**；
但它不能被简单删除——`gFdtTableGuid` 和 MAC 派生有下游依赖，需要先理清再动手。

## 待办

- [ ] 确认 `GmacPlatformDxe` 对 `FdtPlatformDxe` 的 MAC 派生到底是不是硬依赖
- [ ] 确认 `AcpiPlatformDxe` 是否也依赖 FDT（它要读 `PcdFdtCompatMode`）
- [ ] 决定 `devicetree/mainline/upstream` 子模块的去留

