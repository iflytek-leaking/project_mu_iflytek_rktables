# 刷写说明（SU30 Pro / T20Pro 通用）

> **设备命名对照**：`T30 Pro` = `SU30 Pro`（同一设备，讯飞学习机 T30 Pro；
> 产物/固件内部名 Rk3588Pkg，artifact 标签 **T30Pro**）。
> `T20Pro` = BestService CTG3.0（artifact 标签 **T20Pro**）。

> 两个入口路径：**FIT**（U-Boot `boot_fit`，推荐）与 **bootshim-*.bin**（ABL/内核头路径，备用）。
> DEBUG 版 = 全量 DEBUG 日志（USB 直播调试用）；RELEASE 版 = 正式版。

## 方式 A：fastboot boot（零写入，最安全，随时可退出）

```bash
fastboot boot uefi-<设备>-<目标>.fit
```

- 不改动任何分区，重启即回 Android。
- 每次进 UEFI 都需要重新执行（调试/体验首选）。
- USB Type-C 同时作为日志口：PC 上 `minicom /dev/ttyACM0` 可看全量 DEBUG。

## 方式 B：塞 recovery 分区（按键可重复进入）

> **必须用 `rec-*.img`，不能塞 raw FIT。**
> vendor U-Boot 的 recovery 引导链（common/android_bootloader.c）只认
> **Android boot image（"ANDROID!" magic）+ AVB 校验**；raw FIT（0xd00dfeed）
> 格式检查过不去，rec 引导直接失败（黑屏，但 Android 正常启动不受影响）。
> `rec-*.img` = Android boot image v2 包裹的 FV，kernel_addr=0x400000。
>
> 前提：**bootloader 已解锁**（AVB 校验错误仅在解锁态被允许）。
> **写入前必须备份 + 核对分区大小**。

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
- bootshim-*.bin 是给 ABL（ABL 只认内核头镜像）场景的备用包，塞 rec 用 **FIT** 不要用 bootshim。
- recovery 分区被占用后 OTA 会失败——回 Android 前先还原备份。
- U-Boot 的 `boot_fit` 若从 rec 地址加载，行为取决于设备 U-Boot 配置；若 rec 启动后无输出，
  回退方式 A 并反馈日志。
