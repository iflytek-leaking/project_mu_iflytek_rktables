# T30 Pro（SU30 Pro）完整启动链还原

> 证据源：真机串口日志 ×2（bootshim/FIT 两次实测）+ dev board 日志（SPL FIT 结构）+
> vendor U-Boot 源码（rk3588s-uboot，su30pro_defconfig）+ 源码级逐环核对。
> 本文档 = 「为什么不开机」的链路背景权威参照。

## 0. 链路总图（上电 → 我们的固件）

```
┌─────────────────────────────────────────────────────────────────┐
│ SPI NOR（8MB，sfc_nor，BootROM 启动介质）                        │
│  0x00000: idblock（BootROM 头 + DDR TPL + SPL）                  │
│  ???     : u-boot.itb（FIT：atf-1/uboot/fdt/atf-2/atf-3/optee）  │
└─────────────────────────────────────────────────────────────────┘
   ↓ BootROM 读 SPI
① idblock：TPL = DDR 初始化（LPDDR4X 2112MHz，12GB = 4×3GB）
   ↓ SPL 从 SPI 加载 FIT（真机 dev board 日志解码加载地址）
② FIT 各节点加载：
     atf-1 (BL31)  → 0x00040000
     uboot (BL33)  → 0x00200000
     fdt           → 0x00340f78（随构建变）
     atf-2         → 0xff100000（SRAM）
     atf-3         → 0x000f0000
     optee (BL32)  → 0x08400000
   ↓ Verified-boot: 0（SHA256 校验过，未强制签名）
③ ATF BL31 v2.3-828（厂商定制 derrick.huang）：
   GICv3/PSCI 初始化 → OP-TEE 初始化（BL32）→ EL3 exit
   → Entry point 0x00200000, SPSR 0x3c9（EL2h，DAIF 全屏蔽）
   ↓
④ U-Boot 2017.09（T30PROFBBBS48 构建）：
   重定位至 0xeb434000 区 → boot mode 检测 → 充电动画（非产测态）
   → Exit charge: due to boot mode → Android 启动流
   ↓
⑤ Android 启动流（common/android_bootloader.c）：
   AVB（Vboot=0，UNLOCKED → OK_NOT_SIGNED 放行）
   → boot 分区镜像加载至 kernel_addr_r = 0x400000
   ↓
⑥ 【我们的插入点】boot 分区载荷：
     ✅ rec-*.img（Android boot image v2 + 裸 FV，kernel_addr=0x400000）
     ❌ raw FIT（FDT blob 当代码 → 崩）
     ❌ bootshim combo（重定位 +0x80000 → shim 自覆盖 → 崩）
   ↓
⑦ board_quiesce_devices：kernel_addr_r ≠ ep 时 memmove（ep←0x400000）
⑧ arch_preboot_os：读 ep+10（我们的 FV = 0x00，ZeroVector）→ 2MB 对齐检查
⑨ boot_jump_linux：cleanup（MMU/dcache off）→ 跳 0x400000
   ↓
⑩ 我们的 FV：FV[0] 分支（GenFv 补丁）→ SEC → PEI → DXE → UsbLogDxe…
```

## 1. 各环节证据与状态

### ①-② BootROM → idblock → SPL（vendor 域，不可触碰）

- BootROM 从 SPI NOR 0x0 读 idblock（rksd 格式，tools/rksd.c）
- TPL = 厂商 DDR blob（LPDDR4X 2112MHz 12GB，fwver v1.17 2024/04/12）
- SPL 2017.09-ge4e124926e v1.13（dev board 为 v1.12）
- SPL 从 MMC/SPI 找 FIT：`spl_load_simple_fit` 的 sector 遍历
  （common/spl/spl_fit.c:799：CONFIG_SPL_FIT_IMAGE_MULTIPLE × KB 步进）
- **状态：vendor 域，真机工作正常 ✓（两次实测日志的 U-Boot 前段全通）**

### ③ ATF BL31（厂商定制）

- v2.3-828-g2b5d4e1be derrick.huang（iFlytek 定制 ATF）
- OP-TEE 3.13.0 初始化（BL32 @ 0x8400000）
- EL3 exit → BL33：Entry 0x200000，SPSR 0x3c9（EL2h）
- **对我们的意义**：我们的 FV 若走 BL33 位（SPI FIT 替换路线，未启用），
  入口为 0x400000 时 ATF 按 FIT 声明跳转 ✓（纯数据替换，无校验阻碍——
  dev board 实测 Verified-boot: 0 未强制签名）

