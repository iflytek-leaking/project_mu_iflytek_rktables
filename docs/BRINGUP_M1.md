# M1 Bring-up 判定手册（串口 banner）

M1 的目标只有一个：**在串口上看到第一行输出**。
看到它，就证明 BootROM → rkbin → BL31 → boot_fit → bootm → PeilessSec 整条链是通的。

## 0. 执行顺序（PeilessSec 入口，源码级）

`ArmPlatformPkg/PeilessSec/AArch64/ModuleEntryPoint.S`：

| # | 动作 | 失败表现 |
|---|---|---|
| 1 | 检查 x1 是否 TransferList 签名 `0x14a0fb10b` | x1=0 → 跳过（正常） |
| 2 | `bl ArmPlatformPeiBootAction`（RK3588 实现是 `ret`） | 若改成有内容，可能卡在这 |
| 3 | `bl ArmEnableVFP` | — |
| 4 | 算栈：`mSystemMemoryEnd - FdTop`，必要时下移到 FdBase | — |
| 5 | `blr CEntryPoint` | — |
| 6 | CEntryPoint: `ArmPlatformInitialize(ArmReadMpidr())` | **最容易静默卡住**（时钟/PMIC/CRU） |
| 7 | `SerialPortInitialize()` | — |
| 8 | `SerialPortWrite("UEFI firmware (version ... built at ... on ...")` | **这就是我们要看到的第一行** |

**关键推论：第 6 步之前没有任何输出。**
所以"完全没有串口输出"和"有输出但卡住"是两类完全不同的问题。

## 0.5 串口配置已静态核实（第 47 轮）

| 参数 | 值 | 三方一致 |
|---|---|---|
| 基址 | `0xFEB50000`（UART2） | DSC `RK3588Base.dsc.inc:209` = 内核 `rk3588s.dtsi:5390` = **U-Boot `su30pro_defconfig:177`（实际在用）** |
| 波特率 | 1500000 | DSC :337 = U-Boot `CONFIG_BAUDRATE` |
| 时钟 | 24 MHz | DSC `PcdUartClkInHz` = 上游同值 |
| 驱动 | Dw8250SerialPortLib | 上游同款 |

**含义**：若 M2 串口完全静默，可**排除**配置错误——只剩
"固件没跑到串口初始化"（SEC 早期崩）或"物理口接错"两种可能。


## 1. 前置条件

- FV 按 `PcdFdBaseAddress = 0x00400000` 编译（`boot_fit` 会强制搬到这里）
- FIT 由 `tools/edk2_bl33.its` 打包，`x0` 传的 dtb 无所谓（EDK2 不读）
- 串口：`0xFEB50000`，`1500000 8N1`
- 设备处于 fastboot 模式

## 2. 执行

```bash
fastboot boot edk2.fit
```

失败时 `do_bootm_on_complete()` 会 `do_reset()`，设备自动回 Android——**无副作用，可反复试**。

## 3. 现象 → 定位

| 现象 | 最可能的原因 | 下一步 |
|---|---|---|
| 串口**完全无输出**，设备直接重启 | 卡在第 6 步 `ArmPlatformInitialize`（或 FV 没被正确加载） | 先用 `tools/check_static.py` 扫产物；再在 `ArmPlatformInitialize` 里插 GPIO 翻转做标记 |
| 串口有 boot_fit 的日志，然后无输出 | FV 已加载，跳进去了但 SEC 早期挂了 | 大概率是栈/内存基址不对（PcdFdBaseAddress/PcdFdSize 与 FV 实际落点不符） |
| 看到 banner，然后卡 | SEC 过了，卡在 `DecompressFirstFv` 或 DXE Core | 检查 FV 内嵌的 FVMAIN 是否被裁掉了 |
| 看到 banner 后立刻 `ASSERT` | `IS_XIP()` 或 FD-in-memory 断言失败 | 核对 `PcdSystemMemoryBase/Size` 与 `PcdFdBase/Size` |
| 直接进 Android，根本没走 boot_fit | fastboot 没接住，或 boot_android 抢先 | 确认 `fastboot` 在 U-Boot 里是 active 状态 |

## 4. 成功判据（唯一）

串口出现：

```
UEFI firmware (version ... built at ... on ...)
```

这一行来自 `PeilessSec.c` 的 `SecMain()`，格式是写死的。

## 5. 出了 banner 之后

M2 才需要关心：MemoryPeim（建 MMU）、HOB、DXE Core、BDS。
到那一步再引入 `DeviceTree`/ACPI，顺序不要颠倒。

## 6. 本阶段刻意不做的事

- 不驱动显示（没屏幕也能验证）
- 不碰触摸/充电/PCIe
- 不引入 ACPI（D5 已定：M4 才做）
