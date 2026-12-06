# RK3588 固件变基到 Project Mu：技术报告

> 这不是使用手册。这是**为什么方案长成这样**的说明，以及在过程中归纳出的
> 问题分类——那部分比代码更可复用。

## 摘要

把讯飞 SU30 Pro（RK3588S 平板，板级 v11）的 UEFI 固件从 edk2-rk3588 变基到 Project Mu。
最终方案在**一行 U-Boot 都不改、SPI NOR 一个字节都不碰**的前提下，让 MU 固件作为 BL33
被现成的 <BR><BR>boot_fit<BR><BR> 加载。

交付物是一个 363 文件的仓库：56k 行 C、3 个板级驱动、ACPI 表、5 个静态校验器、17 份文档。
**从未编译、从未上机。**

## 1. 目标与约束，以及它们如何塑造了方案

用户的约束不是建议，是硬边界：

| 约束 | 直接后果 |
|---|---|
| 不改 U-Boot | 只能用现成的 <BR><BR>boot_fit<BR><BR> / <BR><BR>bootm<BR><BR> 路径，不能加新命令 |
| 不碰 SPI NOR | 固件只能放 eMMC；NV 变量只能在 RAM（**接受掉电丢失**） |
| Android GPT 不变 | 只能替换 <BR><BR>boot<BR><BR> 分区内容，或干脆零写入 |
| 充电芯片不写 | 冲电不可用，但**不会炸**（这个取舍是对的） |

第一条约束直接决定了整个技术路线的形状。它逼着我们去翻 U-Boot 源码，
最终发现 <BR><BR>boot_fit<BR><BR> 这个命令本来就是为"加载任意 FIT"设计的 —— 这条路**原本就存在**，
只是没有人为它准备过 EDK2 的镜像。

## 2. 技术路线：三条路，为什么只走通一条

当时看上去有三种可能：

| 路径 | 结论 | 理由 |
|---|---|---|
| <BR><BR>bootefi<BR><BR> 加载 EDK2 | ✗ | <BR><BR>efi_load_pe<BR><BR> 只认 MZ/PE32+，EDK2 是 Firmware Volume |
| <BR><BR>go<BR><BR> 跳过去 | ✗ | <BR><BR>do_go_exec<BR><BR> 直接 <BR><BR>entry(argc, argv)<BR><BR>，不关 MMU/cache，x0 也不是 DTB |
| **<BR><BR>bootm<BR><BR> + 自制 FIT** | ✓ | ARM64 的 <BR><BR>boot_jump_linux<BR><BR> 做的正是 BL33 交接 |

第三条能成，是因为三个独立事实刚好对得上：

1. <BR><BR>bootm<BR><BR> 在 ARM64 上给的是 **x0=FDT、MMU 关、cache 关、EL2**（<BR><BR>bootm.c:394-417<BR><BR>）
2. PeilessSec 的入口**不读 x0**（<BR><BR>ModuleEntryPoint.S<BR><BR> 里 x0 被 <BR><BR>sub<BR><BR> 覆盖），只认 x1 的 TransferList 签名
3. MU 与 edk2-rk3588 **共用同一个 SEC 模块**（<BR><BR>QemuArmVirtPkg.dsc:907<BR><BR> 也是 <BR><BR>ArmPlatformPkg/PeilessSec<BR><BR>）

第 3 条是转折点。在确认它之前，"MU 的 SEC 契约是否不同"是最大的未知；
确认之后，这件事从"研究项目"变成了"移植项目"。

代价是 <BR><BR>boot_fit<BR><BR> 会强制把 kernel 节点搬到 <BR><BR>kernel_addr_r = 0x400000<BR><BR>，
所以 FV 基址必须从默认的 <BR><BR>0x200000<BR><BR> 改成 <BR><BR>0x400000<BR><BR>，NV 区随之搬家。

## 3. 移植的分层

三层的改动性质完全不同：

| 层 | 位置 | 性质 |
|---|---|---|
| SoC | <BR><BR>Silicon/Rockchip/<BR><BR>（65 个 .inf） | **照搬 + 修 bug**。3.6 MB 原样复制，然后按原厂驱动修正 6 处 |
| 板级 | <BR><BR>Platforms/Rk3588Pkg/<BR><BR> | **新写**。PCD、PCIe hook、3 个驱动、ACPI |
| 数据 | <BR><BR>Device/iflytek-su30pro/<BR><BR> | **生成**。面板 429 条序列从 DTS 自动提取 |

一个反直觉的结论：**SoC 层不是"复制粘贴"，而是"校对"**。复制来的代码里，
多处与这块板子的实际硬件不符（HS400、PCIe seg3、ComboPhy 模式、双通道 DSI 被 <BR><BR>#if 0<BR><BR>）。

## 4. 问题分类学（本报告的核心）

20 轮里遇到的失败，可以分成四类。**这个分类比任何单条修复都更有用**，
因为它决定了"该用什么方法去发现它们"。

### A 类：与原厂不一致

单独看每块代码都对，拼起来顺序或数值反了。

