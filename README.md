# mu-rk3588

RK3588（首个目标：讯飞 SU30 Pro 平板）UEFI 固件，**基于 Project Mu**，从 edk2-rk3588 变基而来。

> 状态：**M1 已达成（2026-12-08）**——DEBUG/RELEASE 双变体编译通过（本地 aarch64 原生 + GitHub Actions x86_64 matrix），FIT 与 BootShim 包自动产出。**未上真机**（M2 待设备操作）。
> 调试：无串口 TTL——**USB Type-C 即日志口**（DWC3 gadget → /dev/ttyACM0，全量 DEBUG 直播，见 [docs/DEBUG_MAP.md](docs/DEBUG_MAP.md)）。
>
> 👉 **想先看"为什么这样做"，读 [docs/REPORT.md](docs/REPORT.md)** —— 技术报告，含失败分类学。
> **真机调试看 [docs/DEBUG_MAP.md](docs/DEBUG_MAP.md)** —— 全量失败点地图（六阶段 + 109 模块 GUID 反查）。
> 本 README 是使用说明，不是设计说明。

## 为什么变基到 MU

| 维度 | edk2-rk3588（原） | Project Mu（本仓库） |
|---|---|---|
| WOA 体验层 | 裸 BDS | `MsGraphicsPkg` 启动画面、`PcBdsPkg` 启动策略、`MsWheaPkg`、`MfciPkg`、`AdvLoggerPkg` |
| 构建系统 | BaseTools + make | `stuart`（Python） |
| ARM SEC | `ArmPlatformPkg/PeilessSec` | **同一个模块**（已核实） |

**关键结论：MU 与 edk2-rk3588 用的是同一个 ARM SEC 模块**（`ArmPlatformPkg/PeilessSec/PeilessSec.inf`），
见 `docs/BL33_HANDOFF.md`。BL33 交接契约因此不变，变基代价在**构建系统与平台包结构**，不在启动链。

## 布局

```
mu-rk3588/
├── Platforms/Rk3588Pkg/           # 平台包（板无关）
│   ├── Rk3588Pkg.dsc / .dec / .fdf
│   ├── PlatformBuild.py           # stuart 入口（骨架）
│   └── Library/Rk3588PlatformLib/ # 板级占位（Firefly 参考板，待替换）
├── Silicon/Rockchip/              # SoC 层，从 edk2-rockchip 复制（65 个 .inf）
├── docs/                          # PLAN / PORTING / BL33_HANDOFF
├── ci/                            # 构建容器（x86_64）
└── tools/check_static.py          # 静态一致性校验
```

## 约束（不可变）

1. **不改 U-Boot** — 走现成 `boot_fit` + `bootm`
2. **不碰 SPI NOR** — 固件放 eMMC 的 Android 分区
3. **Android GPT 不变** — 只替换 `boot` 分区内容
4. **不编译** — 本机 aarch64，构建须在 x86_64 容器

## 已接受的后果

- **efivars 不持久**：NV 在 RAM（0x900000），每次重启重新格式化
- **无 TPM**：MU 当前无 fTPM，Win11 需绕过检查
- **显示未解决**：SU30 Pro 为 3024×2016 DSC 双通道 DSI，原双通道代码被 `#if 0` 掉

## 部署（零写入优先）

`fastboot boot edk2.fit` 已验证可行（U-Boot 的 `cb_boot` → `bootm` → `boot_fit`），
**全程不写任何分区**。详见 `docs/DEPLOY.md`。

## 设备包

`Platforms/Rk3588Pkg/Device/iflytek-su30pro/` — 目录结构对齐 Project Aloha 的
`Device/<brand>-<codename>/` 约定，但**不含** `Binaries/`/`PatchedBinaries/`
（RK3588 没有可利用的厂商预编译 UEFI 驱动）。


## 仓库状态与分发

- 分支：`main`
- 里程碑 tag：`v0.1-skeleton<BR><BR>（静态骨架完成：**未编译、未上机**）
- 子智能体原始报告归档在 `docs/reports/<BR><BR>

### 没有远端，怎么带走

本仓库当前**没有配置 remote**（无 gh CLI、无 SSH key）。两种方式：

**A. 整体打包（推荐）**

<BR><BR><BR>bash
git bundle create mu-rk3588.bundle --all
# 另一台机器：
git clone mu-rk3588.bundle mu-rk3588
<BR><BR><BR>

**B. 推自己的远端**

