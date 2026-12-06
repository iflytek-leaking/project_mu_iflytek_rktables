# 背光 DXE 驱动（KTZ8868 / SU30 Pro v11）

日期：2026-12-06
范围：`Platforms/Rk3588Pkg/Device/iflytek-su30pro/Drivers/BacklightDxe/`
状态：代码与集成完成，静态检查全绿；**未上机验证**（本机无法编译/烧写）。

## 1. 交付物

| 文件 | 说明 |
|---|---|
| `Drivers/BacklightDxe/BacklightDxe.inf` | DXE_DRIVER，depex = `gRockchipPlatformConfigAppliedProtocolGuid` |
| `Drivers/BacklightDxe/BacklightDxe.c` | 初始化序列 + PWM 亮度协议实现 |
| `Drivers/BacklightDxe/BacklightDxe.h` | `IFLYTEK_BACKLIGHT_PROTOCOL`（GUID + `SetBrightness/GetBrightness`） |
| `DXE.dsc.inc` | 注册进 `[Components.common]` |
| `Board.fdf.inc` | `INF` 进 FV.FvMain |
| `PcdsFixedAtBuild.dsc.inc` | I2C 从机表新增 `0x11 @ bus 8`（**必需**，见 3.2） |

## 2. 硬件事实（均已对照源码核实）

| 项目 | 值 | 来源 |
|---|---|---|
| 背光升压 | KTZ8868，I2C8，0x11 | v11.dtsi `ktz8868@11` |
| 调光 | PWM6，`<&pwm6 0 25000 0>`（40 kHz） | v11.dtsi `backlight` |
| 背光使能 | GPIO1_A1，ACTIVE_HIGH | `backlight.enable-gpios` |
| 3.3 V 供电使能 | GPIO3_PC5（vcc3v3_ktz8868），ACTIVE_HIGH | `regulator-fixed` 节点 |
| 面板电源 | VSP_EN=GPIO0_PC3、VSN_EN=GPIO3_PC6，均 ACTIVE_HIGH | `outp0/outn0 enable-gpios` |
| 初始化序列 | 0x0C/0x0D/0x0E/0x09/0x02/0x03/0x08/0x11/0x15/0x01，0x01 最后 | `drivers/regulator/ktz8868-regulator.c` `ktz8868_en_default_reg[]` |
| PWM 编号 | pwm6 = ControllerID 1 / ChannelID 2（0xfebd0020） | PWMLib.h 基址表 + DTS |
| I2C8 引脚 | GPIO1_D6/D7，func 9（i2c8m2_xfer） | rk3588s-pinctrl.dtsi:1105 |
| PWM6 引脚 | GPIO4_C1，func 11（pwm6m1_pins） | rk3588s-pinctrl.dtsi:2141 |

## 3. 设计要点

### 3.1 上电顺序（严格按需求）

```
GPIO3_PC5=1 → MicroSecondDelay(15000)
  → I2C 写 10 条寄存器（0x01 最后）
  → VSP_EN=1 → VSN_EN=1
  → PWM 25 us / 50% → RkPwmSetConfig + RkPwmEnable
  → BL_EN=1
```

- 寄存器写是"每条一个 2 字节事务"（reg, value），不是 20 字节连写：地址不连续，
  且 0x01 必须最后写。
- 供电延时取 15 ms（要求 ≥10 ms），给负载开关斜坡留余量。
- 所有使能脚都是"先写数据寄存器、再切输出方向"，避免输入→输出切换时打出低脉冲
  （GpioPinWrite 直接写 SWPORT_DR，不需要先设成输出）。

### 3.2 I2C 总线定位与时序

- **必须先在 PCD 里声明 bus 8**：`I2cDxe` 只为 `PcdI2cSlaveBuses` 中出现过的总线
  调用 `I2cInitialiseController()`。原来表里只有 `0x51 @ 6`（RTC），
  所以 bus 8 根本不存在 `EFI_I2C_MASTER_PROTOCOL`。本次改成：
  ```
  PcdI2cSlaveAddresses            | { 0x51, 0x11 }
  PcdI2cSlaveBuses                | { 6, 8 }
  PcdI2cSlaveBusesRuntimeSupport  | { TRUE, FALSE }
  ```
  （KTZ8868 只在 Boot Services 使用，不需要 runtime。）
