# 交接文档（HANDOVER）

> 给下一个接手的人：读完这一份，你应该能在半小时内理解
> **每个地方为什么是这样决定的、哪些是验证过的、哪些是猜的**。

## 1. 这是什么

把 RK3588（首台目标机器：讯飞 SU30 Pro 平板，板级版本 **v11**）的 UEFI 固件，
从 edk2-rk3588（TianoCore 系）**变基到 Project Mu**。

仓库：`/root/gift/mu-rk3588`

**当前状态**：静态骨架完成，**从未编译、从未上机**。

## 2. 硬约束（用户给定，不可谈判）

| # | 约束 | 后果 |
|---|---|---|
| C1 | **不改 U-Boot** | 只能用现成的 `boot_fit` + `bootm` 路径 |
| C2 | **不碰 SPI NOR** | 固件放 eMMC；NV 变量只能在 RAM（易失） |
| C3 | **Android GPT 不变** | 只替换 `boot` 分区内容，或干脆用 `fastboot boot` 零写入 |
| C4 | **充电芯片一个寄存器都不写**（D9） | Win11/长时间运行不保证，但**不会炸** |
| C5 | **不编译**（本机 aarch64 缺 mono） | 所有代码都未经编译器检验 |

## 3. 架构

```
BootROM
  └─ rkbin DDR init（NOR，不动）
       └─ BL31 ATF（NOR，不动）
            └─ U-Boot（NOR，一行没改）
                 └─ boot_fit  ← 读 eMMC boot 分区的 FIT
                      └─ bootm 把 FV 搬到 0x00400000 并跳入
                           └─ MU 固件（本仓库）
```

仓库布局（对齐 Project Aloha / mu_tiano_platforms 约定）：

```
mu-rk3588/
├── Platforms/Rk3588Pkg/
│   ├── Rk3588Pkg.dsc / .fdf / .dec / .ci.yaml / PlatformBuild.py   ← MU 五件套
│   ├── Library/Rk3588PlatformLib/     ← 板级库（PCIe hook 已按 SU30 Pro 改）
│   └── Device/iflytek-su30pro/
│       ├── Defines.dsc.inc            ← 板级宏
│       ├── PcdsFixedAtBuild.dsc.inc   ← 板级 PCD（全部关键覆盖在这）
│       ├── DXE.dsc.inc                ← 板级组件
│       ├── Board.fdf.inc              ← 进 FV 的板级模块
│       ├── AcpiTables/                ← Dsdt.asl + AcpiTables.inf
│       └── Drivers/AdcKeysDxe/        ← 音量键 → SimpleTextIn
├── Silicon/Rockchip/                  ← 从 edk2-rockchip 复制（65 个 .inf），已修 7 处
├── docs/                              ← 15 份文档
└── tools/                             ← 3 个校验器 + FIT 打包
```

## 4. 已经**从源码验证**的事实（不是推测）

| # | 事实 | 证据 |
|---|---|---|
| F1 | MU 与 edk2-rk3588 **共用同一个 SEC** | `QemuArmVirtPkg.dsc:907` 也是 `ArmPlatformPkg/PeilessSec` |
| F2 | `boot_fit` 强制把 FV 搬到 `kernel_addr_r = 0x00400000` | `fit.c:216-243` 的 `fix_image_set_addr()` |
| F3 | `bootm` 给的是 x0=FDT、MMU 关、cache 关、EL2 | `bootm.c:394-417` + `macro.h:164` |
| F4 | PeilessSec **不读 x0**（DTB 无用） | `ModuleEntryPoint.S`：x0 在 `sub x0,x1,x3` 处被覆盖 |
| F5 | 面板是 **NT36532E**（TDDI，显示+触摸同芯片） | 板级 dts `CONFIG_LCM_NT36532E_SU30PRO` |
| F6 | PPS 结构体与原厂内核 **45 字段完全一致** | 脚本逐字段比对 |
| F7 | `target_bits_per_pixel_x16 = 128`（8.0 bpp） | 从 DTS 的 PPS 字节算得，与 EDK2 硬编码的 `8<<4` 一致 |
| F8 | 双通道 DSI 必须 4+4 lane，单路跑不通 | 面板 3024×2016 + `rockchip,dual-channel` |