<BR><BR><BR>bash
git remote add origin <你的仓库地址>
git push -u origin main --tags
<BR><BR><BR>

## 校验（七个，都不需要编译）

```bash
./tools/run_checks.sh               # 一次跑完下面三个
```

| 脚本 | 检查 |
|---|---|
| `check_static.py` | 描述文件引用完整性 + Python 语法 + **ASL include 存在性** |
| `check_board_pcds.py` | 板级 PCD 是否覆盖 + 宏是否有定义 + 危险默认值 |
| `check_dsc_fdf_consistency.py` | 模块是否"DSC 与 FDF 各写一遍"（MU 硬规则） |
| `check_libclass.py` | 每个模块需要的 LibraryClass 是否都有映射（首次构建失败榜首） |
| `check_inf_sources.py` | <BR><BR>[Sources]/[Binaries]<BR><BR> 列出的文件是否都存在 |
| `check_constants.py` | 领域常量<BR><BR>MIPI_/IPI_/GPIO_PIN_…<BR><BR>是否都有定义（抓"用了但没定义"的编译错误） |
|  | stuart 解析器不支持的语法（DSC 位运算条件、FDF 注释 include）—— M1 首轮构建的真实失败形态 |

当前状态：**五个检查全绿**
（DSC/FDF 模块对齐；活跃模块的库类全部有映射；70 个本地 .inf 的 128 个源文件条目全部存在）。

第二个是本项目踩坑经验的固化。它检查三件事：

| 检查 | 内容 | 为什么需要 |
|---|---|---|
| A | `REQUIRED_PCDS` 里的 PCD 是否被板级显式设置 | 默认值会静默关功能（已踩 5 次） |
| B | `$(NAME)` 引用的宏是否有 `DEFINE` / `!ifndef` / `[Defines]` 定义 | `RK_PCA95XX_ENABLE` 就是这样炸的 |
| C | dec 里"危险默认值"的 PCD 未被覆盖且不在白名单 | 提醒复核 |

自测（破夹具应报 8 个 error）：

```bash
mkdir -p /tmp/t/Platforms/X && echo '[Defines]' > /tmp/t/Platforms/X/X.dsc
python3 tools/check_board_pcds.py --root /tmp/t   # 期望 FAIL
```

## 参考来源与许可声明

本仓库是**移植集成**工作——各组件来自下列上游，许可证随上游：

| 来源 | 本仓库中的部分 | 许可 |
|---|---|---|
| [Project Mu](https://github.com/microsoft/mu_basecore)（mu_basecore，release/202608） | 构建底座：MdePkg/MdeModulePkg/SecurityPkg/EmbeddedPkg… | BSD-2-Clause-Patent |
| [Project Mu](https://github.com/microsoft/mu_plus)（mu_plus，release/202608） | AdvLoggerPkg（全量日志）、MsCorePkg（库实现） | BSD-2-Clause-Patent |
| [edk2-rockchip](https://github.com/edk2-porting/edk2-rockchip)（Rockchip/Mario Bălănică） | Silicon/Rockchip SoC 层移植源（含我方 20+ 修复） | BSD-2-Clause-Patent |
| [Mu-Silicium](https://github.com/Project-Silicium/Mu-Silicium)（Project-Silicium） | tools/bootshim BootShim 源；库映射矩阵参照 | BSD-2-Clause-Patent |
| [mu_tiano_platforms](https://github.com/microsoft/mu_tiano_platforms)（Microsoft） | AdvLogger 集成模式参照；CI 结构参照 | BSD-2-Clause-Patent |
| Rockchip vendor kernel（rk3588s 内核树） | 寄存器序列参照（DWC3/VOP2/DSI）；Resources 板级 DTB **由 GPL-2.0 DTS 编译** | GPL-2.0（DTS 部分） |
| 讯飞 SU30 Pro 出厂固件 | 硬件参数对照基准（DTS/驱动行为），未复制代码 | — |

**声明**：

1. 本仓库自有代码（Platforms 板级驱动、tools、docs）以 BSD-2-Clause-Patent 提供（见 LICENSE）。
2. Silicon/Rockchip 保留上游 edk2-rockchip 的原始许可头。
3. Resources 下的 DTB 编译自 GPL-2.0 设备树源文件——**如以二进制形式分发固件**，按 GPL-2.0 第 3 条需同时提供对应 DTS 源（tools/build_dtb.sh + 内核树即源）。
4. BootShim 移植自 Mu-Silicium（BSD-2-Clause-Patent），保留原版权声明于文件头。