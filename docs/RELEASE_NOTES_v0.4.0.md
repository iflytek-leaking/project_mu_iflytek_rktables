# UEFI v0.4.0 — T30Pro / T20Pro (RK3588S)

双设备全量固件。本版本 = 启动链静态还原 + 三轮真机崩溃归因修复后的首次完整发布。

## 产物说明（每个设备 × DEBUG/RELEASE）

| 文件 | 路线 | 用法 |
|---|---|---|
| `uefi-*.fit` | fastboot boot（零写入） | `fastboot boot uefi-*.fit` |
| `bootshim-part-*.img` | **boot 分区 dd（主路线）** | `dd if=bootshim-part-*.img of=/dev/block/by-name/boot` |
| `rec-*.img` | boot/recovery 分区 dd（等价最简，无 NV 预置） | 同上 |

## 蹦床 bootshim（本版核心）

- Android 启动流会把 kernel 载荷重定位——旧 shim 的自拷贝在源/目标重叠时自毁（真机崩溃实录）
- 本版：拷贝循环先复制到远端暂存址（TRAMP_BASE=0x10000000）再执行——任意加载地址存活
- 文字池落位修正（.ltorg）、残留擦除（高加载护栏）

## 修复清单

- 面板时序与调用顺序对齐 vendor（EN 单脉冲、Prepare 前置、DSC 3024x2016@120）
- CRU 门控 TRM 级验证（VOP/DSIHOST/DCPHY/USB3OTG）
- USB 链路：复位协议、refclk 表、SPL/PLL 序列对齐 vendor
- T20Pro：RK3588S 基线修正、内存重叠修复、eDP 参数
- ramoops 诊断回路：UEFI 日志接入 Android pstore（无串口设备全链可观测）

## 刷写前必读

1. **备份 boot 分区**：`dd if=/dev/block/by-name/boot of=/sdcard/boot-backup.img`
2. 核对分区大小 ≥ 镜像大小
3. bootloader 已解锁
4. 失败后：暖重启（保留 RAM）→ recovery/Android → `/sys/fs/pstore/console-ramoops` 读日志

详见仓库 `docs/FLASHING.md` 与 `docs/BOOT_CHAIN.md`。
