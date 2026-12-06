# 变基到 Project Mu：RK3588 / SU30 Pro 固件移植计划

状态：进行中（Round 1）
目标：把 RK3588（首个目标板 SU30 Pro）的 UEFI 固件从 edk2-rk3588（TianoCore 系）变基到 Project Mu 系。

---

## 0. 前提与约束（来自用户，不再讨论）

| 约束 | 说明 | 对方案的影响 |
|---|---|---|
| 不改 U-Boot | 不重新编译、不打补丁 | 启动只能借现成的 `boot_fit` + `bootm` 路径 |
| 不碰 SPI NOR | 不动 NOR 上的固件 | 固件放 eMMC 的 Android 分区；NV 变量只能放 RAM（易失） |
| Android 分区布局不变 | GPT 不动 | 只替换 `boot`/`recovery` 分区内容 |
| 变基到 MU | 用 Project Mu 而非 TianoCore edk2 | 换底座 + 换构建系统（stuart） |
| 本机不能编译 | aarch64 主机 | 构建走 x86_64 容器；本仓库只产出源码与静态校验 |

内置事实（已核实）：
- `boot_fit` 会把 FIT 的 kernel 节点强制搬到 `kernel_addr_r = 0x00400000`
  （`rk3588s-uboot/arch/arm/mach-rockchip/fit.c:216-243`）
- `bootm` 在 ARM64 上的交接 = x0=FDT、MMU off、cache off、EL2
  （`rk3588s-uboot/arch/arm/lib/bootm.c:374-418`）→ 与 BL33 契约一致
- MU 当前 `mu_plus` 全树无 fTPM 实现 → Win11 原生 TPM 要求无法满足，只能绕过

---

## 1. 目标产物

一个自包含仓库 `mu-rk3588`，结构对齐 `mu_tiano_platforms`：

```
mu-rk3588/
├── Platforms/
│   └── Rk3588Pkg/              # 平台包（板无关的 RK3588 平台）
│       ├── Rk3588Pkg.dsc
│       ├── Rk3588Pkg.fdf
│       ├── PlatformBuild.py
│       ├── env/                # dsc/fdf 片段
│       └── Drv/                # 平台驱动（引导画面、BDS 覆盖等）
├── Silicon/
│   └── Rockchip/
│       ├── RK3588/             # SoC 层（从 edk2-rockchip 迁移）
│       │   ├── Include/  Library/  Drivers/
│       │   └── RK3588.dsc.inc
│       └── Common/             # Dw8250SerialPortLib 等共用件
├── Platforms/Rk3588Su30ProPkg/ # SU30 Pro 板级包（后续）
├── ci/                         # 构建容器 + 流水线
└── README.md
```

---

## 2. 代码来源与分类

| 来源 | 用途 | 处理方式 |
|---|---|---|
| `microsoft/mu_basecore` | MU 核心（替代 edk2） | 作为依赖，不 vendoring |
| `microsoft/mu_plus` | WOA 体验层（MsGraphicsPkg / PcBdsPkg / MsWheaPkg / MfciPkg / AdvLoggerPkg / HidPkg） | 作为依赖 |
| `microsoft/mu_tiano_platforms` | 平台模板（PlatformBuild.py / dsc / fdf 结构） | 只参考结构 |
| `edk2-rk3588/edk2-rockchip` | RK3588 SoC 代码素材 | 复制本仓库，分 A/B/C 迁移 |

迁移分类（待 inventory 报告确认数量）：
- **A 类**：纯 SoC 通用（GpioLib、CruLib、OtpLib、SaradcLib、PciSegmentLib…）→ 基本原样拷贝，改 `[Packages]`
- **B 类**：依赖 ArmPlatformPkg / EmbeddedPkg 私有 API（PlatformLib、MemoryInitPeiLib、DwcSdhciPlatformLib…）→ 适配 MU 的等价物
- **C 类**：板级（Power rail、Panel、GPIO 描述）→ 在 Platforms 下新写

---

## 3. 启动链设计

```
BootROM
  └─ rkbin DDR init (loader)
       └─ BL31  ATF (SPI NOR 中的老固件，不动)
            └─ BL33 = MU 固件（放在 eMMC boot 分区，被 U-Boot 的 boot_fit 加载）
```

关键地址约定（与 `boot_fit` 对齐，EDK2/MU 侧改）：

| 区域 | 地址 | 说明 |
|---|---|---|
| FV | **0x00400000** | = `kernel_addr_r`，boot_fit 强制落点 |
| FV 大小 | 0x00500000 | 5 MB |
| NV 变量 | 0x00900000 | 紧贴 FV 之后，RAM（易失） |
| System RAM 起点 | 0x00930000 | 由 NV 基址自动推导 |

---

## 4. 阶段与里程碑

| 阶段 | 目标 | 验收标准 | 依赖 |
|---|---|---|---|
| **P0** | 仓库骨架 + 包定义 + 构建容器 | `stuart` 能解析包、产生 build 目录 | 本计划 |
| **P1** | SEC 起来 + 串口输出 | 真机串口看到 MU/自建 SEC 的 banner | 交接契约 |
| **P2** | MMU + 内存 HOB + DXE Core | 串口看到 DXE Core 启动日志 | P1 |
| **P3** | eMMC + GOP | 能进 UEFI Shell / 看到画面 | P2 |
| **P4** | MU 体验层 | 启动画面 + 启动菜单 | P3 |
| **P5** | ACPI/DSDT | Windows 能识别基本设备 | P4 |
| **P6** | SU30 Pro 板级（RK806 / 背光 / DSI） | 平板自身硬件可用 | P3 |

---

## 5. 最大风险（按严重度）

1. **MU 的 ARM SEC 契约未知** — mu_tiano_platforms 的 QemuSbsaPkg 走 TF-A + 某 SEC；若它不是 PeilessSec 等价物，BL33 交接（x0/x1/EL）可能不同。→ P1 前必须先定死。
2. **构建必须 x86_64** — 本机 aarch64 无法编译；需要容器 + CI。
3. **edk2-rockchip 的 B 类依赖** — ArmPlatformPkg 的 PrePi/PeilessSec 在 MU 中可能已重构。
4. **无 fTPM** — Win11 需绕过 TPM 检查。
5. **DSI 双通道 + DSC** — 原 edk2-rockchip 里双通道代码被 `#if 0`，迁移后仍需重写。

---

## 6. 本轮（Round 1）交付物

- [ ] 三份子智能体报告（模板 / 清点 / 构建主机）
- [ ] 本计划文档
- [ ] 仓库骨架目录 + 第一批 A 类库拷贝
- [ ] Python 语法静态校验

## 7. 不做的事（明确排除）

- 不在本机尝试编译（会失败且浪费时间）
- 不改 U-Boot、不动 SPI NOR
- 不做真机刷写（无硬件）

---

## 8. 参考文件索引

- `/root/gift/edk2-rk3588` — 素材来源（edk2-rockchip）
- `/root/gift/rk3588s-uboot` — U-Boot 事实依据（boot_fit / bootm / 内存布局）
- `/root/gift/kernel-rk3588s` — SU30 Pro 硬件清单（DTS）
- `/root/gift/work/REPORT_*.md` — 子智能体报告