| 实例 | 怎么发现的 |
|---|---|
| DTS 注释写 60Hz，实际是 120Hz | 按时序参数反算 <BR><BR>htotal × vtotal<BR><BR> |
| 面板 <BR><BR>Prepare()<BR><BR> 在 DSI 起来**之后**才调用 | 对照原厂 <BR><BR>encoder_enable<BR><BR> 的调用链 |
| I2C8/PWM6 没设上下拉 | 逐项比对 DTS pinctrl |

**发现方法**：拿原厂代码当标准答案，逐段对。没有别的办法。

### B 类：移植版新增的错误校验

更难发现——它不是漏了什么，而是**多做了一件错的事**。

| 实例 | 表现 |
|---|---|
| <BR><BR>VOP_PIXEL_CLOCK_MAX = 600000<BR><BR> | 拿"像素时钟"（1.19 GHz）比"输出 dclk 上限"（600 MHz），合法面板被判不支持并 <BR><BR>ASSERT(FALSE)<BR><BR> |

**发现方法**：<BR><BR>grep ASSERT<BR><BR>，把条件分三类（编程不变量 / 配置冲突 / **硬件上限比较**），
对第三类去原厂找对应检查。**原厂没有而移植版有的，一律怀疑。**

### C 类：默认值静默关功能

编译能过、日志正常、功能不工作。

| 实例 | 默认值 | 后果 |
|---|---|---|
| <BR><BR>PcdDisplayConnectors<BR><BR> | <BR><BR>{0x0}<BR><BR> | mask=0，所有显示驱动直接返回 |
| <BR><BR>PcdConfigTableModeDefault<BR><BR> | <BR><BR>0<BR><BR> | 既无 ACPI 位也无 FDT 位，**DSDT 永不安装** |
| <BR><BR>PcdComboPhy*ModeDefault<BR><BR> | <BR><BR>0<BR><BR> | PCIe 段不会被枚举 |
| <BR><BR>PcdI2cSlaveAddresses<BR><BR> | <BR><BR>{0x0}<BR><BR> | 枚举出地址 0 的假设备 |

**规律：edk2-rockchip 的功能开关几乎都在板级 PCD 上，默认值几乎都是"关"。**
在参考板上是对的（它们都显式设了），换新板全部失效，编译器一个都不报。

**发现方法**：把 PCD 审计工具化（<BR><BR>check_board_pcds.py<BR><BR>），因为靠人眼看不出来。

### D 类：配置缺失导致依赖断裂

| 实例 | 后果 |
|---|---|
| <BR><BR>RK_PCA95XX_ENABLE<BR><BR> 被 <BR><BR>!if<BR><BR> 引用但全仓库无定义 | 必然的构建错误 |
| I2C8 不在 <BR><BR>PcdI2cSlaveBuses<BR><BR> 里 | 总线根本不会被实例化，背光驱动找不到设备 |
| 模块只在 DSC 或只在 FDF 列一次 | 前者白编译，后者构建直接失败 |

**发现方法**：交叉校验（<BR><BR>check_dsc_fdf_consistency.py<BR><BR>、<BR><BR>check_libclass.py<BR><BR>、<BR><BR>check_inf_sources.py<BR><BR>）。

### 四类的分布

| 类 | 数量 | 能否被编译器发现 |
|---|---|---|
| A 不一致 | 3 | 否 |
| B 多余校验 | 1 | 否（运行时 ASSERT） |
| C 静默关功能 | 6 | **否**（这是最危险的一类） |
| D 依赖断裂 | 4 | **是**（但往往很晚才报） |

**结论：8/14 的问题编译器永远发现不了。**这就是为什么工具化审计是必要的，
而不是"多读几遍代码"。

## 5. 验证方法

没有硬件，能做的验证只有三种：

1. **源码比对**：拿原厂 Linux 驱动当参考实现（显示/PCIe/SDHCI/USB 四个子系统都做过）
2. **数值反算**：比如从时序参数反推刷新率、从 PPS 字节反推 DSC 参数
3. **交叉一致性**：DSC vs FDF、INF vs 文件系统、PCD 需求 vs 映射

第 3 类被工具化了，第 1、2 类只能人工做。

## 6. 当前状态与剩余风险

**已从源码验证**（置信度高）：

- 启动链接口契约
- 四类一致性问题（PCD/路径/库类/模块登记）
- 显示链路的调用顺序与参数（含 DSC、双通道、背光）
- PCIe/SDHCI/USB 无 B 类问题

**完全未验证**：

- 任何编译错误（语法、类型、API 签名、MU 与 edk2 的差异）
- 任何运行时行为

**根本障碍**：本机 aarch64 且缺 <BR><BR>mono<BR><BR>，无法运行 MU 的 <BR><BR>stuart<BR><BR> 构建链。
这不是"再想想办法"能解决的，需要另一台机器。

## 7. 如果继续做，该做什么

按价值排序：

1. **编译**（一次 <BR><BR>stuart_build<BR><BR> 暴露的问题，比再写 20 轮文档都多）
2. 编译通过后 <BR><BR>fastboot boot<BR><BR>，看串口 banner
3. 之后才谈点亮屏幕、ACPI、Windows

在那之前，静态工作的边际收益已接近零。
