```
# BL33 交接契约（已核实，非推测）

## 1. boot_fit 把 FV 放到 0x400000

rk3588s-uboot/arch/arm/mach-rockchip/fit.c:216-243：

```c
addr = env_get_ulong(addr_name, 16, 0);            // kernel_addr_r
fix_image_set_addr(fit, prop_name, load, addr);    // 强制改写 load/entry
sysmem_alloc_base(mem, addr, ALIGN(size, RK_BLK_SIZE));
```

kernel_addr_r = 0x00400000（include/configs/rk3588_common.h:66）
因此 **FV 落点是 0x00400000**，不是 edk2-rk3588 默认的 0x00200000。

## 2. bootm 的寄存器状态

rk3588s-uboot/arch/arm/lib/bootm.c:394-417：

```c
announce_and_cleanup(images, fake);        // 调 cleanup_before_linux()
armv8_switch_to_el2((u64)images->ft_addr, 0, 0, es_flag,
                    images->ep, ES_TO_AARCH64);
```

- cleanup_before_linux() 调 dcache_disable()，清 SCTLR_EL1.CR_M（MMU 关）
- armv8_switch_to_el2_m 把 SCTLR_EL2 设成 MMU/DCACHE/ICACHE 全关
- 寄存器约定（arch/arm/include/asm/macro.h:164）：64-bit OS 时 x0 即 FDT 物理地址

| 寄存器 | 值 |
|---|---|
| x0 | FDT 地址 |
| x1 / x2 | 0 |
| x3 | es_flag = 1 |
| EL | EL2 |
| MMU / cache / 中断 | 关闭 |

## 3. PeilessSec 实际读什么

edk2/ArmPlatformPkg/PeilessSec/AArch64/ModuleEntryPoint.S：

```asm
MOV64 (x4, 0x14a0fb10b)   ; Firmware Handoff TransferList 签名
cmp   x1, x4
b.ne  _SkipTransferList
cbnz  x2, _SkipTransferList
msr   TPIDRRO_EL0, x3
_SkipTransferList:
  bl  ASM_PFX(ArmPlatformPeiBootAction)   ; RK3588 里是空函数（只有 ret）
  ...
  sub  x0, x1, x3          ; x0 在此被覆盖
  blr x4                   ; CEntryPoint(x0=UefiMem, x1=Stacks, x2=TL)
```

- **x0 全程未被当作 DTB 使用**
- 平台 DT 编译进固件（DeviceTree/Vendor.inf 的 BIN|...dtb）
- ArchInitialize() 在 EL2 时写 HCR_TGE，明确按 EL2 设计

## 4. MU 用同一个 SEC

mu_tiano_platforms/Platforms/QemuArmVirtPkg/QemuArmVirtPkg.dsc:907：
```
ArmPlatformPkg/PeilessSec/PeilessSec.inf {
```

## 6. 地址契约核对（第 32 轮补充）

三方必须一致，已逐项核对：

| 项 | 值 | 来源 |
|---|---|---|
| U-Boot <BR><BR>kernel_addr_r<BR><BR> | <BR><BR>0x00400000<BR><BR> | <BR><BR>rk3588_common.h:22<BR><BR> |
| FDF <BR><BR>BaseAddress<BR><BR> | <BR><BR>0x00400000<BR><BR> | <BR><BR>Rk3588Pkg.fdf:26<BR><BR>（同时给 <BR><BR>PcdFdBaseAddress<BR><BR> 赋值） |
| FV 在 FD 内偏移 / 大小 | <BR><BR>0x00000000<BR><BR> / <BR><BR>0x00500000<BR><BR> | <BR><BR>Rk3588Pkg.fdf:50<BR><BR> |
| <BR><BR>PcdFvBaseAddress<BR><BR> | 由 FDF 的 <BR><BR>PcdOffsetCName|PcdSizeCName<BR><BR> 布局**自动生成** = <BR><BR>0x400000<BR><BR> | 无需在 DSC 重复定义 |
| FIT <BR><BR>load<BR><BR> / <BR><BR>entry<BR><BR> | <BR><BR>0x00400000<BR><BR> | <BR><BR>tools/edk2_bl33.its:23-24<BR><BR> |

### NV 变量区（易失，见 D4）

| 项 | 值 |
|---|---|
| 位置 | FD 偏移 <BR><BR>0x500000<BR><BR> → 绝对 <BR><BR>0x00900000<BR><BR> |
| 大小 | 变量 64K + FTW working 64K + FTW spare 64K |
| 谁初始化 | <BR><BR>RkFvbDxe<BR><BR> 自己写头并格式化（<BR><BR>RkFvbDxe.c:150<BR><BR> 起） |
| 依赖 | depex 只有 <BR><BR>gEfiResetNotificationProtocolGuid<BR><BR>，**不依赖 NorFlashDxe** |

> ⚠️ FIT 只加载 5 MB 的 FV（<BR><BR>0x400000<BR><BR>–<BR><BR>0x900000<BR><BR>），**NV 区不在加载范围内**。
> 首次启动时那片 RAM 是任意内容，靠 RkFvbDxe 重新格式化才可用 ——
> 这意味着变量只在单次开机内有效，掉电即失，与 D4 的取舍一致。

## 5. 结论

| 要求 | bootm 提供 | 结论 |
|---|---|---|
| x0 = DTB | 有（EDK2 不读） | 无害 |
| x1 非 TL 签名 | x1 = 0 | 走 _SkipTransferList |
| EL2 / MMU 关 / cache 关 / 中断关 | 均满足 | OK |
