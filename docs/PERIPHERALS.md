# SU30 Pro 外设 → 原厂驱动 → 移植结论

来源：`rk3588s-tablet-su30pro-v11.dtsi`（1965 行）与 `rk3588s-tablet-su30pro-ssd-v11.dts`，
逐个 compatible 反查原厂内核驱动。

> **板级版本：v11**（不是 v12）。两版 diff 仅 4 处：`cps8601` 的 `support-irq-wake`、
> `aw9110.shdn_en` 极性（v11 = `GPIO_ACTIVE_LOW`）、`pwm10` 注释、model/compatible 字符串。
> 全流程以 v11 为准。

**面板是 NT36532E**（Novatek TDDI，显示 + 触摸一体，宏 `CONFIG_LCM_NT36532E_SU30PRO`）：
MIPI DSI 传显示、SPI 传触摸，是同一颗芯片的两条通路。

## 已定位的器件（21 个）

| 器件 | compatible | 原厂驱动 | 子系统 | UEFI 需要？ |
|---|---|---|---|---|
| DSI 面板（NT36532E TDDI） | `simple-panel-dsi` | `panel-simple.c` | DRM | ✅ 必须（唯一显示） |
| 背光 | `pwm-backlight` | `pwm_bl.c` | backlight | ✅ 必须 |
| 背光升压 | `ktz8868` | `ktz8868-regulator.c` | regulator | ✅ 必须（是 regulator，不是 backlight） |
| 触摸（同一颗 NT36532E） | `novatek,NVT-ts-spi` | `nt36xxx.c` | input | ❌ 交给 OS |
| RTC | `haoyu,hym8563` | `rtc-hym8563.c` | rtc | ⚠️ 可选 |
| 按键 | `adc-keys` | `adc-keys.c` | input | ✅ 建议（音量键进 BootManager） |
| 主充电 | `sgm,sgm41542` | `sgm41542_charger.c` | power | ⚠️ 视供电策略 |
| 副充电 | `sc,sc89890` | `sc89890_charger.c` | power | ⚠️ |
| 电池保护 | `sc,sc8551-standalone` | `sc8551_charger.c` | power | ❌ |
| 电量计 | `cellwise,cw221X` | `cw221x_battery.c` | power | ⚠️ 影响低电判定 |
| PD 控制 | `hynetek,husb311` | `tcpci_husb311.c` | typec | ❌ 初期 |
| USB-C 音频开关+OVP | `dioo,dio4480` | `dio4480.c` | typec/mux | ❌（**不是稳压器**） |
| 充电管理 | `rockchip-charger-manager` | `rockchip_charger_manager.c` | power | ❌ |
| CPU 供电 | `rockchip,rk8602` / `rk8603` | `rk860x-regulator.c` | regulator | ✅ 必须 |
| 显示供电 | `willsemi,wl2868c` | `wl2868c-regulator.c` | regulator | ✅ 必须 |
| 无线充电接收 | `cps8601` | `cps8601_wl_charger.c` | power | ❌（**不是稳压器**，不产生 RK3588 电源轨） |
| 电池模型 | `simple-battery` | `power_supply_core.c` | power | ❌ |
| 固定轨 | `regulator-fixed` | `fixed.c` | regulator | ✅ 按 DTS 建 |
| OTG 供电 | `otg-vbus` | `sgm41542_charger.c` | power | ❌ |

## 未定位（32 个）—— 基本都不需要 UEFI

| 子系统 | 器件 | 位置（未拉取） |
|---|---|---|
| 音频 | `everest,es8326`、`awinic,aw883xx_smartpa`×4、`ES7202_PDM_ADC`×2、multicodecs-card、simple-audio-card | `sound/soc/` |
| 摄像头 | ov02b10、ov08d10、ov16880、ov16885、dw9714 | `drivers/media/i2c/` |
| 传感器 | qst,qmi8658、st,lsm6dsr、stk,ak09973、senodia,sh3201、evisionics,vi5300 | `drivers/iio/` |
| 灯效 | awinic,aw9110、awinic,aw95016、awinic,aw36518 | `drivers/leds/` |
| 杂项 | jedec,spi-nor、rockchip,rk3588-grf、hall-mh248、sgmicro,sgm42622b（马达） | 各处 |

**结论：这些全部交给 OS，UEFI 阶段不碰。**

## 与 Aloha 模型的对照

| Aloha（高通） | 本项目（RK3588） |
|---|---|
| 从 XBL 抠预编译 DXE 驱动 | 无 XBL，必须按原厂 Linux 驱动复刻序列 |
| Binaries/ + PatchedBinaries/ | 改为「读原厂 C 驱动 → 在 EDK2 里重写最小序列」 |
| 触摸驱动在 Windows 侧 | 相同：UEFI 不驱动触摸 |

## SSD 的存在性：选配变体，不分 v11/v12（第 35 轮核实）

**机器可能带也可能不带 SSD** —— 厂商用 `-ssd` 后缀的 DTS 变体区分：

| 文件 | 内容 |
|---|---|
| `rk3588s-tablet-su30pro-v11.dtsi` | 主配置：只有 WiFi（`pcie2x1l2`，combphy0_ps） |
| `rk3588s-tablet-su30pro-ssd-v11.dts` | SSD 变体：**加** combphy2_psu okay + `&pcie2x1l1`（PERST=GPIO1_A7、`vcc2v5_pcie20`=GPIO3_C3）+ bs21 模组（GPIO3_C1） |
| `ssd-v12.dts` vs `ssd-v11.dts` | **仅差 include 行**，SSD 配置相同 |

PHY 接线（`rk3588s.dtsi`）：seg3←combphy2_psu（:4679）、seg4←combphy0_ps（:4733），
与 EDK2 门控（`PCIE20L1←ComboPhy2`、`PCIE20L2←ComboPhy0`）一致。

**固件策略（已实现，无需改）**：seg3 无条件使能 ——
- 带 SSD：正常训练枚举
- 不带：训练失败自动跳过，且主 dtsi 里 combphy2 无其他占用，**无误伤**

引脚冲突自查：ssd 变体的 bs21 模组用 `GPIO3_C1`，我们的 PWM6 在 `GPIO4_C1`，不同 bank。
## 待补

四个域的深度分析（子智能体产出）：

- `work/REPORT_drv_display.md` — DSI/VOP2/DSC/面板/背光时序
- `work/REPORT_drv_power.md` — 电源轨顺序、充电芯片最小初始化
- `work/REPORT_drv_storage.md` — eMMC/PCIe 序列
- `work/REPORT_drv_input.md` — Novatek/HYM8563/ADC 按键
