# RK3588 板级 PCD 全量审计 — 讯飞 SU30 Pro (RK3588S, board v11)

审计对象：`mu-rk3588` @ `/root/gift/mu-rk3588`
基线硬件：`kernel-rk3588s/arch/arm64/boot/dts/rockchip/rk3588s-tablet-su30pro-v11.dtsi`
         `kernel-rk3588s/arch/arm64/boot/dts/rockchip/rk3588s-tablet-su30pro-ssd-v11.dts`（**v11，非 v12**）
参考实现：`edk2-rk3588/edk2-rockchip/Platform/**`
约束：只读，未编译，未修改 mu-rk3588。

---

## 0. 关键方法论发现：DEC 默认值几乎从不生效

**这是本次审计最重要的结论，直接决定了"哪些 PCD 会真的用默认值静默关功能"。**

EDK2 的 DSC 是后定义覆盖前定义。我们平台的 include 链是：

```
mu-rk3588/Platforms/Rk3588Pkg/Rk3588Pkg.dsc:48   !include Silicon/Rockchip/RK3588/RK3588Platform.dsc.inc
        └─ RK3588Platform.dsc.inc:9             !include Silicon/Rockchip/RK3588/RK3588Base.dsc.inc
              └─ RK3588Base.dsc.inc:115         !include Silicon/Rockchip/Rockchip.dsc.inc
mu-rk3588/Platforms/Rk3588Pkg/Rk3588Pkg.dsc:57   !include .../iflytek-su30pro/PcdsFixedAtBuild.dsc.inc  ← 板级，最后生效
```

`RK3588Base.dsc.inc:253-315` 已经把 `RK3588.dec` `[PcdsFixedAtBuild]` 里 **41 个 PCD 中的 29 个**重新赋了值。
所以：

- 对那 29 个，"DEC 默认值"是死代码，真正生效的默认值写在 `RK3588Base.dsc.inc`；
- 真正会"漏"的，是 **`RK3588Base.dsc.inc` 根本没有覆盖的 12 个**：
  `PcdUsbDpPhy0Supported` / `PcdUsbDpPhy1Supported` / `PcdDp0LaneMux` / `PcdDp1LaneMux` /
  `PcdGmac0Supported` / `PcdGmac1Supported` /
  `PcdGmac0TxDelay` / `PcdGmac0RxDelay` / `PcdGmac1TxDelay` / `PcdGmac1RxDelay` /
  `PcdI2S0Supported` / `PcdI2S1Supported`
  —— 这 12 个的 `RK3588.dec` 默认值（`FALSE` / `{ 0x0 }` / `0`）**就是最终值**。

> 交叉验证：已知踩坑 1（`PcdDisplayConnectors`）和坑 2（`PcdComboPhy*ModeDefault`）恰好也是
> `RK3588Base.dsc.inc:295` / `:268-270` 把默认值又写了一遍"关"，属于同一模式。
> 而 `RockchipPkg.dec` 的 `[PcdsFixedAtBuild]`（51 个）几乎全部被 `RK3588Base.dsc.inc:180-250` 覆盖，
> **唯一没被覆盖、且确实是板级硬件事实的是这 10 个**：
> `PcdI2cSlaveAddresses` / `PcdI2cSlaveBuses` / `PcdI2cSlaveBusesRuntimeSupport`（§2.6）、
> `PcdRk860xRegulatorAddresses` / `Buses` / `Tags`（§2.6）、
> `PcdRtc8563Bus`（§2.7）、`PcdPca95xxAddress` / `Bus` / `Type`（§4.1）。

下面 §1 逐个列出 `RK3588.dec` `[PcdsFixedAtBuild]`（行 32-99）的 41 个 PCD；
§3.2 用同样方式处理 `RockchipPkg.dec` `[PcdsFixedAtBuild]`（行 50-114）的 51 个 PCD。

---

## 1. `RK3588.dec` `[PcdsFixedAtBuild]` 全量清单（行 32-99）

| # | PCD | DEC 默认值 | 类型 | DEC 行 |
|---|-----|-----------|------|--------|
| 1 | `PcdCPULClusterClockPresetDefault` | `0` | UINT32 | 33 |
| 2 | `PcdCPUB01ClusterClockPresetDefault` | `0` | UINT32 | 34 |
| 3 | `PcdCPUB23ClusterClockPresetDefault` | `0` | UINT32 | 35 |
| 4 | `PcdComboPhy0Switchable` | `FALSE` | BOOLEAN | 37 |
| 5 | `PcdComboPhy1Switchable` | `FALSE` | BOOLEAN | 38 |
| 6 | `PcdComboPhy2Switchable` | `FALSE` | BOOLEAN | 39 |
| 7 | `PcdComboPhy0ModeDefault` | `0` | UINT32 | 40 |
| 8 | `PcdComboPhy1ModeDefault` | `0` | UINT32 | 41 |
| 9 | `PcdComboPhy2ModeDefault` | `0` | UINT32 | 42 |
| 10 | `PcdPcie30Supported` | `FALSE` | BOOLEAN | 44 |
| 11 | `PcdPcie30x2Supported` | `FALSE` | BOOLEAN | 45 |
| 12 | `PcdPcie30PhyModeSwitchable` | `FALSE` | BOOLEAN | 46 |
| 13 | `PcdPcie30PhyModeDefault` | `0` | UINT8 | 47 |
| 14 | `PcdConfigTableModeDefault` | `0` | UINT32 | 49 |
| 15 | `PcdAcpiPcieEcamCompatModeDefault` | `0` | UINT32 | 50 |
| 16 | `PcdFdtCompatModeDefault` | `0` | UINT32 | 51 |
| 17 | `PcdFdtForceGopDefault` | `0` | UINT8 | 52 |
| 18 | `PcdFdtSupportOverridesDefault` | `0` | UINT8 | 53 |
| 19 | `PcdFdtOverrideFixupDefault` | `0` | UINT8 | 54 |
| 20 | `PcdFdtOverrideBasePathDefault` | `L""` | VOID* | 55 |
| 21 | `PcdFdtOverrideOverlayPathDefault` | `L""` | VOID* | 56 |
| 22 | `PcdHasOnBoardFanOutput` | `FALSE` | BOOLEAN | 58 |
| 23 | `PcdUsbDpPhy0Supported` | `FALSE` | BOOLEAN | 60 |
| 24 | `PcdUsbDpPhy1Supported` | `FALSE` | BOOLEAN | 61 |
| 25 | `PcdDp0LaneMux` | `{ 0x0 }` | VOID* | 62 |
| 26 | `PcdDp1LaneMux` | `{ 0x0 }` | VOID* | 63 |
| 27 | `PcdGmac0Supported` | `FALSE` | BOOLEAN | 65 |
| 28 | `PcdGmac1Supported` | `FALSE` | BOOLEAN | 66 |
| 29 | `PcdGmac0TxDelay` | `0` | UINT8 | 67 |
| 30 | `PcdGmac0RxDelay` | `0` | UINT8 | 68 |
| 31 | `PcdGmac1TxDelay` | `0` | UINT8 | 69 |
| 32 | `PcdGmac1RxDelay` | `0` | UINT8 | 70 |
| 33 | `PcdI2S0Supported` | `FALSE` | BOOLEAN | 72 |
| 34 | `PcdI2S1Supported` | `FALSE` | BOOLEAN | 73 |
| 35 | `PcdDisplayConnectors` | `{ 0x0 }` | UINT32[] | 75 |
| 36 | `PcdDisplayModePresetDefault` | `{ 0x0 }` | DISPLAY_MODE_PRESET_VARSTORE_DATA | 81 |
| 37 | `PcdDisplayModeCustomDefault` | `{ 0x0 }` | DISPLAY_MODE | 88 |
| 38 | `PcdDisplayForceOutputDefault` | `FALSE` | BOOLEAN | 95 |
| 39 | `PcdDisplayDuplicateOutputDefault` | `FALSE` | BOOLEAN | 96 |
| 40 | `PcdDisplayRotationDefault` | `0` | UINT16 | 97 |
| 41 | `PcdHdmiSignalingModeDefault` | `0` | UINT8 | 98 |