- **不用设备路径猜总线**：I2cDxe 在同一个 handle 上还装了
  `gRockchipI2cMasterProtocolGuid`，其 `ROCKCHIP_I2C_MASTER_PROTOCOL.Bus` 就是
  DTS 总线号。驱动遍历 master handle，`Bus == 8` 才算命中，再取同 handle 的
  `EFI_I2C_MASTER_PROTOCOL`（做法与 `Rtc8563PlatformDxe` 一致）。
- **不假设 I2cDxe 已经跑过**：本驱动 depex 只有
  `gRockchipPlatformConfigAppliedProtocolGuid`，而 I2cDxe 的 depex 是 `TRUE`，
  派发顺序没有保证。因此入口只注册
  `gRockchipI2cMasterProtocolGuid` 的 protocol notify（`CreateEvent` +
  `RegisterProtocolNotify`），在回调里完成初始化并安装亮度协议。
  若 bus 8 尚未出现，事件保持注册；一旦出现即初始化。初始化失败或成功后关闭事件，
  避免重复执行有破坏性的上电序列。

### 3.3 引脚复用（驱动自己补）

- `Rk3588PlatformLib::I2cIomux()` 的 switch 只有 case 0–7（其中 1/5 是空分支），**没有 bus 8**；
- DXE 里也没有任何地方配 `pwm6m1`（RK3588Dxe 只管 I2S/HDMI 等）。

所以驱动在初始化开头把两处 pinmux 显式配好（与 DTS 完全一致、可重复执行）：

    GpioPinSetFunction (1, GPIO_PIN_PD6, 9);   // i2c8_scl_m2
    GpioPinSetFunction (1, GPIO_PIN_PD7, 9);   // i2c8_sda_m2
    GpioPinSetFunction (4, GPIO_PIN_PC1, 11);  // pwm6_m1

这是有意的选择：不改共享的 `RockchipPlatformLib.c`，把板级差异收敛在驱动内；
将来若别的驱动也要用 I2C8，再把 case 8 移到 platform lib。

注意 GPIO4_C1 与 `hdmim0_tx0_cec`（`HdmiTxIomux(0)`，func 5）是同一个引脚。
本板 `PcdDisplayConnectors` 只有 MIPI0/MIPI1、HDMI 不启用，且驱动在 RK3588Dxe
之后才跑，所以 PWM6 的 func 11 最终生效；若以后要开 HDMI，需要重新分配引脚。

### 3.4 PWM 极性与编号

- `PWM_DATA.ControllerID = 1`（0xfebd0000 寄存器组），`ChannelID = 2`
  → 0xfebd0020，与 DTS `pwm6` 一致。
- `Polarity = FALSE`：对应 DTS 第 4 个 cell = 0（PWM_POLARITY_NORMAL），
  也与 `RkPwmSetConfig` 内部的 `PWM_DUTY_POSTIVE | PWM_INACTIVE_NEGATIVE`
  分支一致 —— 输出高电平时间 = `DutyNs`。U-Boot 的 `rk_pwm_set_invert(false)`
  走的是同一组位，可交叉印证。
- 时钟换算：`PeriodCycle = 24 MHz * 25000 ns / 1e9 = 600`，正好 40 kHz。

### 3.5 亮度协议

`BacklightDxe.h` 定义板级私有协议（GUID 未进 DEC，因此 INF 的 `[Protocols]` 不列它）：

    IFLYTEK_BACKLIGHT_PROTOCOL_GUID
      { 0x6f0d3c1a, 0x2b8e, 0x4c57, { 0x9a,0x41,0x5e,0xd2,0x1c,0x7b,0x03,0x8f } }

    SetBrightness(UINT8 Percent)  // 0..100，>100 → EFI_INVALID_PARAMETER
    GetBrightness(UINT8 *Percent) // 回读上次值，初值 50