## 5. 决策记录（完整版在 `docs/DECISIONS.md`）

| ID | 决策 | 一句话理由 |
|---|---|---|
| D1 | 底座选 MU | WOA 体验层（启动画面/启动策略/WHEA/DFCI）现成 |
| D2 | 不改 U-Boot、不碰 NOR | 用户约束；走 `boot_fit` |
| D3 | FV 基址 = 0x00400000 | `boot_fit` 强制改写 load |
| D4 | NV 放 RAM，接受易失 | 由 D2 推导 |
| D5 | **纯 ACPI**，放弃 FDT | MU 是 ACPI 路线；省 1479 行 + 34 个 .inf |
| D6 | 不做 capsule | 固件在分区里，capsule 语义不成立 |
| D7 | 板级库重写 | 23 套板级库共 9962 行，与具体板绑定 |
| D8 | 裁剪外部依赖 | AMD GOP / x64 模拟 / Ext4 / Realtek 全部摘掉 |
| D9 | **充电芯片一律不写** | 安全红线；`sc8551` 误开 regulation 会 VBUS 直灌 VBAT |
| D10 | 裁掉 SD 驱动 | 无卡槽，且 `RkSdmmcDxe` 抢 GPIO0_A4（霍尔中断） |
| D11 | 设备包接入平台 DSC | 单一来源：板级身份只在设备包 |
| D12 | ACPI 照搬 ROCK5B 的 .inf | `include()<BR><BR> 搜索路径依赖 BaseTools 细节，不 build 无法确认 |
| D13 | **用 RK3588S 基线** | RK3588 全功能版会带 PCIe3 幽灵设备、多一个不存在的 DWC3 |

## 6. 实现清单

### 已完成（静态）

| 类别 | 内容 |
|---|---|
| SoC 修正 | eMMC ATCTRL + DLL 超时 500ms、HS400 关闭、PCIe seg3、WiFi poweren、ComboPhy <BR><BR>force_det_out<BR><BR>、双通道 DSI 恢复 |
| 板级 | PCIe PERST/rail 按 v11 DTS、SD 裁剪、FDT 门控、显示连接器、ComboPhy 模式、RTC 总线、I2C 从机 |
| ACPI | Dsdt.asl（15 条 include）+ AcpiTables.inf + <BR><BR>PcdConfigTableMode<BR><BR> 修复 |
| 输入 | AdcKeysDxe（538 行，桩编译零告警） |
| 工具 | <BR><BR>check_static<BR><BR> / <BR><BR>check_board_pcds<BR><BR> / <BR><BR>check_dsc_fdf<BR><BR> / <BR><BR>make_fit.sh<BR><BR> |
| 文档 | 15 份，含 BL33 交接契约、M1 判定图、原厂驱动研究、PCD 审计、构建 runbook |

### 未完成

| 项 | 阻塞点 |
|---|---|
| **编译** | 需要一台装了 <BR><BR>mono<BR><BR> 的机器 |
| **M1 串口 banner** | 需要构建产物 + 真机 |
| 面板点亮 | 需要 M1 + 面板 datasheet（VSP/VSN 顺序） |
| Windows 启动 | 需要 ACPI 补全 + 无 TPM（Win11 需绕过） |
| 充电 | 按 D9 永久不做 |

## 7. 五个静默失败（最有价值的教训）

这些都是**编译能过、但功能不工作**的配置问题：

| # | 项 | 默认值 | 后果 |
|---|---|---|---|
| 1 | `PcdDisplayConnectors<BR><BR> | <BR><BR>{0x0}<BR><BR> | mask=0 → 所有显示驱动 <BR><BR>EFI_UNSUPPORTED<BR><BR> |
| 2 | `PcdComboPhy*ModeDefault<BR><BR> | <BR><BR>0<BR><BR> | 非 PCIe → PCIe 起不来 |
| 3 | `RK_SD_ENABLE<BR><BR> | <BR><BR>TRUE<BR><BR> | 抢 GPIO0_A4（霍尔中断） |
| 4 | `PcdDwcSdhciDisableHs400<BR><BR> | <BR><BR>FALSE<BR><BR> | 本板只有 HS200 |
| 5 | `PcdConfigTableModeDefault<BR><BR> | <BR><BR>0<BR><BR> | **ACPI 表永不安装** |
| 6 | `PcdI2cSlaveAddresses<BR><BR> | <BR><BR>{0x0}<BR><BR> | 枚举出地址 0 的假 I2C 设备 |
| 7 | `RK_PCA95XX_ENABLE<BR><BR> | 未定义 | 被 <BR><BR>!if<BR><BR> 引用 → 构建必炸 |