---

## 2. 表 1：**必须板级覆盖**的 PCD

状态说明：✅ 已设对 ／ ⚠️ 已设但可疑（含"继承来的错值"）／ ❌ 未设（吃默认值）

### 2.0 【最高优先级】平台基线 include 选错：用了 RK3588 而非 RK3588S

这一条不是一个 PCD，但它一次性决定了 3 个 PCD 的错值，且属于"静默"类（不报错、不 assert）。

| 项 | 位置 | 说明 |
|----|------|------|
| 现状 | `mu-rk3588/Platforms/Rk3588Pkg/Rk3588Pkg.dsc:48` | `!include Silicon/Rockchip/RK3588/RK3588Platform.dsc.inc`（**RK3588 全功能版**） |
| 应为 | — | `Silicon/Rockchip/RK3588/RK3588SPlatform.dsc.inc`（RK3588S 版） |
| 参考 | `edk2-rockchip/Platform/Firefly/ROC-RK3588S-PC/ROC-RK3588S-PC.dsc.inc:28`<br>`edk2-rockchip/Platform/FydeInnovations/FydetabDuo/FydetabDuo.dsc:45` | 所有 RK3588S 板都 include `RK3588SPlatform.dsc.inc` |

两个 .inc 的差异只有 3 行，但都是致命的：

| PCD | `RK3588Platform.dsc.inc`（当前生效） | `RK3588SPlatform.dsc.inc`（应为） |
|-----|--------------------------------------|-----------------------------------|
| `PcdProcessorName` | `:19` `"Rockchip RK3588"` ❌ | `:19` `"Rockchip RK3588S"` |
| `PcdDwc3BaseAddresses` | `:24` `{ 0xfc000000, 0xfc400000, 0xfcd00000 }` ❌ 3 个 | `:24` `{ 0xfc000000, 0xfcd00000 }` 2 个 |
| `PcdPcie30Supported` | `:29` `TRUE` ❌ | `:29` `FALSE` |

---

### 2.1 `PcdPcie30Supported` — ⚠️ 当前被继承为 `TRUE`，RK3588S **没有 PCIe 3.0 控制器**

- **证据（无 PCIe3）**：RK3588S 是裁剪版；`RK3588SPlatform.dsc.inc:29` 明确写 `FALSE`，
  而 `RK3588Platform.dsc.inc:29` 写 `TRUE`——两个 .inc 的唯一目的就是区分这一点。
- **默认值会造成什么**（逐层消费点）：
  1. `Silicon/Rockchip/RK3588/Drivers/RK3588Dxe/PciExpress30.c:46-48`
     ```c
     if (EFI_ERROR (Status) || !FixedPcdGetBool (PcdPcie30Supported)) {
       Status = PcdSet32S (PcdPcie30State, FixedPcdGet32 (PcdPcie30Supported));  // → 1 (ENABLED)
     ```
  2. `Library/Rk3588PciHostBridgeLib/PciHostBridgeInit.c:111-113` → `PCIE_SEGMENT_PCIE30X4` 被注册为 host bridge
  3. `Drivers/AcpiPlatformDxe/AcpiPlatformDxe.c:118` → `\_SB.PCI0._STA` **保持 0xF**（不去置 0）
  4. `Drivers/FdtPlatformDxe/FdtPlatformDxe.c:278-288` → 试图 `FdtEnableNode("/pcie@fe150000")`
- **后果**：ACPI 里出现一个不存在的 PCI0 root complex（segment 0）；PciHostBridgeDxe 去 probe `0xfe150000`。
  在 RK3588S 上这是"幽灵设备"，最坏情况是 PCIe 枚举阶段卡死/长时间超时。
- **注意**：SSD（seg3 / `pcie2x1l1`）和 WiFi（seg4 / `pcie2x1l2`）**不依赖这个 PCD**，
  它们走 `PciHostBridgeInit.c:128-137` 的 `PcdComboPhy2Mode` / `PcdComboPhy0Mode` 判断，已设对。
- **当前状态**：❌ 未覆盖（继承 `RK3588Platform.dsc.inc:29` 的 `TRUE`）
- **正确值**：`FALSE`

### 2.2 `PcdDwc3BaseAddresses` — ⚠️ 当前 3 个地址，RK3588S 只有 2 个 USB3 控制器

- **证据（硬件）**：`rk3588s-tablet-su30pro-v11.dtsi:1902-1919` 只有 `&usbdrd3_0`（`dr_mode="otg"`）；
  全文无 `&usbdrd3_1`（grep `usbdrd3` 仅 1 处命中）。
- **证据（参考）**：`RK3588SPlatform.dsc.inc:24` 只列 `0xfc000000, 0xfcd00000`；
  `RK3588Platform.dsc.inc:24` 多一个 `0xfc400000`（那是 RK3588 的 USB3 OTG1）。
- **默认值会造成什么**：`Silicon/Rockchip/Drivers/UsbHcdInitDxe/UsbHcd.c:346-347` 取数组遍历；
  `UsbHcd.c:375` 用 `PcdDwc3Size`（0x400000）对 `0xfc400000` 做 `gDS->AddMemorySpace`/`SetMemoryAttributes`。
  对不存在的控制器做 MMIO 映射 → 轻则启动日志刷错误，重则访问空洞总线。
- **附带问题**：板级 `AcpiTables/Dsdt.asl:49-52` 声明了 `Usb3Host0/1/2` 三个 ACPI 设备，
  同样是 RK3588（非 S）的拓扑；RK3588S 只有 2 个。
- **当前状态**：❌ 未覆盖（继承 3 个地址）
- **正确值**：`{ UINT32(0xfc000000), UINT32(0xfcd00000) }`

### 2.3 `PcdUsbDpPhy0Supported` — ❌ **未设 → `FALSE` → USB3 与 DP alt-mode 全部静默失效**

这是本次审计发现的**最严重的新坑**，和坑 1/坑 2 完全同构。

- **DEC 默认**：`RK3588.dec:60` `FALSE`；`RK3588Base.dsc.inc` **完全没有覆盖它** → 默认值就是最终值。
- **消费点**：`Silicon/Rockchip/RK3588/Drivers/UsbDpPhyDxe/UsbDpPhyDxe.c:1236-1242`
  ```c
  if (PcdGetBool (PcdUsbDpPhy0Supported)) {
    UsbDpPhySetup (&usbdp_phy[0], PcdGetPtr (PcdDp0LaneMux), PcdGetSize (PcdDp0LaneMux), ...);
  }
  ```
  → `FALSE` 时整段跳过：**USBDP PHY0 不初始化**。
- **驱动是否在 FV 里**：在。`RK3588Base.dsc.inc:429` 无条件加入 `UsbDpPhyDxe.inf`
  （`RK3588Base.dsc.inc:426-429`）——所以不是"没编译"，是"编译了但空转"，最典型的静默失效。
- **硬件事实（本板确实需要）**：
  - `v11.dtsi:1871-1891` `&usbdp_phy0 { status = "okay" }` + orientation-switch + DP altmode mux endpoint
  - `v11.dtsi:1893-1896` `&usbdp_phy0_dp { max-link-rate = <5400>; status = "okay" }` ← **DP over USB-C 在用**
  - `v11.dtsi:1898-1900` `&usbdp_phy0_u3 { status = "okay" }` ← **USB3 SuperSpeed 在用**
  - `v11.dtsi:1862-1869` `&u2phy0` / `&u2phy0_otg` okay（USB2 侧，不受此 PCD 影响）
  - `v11.dtsi:1223-1292` `usbc0: husb311@4e` USB-C PD 控制器，挂 `usbdp_phy0_dp_altmode_mux`
- **后果**：Type-C 口掉到 USB2 速率；DP alt-mode 完全不输出（外接显示器无信号）。
- **参考（22 块板全部设 TRUE）**：`FydetabDuo.dsc:88`、`ROC-RK3588S-PC.dsc.inc:71`、
  `Radxa/ROCK5B/ROCK5B.dsc:91`、`Khadas/Edge2/Edge2.dsc:90` …（`edk2-rockchip/Platform` 下 22 处）
