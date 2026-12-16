# 刷写说明（SU30 Pro / T20Pro 通用）

> **设备命名对照**：`T30 Pro` = `SU30 Pro`（同一设备，讯飞学习机 T30 Pro；
> 产物/固件内部名 Rk3588Pkg，artifact 标签 **T30Pro**）。
> `T20Pro` = BestService CTG3.0（artifact 标签 **T20Pro**）。

> 三个产物：**uefi-*.fit**（FIT，fastboot boot / boot_fit 用）、**rec-*.img**（Android boot image，塞 recovery/boot 分区用）、
> **bootshim-*.bin**（ABL 专用，塞分区会崩——见方式 B 警告）。
> DEBUG 版 = 全量 DEBUG 日志（USB 直播调试用）；RELEASE 版 = 正式版。

## 方式 A：fastboot boot（零写入，最安全，随时可退出）

```bash
fastboot boot uefi-<设备>-<目标>.fit
```

- 不改动任何分区，重启即回 Android。
- 每次进 UEFI 都需要重新执行（调试/体验首选）。
- USB Type-C 同时作为日志口：PC 上 `minicom /dev/ttyACM0` 可看全量 DEBUG。

## 方式 B：塞 boot 分区（主路线，按键/开机自动进 UEFI）

> **用 `bootshim-part-*.img`**（Android boot image v2：ARM64 头 + 蹦床 shim + FV + NV，
> kernel_addr=0x400000 = kernel_addr_r = 零重定位，FV 原位运行）。
>
> 蹦床 shim 经两轮真机崩溃归因后重生：
> v1 崩于 Android 重定位后自拷贝自覆盖 → 蹦床把拷贝循环移出重叠区修复 ✓
> 文字池落位 .ltorg 修复 ✓ 残留擦除 ✓（详见 git log bootshim 系列）
>
> ~~rec-*.img~~（已归档：与 bootshim-part 等价但无 NV 预置）、
> ~~raw FIT 塞分区~~（归档：FDT blob 当代码崩，实测 2026-12-13）。
>
> 前提：**bootloader 已解锁**。**写入前必须备份 + 核对分区大小**。

### ⚠️ 为什么不能用 bootshim-*.bin 塞分区（真机崩溃实录 2026-12-13）

Android 启动流程会把 kernel 从 kernel_addr_r(0x400000) **重定位到 boot image 头里
的 kernel_addr**（board.c:1032 DO RELOCATE）。bootshim combo 被搬到 +0x80000 后，
shim 的自拷贝源落进目标区内部 → 拷贝覆盖 shim 自身代码 → Synchronous Abort
（ESR 0x8a000000，PC=垃圾）。**bootshim 只适用于加载地址远离 0x400000 的
ABL 场景，塞分区一律用 rec-*.img。**

### 实测记录（T30 Pro，boot 分区，kernel_addr=0x480000 的包）
```
Booting IMAGE kernel at 0x00400000 with fdt at 0x0a100000
== DO RELOCATE == Kernel from 0x00400000 to 0x00480000
Starting kernel ...
"Synchronous Abort" handler, esr 0x8a000000   ← shim 自覆盖
```
换 rec-*.img（kernel_addr=0x400000，裸 FV 原位运行，零重定位）即绕过。

```bash
# 设备端（root shell）
REC=/dev/block/by-name/recovery
blockdev --getsize64 $REC                      # ① 分区容量（字节）
dd if=$REC of=/sdcard/recovery-backup.img      # ② 备份原 recovery
ls -l rec-<设备>-<目标>.img                     # ③ 镜像大小必须 ≤ ①
dd if=rec-<设备>-<目标>.img of=$REC            # ④ 写入
sync
adb reboot recovery                            # ⑤ 重启进 rec → UEFI
```

回 Android：UEFI 的 SimpleInit 菜单里选 Android 启动项；或电脑端还原：

```bash
fastboot flash recovery recovery-backup.img
```

### 注意

- 首次建议用 **DEBUG 版**进 rec（日志可见，出问题能定位）。
- boot 分区与 recovery 分区都可用 rec-*.img（同一格式）；boot 分区被占后 OTA 失败——先还原。
- bootshim-*.bin 仅限 ABL 场景（加载地址远离 0x400000 时），塞分区会崩（见上）。
- U-Boot 的 `boot_fit` 若从 rec 地址加载，行为取决于设备 U-Boot 配置；若 rec 启动后无输出，
  回退方式 A 并反馈日志。
