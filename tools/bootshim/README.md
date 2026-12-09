# BootShim（备用启动跳板）

来源：Project-Silicium/Mu-Silicium 的 BootShim/（BSD-2-Clause-Patent）。
**本仓库当前链条不需要它**——U-Boot 的 `boot_fit` 原生把 kernel 节点搬到
`kernel_addr_r = 0x00400000`（fit.c:216-243，我们的 FV 就按这个地址链接）。
归档于此作为**备用出口**。

## 它解决什么问题

当引导器把镜像加载到的地址 ≠ UEFI 链接基址（FD_BASE）时：

    _Head:   x1 = 载荷地址 → b _Start
    _Start:  载荷已在 FD_BASE？ → 直接跳
             否则按 16 字节把 FD_SIZE 自搬运到 FD_BASE → br 进 UEFI

可选 `REQUIRES_KERNEL_HEADER=1` 在镜像头部生成标准 **ARM64 kernel header**
（"ARM\x64" 魔数 + Text Offset/Size），供按 boot.img 加载内核的引导器
（高通 ABL 等）识别。

## 何时需要

| 场景 | 是否需要 |
|---|---|
| 本板：U-Boot `boot_fit` + FIT | **不需要**（boot_fit 自带搬运） |
| 设备 U-Boot 无 boot_fit，只能走 Android boot.img / ABL | 需要（kernel-header 变体） |
| FIT 签名校验开启导致 boot_fit 被拒、转走 ABL 路径 | 需要 |

## 构建

```bash
# 本机 aarch64 原生 gcc（无需 clang）：
aarch64-linux-gnu-gcc -c BootShim.S -o BootShim.elf \
    -DFD_BASE=0x00400000 -DFD_SIZE=0x00600000 -DREQUIRES_KERNEL_HEADER=1
aarch64-linux-gnu-objcopy -O binary BootShim.elf BootShim.bin
```

`FD_SIZE` = 引导器加载的**完整镜像**大小（本仓库 FD = FV 0x500000 + NV 0x100000
= 0x600000；若引导器只加载 FV 则用 0x500000）。

## 与本仓库的部署路径对比

| | 本仓库主链 | ABL + BootShim |
|---|---|---|
| 载体 | FIT（boot_fit 识别） | boot.img（ABL 识别） |
| 搬运 | boot_fit 强制 kernel_addr_r | BootShim 自搬运 |
| 校验 | U-Boot FIT 签名（若开）| ABL verified boot（若开） |

## 风险提示（M2 判定表补充）

若 `fastboot boot edk2.fit` 被拒/直接重启回 Android，第一查：
U-Boot 是否开启 `CONFIG_FIT_SIGNATURE`（未签名 FIT 会被拒）。
该情形的 workaround 之一就是走 ABL + BootShim 路径。