- **当前状态**：❌ 未设
- **正确值**：`TRUE`

### 2.4 `PcdDp0LaneMux` — ❌ **未设 → `{ 0x0 }`（只有 1 个元素）→ DP lane 映射错**

- **DEC 默认**：`RK3588.dec:62` `{ 0x0 }`；`RK3588Base.dsc.inc` 未覆盖。
- **消费点**：`UsbDpPhyDxe.c:1238-1239` 把指针 + size 一起传给 `UsbDpPhySetup`；
  `PcdGetSize` 得到 1，而正确配置需要 2 个 lane 条目。
- **参考**：**21 块板全部是 `{ 0x2, 0x3 }`**（`FydetabDuo.dsc:89`、`ROC-RK3588S-PC.dsc.inc:72`、
  `ROCK5B.dsc:93` …）。只有 `PcdDp1LaneMux` 才有人写 `{ 0x0 }`（表示不用）。
- **当前状态**：❌ 未设
- **正确值**：`{ 0x2, 0x3 }`

### 2.5 `PcdDisplayConnectors` — ⚠️ 已设，但**漏了 DP0**

- **当前值**：`Platforms/Rk3588Pkg/Device/iflytek-su30pro/PcdsFixedAtBuild.dsc.inc:20-23`
  ```
  {CODE({ VOP_OUTPUT_IF_MIPI0, VOP_OUTPUT_IF_MIPI1 })}
  ```
- **消费点**：`RK3588Dxe/Display.c:42-49` OR 成 mask → `Display.c:67` 写 `PcdDisplayConnectorsMask`；
  `Display.c:70-72` 若 mask==0 直接 `EFI_UNSUPPORTED`。
  各显示驱动的门禁：`DisplayLib/DwDpLib.c:1885`、`DwMipiDsi2Lib.c:1594`、`DwHdmiQpLib.c:1120`、`AnalogixDpLib.c:1518`。
- **MIPI 部分是对的**：`v11.dtsi:366-372` `&dsi0 { rockchip,dual-channel = <&dsi1>; status="okay" }`、
  `:929-931` `&dsi1 { status = "okay" }`、`:933-939` `mipi_dcphy0/1` okay → 双通道 DSI 必须 MIPI0+MIPI1 同时置位。✅
- **缺的是 DP0**：`v11.dtsi:354-356` `&dp0 { status = "okay" }`、
  `:358-360` `&dp0_in_vp0 { status = "okay" }`。
  `VOP_OUTPUT_IF_DP0 = 0x00000200`（`Include/RockchipDisplay.h:21`）。
  `DwDpLib.c:1885` 的 `(PcdGet32(PcdDisplayConnectorsMask) & DwDp->output_if)` 为 0 → DP 不枚举。
- **冲突检查**：`Display.c:51-65` 只禁止 `HDMI0+EDP0` / `HDMI1+EDP1` 同时存在；DP0 与 MIPI0/1 不冲突。
- **参考**：`FydetabDuo.dsc:102-105`（同样是 RK3588S 平板）用 `{ VOP_OUTPUT_IF_DP0, VOP_OUTPUT_IF_MIPI0 }`；
  `ROC-RK3588S-PC.dsc.inc:93-96` 用 `{ VOP_OUTPUT_IF_HDMI0, VOP_OUTPUT_IF_DP0 }`。
- **当前状态**：⚠️ 已设但缺 DP0
- **正确值**：`{CODE({ VOP_OUTPUT_IF_MIPI0, VOP_OUTPUT_IF_MIPI1, VOP_OUTPUT_IF_DP0 })}`

### 2.6 `PcdI2cSlaveAddresses` / `PcdI2cSlaveBuses` / `PcdI2cSlaveBusesRuntimeSupport` — ❌ 全未设 → **UEFI 阶段只有 i2c0 能用，RK860x 电压调节器完全不工作**

- **DEC 默认**：`RockchipPkg.dec:63-65` 全是 `{ 0x0 }`；`RK3588Base.dsc.inc` 未覆盖。
- **消费点 1（总线初始化）**：`Silicon/Rockchip/Drivers/I2c/I2cDxe/I2cDxe.c:385-420`
  ```c
  DeviceBusPcd   = PcdGetPtr (PcdI2cSlaveBuses);      // {0x0} → 只有 1 个元素
  DeviceBusCount = PcdGetSize (PcdI2cSlaveBuses);     // = 1
  for (Index = 0; Index < DeviceBusCount; Index++) { ... I2cIomux(bus); I2cInitialiseController(bus); }
  ```
  → 只会初始化 **bus 0**。而本板需要的是 i2c0(0) / i2c2(2) / i2c6(6) / i2c7(7) / i2c8(8)。
- **消费点 2（从设备枚举）**：`I2cDxe.c:1079-1081` 用 `PcdI2cSlaveAddresses` 逐项 probe；
  默认 `{0x0}` → 去 probe 地址 0x00（广播地址），无意义。
- **消费点 3（RK860x 电压调节器，最致命）**：
  `Silicon/Rockchip/Drivers/I2c/Rk860xRegulatorDxe/Rk860xRegulatorDxe.c:473-508`
  ```c
  Rk860xRegulatorAddresses = PcdGetPtr (PcdRk860xRegulatorAddresses);   // {0x0}
  for (Index = 0; Rk860xRegulatorAddresses[Index] != '\0'; Index++) {   // ← 第 0 项就是 '\0'，循环体一次都不进
      ... Rk860xRegulatorProtocol->Tag = Rk860xRegulatorTags[Index]; ...
  }
  ```
  → `Tag` 保持 0、`PreferredVoltageRange` 不收敛，但**函数返回 `EFI_SUCCESS`**（`Rk860xRegulatorDxe.c:510`），
  协议照常安装。上层完全感知不到异常。
- **硬件事实**：
  - `v11.dtsi:977-1015` `&i2c0`：`rk8602@42`（`vdd_cpu_big0_s0`）+ `rk8603@43`（`vdd_cpu_big1_s0`）
  - `v11.dtsi:1017-1048` `&i2c2`：`rk8602@42`（`vdd_npu_s0`）
  - 小核 `vdd_cpu_lit_s0` 由 RK806 PMIC 直接供（`v11.dtsi:19` `rk3588-rk806-single.dtsi`），不走 I2C
- **放大风险**：`RK3588Base.dsc.inc:253-255` 把 `PcdCPUL/B01/B23ClusterClockPresetDefault` 设成
  `CPU_PERF_CLUSTER_CLOCK_PRESET_MAX`（`=2`，`RK3588Base.dsc.inc:30`）。
  `CpuPerformance.c:426/452/478` 在无 NV 变量时会把 cluster 时钟拉到 MAX，
  而 RK860x 电压没起来 → **欠压跑高频**。这条不一定会立刻死，但会表现为随机 hang。
- **参考（每块有 RK860x 的板都设）**：
  `FydetabDuo.dsc:71-76`、`ROC-RK3588S-PC.dsc.inc:51-56`
  ```
  gRockchipTokenSpaceGuid.PcdI2cSlaveAddresses|{ 0x42, 0x43, ... }
  gRockchipTokenSpaceGuid.PcdI2cSlaveBuses|{ 0x0, 0x0, ... }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorAddresses|{ 0x42, 0x43 }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorBuses|{ 0x0, 0x0 }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorTags|{ $(SCMI_CLK_CPUB01), $(SCMI_CLK_CPUB23) }
  ```
- **当前状态**：❌ 未设（`PcdRk860xRegulatorAddresses/Buses/Tags` 同样未设）
- **正确值**：见 §5.2 片段

### 2.7 `PcdRtc8563Bus` + `RK_RTC8563_ENABLE` — ❌ **总线号默认 0，且宏被显式关掉 → 硬件 RTC 完全不用**

