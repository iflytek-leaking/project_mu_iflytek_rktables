# 板级 PCD 审计（RK3588 → SU30 Pro）

## 为什么做这件事

移植过程中已经踩到 **4 个"默认值静默关功能"** 的坑，编译器一个都不报，只有上机才暴露：

| # | PCD | 默认值 | 后果 | 状态 |
|---|---|---|---|---|
| 1 | `PcdDisplayConnectors` | `{ 0x0 }` | mask=0 → 所有显示驱动 `EFI_UNSUPPORTED`，屏幕永不亮 | ✅ 已修 |
| 2 | `PcdComboPhy0/2ModeDefault` | `0`（非 PCIe） | Switchable=FALSE 时强制用 0 → PCIe 起不来 | ✅ 已修 |
| 3 | `RK_SD_ENABLE`（宏） | `TRUE` | RkSdmmcDxe 抢 GPIO0_A4（霍尔中断） | ✅ 已修 |
| 4 | `PcdDwcSdhciDisableHs400` | `FALSE` | 本板只支持 HS200，开 HS400 会挂 | ✅ 已修 |
| 5 | `PcdConfigTableModeDefault` | `0` | 0 既不含 ACPI 位也不含 FDT 位 → `AcpiPlatformDxe` 直接 `EFI_UNSUPPORTED<BR> **Windows 拿不到任何 ACPI 表** | ✅ 已修（设为 1） |

所以对 `RK3588.dec` 的 `[PcdsFixedAtBuild]` 段做了逐项审计（约 45 个 PCD）。

## 表 1：已正确设置（板级覆盖）

| PCD | 值 | 依据 |
|---|---|---|
| `PcdDisplayConnectors` | `{MIPI0, MIPI1}` | NT36532E 双通道 DSI |
| `PcdComboPhy0Switchable/ModeDefault` | FALSE / PCIE | combphy0_ps → pcie2x1l2（WiFi） |
| `PcdComboPhy2Switchable/ModeDefault` | FALSE / PCIE | combphy2_psu → pcie2x1l1（SSD） |
| `PcdDwcSdhciDisableHs400` | TRUE | 原厂 DTS 只有 HS200 |
| `RK_SD_ENABLE` | FALSE | 无 SD 卡槽 + 抢霍尔中断 |
| `PcdSerialRegisterBase` | 默认 0xFEB50000（UART2） | 与 U-Boot `DEBUG_UART_BASE` 一致，M1 banner 依赖它 |

## 表 2：默认值即为正确，无需覆盖

| PCD | 默认 | 理由 |
|---|---|---|
| `PcdPcie30Supported` / `Pcie30x2Supported` | FALSE | RK3588S **没有** PCIe3 PHY（DTS 无该节点） |
| `PcdGmac0/1Supported` | FALSE | 本板无以太网 |
| `PcdI2S0/1Supported` | FALSE | 音频 M4 之后再说 |
| `PcdHasOnBoardFanOutput` | FALSE | 平板无风扇 |
| `PcdFdt*`（6 个） | 0 / L"" | D5 已定纯 ACPI |
| `PcdDisplayForceOutput/DuplicateOutput` | FALSE | 单屏 |
| `PcdHdmiSignalingModeDefault` | 0 | 无 HDMI 输出 |
| `PcdComboPhy1*` | FALSE / 0 | combphy1 本板未接线 |

## 表 3：高风险待确认（静态无法判定）

| PCD | 现状 | 风险 | 建议 |
|---|---|---|---|
| `PcdUsbDpPhy0Supported` | FALSE | DTS 启用了 `usbdp_phy0`（Type-C 的 USB3 + DP altmode）。设 FALSE 则 USB3 不初始化；但 **USB2 走 u2phy 仍可用**，键盘够用 | 先保持 FALSE；若要 USB3/DP 再开，且 `PcdDp0LaneMux` 必须与 Type-C mux 匹配 |
| `PcdDisplayRotationDefault` | 0 | PPS 里 pic 是 3024×2016（横向），DTS timings 也是 3024 横向，一致；但面板物理朝向未确认 | 若点亮后画面旋转 90°，改这里 |
| `PcdConfigTableModeDefault` | 0 | 决定向 OS 提供 ACPI 还是 DT | 纯 ACPI 路线下应为 0（ACPI），需与 `AcpiPlatformDxe` 行为核对 |
| `PcdAcpiPcieEcamCompatModeDefault` | 0 | 影响 Windows 下 PCIe ECAM 访问方式 | 若 Windows 认不到 PCIe 设备，先试这个 |
| `PcdCPUL/B01/B23ClusterClockPresetDefault` | 0 | 0 是否为"自动"需看 `RK3588Dxe` 的实现 | M2 之后再看 |

## 表 4：本轮追加修正（子智能体审计发现）

| # | 问题 | 后果 | 修正 |
|---|---|---|---|
| 6 | **SoC 基线选错**：用了 `RK3588Platform.dsc.inc`（全功能版） | `PcdPcie30Supported=TRUE`（RK3588**S 没有** PCIe3 PHY）、`PcdDwc3BaseAddresses` 多一个不存在的 `0xfc400000`、ProcessorName 错成 RK3588 | 改成 `RK3588SPlatform.dsc.inc`（D13） |
| 7 | `PcdUsbDpPhy0Supported` 未设（默认 FALSE） | DTS 里 `usbdp_phy0/_u3/_dp` 全部 okay；设 FALSE 则 UsbDpPhyDxe 整段跳过 → Type-C 掉到 USB2、DP altmode 全哑。22 块参考板全设 TRUE | 设 TRUE + `PcdDp0LaneMux={0x2,0x3}` |
| 8 | `PcdRtc8563Bus` 默认 0 | HYM8563 在 I2C**6**/0x51，总线号不改则驱动永远匹配不到 | 设 6，并打开 `RK_RTC8563_ENABLE` |
| 9 | `RK_PCA95XX_ENABLE` **全仓库无定义** | 被 `Rockchip.dsc.inc:618` / `FvMainModules.fdf.inc:112` 引用，缺定义 = 必然的构建错误 | 显式 `DEFINE ... = FALSE` |
| 10 | `RK_DW_HDMI_QP_ENABLE` 默认 TRUE | 本板无 HDMI，白白编入 HDMI QP 显示库及其外部依赖 | 显式 FALSE |

## 表 5：有意不做的（附理由）

| 项 | 为什么不做 |
|---|---|
| `PcdI2cSlaveAddresses/Buses` + `PcdRk860xRegulator*` | 不设的话 Rk860xRegulatorDxe 的循环一次都不执行（CPU 轨保持 bootloader 设好的值）。RK3588 的电压调节走 **SCMI voltage domain**（由 BL31 负责），UEFI 侧再写 rk8602 反而多一层风险。<BR>**注**：我们用的是 NOR 里的原厂 BL31，若它不支持 SCMI voltage domain，`PcdCPULClusterClockPresetDefault=MAX` 会让 CPU 跑高频而电压不跟——这条留作真机观察项 |
| `PcdDisplayConnectors` 加 DP0 | DTS 里 `&dp0` 确实 okay，但我们的显示目标是 DSI 面板；加 DP0 会改变连接器优先级。等 M3 点亮再说 |
| `PcdI2S0Supported` / `PcdGmac*` | 音频/以太网都不在 M1–M3 范围内 |

## 结论

- **必须覆盖的 6 项已全部设置**，另有 5 项在本轮追加修正（表 4）
- 5 项待真机验证（都不阻塞 M1）
- 其余默认值正确

> 这份审计的价值不在"现在改了什么"，而在于记录了一条经验：
> **edk2-rockchip 的功能开关大量放在板级 PCD 上，默认值几乎都是"关闭"。**
> 换一块新板时，这类 PCD 必须逐项对照硬件，不能假设"默认能用"。
