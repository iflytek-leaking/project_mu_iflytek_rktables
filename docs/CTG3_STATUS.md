# CTG3 / T20Pro 移植状态（ctg3-t20pro 分支）

> 本分支在 SU30 Pro 固件基础上新增第二台设备：**T20Pro**（BestService CTG3.0，
> RK3588 非 S）。多设备构建已验证：DEBUG + RELEASE 双变体全绿。

## 与原分支（main）的关系

- 本分支基于 main（aab3e3b）创建，**不修改任何主线构建行为**：
  默认构建（无 RK_DEVICE 变量）仍产出 SU30 Pro 固件，CI workflow 未改动。
- 合并方式：`git merge ctg3-t20pro`（或按需 cherry-pick）。
- 合并后 t30pro 主线 CI 不受影响（workflow 未改；t20pro 构建需显式 RK_DEVICE）。

## 构建命令

```bash
export GCC_AARCH64_PREFIX=/usr/bin/aarch64-linux-gnu-
stuart_build -c Platforms/Rk3588Pkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC \
    TARGET=DEBUG RK_DEVICE=T20Pro
# FV: Build/Rk3588T20Pro/DEBUG_GCC/FV/BL33_AP_UEFI.Fv
```

## T20Pro 硬件参数（来源 ctg3-v1.dts / ctg3.dtsi）

| 项 | 值 | 与 SU30 Pro 对比 |
|---|---|---|
| SoC | RK3588 **非 S** | 平台基线 = RK3588Platform.dsc.inc |
| 面板 | InnoLux P120ZDG-BF4 **eDP**，2160x1440@206MHz，经 edp0@0xFDEC0000 + **hdptxphy0**（Samsung eDP/DP PHY）→ VP2，force-hpd | SU30 = MIPI DSI 双通道 + DSC（管线不同） |
| 面板电源 | vcc3v3_lcd_edp = GPIO1_B1 高有效 | 已在 PwmBacklightDxe 处理 |
| 背光 | **PWM12**（Controller3/Ch0，25us 周期）+ 亮度表 | SU30 = KTZ8868 I2C + PWM6 |
| RTC | HYM8563 @ **I2C2**/0x51 | SU30 在 I2C6 |
| 充电 | sc89890 + sc8551（**同款**） | D9 约束原样适用 |
| ADC 按键 | 阈值与 SU30 **完全相同**（17000/417000 uV） | 零改动复用 |
| SSD | 无（pcie2x1l1 不存在） | ComboPhy2 保持默认关 |
| WiFi | pcie2x1l2 + combphy0_ps | 同 SU30 路径 |
| PMIC | RK806 **dual** | 固件不触碰 |

## 验证状态

| 项 | 状态 |
|---|---|
| DEBUG + RELEASE 构建 | ✅（aarch64 原生） |
| 七校验器 | ✅ 全绿 |
| FIT（ctg3 DTB） | ✅ 5,409,816B，load/entry 0x400000 |
| BootShim 组合包（ABL 路径） | ✅ 5,439,616B |
| **eDP 点亮** | ⏳ 需 T20Pro 真机（AnalogixDpLib 树内首次启用） |
| **USB 日志（/dev/ttyACM0）** | ⏳ 需真机（DWC3 gadget 同款已证） |

## eDP 显示路径（T20Pro 的最大未知项）

AnalogixDpLib（树内首次启用）+ Samsung Hdptx PHY 的 DP 模式。链路：

    VOP2 VP2 → edp0@0xFDEC0000（Analogix eDP）→ hdptxphy0 → InnoLux 面板

- force-hpd 已由 DTS 声明（省掉 HPD 依赖）
- 面板无 init 序列（simple-panel）
- 若点亮失败：按 AnalogixDpLib 的 link-training 日志定位
  （PHY configure → training → DPCD 读写逐段可见）

## 已知差异/注意事项

1. PMIC 为 RK806 **dual**（SU30 是 single）——固件不触碰（D9），仅记录
2. sdmmc（SD 卡）节点存在但未启用（RK_SD_ENABLE=FALSE，先 eMMC）
3. UART2 为 **m1** pinmux（SU30 是 m0）——pinmux 由 U-Boot 配置，驱动无关