内部换算与需求一致：

    DutyNs = Percent * 25000 / 100;   // 50 → 12500；100 → 25000；0 → 0
    RkPwmSetConfig(&mBacklightPwm);

只重配 PWM，不动 KTZ8868 寄存器：0% 占空比让调光脚恒低，LED 电流自然关断，
也避免把 0x01 的使能状态改坏。`RkPwmSetConfig` 保留 `PWM_EN` 位，所以不需要
每次再 `RkPwmEnable`（初始化时调用一次）。

### 3.6 容错

- 任一 I2C 写失败：`DEBUG_ERROR` 打印寄存器/值/状态，**立即返回**，不打开
  VSP/VSN、PWM、BL_EN。10 条寄存器是逐条写的，所以失败位置会精确打印
  （`step n/10 (reg 0xXX)`）。
- 不关断 3.3 V：该轨可能已被 U-Boot 打开、且关断对重试没有帮助；注释中写明。
- 没有死循环等待：所有等待只有固定的 `MicroSecondDelay(15000)`；I2C 层自带
  100 ms 超时（I2cDxe 的 `I2C_TRANSFER_TIMEOUT`）。
- 找不到 bus 8 时打 `DEBUG_WARN`：提示检查 PcdI2cSlaveBuses，这是"屏幕不亮"
  的第一排查点。

## 4. 亮度换算说明

PWM 周期 25000 ns；24 MHz 计数器下 1 个周期 = 600 个计数。整数换算
`cycles = 24e6 * DutyNs / 1e9`，列表如下：

| Percent | DutyNs | 计数值 | 占周期 |
|---:|---:|---:|---:|
| 0 | 0 | 0 | 0 % |
| 1 | 250 | 6 | 1 % |
| 5 | 1250 | 30 | 5 % |
| 10 | 2500 | 60 | 10 % |
| 20 | 5000 | 120 | 20 % |
| 25 | 6250 | 150 | 25 % |
| 30 | 7500 | 180 | 30 % |
| 40 | 10000 | 240 | 40 % |
| **50（默认）** | **12500** | **300** | **50 %** |
| 60 | 15000 | 360 | 60 % |
| 75 | 18750 | 450 | 75 % |
| 80 | 20000 | 480 | 80 % |
| 90 | 22500 | 540 | 90 % |
| 100 | 25000 | 600 | 100 % |

注意：

1. 这是**线性占空比**接口，不是感知亮度。LED 亮度≈占空比，人眼感知≈亮度的
   1/2.2 次方，所以 50% 占空比看起来约 73% 亮。若后续要做 UI 亮度条，建议在
   消费端做 gamma 或在驱动里加查找表。
2. 内核 `pwm-backlight` 的 `brightness-levels` 有 256 项、
   `default-brightness-level = 200`，即默认约 78% 占空比。本驱动默认 50%
   比 Linux 启动时暗，属于有意保守取值（首次点屏避免过亮/过流）。
3. 100% 时 `DutyNs == PeriodNs`；RK PWM 在该边界输出恒高，属于正常用法。

## 5. 集成改动

- `DXE.dsc.inc`：`[Components.common]` 增加 `BacklightDxe.inf`，并把
  "TODO(M3): 背光 ktz8868 / 面板 DSI" 改成只剩面板 DSI。
- `Board.fdf.inc`：`INF .../BacklightDxe.inf`（进 FV.FvMain）。
- `PcdsFixedAtBuild.dsc.inc`：I2C 从机表加 `0x11 @ 8`（见 3.2）。
- 未改共享 `Silicon/` 代码，未改 `RockchipPlatformLib.c`。

## 6. 未验证项与风险

按影响从大到小：

1. **完全未上机**：本机是 aarch64、缺 mono，没有做 EDK2 构建，更没有烧录。
   只做了 4 个静态检查 + 一次宿主 `gcc -fsyntax-only`（用按 EDK2 声明写的
   stub 头文件）语法核对。
2. **I2C8 控制器时钟**：DXE 里没有任何代码 ungate `CLK_I2C8_GATE`（全仓库搜不到
   I2C 的 gate 操作）。这里依赖 BL31/U-Boot 交班时已打开（U-Boot 有 ktz8868 的
   pmic/regulator 驱动，很可能用过 i2c8）。若上机 I2C 全部 NACK，先查这一点，
   其次查 `I2cIomux`。
