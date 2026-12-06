# 执行清单（可勾选）

> 计划见 <BR><BR>docs/PLAN.md<BR><BR>（顺序与理由）。本文件只列**动作**，从当前状态往下做。

## M1 · 编译（无硬件也能做，最高优先）

- [ ] **1.1** 任何机器上跑 <BR><BR>./tools/run_checks.sh<BR><BR>，六项全绿（30 秒）
- [ ] **1.2** 准备构建机：x86_64 Linux，或 aarch64 + <BR><BR>mono-runtime<BR><BR>
- [ ] **1.3** <BR><BR>apt install mono-runtime ca-certificates-mono acpica-tools device-tree-compiler python3-venv<BR><BR>
- [ ] **1.4** 拉 <BR><BR>mu_basecore<BR><BR> / <BR><BR>mu_plus<BR><BR>（release/202608），与仓库同级
- [ ] **1.5** <BR><BR>export PACKAGES_PATH=$PWD:$PWD/../mu_basecore:$PWD/../mu_plus<BR><BR>
- [ ] **1.6** <BR><BR>stuart_setup<BR><BR> → <BR><BR>stuart_update<BR><BR>
- [ ] **1.7** <BR><BR>stuart_build -c Platforms/Rk3588Pkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC5<BR><BR>
- [ ] **1.8** 第一个错误按 <BR><BR>docs/BUILD_RUNBOOK.md<BR><BR> §5 的 8 条对照
- [ ] **1.9** 循环修到通过，**每条错误记进 §M1 日志**
- [ ] **1.10** 确认 <BR><BR>FV/BL33_AP_UEFI.Fv<BR><BR> 大小 ≤ 0x500000
- [ ] **1.11** <BR><BR>tools/make_fit.sh<BR><BR> 打 FIT，<BR><BR>mkimage<BR><BR> 成功

### M1 日志（每修一个错误记一行）

| # | 错误信息 | 原因 | 修法 |
|---|---|---|---|
| | | | |

## M0 遗留 · 无硬件可做

- [ ] **2.1** 【高】VOP2 10bpc dither：补 <BR><BR>DITHER_DOWN_MODE<BR><BR>，pre_dither 按 <BR><BR>OutputMode<BR><BR>
      依据：tri-vop2 #6；U-Boot <BR><BR>rockchip_vop2.c:3374-3416<BR><BR>
- [ ] **2.2** 【中】VOP2 per-window AXI id
      依据：U-Boot <BR><BR>:3734-3753<BR><BR>，Linux <BR><BR>:5010-5027<BR><BR>
- [ ] **2.3** 【中】筛 <BR><BR>check_unused_symbols.py<BR><BR> 报的 564 条零引用，挑出"本该接上"的
- [ ] **2.4** 【低】<BR><BR>DSP_BG<BR><BR> 写 Val（仅 YUV overlay）
- [ ] **2.5** 【低】隔行 <BR><BR>VActEndF1<BR><BR> 用 VDisplay

## M2 · 启动（需要真机 + 串口）

- [ ] **3.1** 串口接好：1500000 8N1，先确认能看到 U-Boot 自己的输出
- [ ] **3.2** <BR><BR>fastboot boot out/edk2.fit<BR><BR>（**不写任何分区**）
- [ ] **3.3** 抓 3 秒日志
- [ ] **3.4** 对照 <BR><BR>docs/BRINGUP_M1.md<BR><BR> 判定图：
      - 有 <BR><BR>UEFI firmware (version ...)<BR><BR> → M2 达成
      - 完全静默 → 查 FIT 是否是 <BR><BR>boot_fit<BR><BR> 认的格式 / load 地址
      - 有 U-Boot 输出但跳过去后死 → 查 PeilessSec 契约

## M3 · 面板（M2 之后）

- [ ] **4.1** 串口找 <BR><BR>NT36532E prepared<BR><BR>
- [ ] **4.2** 找 <BR><BR>found I2C master for bus 8<BR><BR>（背光）
- [ ] **4.3** 找 DSC / lane rate 打印，核对 1.2 Gbps
- [ ] **4.4** 无画面 → <BR><BR>docs/PANEL_SPEC.md<BR><BR> §4 九步逐段验证
- [ ] **4.5** 有画面但偏色 → 查 <BR><BR>OutputMode=AAAA<BR><BR> 与 DSC 深度 8bit

## 阻断项（需要外部资源）

| 需要什么 | 卡住什么 |
|---|---|
| 一台装 mono 的机器 | 整个 M1 |
| 真机 + 串口 | M2 及之后 |
| 面板 datasheet（VSP/VSN 上电顺序） | M3 的确定性 |

## 变更记录

| 日期轮次 | 变更 |
|---|---|
| 29 | 建立本清单 |
