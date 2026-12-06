# 关键决策记录（ADR）

## D1 — 底座选 Project Mu，不选 TianoCore edk2
**状态**：已定（用户决定）
**理由**：WOA 体验层（启动画面、启动策略、WHEA、DFCI、持久日志）在 MU 里现成。
**代价**：构建系统换 stuart；平台包要重组。
**风险**：MU 当前无 fTPM（已核实 mu_plus release/202608 全树）。

## D2 — 不改 U-Boot、不碰 SPI NOR
**状态**：已定（用户约束）
**做法**：固件作为 BL33 由现成的 `boot_fit` 从 eMMC 的 `boot` 分区加载。
**依据**：`docs/BL33_HANDOFF.md`。

## D3 — FV 基址 = 0x00400000（不是 0x00200000）
**状态**：已定
**理由**：`fit_image_fixup_alloc()` 强制把 kernel 节点搬到 `kernel_addr_r`。
**影响**：FDF 的 [FD] 整体重排；NV 必须挪出 FV 范围。

## D4 — NV 变量区放 RAM（0x900000），接受易失
**状态**：已定（由 D2 推导）
**后果**：每次重启重新格式化；`Boot####`/`BootOrder` 不持久。
**后续**：若要持久化，唯一非易失载体是 SPI NOR（与 D2 冲突）或 ESP 文件（需让 EDK2 在 BDS 前挂载文件系统）。

## D5 — FDT 还是 ACPI？（**已定：纯 ACPI**）
**背景**：MU 是纯 ACPI 路线；edk2-rockchip 有 `FdtPlatformDxe`（1,479 行）+ 34 个 DT .inf。
**选项**：
- A. 只做 ACPI（面向 Windows）→ 可整体砍掉 FdtPlatformDxe + 34 个 DT inf，工作量显著下降
- B. 两者都留（Windows + Linux DT 模式）→ 保留 1,479 行移植成本
**建议**：先按 A 走（目标是 Windows），Linux 侧后续用 UEFI 的 ACPI 或单独 DT 方案。

## D6 — 不做 capsule / 固件更新
**状态**：已定
**理由**：`PlatformFlashAccessLib` 在 edk2-rk3588 里本来就是注释掉的；且固件在 RAM/分区里，capsule 语义不成立。

## D7 — 板级库重写，不从 edk2-rockchip 复制
**状态**：已定（但当前仓库里放了 Firefly 的占位实现）
**理由**：23 套板级库共 9,962 行，每套 350~570 行，全是电源轨/面板/GPIO，与具体板子强绑定。
**动作**：SU30 Pro 的 `Rk3588PlatformLib` 需按 DTS 重写（RK806 轨、ktz8868 背光、DSI 面板）。

## D8 — 裁剪 edk2-platforms 依赖
**状态**：待办
**内容**：`Rockchip.dsc.inc` / `FvMainModules.fdf.inc` 引用了 AMD GOP、Realtek UNDI、X86Emulator、Ext4Pkg、DesignWare 等，与 RK3588/WOA 无关，构建前必须裁掉或补依赖。

## D9 — 充电链路一律不碰（**安全红线**）

**状态**：已定（用户明确要求，优先级高于一切功能诉求）
**原话**：「充电甚至可以不用活着，你直接不使能充电芯片都行，usb 传输活着就 ok……我怕充电芯片写错了炸飞学习机」

### 规则

| 芯片 | 处理 |
|---|---|
| **SGM41542**（I2C6 0x3B） | **不写任何寄存器** |
| **sc89890**（I2C6） | **不写**（DTS 里本就是 disabled） |
| **sc8551**（电荷泵） | **绝对不写** —— 误开 regulation 会让 VBUS 直灌 VBAT，就是"炸飞"的那条路径 |
| **cps8601**（无线充接收） | **不写** |
| **husb311**（PD） | **不写** |
| **cw221X**（电量计） | 只读也不做（M1–M4 阶段） |
| **RK806** | **只读回校验**，不写（只读无风险，且可选） |

### 为什么"不碰"反而安全

1. 芯片寄存器在断电前是**保持**的。正常流程是 Android 启动时 Linux 驱动已把它配好；
   我们只是 `fastboot boot` 进去跑 UEFI，芯片状态沿用上一次 Android 的配置。
2. 即使完全冷启动，硬件默认值（BATFET 开、HIZ 关、IINDPM 2.4 A）也是安全的 ——
   唯一副作用是**弱 USB 源（如 PC 的 500 mA 口）可能拉垮导致反复重启**。
   → 对策：**用正规 5V/2A 适配器或带供电的 hub**，不要靠 PC 口供电。

### 代价

