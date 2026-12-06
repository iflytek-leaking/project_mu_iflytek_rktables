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