- **当前**：`Platforms/Rk3588Pkg/Rk3588Pkg.dsc:26` `DEFINE RK_RTC8563_ENABLE = FALSE`
- **DEC 默认**：`RockchipPkg.dec:75` `PcdRtc8563Bus|0`（bus 0）；`RK3588Base.dsc.inc` 未覆盖。
- **消费点 1（宏）**：`Silicon/Rockchip/Rockchip.dsc.inc:520-527`
  ```
  !if $(RK_RTC8563_ENABLE) == TRUE
    RealTimeClockLib|.../Pcf8563RealTimeClockLib.inf
  !else
    RealTimeClockLib|EmbeddedPkg/Library/VirtualRealTimeClockLib/...   ← 假时钟
  ```
  以及 `Rockchip.dsc.inc:615-617` / `FvMainModules.fdf.inc:109-111` → `Rtc8563PlatformDxe` 不进 FV。
- **消费点 2（总线过滤）**：`Silicon/Rockchip/Drivers/Rtc8563PlatformDxe/Rtc8563PlatformDxe.c:63`
  ```c
  if (RockchipI2cMaster->Bus != FixedPcdGet8 (PcdRtc8563Bus)) { continue; }   // 默认 0 ≠ 6 → 永远不匹配
  ```
  → `gPcf8563RealTimeClockLibI2cMasterProtocolGuid` 永不安装 → `GetTime()` 失败。
- **硬件事实**：`v11.dtsi:1110-1140` `&i2c6 { ... hym8563@51 { compatible = "haoyu,hym8563"; reg = <0x51>; ... } }`
  → **HYM8563 在 I2C6，地址 0x51**（不是 bus 0）。
- **参考（同一颗芯片、同一总线、同一地址）**：
  `FydetabDuo.dsc:37` `DEFINE RK_RTC8563_ENABLE = TRUE`、`:78` `PcdRtc8563Bus|0x6`、`:77` `PcdI2cSlaveAddress|0x51`
  `ROC-RK3588S-PC.dsc.inc:23` / `:58`（该板 RTC 在 bus 2，所以是 0x2——印证"每板必须自己填"）
- **后果**：UEFI/OS 拿不到真实时间；RTC 电池白装。
- **当前状态**：❌ `PcdRtc8563Bus` 未设（默认 0）；宏方向也是错的
- **正确值**：`DEFINE RK_RTC8563_ENABLE = TRUE` + `PcdRtc8563Bus|0x6` + `PcdI2cSlaveAddress|0x51`

### 2.8 `PcdI2S0Supported` — ❌ 未设 → 音频子系统完全不初始化

- **DEC 默认**：`RK3588.dec:72` `FALSE`；`RK3588Base.dsc.inc` 未覆盖 → 默认值即最终值。
- **消费点 1（引脚/时钟）**：`Silicon/Rockchip/RK3588/Drivers/RK3588Dxe/RK3588Dxe.c:267-278`
  ```c
  if (FixedPcdGetBool (PcdI2S0Supported)) {
    GpioPinSetFunction (1, GPIO_PIN_PD4, 2); // i2s0_sdi0
    GpioPinSetFunction (1, GPIO_PIN_PC7, 1); // i2s0_sdo0
    ...
    HAL_CRU_ClkSetMux (CLK_I2S0_8CH_TX_SRC, 0x1);
  }
  ```
- **消费点 2（ACPI）**：`Silicon/Rockchip/RK3588/AcpiTables/I2s.asl:18` `#if FixedPcdGetBool(PcdI2S0Supported)`
  → `Device (I2S0)`（`I2s.asl:19-40`，`_HID "RKCP3003"`，MMIO `0xfe470000`，IRQ 212）不生成。
- **硬件事实**：`v11.dtsi:1501-1510` `&i2s0_8ch { status = "okay"; rockchip,i2s-tx-route = <0 3 2 1>; rockchip,always-on; }`
  → 四路 aw883xx 智能功放（`v11.dtsi:50-59` `aw883xx_sound`，codec 在 i2c7/i2c8 的 0x34/0x35）。
- **参考**：`FydetabDuo.dsc:94`、`ROC-RK3588S-PC.dsc.inc:88`、`ROCK5B.dsc:99` …（20+ 块板设 TRUE）
- **当前状态**：❌ 未设
- **正确值**：`TRUE`

### 2.9 `PcdI2S1Supported` — ❌ 未设（**但需真机确认，见 §4.2**）

- **DEC 默认**：`RK3588.dec:73` `FALSE`，未被覆盖。
- **消费点**：`RK3588Dxe.c:280-291`（引脚 `4_PA0..PA2, PB4, PA6` + `MCLK_I2S1_8CH_TX`）、`I2s.asl:94`。
- **硬件事实**：`v11.dtsi:1512-1522` `&i2s1_8ch { status = "okay"; ... }`；
  `:1338-1355` `es8326@18` 在 i2c7，`clocks = <&cru I2S1_8CH_MCLKOUT>`，`assigned-clock-rates = <12288000>`
  → 耳机/录音 codec 走 I2S1。
- **⚠️ 反向证据（必须真机验证）**：`RK3588Dxe.c:265-266` 源码注释明确写着
  `// Warning: Only enable I2S if present.` / `// E.g. Enabling I2S1 on OPI5+ causes PCIe devices to disappear`。
  本板同时有 `pcie2x1l1`(SSD) 和 `pcie2x1l2`(WiFi)，存在引脚冲突风险 → 列入表 3。
- **当前状态**：❌ 未设
- **正确值**：`TRUE`（**待 §4.2 真机验证后启用**）

### 2.10 `PcdDisplayRotationDefault` — ⚠️ 未设 → `0`（不旋转）

- **DEC 默认**：`RK3588.dec:97` `0`；`RK3588Base.dsc.inc:314` 也是 `0`。
- **消费点**：`RK3588Dxe/Display.c:177` `PcdSet16S (PcdDisplayRotation, FixedPcdGet16 (PcdDisplayRotationDefault))`；
  `RK3588DxeHii.vfr:494` 作为 Setup 默认值。
- **参考**：`FydetabDuo.dsc:106` `PcdDisplayRotationDefault|90`（同为竖装平板的先例）。
- **无法静态判定**：面板原生 3024×2016（横向，`v11.dtsi:877-880`），但整机装配方向取决于结构件。
  → 列入表 3，**真机点亮后按实际朝向定**。
- **当前状态**：⚠️ 未设（吃 0）
- **正确值**：待定（0 / 90 / 180 / 270）

### 2.11 已在板级正确设置、本次审计确认无需改动（✅ 4 条）

| PCD | 当前值 | 位置 | 为什么必须板级覆盖 + 证据 |
|-----|--------|------|--------------------------|
| `PcdComboPhy0Switchable` | `FALSE` | `PcdsFixedAtBuild.dsc.inc:34` | ✅ 与 `RK3588Base.dsc.inc:265` 同值，属显式声明。combphy0 单用途接 `pcie2x1l2`（`v11.dtsi:335-337` `&combphy0_ps` okay + `:1728-1736` `&pcie2x1l2` okay），无 SATA/USB3 切换需求。`ComboPhy.c:212` 在 Switchable=FALSE 时强制用 ModeDefault |
| `PcdComboPhy0ModeDefault` | `$(COMBO_PHY_MODE_PCIE)` | `PcdsFixedAtBuild.dsc.inc:35` | ✅ **坑 2 的修复，正确**。`ComboPhy.c:213` `PcdSet32S (PcdComboPhy0Mode, FixedPcdGet32 (PcdComboPhy0ModeDefault))`；DEC 默认 `0`=UNCONNECTED 会让 `PciHostBridgeInit.c:136` 的 `PCIE_SEGMENT_PCIE20L2` 判定为 disabled → WiFi 不枚举。参考 `FydetabDuo.dsc:83`、`ROC-RK3588S-PC.dsc.inc:65` |
| `PcdComboPhy2Switchable` | `FALSE` | `PcdsFixedAtBuild.dsc.inc:36` | ✅ combphy2 单用途接 `pcie2x1l1`（`ssd-v11.dts:87-89` `&combphy2_psu` okay + `:232-238` `&pcie2x1l1` okay），`ComboPhy.c:238` |
| `PcdComboPhy2ModeDefault` | `$(COMBO_PHY_MODE_PCIE)` | `PcdsFixedAtBuild.dsc.inc:37` | ✅ **坑 2 的修复，正确**。`ComboPhy.c:239`；DEC 默认 `0` 会让 `PciHostBridgeInit.c:130` 的 `PCIE_SEGMENT_PCIE20L1` 判定为 disabled → **SSD 不枚举**。参考 `ROCK5ITX.dsc:88`、`NanoPC-T6.dsc:87` |

