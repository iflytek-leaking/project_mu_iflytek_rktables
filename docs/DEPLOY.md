# 部署与测试（两条路径）

## 路径 A —— 零写入测试（推荐先做）

**已核实：这棵 U-Boot 支持 `fastboot boot`。**

`drivers/usb/gadget/f_fastboot.c:1714-1732`：

```c
static void do_bootm_on_complete(...)
{
    sprintf(boot_addr_start, "0x%lx", (long)CONFIG_FASTBOOT_BUF_ADDR);
    do_bootm(NULL, 0, 2, bootm_args);      // bootm <addr>
}
static void cb_boot(...) { ... }
```

而 `cmd/bootfit.c:56` 注释写明：**`bootm <fit_addr>` → `do_bootm()` → `board_do_bootm()` → `boot_fit <fit_addr>`**。
所以 `fastboot boot edk2.fit` 等价于让 U-Boot 走 `boot_fit` 路径，且**全程不写任何分区**。

```bash
# 1. 进 U-Boot 的 fastboot
adb reboot bootloader          # 或按住组合键进 loader

# 2. 直接把 FIT 喂进去跑（不落盘）
fastboot boot edk2.fit

# 3. 观察串口（1500000 8N1）是否出现 UEFI banner
```

- `CONFIG_FASTBOOT_BUF_ADDR = 0xc00800`、`SIZE = 0x07000000`（112 MB），装 5 MB FV + dtb 绰绰有余
- 失败时 `do_bootm_on_complete` 会 `do_reset()`，设备重启回 Android —— **无副作用**

> 这条路径完全满足"不改 U-Boot、不碰 SPI NOR、Android GPT 不变"。

## 路径 B —— 持久化（验证通过后再做）

把 FIT 写进 eMMC 的 `boot` 分区（GPT 不变，只换内容）：

```bash
adb root
adb shell "dd if=/dev/block/by-name/boot of=/data/local/tmp/boot.orig.img"   # 先备份
adb push edk2.fit /data/local/tmp/
adb shell "dd if=/data/local/tmp/edk2.fit of=/dev/block/by-name/boot"
adb reboot
```

启动流程：`boot_android` 读到非 Android 镜像 → 失败 → 分号继续 → `boot_fit` 读到 FIT → `bootm` → EDK2。

回滚：把 `boot.orig.img` dd 回去。

## 注意

- 两条路径都要求 **FV 按 0x00400000 编译**（`fit_image_fixup_alloc` 会覆盖 FIT 里的 load）
- 串口波特率 1500000，这是最快的成功判据