### ④-⑤ U-Boot 厂商层（不可触碰，行为已完全解码）

- 重定位：Relocation Offset ed434000（运行于 0xeb434000+ 区）
- 显示栈真机初始化成功：VOP2/DSC/DSI @296.936MHz（与我们的审计时钟一致 ✓）
- 充电动画流程：`not fac mode, enter charger` → `Exit charge: due to boot mode`
- pstore/ramoops：putc_to_ram 写 0x110000 区（persistent_ram_buffer 格式）
  —— Android /sys/fs/pstore 可回读 U-Boot 日志（**无串口诊断回路的根基** ✓）
- HUSB311 PD @I2C6/0x4e：CC 方向检测（CC1 as UFP ✓）
- AVB：Vboot=0，UNLOCKED → OK_NOT_SIGNED 放行（不强制）

### ⑥-⑨ 我们的插入点与交接（已修尽）

- 载荷格式：**必须 Android boot image v2 + 裸 FV @kernel_addr=0x400000**
  （raw FIT = FDT blob 当代码崩 ✓实测；bootshim combo = 重定位自覆盖崩 ✓实测）
- board_quiesce_devices：kernel_addr_r ≠ ep 时 memmove —— 因此
  **kernel_addr 必须 = 0x400000**（= kernel_addr_r = 链接地址，三值一体）
- arch_preboot_os：读 ep+10 判内核代次——我们的 FV byte10 = 0x00（ZeroVector）
  → round_down 分支 → 0x400000 已 2MB 对齐 → 原样跳转 ✓（EDK2 FV 头设计恰好喂饱 vendor 逻辑）
- boot_jump_linux：cleanup（MMU/dcache off）→ 跳 0x400000，x0=FDT（0xa100000，我们不用）
- FV[0] = GenFv 补丁分支（ba2c0014 形态）→ SEC 入口 ✓ 已验证

### ⑩ 我们的固件（SEC → DXE → UsbLogDxe）

- sec-path-audit：§0-§12 全 10 模块，❌=0
  （SEC 入口/PeiBootAction/串口/定时器/内存表+MMU/早期 DXE/控制台组/GIC/Timer/WDT）
- ramoops sink：UEFI 日志追加进 U-Boot 的 persistent_ram_buffer
  → 固件任何阶段挂死，Android pstore 均可回读日志 ✓（诊断闭环）
- 面板/显示：时序与调用顺序已对齐 vendor（_prepare 单脉冲、Prepare 前置）
- **剩余未知 = 运行时行为**（面板唤醒/信号质量），须真机日志

## 2. 失败模式史（三次真机实测）

| # | 载荷 | kernel_addr | 结果 | 根因（源码级） |
|---|---|---|---|---|
| 1 | bootshim combo | 0x480000 | 重定位 + 跳进 ANDROID! 头 → 崩 | quiesce memmove 把镜像头搬到 ep；头字节非指令 ✓已解码 |
| 2 | raw FIT | 0x400000 | 零重定位，跳进 FDT magic → 崩 | FIT = FDT blob（数据）非代码 ✓已解码 |
| 3 | rec-*.img | 0x400000 | 全静默（c1d1690 版） | 死因未定——当时无 ramoops sink 零痕迹；
|   |  |  |  | 当前镜像已接 sink，重测即有观测 |

## 3. 诊断回路（无串口设备的完整可观测性）

```
刷 rec-*.img → 启动 → （任何结果）→ 回 Android
  → cat /sys/fs/pstore/console-ramoops
  → U-Boot 日志 + 我们的 UEFI 日志（ramoops sink 追加）连续可读
```

- ramoops 区：0x110000-0x1F0000（896KB，DTS ramoops@110000）
- 我们的内存表已显式映射该区（UNCACHED，649c36a）
- U-Boot 的 persistent_ram_buffer 格式：sig=DBGC + start/size 游标 + data
- 我们的 sink 按同格式追加（容量 0x7F00 封顶，防越区）

## 4. 未决项

- rec 镜像（649c36a+ 版，带 ramoops sink）的真机重测结果
- 若 pstore 出现 UEFI 行：按日志定位挂点
- 若 pstore 仅 U-Boot 行：死点在 SEC/PEI/早期 DXE（sec-path 审计区间收窄）
- 若 pstore 全空：U-Boot 层异常（AVB/加载——发 pstore 读取方式细节）