> 注：这 4 条的值恰好和 `RK3588Base.dsc.inc` 相同，所以"设了等于没设"——但**必须保留**，
> 因为它们是板级意图的显式声明，且一旦将来有人把 Switchable 改成 TRUE 或改 Mode，就会真正起作用。

---

## 3. 表 2：**默认值即可、无需覆盖**的 PCD

> 说明：这里"默认值"指**最终生效值**（多数来自 `RK3588Base.dsc.inc`，不是 DEC）。

### 3.1 `RK3588.dec` `[PcdsFixedAtBuild]` 中无需覆盖的（30 个）

> 41 − 表 1 的 11 条 = 30 条。

| PCD | 最终生效值 | 理由 / 证据 |
|-----|-----------|-------------|
| `PcdCPULClusterClockPresetDefault` | `MAX`(`2`) | `RK3588Base.dsc.inc:253` 覆盖，DEC 的 `0` 是 BOOTDEFAULT 不生效；SMBIOS/Setup 用 |
| `PcdCPUB01ClusterClockPresetDefault` | `MAX`(`2`) | `RK3588Base.dsc.inc:254` |
| `PcdCPUB23ClusterClockPresetDefault` | `MAX`(`2`) | `RK3588Base.dsc.inc:255`（但需 §2.6 的 RK860x 配合，否则欠压） |
| `PcdComboPhy1Switchable` | `FALSE` | 本板 **无 combphy1 节点**（`v11.dtsi`/`ssd-v11.dts` grep `combphy` 只命中 `combphy0_ps` 与 `combphy2_psu`）→ 正确 |
| `PcdComboPhy1ModeDefault` | `UNCONNECTED`(`0`) | 同上，combphy1 不存在 → `UNCONNECTED` 正确。**注意：不是漏设，是本来就不用**（`ComboPhy.c:225-228` 仍会写 `PcdComboPhy1Mode=0`，`PciHostBridgeInit.c:123` 因此判 `PCIE_SEGMENT_PCIE20L0` disabled，符合硬件） |
| `PcdPcie30x2Supported` | `FALSE` | RK3588S 无 PCIe3x2；`PciHostBridgeInit.c:116-118` 不会注册该 segment |
| `PcdPcie30PhyModeSwitchable` | `FALSE` | PCIe3 关闭后无意义；`PciExpress30.c:60` 只在 Supported 时才被读 |
| `PcdPcie30PhyModeDefault` | `AGGREGATION`(`4`) | 同上，Pcie30 关掉后无消费者（`PciHostBridgeInit.c:118/125/132` 的 `& 0x1 / & 0x2` 分支不会走到） |
| `PcdConfigTableModeDefault` | `ACPI_FDT`(`3`) | `RK3588Base.dsc.inc:283`。保留 FDT 回退能力，`ConfigTable.c:87` 消费 |
| `PcdAcpiPcieEcamCompatModeDefault` | `AUTO`(`0`) | `RK3588Base.dsc.inc:284`，`ConfigTable.c:100` |
| `PcdFdtCompatModeDefault` | `MAINLINE`(`2`) | `RK3588Base.dsc.inc:285`，`FdtPlatformDxe.c:1458`。DEC 的 `0`=`UNSUPPORTED` 才危险，已被覆盖 |
| `PcdFdtForceGopDefault` | `FALSE` | `RK3588Base.dsc.inc:286`；纯 ACPI 路线不需要往 FDT 塞 GOP |
| `PcdFdtSupportOverridesDefault` | `FALSE` | `RK3588Base.dsc.inc:287`，本板暂无 overlay |
| `PcdFdtOverrideFixupDefault` | `TRUE` | `RK3588Base.dsc.inc:288`，DEC 的 `0` 才是坑，已被覆盖 |
| `PcdFdtOverrideBasePathDefault` | `L""` | `RK3588Base.dsc.inc:289`，空路径 = 不覆盖 |
| `PcdFdtOverrideOverlayPathDefault` | `L""` | `RK3588Base.dsc.inc:290` |
| `PcdHasOnBoardFanOutput` | `FALSE` | `RK3588Base.dsc.inc:260`。**证据**：`v11.dtsi`/`ssd-v11.dts` grep `fan\|pwm-fan\|pwm_fan` **0 命中** → 本板无风扇。`RK3588DxeHii.vfr:282/904` 只是隐藏 Setup 页 |
| `PcdUsbDpPhy1Supported` | `FALSE` | 本板无 `usbdp_phy1` 节点（`v11.dtsi` grep `usbdp_phy` 只有 0） |
| `PcdDp1LaneMux` | `{ 0x0 }` | 同上，`UsbDpPhyDxe.c:1244-1250` 不会被调用 |
| `PcdGmac0Supported` / `PcdGmac1Supported` | `FALSE` | 本板无以太网：`v11.dtsi` grep `gmac\|ethernet` **0 命中**；`Rk3588Pkg.dsc:25` `RK3588_GMAC_ENABLE=FALSE` 使 `RK3588Base.dsc.inc:434-442` 整块不进 FV |
| `PcdGmac0/1TxDelay` / `PcdGmac0/1RxDelay` | `0` | 同上，无 GMAC 时 `GmacPlatformDxe` 不进 FV |
| `PcdDisplayModePresetDefault` | `{ DISPLAY_MODE_NATIVE }` | `RK3588Base.dsc.inc:296-298`。DEC 的 `{0x0}` 才是坑，已被覆盖 |
| `PcdDisplayModeCustomDefault` | 640×480 结构体 | `RK3588Base.dsc.inc:299-311`，仅 `DISPLAY_MODE_CUSTOM` 时用 |
| `PcdDisplayForceOutputDefault` | `TRUE` | `RK3588Base.dsc.inc:312`（DEC 的 `FALSE` 已被覆盖） |
| `PcdDisplayDuplicateOutputDefault` | `FALSE` | `RK3588Base.dsc.inc:313`，单内屏 + 可选 DP，不需要镜像 |
| `PcdHdmiSignalingModeDefault` | `AUTO`(`0`) | `RK3588Base.dsc.inc:315`，本板无 HDMI |

### 3.2 `RockchipPkg.dec` `[PcdsFixedAtBuild]` 中无需覆盖的

> `PcdProcessorName` 不在此表——它属于表 1（见 §2.0，❌ 需覆盖为 `"Rockchip RK3588S"`）。