3. **PWM1 控制器时钟**同理：依赖 U-Boot 已 ungate `CLK_PWM1_GATE`；DXE 无 gate 代码。
4. **PWM 极性**：`Polarity=FALSE` 是依据 DTS flags=0 + RkPwmSetConfig/U-Boot
   `rk_pwm_set_invert` 的位定义推出来的，没有示波器确认。若上机发现"50% 时
   最暗、0% 最亮"，把 `mBacklightPwm.Polarity` 改成 `TRUE` 即可（单点改动）。
5. **KTZ8868 初始化时序**：15 ms 供电延时、VSP/VSN 与 PWM 之间没有额外延时。
   原厂 regulator 驱动里 `msleep(10)` 是被注释掉的，`enable_time` 为 1 ms；
   若出现闪屏/花屏，可在 VSP/VSN 之后加 10–20 ms 再开 PWM（需求顺序不变）。
6. **0x01 早于 PWM 生效**：按需求顺序，0x01 在 PWM 配置之前写入。此时 BL_EN 仍为低，
   面板不亮，理论上不会闪；但若 KTZ8868 的 0x01 会立刻抬升 LED 电流而 PWM 脚
   仍是 U-Boot 遗留波形，可能有极短亮斑。未实测。
7. **亮度曲线**：线性占空比，未做 gamma；默认 50% 是否合适需目测。
8. **协议 GUID 未进 DEC**：目前只有 `BacklightDxe.h`。其他模块要消费需要
   直接 include 该头文件（或后续把 GUID 提升到 `Rk3588Pkg.dec` 的 `[Protocols]`）。
9. **没有实现**：ACPI `_BCM/_BQC`（OS 阶段亮度仍由 OS 驱动接管）、
   ExitBootServices 时关背光、Suspend/Resume、亮度渐变、DTS 里 256 级
   `brightness-levels` 的非线性表。
10. **U-Boot 可能已点过背光**：本驱动会重新走完整序列（幂等），但不会先关断，
    所以若 U-Boot 已点亮，中间不会有黑屏；如果要求"UEFI 接管时先灭再亮"，需另加。
11. **GPIO4_C1 复用**：与 HDMI0 CEC 共用（见 3.3）。本板不开 HDMI，暂不冲突。

## 7. 静态检查结果

`tools/run_checks.sh` 是 bash 脚本（`#!/usr/bin/env bash`），不能用 `python3` 执行；
分别用 `bash tools/run_checks.sh` 和逐个 `python3 tools/<check>.py` 跑过，全部通过：

    check_static.py               OK（本地引用 225 个全部存在）
    check_board_pcds.py           OK（0 error, 0 warning）
    check_dsc_fdf_consistency.py  OK（DSC/FDF 各 30 个本地模块，0 error）
    check_libclass.py             OK（45 个库类需求全部有映射）

另外做了一次宿主语法核对（非 EDK2 构建）：

    gcc -fsyntax-only -std=c99 -Wall -Wextra ... BacklightDxe.c   → 无错误、无警告

## 8. 参考

- `kernel-rk3588s/drivers/regulator/ktz8868-regulator.c`（寄存器序列）
- `Silicon/Rockchip/Library/Pcf8563RealTimeClockLib/Pcf8563RealTimeClockLib.c`（EFI_I2C_REQUEST_PACKET 用法）
- `Silicon/Rockchip/Drivers/Rtc8563PlatformDxe/Rtc8563PlatformDxe.c`（按 Bus 字段找 master + notify）
- `Silicon/Rockchip/Include/Library/PWMLib.h` / `Library/PWMLib/PWMLib.c`（控制器编号、极性位）
- `rk3588s-uboot/drivers/pwm/rk_pwm.c`（`set_invert` 位映射交叉印证）
- EDK2 pinned `MdePkg/Include/Protocol/I2cMaster.h` /
  `MdePkg/Include/Pi/PiI2c.h`（request packet 布局）