- UEFI 阶段**不会主动充电**（电池只会缓慢掉电，跑几十分钟没问题）
- 低电时不能靠 UEFI 补电 → 进 UEFI 前先用 Android 充满
- 电源报告里的 M2/M3（SGM41542 四个写 + 关看门狗）**全部作废**

### 对其他决策的影响

- 显示电源链（M4）与充电无关，**保留**
- eMMC / PCIe / 显示依赖的是 RK806 的 always-on 轨，与充电芯片无关，**不受影响**


## D10 — 裁掉 SD 驱动

**状态**：已实施
**理由**：原厂 DTS 里 `&sdmmc` 从未 enable（本板无卡槽）；
而 `RkSdmmcDxe` 的卡检测固定绑 `GPIO0_A4`，那是霍尔传感器的中断脚。
**做法**：在 `Rk3588Pkg.dsc` 的 `[Defines]` 里 `DEFINE RK_SD_ENABLE = FALSE`，
让 `RkSdmmcDxe` 与 `DwMmcHcDxe` 都不进 FV —— 不改共享的 .inc 文件。


## D8 — 裁剪 edk2-platforms 依赖（**已完成，最小手术**）

**状态**：已实施

| 依赖 | 处理方式 | 结果 |
|---|---|---|
| AMD GOP（`Drivers/AMD/Gop/*`） | `DEFINE RK_AMD_GOP_ENABLE = FALSE` | 宏已隔离，不进 FV |
| x64 模拟器（`Emulator/X86EmulatorDxe`） | `DEFINE RK_X86_EMULATOR_ENABLE = FALSE` | 同上 |
| Ext4Pkg（`Features/Ext4Pkg`） | 注释掉两处无条件的 `!include` | 已移除 |
| Realtek UNDI（`Drivers/Realtek/*`） | 注释掉 dsc/fdf 各两行 | 已移除（本板无 Realtek 网卡） |
| DesignWare（`Silicon/Synopsys/*`） | 不单独处理 | 只被 GMAC/SD 用，二者宏已 FALSE |

**为什么不全删**：`NETWORK_ENABLE` 在本仓库没有板级先例设 FALSE，
整个网络栈关掉风险大于收益，所以只摘掉 Realtek 那两个外部驱动，网络栈本身保留。

## D11 — 设备包接入平台 DSC

**状态**：已实施

`Rk3588Pkg.dsc` 现在通过三处 `!include` 接入 `Device/iflytek-su30pro/`：

| 位置 | 引入 |
|---|---|
| `[Defines]` | `Defines.dsc.inc`（板级宏） |
| `[PcdsFixedAtBuild.common]` | `PcdsFixedAtBuild.dsc.inc`（板级身份 PCD） |
| `[Components.common]` | `DXE.dsc.inc`（当前为空，M2 起填） |

平台 DSC 里不再直接写板级 SMBIOS PCD —— 单一来源原则。


## D12 — ACPI 表结构

**状态**：已实施（M4 的第一块）

```
Platforms/Rk3588Pkg/Device/iflytek-su30pro/
├── AcpiTables/
│   ├── AcpiTables.inf   ← 照搬 ROCK5B 的 .inf（公共 aslc 取自 RK_COMMON_ACPI_DIR）
│   └── Dsdt.asl         ← 板级选择：include 哪些公共 ASL
└── Board.fdf.inc        ← 进 FV.FvMain（RuleOverride = ACPITABLE）
```

**设计要点**

1. **不重写公共 ASL**。`Silicon/Rockchip/RK3588/AcpiTables/` 里已有 Emmc/Pcie/Gpio/I2c/Uart/Usb2/Usb3 等 26 个 .asl，
   板级 `Dsdt.asl` 只负责选哪几份 + 板级参数。
2. **照搬而不是自创 .inf**：`include()` 的搜索路径依赖 BaseTools 的 `-I + 源文件目录` + Trim 的 include 列表，
   机制细节不 build 无法确认，所以直接用上游验证过的 .inf。
3. **按 v11 DTS 裁剪**：去掉 Sdhc（无卡槽，D10）、Sata、Gmac；保留 Pcie（5 个 RC 全声明，seg3/seg4 有用）。

**当前 DSDT 覆盖**：SCMI、CPU、PCIe×5、eMMC、DMA、GPIO、I2C、UART、USB2、USB3×3。

**尚未覆盖**（M4 后续）：
- 音频 es8326（I2C7）——需 I2s.asl + 板级 codec ASL
- 触摸 Novatek NT36532E（SPI0）
- 音量按键 adc-keys（SARADC ch1）——公共库里没有，需自写
- 背光 / 面板（显示链路走 UEFI GOP，不一定要 ASL）