| PCD | 最终生效值 | 理由 / 证据 |
|-----|-----------|-------------|
| `PcdPlatformName` | `"SU30 Pro"` | ✅ 板级已设 `PcdsFixedAtBuild.dsc.inc:6` |
| `PcdPlatformVendorName` | `"iFlytek"` | ✅ `:7` |
| `PcdFamilyName` | `"RK3588S"` | ✅ `:8` |
| `PcdBoardName` | `"iflytek-su30pro"` | ✅ `:9` |
| `PcdDeviceTreeName` | `"rk3588s-su30pro"` | ✅ `:10`（与 `v11.dtsi` 的 `model` 需再核对，非阻塞） |
| `PcdBoardVendorName` | `"Unknown"` | ⚠️ 未设，只影响 SMBIOS Type 1 字符串，无功能影响 |
| `PcdProductUrl` / `PcdMemoryVendorName` | `"Unknown"` | 同上，纯展示 |
| `PcdFitImageFlashAddress` | `0` | 见 §4.4，当前引导方式下无影响 |
| `PcdI2cClockFrequency` | `198000000` | `RK3588Base.dsc.inc:193`（DEC 的 `0` 会导致 `I2cDxe.c:220` 分频除零，已被覆盖） |
| `PcdI2cBaudRate` | `100000` | `RK3588Base.dsc.inc:194` |
| `PcdI2cDemoAddresses` / `PcdI2cDemoBuses` | `{ 0x0 }` | 仅 `ShellI2cDemo` 用，本平台未启用该应用 |
| `PcdRk860xRegulatorMinVoltages` / `MaxVoltages` | `{ 0x0 }` | `Rk860xRegulatorDxe.c:492/499` 只有 size 匹配才读；不设则用 `SupportedVoltageRange`（`Rk860xRegulatorDxe.c:468-471`） |
| `PcdRkSdmmcBaseAddress` | `0xfe2c0000` | `RK3588Base.dsc.inc:230`。且 `RK_SD_ENABLE=FALSE`（`Rk3588Pkg.dsc:33`）→ `RkSdmmcDxe` 不进 FV，**GPIO0_A4 冲突已规避**（坑 3） |
| `PcdRkSdmmcCardDetectBroken` | `FALSE` | 同上，SD 关掉后无消费者（`AcpiTables.inf:52` 引用它，但 `Dsdt.asl:35` 已注释 `Sdhc.asl`） |
| `PcdDwcSdhciBaseAddress` | `0xfe2e0000` | `RK3588Base.dsc.inc:235`，对应 `v11.dtsi:1832` `&sdhci` |
| `PcdDwcSdhciForceHighSpeed` | `FALSE` | `RockchipPkg.dec:81`。不强制降速，让 eMMC 正常协商 HS200 ✅ |
| `PcdDwcSdhciDisableHs400` | `TRUE` | ✅ 板级已设 `Rk3588Pkg.dsc:63`。证据：`v11.dtsi:1832-1840` 只有 `mmc-hs200-1_8v` + `max-frequency = <200000000>`，无 hs400 节点；`DwcSdhciDxe.c:25,72` `Capability->Hs400 = !EMMC_DISABLE_HS400`（坑 4，已修） |
| `SpiRK806BaseAddr` | `0xFEB20000` | `RK3588Base.dsc.inc:205`（DEC 的 `0` 会让 `RK806.c:776` 访问 0 地址，已被覆盖） |
| `PcdEhciBaseAddress` | `0xfc800000` | `RK3588Base.dsc.inc:240` |
| `PcdNumEhciController` | `2` | `RK3588Base.dsc.inc:241` |
| `PcdEhciSize` / `PcdOhciSize` | `0x40000` | `RK3588Base.dsc.inc:242-243` |
| `PcdDwc3Size` | `0x400000` | `RK3588Base.dsc.inc:248` |
| `FspiBaseAddr` | `0xFE2B0000` | `RK3588Base.dsc.inc:208`（DEC 的 `0` 会让 `NorFlashDxe.c:1371` 崩，已被覆盖） |
| `CruBaseAddr` | `0xFD7C0000` | `RK3588Base.dsc.inc:211`（同上，`NorFlashDxe.c:1372`） |
| `PcdNvStoragePreferSpiFlash` | `FALSE` | 本平台 NV 在 RAM（`Rk3588Pkg.dsc:66-69`），不从 SPI NOR 读 |
| `PcdRkMtlMailBoxBase` | `0x0010f000` | `RockchipPkg.dec:99` 是 SoC 硬编码，`Scmi.asl:11` 直接用，无需板级改 |
| `PcdRkMtlMailBoxSize` | `0x100` | `RockchipPkg.dec:100` |
| `PcdRkMtlMailBoxSmcId` | `0x82000010` | `RockchipPkg.dec:101`，SiP SMC ID，SoC 级常量 |
| `PcdPca95xxAddress` / `Bus` / `Type` | `0` / `0` / `"Unknown"` | 只要 `RK_PCA95XX_ENABLE=FALSE`（§4.1）就不进 FV，无需设 |
| `PcdUartClkInHz` | `24000000` | `RK3588Base.dsc.inc:202`（DEC 的 `0` 会让 `Dw8250SerialPortLib.c:42` 波特率除零） |
| `PcdSerialPortSendDelay` | `500000` | `RK3588Base.dsc.inc:201` |
| `PcdNetworkStackEnabledDefault` 等 5 个 | `TRUE/TRUE/TRUE/FALSE/FALSE` | `RK3588Base.dsc.inc:320-324`；本板 WiFi 走 PCIe（`pcie2x1l2`），需要网络栈 |

---

## 4. 表 3：**高风险待确认**（无法静态判定）

### 4.1 `RK_PCA95XX_ENABLE` 宏从未被定义 —— 可能直接导致 build 失败

- `Silicon/Rockchip/Rockchip.dsc.inc:618` 与 `Silicon/Rockchip/FvMainModules.fdf.inc:112` 都写
  `!if $(RK_PCA95XX_ENABLE) == TRUE`。
- 全仓库（`mu-rk3588`）grep `RK_PCA95XX_ENABLE` 只有这 2 处引用，**没有任何 `!ifndef` 默认值**
  （对比：`RK_STATUS_LED_ENABLE` 有 `RK3588Base.dsc.inc:77-79` 兜底、`RK_AHCI_ENABLE` 有 `:92-94` 兜底）。
- 上游也只有两块 Firefly 板显式定义：`edk2-rockchip/Platform/Firefly/AIO-3588Q/AIO-3588Q.dsc.inc:29`、
  `.../ITX-3588J/ITX-3588J.dsc.inc:30`。
- 我们 `Rk3588Pkg.dsc` **没有定义** → 宏展开为空 → `!if  == TRUE`。
- **需要确认**：这是否真的会 build 失败（取决于 BaseTools 对未定义宏的处理）。**请构建一次验证**。
- **无论如何都应该显式加**：`DEFINE RK_PCA95XX_ENABLE = FALSE`
  （本板的 GPIO expander 是 `aw9110@5b` / `aw95016@20`（`v11.dtsi:1412-1439`），不是 PCA95xx；
  且 `PcdPca95xxType` 默认 `"Unknown"`（`RockchipPkg.dec:105`），`Pca95xxDxe.c:233-241` 会因找不到变体直接返回。）

### 4.2 I2S1 与 PCIe 的引脚冲突（`PcdI2S1Supported`）

`RK3588Dxe.c:266` 的警告是上游真实踩过的坑。本板 I2S1 走 `i2s1m0_*`（`v11.dtsi:1518-1521`），
PCIe2x1l1/l2 走 `combphy2_psu` / `combphy0_ps`。需要在真机上：
1. 先 `PcdI2S1Supported=FALSE` 确认 SSD + WiFi 都枚举；
2. 改 TRUE 再确认两者仍在。若掉设备，则保持 FALSE（耳机 codec 交给 OS 驱动）。

### 4.3 `PcdDisplayRotationDefault`

见 §2.10。真机点亮后按实际装配方向定。

### 4.4 `PcdFitImageFlashAddress` 默认 0（`RockchipPkg.dec:61`）

`Silicon/Rockchip/Drivers/RkFvbDxe/RkFvbDxe.c:1361-1388` 用它作为偏移去读 `FDT_HEADER`，
判断"这块盘里有没有固件"，从而决定 NV 存储落点。默认 0 会去读盘的 0 扇区（MBR/GPT），
`FdtCheckHeader` 必然失败 → 该盘被判为"无固件"。

**本平台影响**：我们 `Rk3588Pkg.dsc:66-69` 说明 NV 在 RAM（`0x00900000`），
且 BL33 由 U-Boot `bootm` 直接跳入（`Rk3588Pkg.dsc:4-5`），不经过 FIT-on-disk 路径 → 大概率无影响。
但若后续改为从 eMMC 的 FIT 引导，**必须**把它设成实际的 FIT 偏移。→ 需要真机确认 NV 变量是否持久。

### 4.5 `RK_DW_HDMI_QP_ENABLE` 仍为默认 `TRUE`

