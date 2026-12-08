# 执行计划（第 29 轮修订）

> 本文件是**唯一权威计划**。之前的 Round 1 版本已过时，内容全部重写。
> 配套：`docs/REPORT.md<BR><BR>（为什么这样做）、<BR><BR>docs/HANDOVER.md<BR><BR>（交接）、
> <BR><BR>docs/BUILD_RUNBOOK.md<BR><BR>（怎么编译）。

## 0. 当前状态（一句话）

**M0 已完成**：源码骨架、板级配置、3 个驱动、ACPI、6 个静态校验器、17 份文档。
**M1 未开始**：从未编译、从未上机。

<BR><BR><BR>
76+ commits / 365 files / 56k 行 C / 六个校验器全绿
bundle: /root/gift/mu-rk3588.bundle
<BR><BR><BR>

## 1. 阶段划分

| 阶段 | 目标 | 入口条件 | 退出判据（可验证） |
|---|---|---|---|
| **M0** 静态骨架 | 源码完整、配置自洽 | 无 | 六个校验器全绿 ✅ **已完成** |
| **M1** 编译通过 | 产出 BL33 FV | ~~一台装 mono 的机器~~ | ✅ **2026-12-08 达成**（本地 aarch64 原生 + CI x86_64 双通道；FV=5.0MiB 恰满 FD 区；CI run 47965058778 绿） |
| **M2** 启动 banner | 串口出现 UEFI 版本行 | M1 + 真机 + 串口 | 串口 1500000 打出 <BR><BR>UEFI firmware (version ...)<BR><BR> |
| **M3** 面板点亮 | 屏幕出现画面 | M2 | 串口有 <BR><BR>NT36532E prepared<BR><BR>，屏幕有 EFI 图形输出 |
| **M4** ACPI + OS | OS 能看到设备 | M3 | ACPI 表被解析，eMMC/PCIe/USB 可用 |
| **M5** 产品化 | 可部署、可回滚 | M4 | 安装脚本 + 恢复流程演练通过 |

## 2. M1：编译（当前最该做的）

### 入口条件
- x86_64 Linux，或 aarch64 + <BR><BR>mono-runtime<BR><BR>
- <BR><BR>acpica-tools<BR><BR>、<BR><BR>device-tree-compiler<BR><BR>、<BR><BR>python3-venv<BR><BR>
- 拉取 <BR><BR>mu_basecore<BR><BR> 与 <BR><BR>mu_plus<BR><BR>（release/202608）

### 任务

| ID | 任务 | 依赖 | 验收 |
|---|---|---|---|
| M1-T1 | 跑 <BR><BR>./tools/run_checks.sh<BR><BR> | — | 六绿（30 秒，先做） |
| M1-T2 | <BR><BR>stuart_setup<BR><BR> / <BR><BR>stuart_update<BR><BR> | T1 | 无报错 |
| M1-T3 | <BR><BR>stuart_build<BR><BR> | T2 | 产出 <BR><BR>FV/BL33_AP_UEFI.Fv<BR><BR> |
| M1-T4 | 记录并修所有编译错误 | T3 | 重复到 T3 通过 |
| M1-T5 | 核对 FV 大小 ≤ 0x500000 | T3 | 确认大小 |
| M1-T6 | <BR><BR>tools/make_fit.sh<BR><BR> 打 FIT | T3 | <BR><BR>mkimage<BR><BR> 成功 |

### 已知会炸的点
见 <BR><BR>docs/BUILD_RUNBOOK.md<BR><BR> §5（8 条），按概率排序。

## 3. M0 遗留任务（可在无硬件时做）

| ID | 任务 | 依据 | 优先级 |
|---|---|---|---|
| M0-T1 | VOP2 per-window AXI id | tri-vop2 #2；U-Boot <BR><BR>rockchip_vop2.c:3734-3753<BR><BR> | 中（带宽/QoS） |
| M0-T2 | <BR><BR>DITHER_DOWN_MODE<BR><BR> + pre_dither 按 output_mode | tri-vop2 #6；本板 10bpc | **高**（可能影响色彩） |
| M0-T3 | <BR><BR>DSP_BG<BR><BR> 写 Val 而非 0 | tri-vop2 #5 | 低（仅 YUV overlay） |
| M0-T4 | 隔行 <BR><BR>VActEndF1<BR><BR> 用 VDisplay | tri-vop2 #8 | 低（非隔行） |
| M0-T5 | DCPHY APB 复位 | tri-dsi ②；需直接动 CRU | 低（软复位已覆盖） |
| M0-T6 | <BR><BR>EDPI_TE_EN<BR><BR> 条件化 | tri-vop2 #7 | 无（video mode） |
| M0-T7 | 复核零引用符号 | 已完成 → **无可执行缺口** | — |

### M0 收尾结论（第 30 轮）

- **M0-T1（per-window AXI id）推迟**：本固件主图层是 <BR><BR>ESMART0<BR><BR>，其
  <BR><BR>axi_id = 0<BR><BR>，而该字段复位值就是 0 —— 写了等于没写。真正非零的
  AXI id 在 Cluster 窗口（视频通路），本固件不用。**不值得引入无法验证的新代码。**
- **M0-T7 结论**：<BR><BR>check_unused_symbols<BR><BR> 报的 564 条里，绝大部分是
  <BR><BR>Vop2Regs.h<BR><BR> 寄存器地图的完整性定义（Cluster / SMART / HDR / AFBC / YUV），
  本板用不到。<BR><BR>check_port_gaps.py<BR><BR>（"U-Boot 用了、EDK2 没用"）进一步收敛到
  ~148 条，人工过了一遍，**没有新的可执行缺口**。

## 4. M2：启动 banner

| ID | 任务 | 判断依据 |
|---|---|---|
| M2-T1 | <BR><BR>fastboot boot out/edk2.fit<BR><BR>（零写入） | 失败会自动 <BR><BR>do_reset()<BR><BR> 回 Android |
| M2-T2 | 串口 1500000 8N1 抓 log | 见 <BR><BR>docs/BRINGUP_M1.md<BR><BR> 判定图 |
| M2-T3 | 若静默：按判定图逐层排查 | BL31 → U-Boot → PeilessSec → DXE |

**判定分界**：出现 <BR><BR>UEFI firmware<BR><BR> 行 = SEC/PEI 通过；出现 DXE 驱动日志 = DXE 起来。

## 5. M3：面板

| ID | 任务 | 依赖 |
|---|---|---|
| M3-T1 | 确认 <BR><BR>DcpkyBiasCon2=0x3243<BR><BR> 生效（串口打点） | M2 |
| M3-T2 | 确认 429 条序列下发成功（CRI 不超时） | M2 |
| M3-T3 | 无画面：按 PANEL_SPEC §4 的 9 步顺序逐段验证 | M3-T2 |
| M3-T4 | 背光不亮：查 I2C8 是否实例化（<BR><BR>PcdI2cSlaveBuses<BR><BR>） | M2 |
| M3-T5 | 花屏/偏色：查 <BR><BR>OutputMode<BR><BR> 是否 AAAA、DSC 深度是否 8bit | M3-T2 |

## 6. M4 / M5

略写（依赖 M3 结果，现在细化没有意义）。要点：
- ACPI 表能否被 OS 接受（<BR><BR>PcdConfigTableMode<BR><BR> 已修，真机未验）
- eMMC / PCIe / USB 的 OS 侧驱动
- 部署脚本 + 回滚演练

## 7. 并行化：哪些能派子智能体

| 工作 | 适合子智能体 | 理由 |
|---|---|---|
| 文件级差异对照（Linux/U-Boot/EDK2 三方） | ✅ **已验证有效** | 29 轮里 12 个 bug 靠它 |
| 写新驱动 | ✅ 已验证（AdcKeys / Backlight / Panel） | 接口明确 |
| 编译错误修复 | ❌ | 需连续迭代与判断 |
| 真机调试 | ❌ | 需要硬件 |

**派活的正确姿势**（经验）：
1. 给出**已核实的事实清单**（别让子智能体重新推导）
2. 给出**判据**（"EDK2 与 U-Boot 不同 = 移植错误"）
3. 要求**带 file:line 的证据**
4. 要求**分级**（有影响 / 无影响 / 需真机）

## 8. 风险登记册

| 风险 | 概率 | 影响 | 缓解 |
|---|---|---|---|
| 首次编译错误过多（>50） | 高 | 拖一周 | 六个静态校验器已排除机械错误；runbook 列了 8 类 |
| 启动静默无输出 | 中 | 难定位 | 判定图 + FIT 零写入，失败自动回滚 |
| 面板点亮失败 | 中高 | 阻塞 M4 | 已修 12 个显示 bug；PANEL_SPEC 有 9 步逐段验证表 |
| BL31（NOR 里）不支持所需 SCMI/时钟 | 低 | **需改 BL31，违反约束** | 用 U-Boot 已配好的时钟，不依赖 BL31 |
| 想改 U-Boot 的诱惑 | 中 | 违反硬约束 | 已有 boot_fit 路径可用，坚持不动 |
| 无 TPM，Win11 装不上 | 确定 | 只能绕 | 记录为已知限制 |

## 9. 下一步（三件事，按顺序）

1. **M1-T1**：跑 <BR><BR>./tools/run_checks.sh<BR><BR>（任何机器，30 秒）
2. **M1-T2/T3**：找一台装 mono 的机器跑 <BR><BR>stuart_build<BR><BR>
3. 同时可做 **M0-T2**（10bpc dither），这是唯一还可能影响画面的静态项

## 9.5 mu_plus 与 BootShim 路线（第 50 轮新增，对照 Project-Silicium/Mu-Silicium）

触发：用户提出用 USB 虚拟串口（DWC3 gadget，子智能体实现中）替代缺失的串口 TTL；
      同时 Mu-Silicium（Qualcomm/MTK/Nvidia 的 MU 真机项目）的库映射矩阵独立验证了我们的 M1 修复（9/11 同向）。

### mu_plus（Common/Mu @ release/202608）

| 项 | 内容 | 前置 |
|---|---|---|
| P1.1 | 克隆 + PackagesPath 接入（PlatformBuild/CI/runbook） | dwc3-gadget 合入（DSC 文件冲突） |
| P1.2 | 免费升级：MemoryTypeInformationChangeLib→MsCorePkg 真、SecurityLockAuditLib→DebugMessage 变体 | P1.1 |
| P1.3 | DEBUG+RELEASE 构建验证 + 七校验器 | P1.2 |
| P2 | ColorBarDisplayDeviceStateLib（屏显调试 = 『屏幕打印』MU 原生方案，需 GOP 管道） | M3 面板点亮后 |
| P3 | AdvLoggerPkg（日志内存缓冲 → USB CDC 流，与 gadget 绝配） | P1.3 + dwc3-gadget |

### BootShim（Mu-Silicium 的自搬运跳板）

- 语义：bootloader 加载地址 ≠ UEFI 链接基址时，自搬运 FD_SIZE 到 FD_BASE 再跳转；
  可选生成 ARM64 kernel header（供 ABL 按 boot.img 识别）。
| 项 | 内容 |
|---|---|
| B1 | 以 FD_BASE=0x400000/FD_SIZE=0x500000 编译验证 |
| B2 | 归档 tools/bootshim/ + 使用场景文档（U-Boot 无 boot_fit 走 ABL 时；FIT 签名校验风险） |
| B3 | 不接入主链——boot_fit 原生搬运已覆盖（fit.c:216-243） |

### Mu-Silicium 参考价值结论

- 库映射矩阵 9/11 与我们 M1 修复同向（独立验证）；
- 升级选项：MsCorePkg 真 MemoryTypeInfoChange、SecurityLockAudit DebugMessage 变体、自建 OpensslPkg（真 openssl）；
- 屏显调试的 MU 原生方案 = MsGraphicsPkg/ColorBarDisplayDeviceStateLib（对应『屏幕打印』）。

## 10. 变更记录

| 轮次 | 变更 |
|---|---|
| 1 | 初版计划（Phase 0-4） |
| 13 | 定案 D1–D13 |
| 29 | **重写**：改为 M0–M5 阶段制，加入任务表、并行化方案、风险册 |
| 50 | 新增 §9.5：mu_plus 接入路线与 BootShim 备用方案（对照 Mu-Silicium） |