**规律：edk2-rockchip 的功能开关几乎都在板级 PCD/宏上，默认值几乎都是"关"。**
在参考板上是对的（它们都显式设了），换新板全部失效。所以有了 <BR><BR>check_board_pcds.py<BR><BR>。

## 8. 工具

<BR><BR><BR>bash
./tools/run_checks.sh     # 三个校验器一次跑完（当前 0 error / 0 warning）
tools/make_fit.sh FV DTB   # 打 FIT + 打印部署命令
<BR><BR><BR>

## 9. 下一步怎么做

1. 找一台装 <BR><BR>mono-runtime acpica-tools device-tree-compiler<BR><BR> 的机器
2. 照 <BR><BR>docs/BUILD_RUNBOOK.md<BR><BR> 走（8 个已知会炸的点都列了）
3. 出 FV 后 <BR><BR>tools/make_fit.sh<BR><BR> → <BR><BR>fastboot boot<BR><BR>（零写入）
4. 串口 1500000 8N1 看 <BR><BR>UEFI firmware (version ...)<BR><BR>
5. 卡住时查 <BR><BR>docs/BRINGUP_M1.md<BR><BR> 的"现象 → 定位"表

## 10. 风险与未知

| 风险 | 说明 |
|---|---|
| **从未编译** | DSC 语法、库映射、依赖解析都可能有问题 |
| **从未上机** | 交接契约虽然源码验证过，但真机行为未验证 |
| 原厂 BL31 | 我们没换 BL31。若它不支持 SCMI voltage domain，<BR><BR>CPU clock preset=MAX<BR><BR> 可能有问题（见 PCD 审计表 5） |
| 面板上电顺序 | Linux 是四路同时上电，是否满足 datasheet 未知 |
| 显示未点亮 | 双通道代码已恢复但未验证 |
| 无 TPM | Win11 需绕过；<BR><BR>sc8551<BR><BR> 也不能碰 |

## 11. 文档索引

| 文档 | 内容 |
|---|---|
| <BR><BR>docs/PLAN.md<BR><BR> | 总计划与阶段 |
| <BR><BR>docs/BL33_HANDOFF.md<BR><BR> | 启动交接契约（源码级证据） |
| <BR><BR>docs/BRINGUP_M1.md<BR><BR> | 静默 vs banner 的判定图 |
| <BR><BR>docs/BUILD_RUNBOOK.md<BR><BR> | 首次构建步骤 + 8 个坑 |
| <BR><BR>docs/DECISIONS.md<BR><BR> | D1–D13 完整记录 |
| <BR><BR>docs/VENDOR_FINDINGS.md<BR><BR> | 四大外设域的移植结论 |
| <BR><BR>docs/PCD_AUDIT.md<BR><BR> | 板级 PCD 全量审计 |
| <BR><BR>docs/PERIPHERALS.md<BR><BR> | 器件 → 驱动映射表 |
| <BR><BR>docs/DEPLOY.md<BR><BR> | 零写入部署路径 |
| <BR><BR>docs/D5_FDT_VS_ACPI.md<BR><BR> | 为什么放弃 FDT |
| <BR><BR>docs/MU_CONVENTIONS.md<BR><BR> | MU 平台约定摘要 |
| <BR><BR>docs/BUILD_HOST.md<BR><BR> | 构建主机评估（含实测） |
| <BR><BR>docs/PORTING.md<BR><BR> | 迁移清单与外部依赖 |