- 默认值来源：`RK3588Base.dsc.inc:98-100`。
- 本板无 HDMI：`v11.dtsi` 无 `&hdmi0` 节点（grep `hdmi` 只命中 `v11.dtsi:220` 的 `"rockchip,hdmi"`
  音频卡名 和 `:956` 的 `&hdptxphy0`）。
- `Rockchip.dsc.inc:629-631` / `FvMainModules.fdf.inc:123-125` 会因此把 `DwHdmiQpLib` 编进 FV。
- 参考：`FydetabDuo.dsc:40` `DEFINE RK_DW_HDMI_QP_ENABLE = FALSE`（注释就是 "No HDMI output on this platform"）。
- 危害等级：低（`DwHdmiQpLib.c:1120` 会因 mask 无 HDMI0 而直接返回），但属于 FV 体积浪费 + 无谓 probe。→ 建议 FALSE。

### 4.6 `RK_AHCI_ENABLE` 仍为默认 `TRUE`（`RK3588Base.dsc.inc:92-94`）

本板无 SATA（`Dsdt.asl:38` 已注释 `Sata.asl`；`v11.dtsi` 无 `&sata`）。
`Rockchip.dsc.inc:695-699` 会编入 `SataControllerDxe` + `AtaAtapiPassThru` + `AtaBusDxe`。
无功能危害，只是 FV 体积。→ 建议 FALSE，但非必须。

---

## 5. 结论：还需要补的 PCD（可直接粘贴）

### 5.1 需要新增/修改的 PCD 清单：**16 条**（12 条 ❌ 未设 + 4 条 ⚠️ 错值）

| # | PCD | 当前 | 应设为 | 类别 |
|---|-----|------|--------|------|
| 1 | `PcdPcie30Supported` | `TRUE`（继承） | `FALSE` | ⚠️ 幽灵 PCIe3 |
| 2 | `PcdDwc3BaseAddresses` | 3 个地址 | 2 个地址 | ⚠️ 幽灵 USB3 |
| 3 | `PcdProcessorName` | `"Rockchip RK3588"` | `"Rockchip RK3588S"` | ⚠️ SMBIOS |
| 4 | `PcdDisplayConnectors` | 缺 DP0 | 加 `VOP_OUTPUT_IF_DP0` | ⚠️ 外接屏 |
| 5 | `PcdUsbDpPhy0Supported` | 未设(`FALSE`) | `TRUE` | ❌ **USB3 + DP 全废** |
| 6 | `PcdDp0LaneMux` | 未设(`{0x0}`) | `{ 0x2, 0x3 }` | ❌ DP lane |
| 7 | `PcdI2cSlaveAddresses` | 未设(`{0x0}`) | 见片段 | ❌ I2C 总线不初始化 |
| 8 | `PcdI2cSlaveBuses` | 未设(`{0x0}`) | 见片段 | ❌ 同上 |
| 9 | `PcdI2cSlaveBusesRuntimeSupport` | 未设(`{0x0}`) | 见片段 | ❌ 同上 |
| 10 | `PcdRk860xRegulatorAddresses` | 未设(`{0x0}`) | `{ 0x42, 0x43 }` | ❌ **CPU 欠压** |
| 11 | `PcdRk860xRegulatorBuses` | 未设(`{0x0}`) | `{ 0x0, 0x0 }` | ❌ 同上 |
| 12 | `PcdRk860xRegulatorTags` | 未设(`{0x0}`) | `{ $(SCMI_CLK_CPUB01), $(SCMI_CLK_CPUB23) }` | ❌ 同上 |
| 13 | `PcdRtc8563Bus` | 未设(`0`) | `0x6` | ❌ RTC 不工作 |
| 14 | `gPcf8563RealTimeClockLibTokenSpaceGuid.PcdI2cSlaveAddress` | 未设 | `0x51` | ❌ RTC 不工作 |
| 15 | `PcdI2S0Supported` | 未设(`FALSE`) | `TRUE` | ❌ 音频全废 |
| 16 | `PcdI2S1Supported` | 未设(`FALSE`) | `TRUE`（待 §4.2 验证） | ❌ 耳机 codec |

另有 4 处**文件级/DEFINE 级**修改（不属于 PCD，但同一失效类别）：

| # | 项 | 当前 | 应为 | 位置 |
|---|----|------|------|------|
| A | 平台基线 include | `RK3588Platform.dsc.inc` | `RK3588SPlatform.dsc.inc` | `Rk3588Pkg.dsc:48` |
| B | `RK_RTC8563_ENABLE` | `FALSE` | `TRUE` | `Rk3588Pkg.dsc:26` |
| C | `RK_PCA95XX_ENABLE` | 未定义 | `FALSE` | `Rk3588Pkg.dsc`（新增） |
| D | `RK_DW_HDMI_QP_ENABLE` | 默认 `TRUE` | `FALSE` | `Rk3588Pkg.dsc`（新增） |

> ⚠️ 改 A 之后，`PcdProcessorName` / `PcdDwc3BaseAddresses` / `PcdPcie30Supported` 三条自动修好，
> 不需要在板级文件里重复写（写了也无害，可以留作显式声明）。

### 5.2 可直接粘贴的 DSC 片段

**① `mu-rk3588/Platforms/Rk3588Pkg/Rk3588Pkg.dsc`** —— 改 `[Defines]`（行 24-41 区域）

```dsc
[Defines]
  # 本平台不构建 TF-A（BL31 沿用 NOR 中既有固件）
  DEFINE RK3588_GMAC_ENABLE      = FALSE

  #
  # 本板有 HYM8563（i2c6 @0x51），启用硬件 RTC。
  # 原为 FALSE → VirtualRealTimeClockLib 假时钟，RTC 静默失效。
  # 见 v11.dtsi:1128-1140；参考 FydetabDuo.dsc:37 / ROC-RK3588S-PC.dsc.inc:23。
  #
  DEFINE RK_RTC8563_ENABLE       = TRUE

  #
  # D10: SU30 Pro 没有 SD 卡槽（原厂 DTS 里 &sdmmc 从未 enable）。
  # 而且 RkSdmmcDxe 的卡检测固定绑在 GPIO0_A4 —— 本板那是霍尔传感器中断。
  #
  DEFINE RK_SD_ENABLE            = FALSE

  #
  # 本板无 HDMI（v11.dtsi 无 &hdmi0 节点），不编入 DwHdmiQpLib。
  # 参考 FydetabDuo.dsc:40。
  #
  DEFINE RK_DW_HDMI_QP_ENABLE    = FALSE

  #
  # 本板 GPIO expander 是 aw9110/aw95016（v11.dtsi:1412-1439），不是 PCA95xx。
  # 注意：Rockchip.dsc.inc:618 与 FvMainModules.fdf.inc:112 直接引用该宏，
  # 而上游从未给它 !ifndef 默认值 —— 不显式定义可能直接导致 build 失败。
  #
  DEFINE RK_PCA95XX_ENABLE       = FALSE

  #
  # D8: 裁掉与本平台无关的外部仓库依赖
  #
  DEFINE RK_AMD_GOP_ENABLE       = FALSE
  DEFINE RK_X86_EMULATOR_ENABLE  = FALSE
```

**② `mu-rk3588/Platforms/Rk3588Pkg/Rk3588Pkg.dsc`** —— 改 `!include`（行 48）

```dsc
  #
  # 用 RK3588**S** 的平台基线：RK3588S 没有 PCIe 3.0 控制器、只有 2 个 USB3 控制器。
  # RK3588Platform.dsc.inc 会把 PcdPcie30Supported 设成 TRUE 并多给一个
  # 不存在的 DWC3 基址 0xfc400000 —— 都是静默错值。
  # 参考：ROC-RK3588S-PC.dsc.inc:28 / FydetabDuo.dsc:45。
  #
  !include Silicon/Rockchip/RK3588/RK3588SPlatform.dsc.inc
```

**③ `mu-rk3588/Platforms/Rk3588Pkg/Device/iflytek-su30pro/PcdsFixedAtBuild.dsc.inc`** —— 追加到 `[PcdsFixedAtBuild.common]`

```dsc
  #
  # ---- 显式钉死 SoC 型号差异（即使改用 RK3588SPlatform.dsc.inc 也保留，
  #      防止有人误改回 RK3588Platform.dsc.inc）----
  #
  gRockchipTokenSpaceGuid.PcdProcessorName|"Rockchip RK3588S"
  gRK3588TokenSpaceGuid.PcdPcie30Supported|FALSE
  gRockchipTokenSpaceGuid.PcdDwc3BaseAddresses|{ UINT32(0xfc000000), UINT32(0xfcd00000) }

  #
  # ---- I2C 从设备表 —— **必须设置** ----
  # 默认 { 0x0 } 时 I2cDxe.c:385-420 只会初始化 bus 0，
  # 且 Rk860xRegulatorDxe.c:482 的 for 循环一次都不执行（首元素即 '\0'），
  # 结果是 CPU/GPU/NPU 电压不受控，而 CpuPerformance.c:426 又会把
  # cluster 时钟拉到 MAX → 欠压跑高频。
  #
  # 本板设备（v11.dtsi）：
  #   i2c0 (bus 0) : rk8602@42 = vdd_cpu_big0_s0   (v11.dtsi:982-997)
  #                  rk8603@43 = vdd_cpu_big1_s0   (v11.dtsi:999-1014)
  #   i2c2 (bus 2) : rk8602@42 = vdd_npu_s0        (v11.dtsi:1033-1048)
  #   i2c6 (bus 6) : hym8563@51 = RTC              (v11.dtsi:1128-1140)
  #                  husb311@4e / sgm41542@3b / cw221X@64 / sc8551@66 / dio4480@43
  #   i2c7 (bus 7) : es8326@18 / aw883xx@34,35 / ktz8868@11  (v11.dtsi:1338-1403)
  #   i2c8 (bus 8) : aw9110@5b / aw95016@20 / ktz8868@11     (v11.dtsi:1412-1499)
  #
  gRockchipTokenSpaceGuid.PcdI2cSlaveAddresses|{ 0x42, 0x43, 0x42, 0x51, 0x4E, 0x3B, 0x64, 0x66, 0x43, 0x18, 0x34, 0x35, 0x11, 0x5B, 0x20 }
  gRockchipTokenSpaceGuid.PcdI2cSlaveBuses|{ 0x0, 0x0, 0x2, 0x6, 0x6, 0x6, 0x6, 0x6, 0x6, 0x7, 0x7, 0x7, 0x7, 0x8, 0x8 }
  gRockchipTokenSpaceGuid.PcdI2cSlaveBusesRuntimeSupport|{ FALSE, FALSE, FALSE, TRUE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE }

  #
  # ---- RK860x 电压调节器 ----
  # 顺序必须与 PcdI2cSlaveAddresses 中 0x42/0x43 的语义一致：
  # 第一个 = CPUB01 (big0)，第二个 = CPUB23 (big1)。
  # 参考 FydetabDuo.dsc:74-76 / ROC-RK3588S-PC.dsc.inc:54-56。
  #
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorAddresses|{ 0x42, 0x43 }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorBuses|{ 0x0, 0x0 }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorTags|{ $(SCMI_CLK_CPUB01), $(SCMI_CLK_CPUB23) }

  #
  # ---- HYM8563 RTC：i2c6 @0x51 ----
  # 默认 PcdRtc8563Bus = 0，而 Rtc8563PlatformDxe.c:63 用它做总线过滤
  # → 不设就永远匹配不到 i2c6，RTC 协议装不上。
  # 注意：改 PcdRtc8563Bus 的同时必须把 RK_RTC8563_ENABLE 置 TRUE，
  #       否则 Rtc8563PlatformDxe 根本不在 FV 里。
  #
  gRockchipTokenSpaceGuid.PcdRtc8563Bus|0x6
  gPcf8563RealTimeClockLibTokenSpaceGuid.PcdI2cSlaveAddress|0x51

  #
  # ---- USB-C：USBDP PHY0（USB3 + DP alt-mode）—— **必须设置** ----
  # 默认 FALSE → UsbDpPhyDxe.c:1236 整段跳过，PHY 不初始化。
  # 证据：v11.dtsi:1871-1900 usbdp_phy0 / usbdp_phy0_dp(max-link-rate 5400) /
  #       usbdp_phy0_u3 全部 okay；v11.dtsi:1223-1292 husb311 USB-C PD。
  # 参考：FydetabDuo.dsc:88-89 / ROC-RK3588S-PC.dsc.inc:71-72（21 块板全设 TRUE）。
  #
  gRK3588TokenSpaceGuid.PcdUsbDpPhy0Supported|TRUE
  gRK3588TokenSpaceGuid.PcdDp0LaneMux|{ 0x2, 0x3 }

  #
  # ---- I2S ----
  # 默认 FALSE → RK3588Dxe.c:267-291 不配引脚/时钟，I2s.asl:18/94 不生成 ACPI 设备。
  # 证据：v11.dtsi:1501-1510 i2s0_8ch okay（4×aw883xx 功放）
  #       v11.dtsi:1512-1522 i2s1_8ch okay（es8326 耳机 codec，i2c7@0x18）
  #
  gRK3588TokenSpaceGuid.PcdI2S0Supported|TRUE
  #
  # ⚠️ I2S1 与 PCIe 有引脚冲突风险（RK3588Dxe.c:266 的源码注释：
  #    "Enabling I2S1 on OPI5+ causes PCIe devices to disappear"）。
  # 本板同时有 pcie2x1l1(SSD) + pcie2x1l2(WiFi) —— 先留 FALSE，
  # 真机确认 SSD/WiFi 正常后再逐项打开。
  #
  gRK3588TokenSpaceGuid.PcdI2S1Supported|FALSE
```

**④ 显示连接器：在现有 `PcdDisplayConnectors` 上加 `VOP_OUTPUT_IF_DP0`**

```dsc
  #
  # 显示连接器集合 —— **必须设置**。
  # RK3588Dxe/Display.c:42-72 会 OR 成 PcdDisplayConnectorsMask；
  # mask 为 0 → 所有显示驱动直接 EFI_UNSUPPORTED（Display.c:70-72）。
  #
  # MIPI0 + MIPI1：双通道 DSI（v11.dtsi:366-372 rockchip,dual-channel=<&dsi1>；
  #                :929-931 &dsi1 okay；:933-939 mipi_dcphy0/1 okay）
  # DP0          ：USB-C DP alt-mode（v11.dtsi:354-356 &dp0 okay；
  #                :358-360 &dp0_in_vp0 okay；:1893-1896 usbdp_phy0_dp okay）
  #                漏掉它 → DwDpLib.c:1885 的 mask & output_if == 0 → DP 不枚举。
  # 冲突检查：Display.c:51-65 只禁止 HDMI0+EDP0 / HDMI1+EDP1，DP0 与 MIPI 不冲突。
  #
  gRK3588TokenSpaceGuid.PcdDisplayConnectors|{CODE({
    VOP_OUTPUT_IF_MIPI0,
    VOP_OUTPUT_IF_MIPI1,
    VOP_OUTPUT_IF_DP0
  })}
```

---

## 6. 一句话总结

`RK3588.dec` 的 41 个 `[PcdsFixedAtBuild]` 里，**29 个已被 `RK3588Base.dsc.inc` 兜底**，
真正会"吃 DEC 默认值"的有 12 个（`UsbDpPhy0/1Supported`、`Dp0/1LaneMux`、6 个 `Gmac*`、`I2S0/1Supported`），
其中 **`PcdUsbDpPhy0Supported=FALSE` + `PcdDp0LaneMux={0x0}` + `PcdI2S0Supported=FALSE` 是本板三个新的静默失效点**。
更危险的是两个"不在 DEC 里、但同样静默"的问题：
**(a) 平台基线用错（RK3588 而非 RK3588S）→ 幽灵 PCIe3 + 幽灵 USB3；**
**(b) I2C 从设备表全空 → RK860x 电压调节器空转，而 CPU 时钟被拉到 MAX。**