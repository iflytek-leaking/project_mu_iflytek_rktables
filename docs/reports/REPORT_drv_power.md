# REPORT_drv_power — 电源与充电通路拆解（RK3588S / 讯飞 SU30 Pro 平板）

> **基线**：`arch/arm64/boot/dts/rockchip/rk3588s-tablet-su30pro-v11.dtsi` + `rk3588s-tablet-su30pro-ssd-v11.dts`
> （按 lead 指示改用 **v11**。已实做 v11↔v12 diff，差异 4 处，见 §0.3。）
>
> **内核树**：`/root/gift/kernel-rk3588s`（android_12_kernel_RK3588S，sparse checkout）
> **只读**：本报告全部结论来自源码静态阅读，未编译、未上板。
> **引用格式**：`文件:行号`。DTS 省略前缀 `arch/arm64/boot/dts/rockchip/`；驱动省略 `drivers/`。

---

## 0. 前置说明

### 0.1 器件清单校正（任务书有两处归类错误）

| 任务书归类 | 实际是什么 | 证据 |
|---|---|---|
| `cps8601` 归到 "稳压器 (drivers/regulator/)" **且** "充电 (drivers/power/supply/)" | **无线充电接收端 (Wireless Rx)**，不产生任何 RK3588 电源轨 | `power/supply/cps8601/Kconfig:1-6`（"Wireless charge pump converter cps8601"）；`cps8601_wl_charger.c:559-588` |
| `dio4480` 归到 "稳压器" | **USB Type-C 模拟音频开关 + OVP**，不是 regulator | `usb/typec/mux/dio4480.c:2-7`（"USB Type-C Analog Audio Switch Driver"）；寄存器表 `:27-54` |

`drivers/regulator/` 下**没有** dio4480 / cps8601 的 regulator 驱动。

### 0.2 本树实际存在的驱动（sparse checkout 边界）

```
drivers/regulator/rk860x-regulator.c              607 行   rk8600/8601/8602/8603
drivers/regulator/wl2868c-regulator.c             324 行
drivers/regulator/ktz8868-regulator.c             282 行   背光 + LCD bias
drivers/regulator/rk806-regulator.c              1229 行   仅 regulator 侧
drivers/power/supply/sgm41542_charger.c          1570 行
drivers/power/supply/sc89890_charger.c           1214 行
drivers/power/supply/sc8551_charger.c            2250 行
drivers/power/supply/cw221x_battery.c            1686 行
drivers/power/supply/rockchip_charger_manager.c  2731 行
drivers/power/supply/cps8601/cps8601_wl_charger.c 1095 行 (+ api.c, fw_code.h 1570 行)
drivers/usb/typec/tcpm/tcpci_husb311.c            309 行
drivers/usb/typec/mux/dio4480.c                   568 行
```

**不在 checkout 内**（本报告涉及但无法引用）：`drivers/mfd/rk806-core.c`（RK806 的 SPI/中断/OTP）、`drivers/gpio/gpio-aw9110.c` / `aw95016`、`drivers/phy/rockchip/phy-rockchip-inno-usb2.c`（`rockchip,typec-vbus-det` 的实现）。

### 0.3 v11 ↔ v12 差异（实做 diff，共 4 处）

```
dtsi:139    空白字符（poweron-reason-check 注释）        无语义
dtsi:1027   v12 多 support-irq-wake;（cps8601）          v11 无此属性
dtsi:1420   aw9110 shdn_en  v11=GPIO_ACTIVE_LOW / v12=GPIO_ACTIVE_HIGH
dtsi:1741   &pwm10 pinctrl-0 注释文本
ssd:11/18   include 文件名、model/compatible 字符串
```

**对移植的影响**：只有 `aw9110 shdn_en` 有实质影响。v11 = **GPIO4_B4 / ACTIVE_LOW**（`rk3588s-tablet-su30pro-v11.dtsi:1423`）。极性搞反 → aw9110 被关断 → 挂在它上面的 `wl2868c reset`（`:1053`）和 `cps8601 wake`（`:1023`）全部失效。**按 v11 用 ACTIVE_LOW。**

因为 v11/v12 只差 1 行插入（在 v11 第 1029 行之后），**v11 行号 = v12 行号（≤1029），之后 v11 = v12 − 1**。本报告全部行号已按 v11 重新核对。

---

## 1. 电源拓扑总览（总线 / 地址 / 引脚）

### 1.1 总线映射表

| 总线 | MMIO | 引脚复用 | 速率 | 电源相关器件 |
|---|---|---|---|---|
| **SPI2** | `0xFEB2_0000`（`rk3588s.dtsi:5344`） | `spi2m2`：CLK=GPIO0_A5，MISO=GPIO0_B3，MOSI=GPIO0_A6，CS0=GPIO0_B1（`rk3588s-pinctrl.dtsi:2736-2751`） | **1 MHz** | **RK806 PMIC** @CS0 |
| **I2C0** | `0xFD88_0000`（`rk3588s.dtsi:2384`） | `i2c0m2`：SCL=GPIO0_D1，SDA=GPIO0_D2（`rk3588s-pinctrl.dtsi:819-825`） | 未显式设置 | rk8602@**0x42**（大核0），rk8603@**0x43**（大核1） |
| **I2C2** | `0xFEAA_0000`（`rk3588s.dtsi:5243`） | `i2c2m0`：SCL=GPIO0_B7，SDA=GPIO0_C0（`rk3588s-pinctrl.dtsi:877-883`，板级未覆盖，用 dtsi 默认） | 未显式设置 | cps8601@**0x41**，rk8602@**0x42**（NPU），wl2868c@**0x2F** |
| **I2C6** | `0xFEC8_0000`（`rk3588s.dtsi:5700`） | `i2c6m3`：SCL=GPIO4_B1，SDA=GPIO4_B0（`rk3588s-pinctrl.dtsi:1047-1053`） | 未显式设置 | dio4480@**0x43**，hym8563@0x51，**sgm41542@0x3B**，**cw221X@0x64**，sc89890@0x6A(disabled)，**sc8551@0x66**，**husb311@0x4E** |
| **I2C7** | `0xFEC9_0000`（`rk3588s.dtsi:5713`） | `i2c7m0`：SCL=GPIO1_D0，SDA=GPIO1_D1（`rk3588s-pinctrl.dtsi:1067-1073`） | **400 kHz** | ktz8868@0x11（**dummy** 节点），es8326@0x18，aw883xx@0x34/0x35 |
| **I2C8** | `0xFECA_0000`（`rk3588s.dtsi:5726`） | `i2c8m2`：SCL=GPIO1_D6，SDA=GPIO1_D7（`rk3588s-pinctrl.dtsi:1105-1111`） | **400 kHz** | **aw9110@0x5B**，**aw95016@0x20**，**ktz8868@0x11**（真节点） |
| SARADC | `0xFEC1_0000`（`rk3588s.dtsi:5660`） | — | — | ch1=按键（`:22-40`），**ch2=电池 ID**（`:1160`），ch4=Type-C 热敏（`ssd-v11.dts:52`） |

### 1.2 门控依赖（GPIO 扩展器先于被控器件）★ 移植最容易踩的坑

```
aw9110 @ I2C8 0x5B   (v11:1412-1424, shdn_en = GPIO4_B4 ACTIVE_LOW)
  ├─ pin 7 → wl2868c RESET   (v11:1053)  ACTIVE_LOW
  └─ pin 6 → cps8601 WAKE    (v11:1023)  ACTIVE_HIGH

aw95016 @ I2C8 0x20  (v11:1426-1439, reset-gpio = GPIO1_D5 ACTIVE_HIGH)
  ├─ pin 11 → vdd_moto_5v EN (v11:104)   ACTIVE_LOW（马达 5V，非 boot-on）
  ├─ pin 12 → sgm42622b RESET(v11:126)
  ├─ pin 8  → sgm42622b EN   (v11:127)
  ├─ pin 15 → aw36518 torch  (ssd-v11.dts:201)
  ├─ pin 14 → aw36518 tx     (ssd-v11.dts:202)
  └─ pin 9  → tiot bs21 wake (ssd-v11.dts:42)
```

**结论**：wl2868c（摄像头）和 cps8601（无线充）在 aw9110 被正确初始化之前**无法被释放复位**。EDK2 若跳过 aw9110，就必须同时跳过 wl2868c 和 cps8601。

### 1.3 板级固定 LDO / 门控轨

| 轨 | 类型 | 电压 | 控制 | 依赖 | 引用 |
|---|---|---|---|---|---|
| `vcc5v0_sys` | regulator-fixed | 5.0 V | 无（always-on） | 来自 SGM41542 SYS/VBUS | v11:277-284 |
| `vcc_1v1_nldo_s3` | regulator-fixed | 1.1 V | 无（always-on） | vin=`vcc5v0_sys` | v11:286-294 |
| `vcc3v3_ktz8868` | regulator-fixed | 名义 3.3 V | **GPIO3_C5 ACTIVE_HIGH** | **vin=`vcc_1v8_s3`**（DTS 原文如此，见 R3） | v11:296-304 |
| `vcc2v5_pcie20` | regulator-fixed | 2.5 V | **GPIO3_C3 ACTIVE_HIGH**，`startup-delay-us = <5000>` | vin=`vcc5v0_sys`，`regulator-boot-on` | ssd-v11.dts:21-31 |

> `vcc_1v1_nldo_s3` 是 RK806 的 **NLDO 输入**（`rk3588-rk806-single.dtsi:61-62`：`vcc13/vcc14-supply = <&vcc_1v1_nldo_s3>`）；`vcc_2v0_pldo_s3`（RK806 DCDC7）是 **PLDO 输入**（`:59`）。这两个"输入轨"必须先于对应 LDO 输出有效。

---

## 2. 器件逐个拆解（原厂驱动做了什么）

### 2.1 RK806 PMIC —— 全板电源根（SPI2）

**DTS**：`rk3588-rk806-single.dtsi:11-30`
- `&spi2`：`assigned-clock-rates = <200000000>`（SPI 时钟 200 MHz），`spi2m2` 引脚
- `rk806single@0`：`spi-max-frequency = <1000000>`（**1 MHz**）
- 中断：`interrupt-parent = <&gpio0>; interrupts = <7 IRQ_TYPE_LEVEL_LOW>` → **GPIO0_A7 低电平**，同时被 pinctrl 配成 `pmic_int_l`（`rk3588s-pinctrl.dtsi:1980-1983`）
- `pmic-reset-func = <1>`（`:47`）：复位时"reset all power off reset registers, forcing the state to switch to ACTIVE mode" —— **热复位不重走 OTP 上电序列**
- 保护阈值：`low_voltage_threshold = <3000>`、`shutdown_voltage_threshold = <2700>`、`shutdown_temperture_threshold = <160>`、`hotdie_temperture_threshold = <115>`（`:32-38`）
- `pwrkey { status = "okay"; }`（`:65-67`）
- 板级追加：`&rk806single { pwron-on-time-500ms; }`（v11:1768-1770）→ **长按 PWRON 500 ms 强制关机**

**驱动**（仅 regulator 侧，`regulator/rk806-regulator.c`）：
- 电压范围：BUCK 500 mV–1.5 V（6.25 mV/step）或 1.5–3.4 V（25 mV/step）；NLDO 500 mV–3.4 V（1.25 mV/step）（`:32-42`）
- **使能位语义很特殊**：`ENABLE_MASK(id) = BIT(id) | BIT(4+id)`，`DISABLE_VAL(id) = BIT(4+id)`（`:44-45`）
  → 使能 = 同时写 bit(id) 和 bit(4+id) 为 1；**禁用 = 只写 bit(4+id) 为 1、bit(id) 为 0**；写 0x00 是"无动作"。
  → 移植时若照抄"写 1 使能 / 写 0 禁止"会**关不掉任何一路**。
- 使能寄存器分布：`POWER_EN0`=BUCK1-4，`POWER_EN1`=BUCK5-8，`POWER_EN2`=BUCK9-10，`POWER_EN3`=NLDO1-4，`POWER_EN4`=PLDO1/2/3/6，`POWER_EN5`=PLDO4/5 + NLDO5（`:180-226`）
- `probe`（`:1122-1160`）：解析 DT → 注册 21 路 → **每路 `rk806_regulator_sync_voltage(rdev)`**
- `suspend`（`:1162-1180`）：PWRCTRL1/2/3 设 NULL → 所有 `VSEL_CTR_SEL` 设 `CTR_BY_NO_EFFECT` → PWRCTRL1 设 **DVS** → 所有 `VSEL_CTR_SEL` 设 `CTR_BY_PWRCTRL1`。即：**睡眠时由 PMIC 按 SLEEP 引脚自行切换预存电压，SoC 不参与**
- `shutdown`（`:1196-1208`）：`SYSTEM_POWER_OFF` → 切 `pmic-power-off` pinctrl（`rk806_dvs1_pwrdn`）；`SYSTEM_RESTART` → 切 `reset`

**21 路 rail 全表**（`rk3588-rk806-single.dtsi`，行号已算好）：

| 节点 | regulator-name | 电压 | boot-on | always-on | mem | 行 |
|---|---|---|---|---|---|---|
| DCDC1 | vdd_gpu_s0 | 550–950 mV | ✓ | ✗ | off | 155 |
| DCDC2 | vdd_cpu_lit_s0 | 550–950 mV | ✓ | ✓ | off | 167 |
| DCDC3 | vdd_log_s0 | 675–750 mV | ✓ | ✓ | off | 179 |
| DCDC4 | vdd_vdenc_s0 | 550–950 mV，**init 750 mV** | ✓ | ✓ | off | 192 |
| DCDC5 | vdd_ddr_s0 | 675–900 mV | ✓ | ✓ | off | 205 |
| DCDC6 | vdd2_ddr_s3 | — | ✓ | ✓ | **on** | 218 |
| DCDC7 | vdd_2v0_pldo_s3 | 2.0 V | ✓ | ✓ | **on** | 227 |
| DCDC8 | vcc_3v3_s3 | 3.3 V | ✓ | ✓ | **on** | 239 |
| DCDC9 | vddq_ddr_s0 | — | ✓ | ✓ | off | 251 |
| DCDC10 | vcc_1v8_s3 | 1.8 V | ✓ | ✓ | **on** | 260 |
| PLDO1 | avcc_1v8_s0 | 1.8 V | ✓ | ✓ | off | 272 |
| PLDO2 | vcc_1v8_s0 | 1.8 V | ✓ | ✓ | off | 283 |
| PLDO3 | avdd_1v2_s0 | 1.2 V | ✓ | ✓ | off | 295 |
| PLDO4 | vcc_3v3_s0 | 3.3 V | ✓ | ✓ | off | 306 |
| PLDO5 | vccio_sd_s0 | 1.8–3.3 V | ✓ | ✓ | off | 317 |
| PLDO6 | pldo6_s3 | 1.8 V | ✓ | ✓ | **on** | 328 |
| NLDO1 | vdd_0v75_s3 | 0.75 V | ✓ | ✓ | **on** | 340 |
| NLDO2 | vdd_ddr_pll_s0 | 0.85 V | ✓ | ✓ | off | 352 |
| NLDO3 | avdd_0v75_s0 | 0.75 V | ✓ | ✓ | off | 364 |
| NLDO4 | vdd_0v85_s0 | 0.85 V | ✓ | ✓ | off | 375 |
| NLDO5 | vdd_0v75_s0 | 0.75 V | ✓ | ✓ | off | 386 |

> 只有 `vdd_gpu_s0` 是"仅 boot-on、不 always-on"；其余 20 路全部 always-on。

---

### 2.2 rk8602 / rk8603 —— CPU 大核 & NPU buck

**DTS**：
- `rk8602@42` on **I2C0** → `vdd_cpu_big0_s0`/`_mem_s0`（v11:982-997），550–1050 mV，`ramp-delay = <2300>`，`suspend-voltage-selector = <1>`，`boot-on` + `always-on`
- `rk8603@43` on **I2C0** → `vdd_cpu_big1_s0`/`_mem_s0`（v11:999-1014），同上
- `rk8602@42` on **I2C2** → `vdd_npu_s0`/`_mem_s0`（v11:1033-1049），550–950 mV
- 三者 `vin-supply = <&vcc5v0_sys>`
- **无 `vsel-gpios`** → 全部走 I2C 寄存器
- **无 `regulator-init-microvolt`** → 上电电压不由 DTS 决定（见 R2）

**驱动 `regulator/rk860x-regulator.c`**：

寄存器（`:21-34`）：
```
0x00 VSEL0_A   0x01 VSEL1_A   0x02 CONTROL   0x03 ID1
0x04 ID2       0x05 MONITOR   0x06 VSEL0_B   0x07 VSEL1_B   0x08 MAX_SET
bit7 = BUCK_EN   bit6 = MODE(FPWM)   [5:0]/[7:0] = NSEL
```

probe 流程（`:469-564`）：
1. regmap 8-bit reg / 8-bit val（`:404-407`）
2. `rk860x_parse_dt`（`:409-445`）：`initial_state = PM_SUSPEND_MEM`（`:422`）；`suspend-voltage-selector` → `sleep_vsel_id`（本板 1）；`devm_gpiod_get_index_optional(dev,"vsel",0,...)` → 本板无，NULL
3. **读 `ID1 (0x03)` 低 4 位校验**（`:521-544`）：rk8602/8603 必须 `0xa`，否则 `-EINVAL`
4. `rk860x_device_setup`（`:309-379`）：chip 02/03 → `vsel_min=500000`、`vsel_step=6250`、`n_voltages=160`、`vol_mask=0xff`；`sleep_vsel_id=1` ⇒ `sleep_reg=0x07`、`vol_reg=0x06`、`mode_reg=0x00`、`en_reg=0x00`、`sleep_en_reg=0x01`；`slew_reg=0x02`、`slew_mask=0x70`、`slew_shift=4`
5. `rk860x_regulator_register`：`enable_time = 400` µs（`:398`）
6. `shutdown`（`:566-582`）：**写 `CONTROL(0x02) |= BIT(2) CTL_RESET` 强制复位芯片**

**移植要点**：
- 使能 = `0x00` 的 **bit7**；电压 = `0x06` 的 **bit[7:0]**；模式 = `0x00` 的 bit6
- VOUT = 0.5 V + NSEL × 6.25 mV（`:304-308`）
- DTS 没给 init 电压 ⇒ Linux 只做"置 BUCK_EN + 读回校验"，**电压值是芯片默认 VSEL**
- Linux 关机会把这两颗芯片 **force reset**，复位后 BUCK_EN 归 0 → **大核轨掉电**。EDK2 冷启动拿到的是"芯片复位态"，必须自己写电压 + 使能。

---

### 2.3 wl2868c —— 摄像头 7 路 LDO（I2C2 0x2F）

**DTS**（v11:1050-1101）：
- `reset-gpios = <&aw9110 7 GPIO_ACTIVE_LOW>`（`:1053`）← **被 aw9110 门控**
- 输入：ldo1/ldo2 ← `vcc_1v8_s3`；ldo3~ldo7 ← `vcc_3v3_s3`（`:1054-1060`）
- 7 路输出**全部没有 boot-on / always-on**：dvdd1v2_8m_16m、dvdd1v2_16m1 = 1.2 V；avdd2v8_2m、avdd2v8_8m_16m、avdd2v8_16m1、afvdd2v8_16m1 = 2.8 V；camio1v8 = 1.8 V

**驱动 `regulator/wl2868c-regulator.c`**：
- 寄存器（`:21-58`）：`0x03..0x09` = LDO1..LDO7 VOUT（8 mV/step，0xff 掩码）；`0x0E` = LDO_EN（bit0..6 ↔ LDO1..7）；`0x1E` 可改 I2C 地址；`0x24` UVLO_CTL
- 电压：LDO1/2 = 496–2536 mV；LDO3~7 = 1504–3544 mV（`:117-130`）
- `wl2868c_reset()`（`:190-198`）：`reset=0 → 1 ms → reset=1 → 1 ms → reset=0 → 1 ms`（ACTIVE_LOW ⇒ 逻辑 0 = 释放复位，结束时**已释放**）
- probe（`:200-246`）：取 reset GPIO（`GPIOD_OUT_LOW`）→ 复位 → 建 regmap（`REGCACHE_RBTREE` + 可写/可读/volatile 表 `:133-188`）→ 依次注册 7 路
- `shutdown`（`:248-254`）：仅 `SYSTEM_POWER_OFF` 时写 `LDO_EN = 0x80`（全关）
- suspend/resume（`:263-292`）：睡眠前存 `LDO_EN` + 7 个 VOUT，resume 先硬复位再写回

**结论**：纯摄像头供电。EDK2 **完全跳过**。

---

### 2.4 ktz8868 —— LCD bias + 背光升压（I2C8 0x11）

**DTS**：
- 真节点 `&i2c8 { ktz8868@11 }`（v11:1441-1460），`power-supply = <&vcc3v3_ktz8868>`
  - `outp0` = `LCD_VSP`，`enable-gpios = <&gpio0 RK_PC3 ACTIVE_HIGH>`（`:1449-1453`）
  - `outn0` = `LCD_VSN`，`enable-gpios = <&gpio3 RK_PC6 ACTIVE_HIGH>`（`:1455-1459`）
  - pinctrl `i2c8_ktz8868_gpios`（`:1622-1628`）：GPIO0_C3 pull-none、GPIO3_C6 **pull-down**
- **重复节点** `&i2c7 { ktz8868@11 }`（v11:1387-1403），名字带 `-DUMMY`，无 enable-gpios，但 `status = "okay"`。面板同时引用 `vsp1-supply = <&outp1>`/`vsn1-supply = <&outn1>`（v11:383-384）→ 见 R4

**驱动 `regulator/ktz8868-regulator.c`**：

**使能序列**（`:60-71`，一次 `regmap_multi_reg_write`）：
```
0x0C LCD_BOOST_CFG            = 0x32
0x0D OUT_CFG_VPOS             = 0x28
0x0E OUT_CFG_VNEG             = 0x28
0x09 LCD_BIAS_CFG1            = 0x99
0x02 BL_CFG1                  = 0xBB
0x03 BL_CFG2                  = 0x8D
0x08 BL_EN                    = 0x3F   ← 背光 6 串全开
0x11 BL_OPTION2               = 0x77
0x15 PWM_UP_DOWN_RAMP_AND_IFS = 0x58
0x01 BACKLIGHT_ENABLE         = 0x01   ← 背光升压使能
```
- 触发条件：`ktz8868_regulator_enable()` 先读 `0x01`，**只有 `BACKLIGHT_ENABLE` 位为 0 时才写这一整串**（`:85-93`）——"只初始化一次"
- 然后 `gpiod_set_value_cansleep(en_gpiod, 1)` 打开 VPOS/VNEG 使能脚
- **关键副作用**：使能 LCD bias 会**同时打开背光升压**（`BL_EN=0x3F` + `BACKLIGHT_ENABLE=0x01` 在同一序列里）。移植时无法把"点屏"和"点背光"分离。
- 电压：4.0–6.25 V，50 mV/step，46 档（`:39-42`）；`enable_time = 1000` µs（`:179`）
- `of_parse_cb`（`:145-166`）：从子节点取 `enable` GPIO，默认 `GPIOD_OUT_HIGH`（**解析时就拉高**）
- probe（`:208-262`）：regmap（`REGCACHE_NONE`，`:191-196`）→ `devm_regulator_get(dev,"power")` → 注册 VPOS/VNEG
- `CONFIG_LCM_NT36532E_SU30PRO` 下导出 `shutdown_ktz8868()`（`:198-206`）

**面板侧时序**（v11:374-403）：
- `vsp0/vsn0` = ktz8868(i2c8)，`vsp1/vsn1` = ktz8868(i2c7)
- `enable-gpios = <&gpio3 RK_PC2 ACTIVE_HIGH>`（`:386`），`reset-gpios = <&gpio3 RK_PB4 ACTIVE_LOW>`（`:387`）
- `reset-delay-ms=5, prepare-delay-ms=10, init-delay-ms=10, disable-delay-ms=60, unprepare-delay-ms=5`（`:388-393`）
- 背光：`pwm-backlight` on **PWM6**，`pwms = <&pwm6 0 25000 0>`（25 kHz），`enable-gpios = <&gpio1 RK_PA1 ACTIVE_HIGH>`，`default-brightness-level = <200>`（v11:61-100）

**结论**：显示通路必需，**启动不必需**。UEFI 要出图必须复刻这 10 条寄存器 + 4 个 GPIO + 面板 DSI 序列 + 背光 PWM。

---

### 2.5 sgm41542 —— 主充电器（I2C6 0x3B）★ 核心

**DTS**（v11:1142-1157）：
```
compatible = "sgm,sgm41542";  reg = <0x3b>;
interrupt-parent = <&gpio0>;  interrupts = <RK_PD5 IRQ_TYPE_EDGE_FALLING>;
input-voltage-limit-microvolt = <4500000>;   // VINDPM 4.5 V
input-current-limit-microamp  = <2000000>;   // IINDPM 2 A
monitored-battery = <&bat>;
regulators { vbus5v0_typec { regulator-compatible = "otg-vbus"; } }
```
无 `status` ⇒ 默认 okay，**一定会 probe**。

**寄存器**（`power/supply/sgm41542_charger.c:38-53`）：`0x00~0x0F`，regmap 8/8，`REGCACHE_RBTREE`（`:1010-1018`）。

**probe 顺序**（`:1417-1508`）：
1. `devm_regmap_init_i2c`
2. `sgm4154x_parse_dt`（`:1180-1205`）：读 `input-voltage-limit-microvolt`（4.5 V）、`input-current-limit-microamp`（2 A），越界 `-EINVAL`
3. **芯片 ID 校验**（`:1377-1387`）：读 `0x0B`，`(val & 0x78) != 0x68` → "device not found"
4. `devm_request_threaded_irq`（GPIO0_D5，下降沿）+ `enable_irq_wake`
5. 注册 `sgm4154x-charger` power_supply
6. **`sgm4154x_hw_init`**（见下）
7. OTG 参数：`set_otg_voltage(5 V)`、`set_otg_current(1.2 A)` —— **只写 BOOSTV/BOOST_LIM，不使能 OTG**
8. 建 `sgm-monitor-wq` + delayed work
9. 注册 `otg-vbus` regulator（`:1321-1354`），`fixed_uV = 5000000`

**`sgm4154x_hw_init` 逐步（`:1038-1178`）**：

| 步 | 动作 | 寄存器 / 位 | 本板值 | 行 |
|---|---|---|---|---|
| 1 | 取电池参数 | `&bat` simple-battery | Ichg 10 A、Vreg 4.4 V、Ipre 180 mA、Iterm 300 mA | 1044-1081 |
| 2 | **关看门狗** | `0x05`[5:4]=00；随后 `0x05` bit6=1（WDT_RST） | WDT 禁用 | 1083, 519-562, 504-517 |
| 3 | 清 HIZ | `0x00` bit7 = 0 | 解除高阻 | 1088-1091 |
| 4 | 预充电流 | `0x03`[7:4] | 180 mA → code 2 → 0x20 | 1099, 325-346 |
| 5 | 恒压 | `0x04`[7:3] | 4.4 V → code 17 → 0x88 | 1103, 370-396 |
| 6 | 终止电流 | `0x03`[3:0] | 300 mA → code 4 | 1108, 299-323 |
| 7 | **VINDPM** | `0x06`[3:0] + `0x0A`[1:0] offset | 4.5 V（<5.9 V ⇒ OS=3900 mV） | 1113, 414-457 |
| 8 | 读 `0x08`；**若 PG_STAT(bit2)==0** | `0x00`[4:0]=**500 mA**；`0x02`[5:0]=Ichg；`0x01` bit4 CHRG_EN=**0** | 无适配器时 | 1117-1135 |
| 9 | VAC OVP | `0x06`[7:6] | `OVP_14V` → 0x40 | 1138-1141, 651-666 |
| 10 | 清 `0x0D` bit0；**退出 shipmode** | `0x07` bit5 BATFET_DIS = 0 | 保证电池→SYS 通路 | 1143-1147, 636-648 |
| 11 | 关 VINDPM/IINDPM 中断 | `0x0A` bit0=1, bit1=1 | | 1149-1156 |
| 12 | 再充电阈值 | `0x04` bit0 | 200 mV → code 1 | 1159, 668-683 |

**关键发现 1**：`sgm->init_data.ilim`（DTS 的 2 A）**在 hw_init 里从未写进芯片**。全文件只有 `:1172` 一处 DBG 打印用到它。真正写 IINDPM 的只有：`:1124`（无适配器时 500 mA）、`:787`（charger-manager 运行时）、`:959`（中断里若 ≥500 mA 重写）。⇒ **DTS 的 2 A 只是"期望值"。**

**关键发现 2**：`&bat` 的 `constant-charge-current-max-microamp = <10000000>`（10 A），但 SGM41542 的 ICHRG 上限 **3 A**（`:135-139`），`set_ichrg_curr` 会 clamp。10 A 是给 **SC8551 电荷泵**快充通路用的。

**关键发现 3**：`set_watchdog_timer(sgm, 0)` 是 hw_init 的**第一步**。不做则芯片按默认 WDT（40/80/160 s）超时后**停止充电**（SYS 仍由 VBUS/BATFET 供电，不会掉电）。`set_property(ONLINE=1)` 反而会**打开 40 s 看门狗**并起 5 s 周期的 `sgm_battery_work` 去踢（`:779`、`:1389-1414`）。

**关键发现 4**：`sgm4154x_charger_shutdown`（`:1521-1542`）里 `enable_shipmode` 被 `if (0)` 包住 ⇒ **Linux 关机不会进 shipmode**。EDK2 冷启动时 BATFET 通常通。但若历史固件/工厂模式进过 shipmode，板子会"按电源键无反应"，必须插充电器。**EDK2 做一次 `0x07 bit5 = 0` 的防御性清除成本极低。**

---

### 2.6 sc89890 —— 备用充电器（I2C6 0x6A，**DTS 已 disabled**）

**DTS**（v11:1182-1201）：`status = "disabled"`（`:1186`）⇒ **不会 probe**。参数：Vreg 4.4 V、Ichg 3.0 A、Iterm 66 mA、Ipre 130 mA、SYSVMIN 3.0 V、BOOST 5 V/1.6 A、TREG 4.0 V、IbatComp 10 mΩ / clamp 1 V。

**驱动如果被启用会做**（`power/supply/sc89890_charger.c`）：
- `sc89890_get_chip_version`（`:785-802`）
- `sc89890_hw_init`（`:660-732`）：
  1. **`sc89890_chip_reset`**：`F_REG_RST=1`，轮询 10 次 × 5–10 µs（`:637-658`）
  2. **关看门狗**：`F_WD = 0`（`:690`）
  3. 顺序写 12 个字段：ICHG / VREG / ITERM / IPRECHG / SYSVMIN / BOOSTV / BOOSTI / BOOSTF / EN_ILIM / TREG / BATCMP / VCLAMP（`:668-704`）
  4. `F_CONV_RATE = !!online`（`:707`）—— 只有接适配器才开连续 ADC
  5. `F_AUTO_DPDM_EN = 0`、`F_HVDCP_EN = 0`（`:713-723`）
  6. 读一次状态（`:725`）
- 与 SGM41542 **同中断脚冲突**：两者 interrupt 都是 `GPIO0_D5`（`:1188` vs `v11:1147`），物理上只能存在一颗。

**结论**：本板不用。EDK2 跳过，**但 I2C6 0x6A 可能 NAK**，扫描时不要当故障。

---

### 2.7 sc8551 —— 电荷泵快充（I2C6 0x66）

**DTS**（v11:1203-1221）：`sc,sc8551-standalone`，中断 GPIO0_B2 下降沿。参数：bat-ovp-disable=0、bat-ocp-disable=0、bus-ocp-disable=0、bat-ovp-th=4600 mV、bat-ocp-th=4600、bus-ovp-th=12000 mV、bus-ocp-th=4500、ac-ovp-th=13 V、sense-resistor=2 mΩ。

**驱动 probe**（`power/supply/sc8551_charger.c:2137-2203`）：
1. `sc8551_detect_device`（`:1518-1530`）
2. `sc8551_get_work_mode`，**必须 == `SC8551_ROLE_STDALONE`**，否则 `-EINVAL`（`:2171-2175`）
3. `sc8551_parse_dt`（`:1531-1595`）
4. `sc8551_init_device`（`:1733-1763`）：
   - `enable_wdt(false)` → `set_wdt(30000 ms)` → `set_ss_timeout(100000 µs)` → `set_sense_resistor(2 mΩ)`
   - `init_protection`（`:1596-1646`）：BAT OVP/OCP、BUS OCP、BAT/BUS therm 使能 + 阈值 + AC OVP 13 V
   - `init_adc`（`:1648-1688`）：oneshot，使能 IBUS/VBUS/VOUT/VBAT/IBAT/TBUS/TBAT/TDIE/VAC 共 9 通道
   - `init_int_src`（`:1690-1702`）：alarm mask = ADC_DONE
   - `init_regulation`（`:1704-1731`）：Ibat_reg 300 mA、Vbat_reg 100 mV、vdrop deglitch 5 ms、vdrop 400 mV、**`enable_regulation(false)`**、`REG 0x2E = 0x08`
5. 注册 `sc8551-standalone` power_supply + IRQ + `determine_initial_status`

**结论**：**快充旁路，不是启动通路**。POR 后调节器默认关闭。EDK2 **不要碰它**——误开 regulation 会把 VBUS 直灌 VBAT。

---

### 2.8 cw221X —— 电量计（I2C6 0x64）

**DTS**（v11:1158-1181）：
```
compatible = "cellwise,cw221X";  reg = <0x64>;
io-channels = <&saradc 2>;            // 电池 ID 分压 → 选 profile
monitored-battery = <&bat>;
cellwise,battery-profile = /bits/ 8 < 80 字节 >;
bat-cycle-health-table = <100000 99710>, <500000 94800>;
cm-chargers = "sgm4154x-charger";  cm-charge-pump = "sc8551-standalone";
```

**寄存器**（`power/supply/cw221x_battery.c:43-64`）：
```
0x00 CHIP_ID (必须 0xA0)      0x02/0x03 VCELL (14-bit, LSB = 5/16 mV = 312.5 µV)
0x04/0x05 SOC (16-bit 无符号)  0x06 TEMP (0.5 °C, -40 起)
0x08 MODE_CONFIG              0x0A GPIO_CONFIG
0x0B SOC_ALERT                0x0E/0x0F CURRENT
0xA0/0xA1 T_HOST              0xA4/0xA5 CYCLE
0xA6 SOH                      0xA7 IC_STATE (bit IC_READY_MARK)
0xAB FW_VERSION               0x10..0x5F BAT_PROFILE (80 字节)
```
`MODE_CONFIG`：`0x30` = RESTART，`0xF0` = SLEEP，`0x00` = ACTIVE（`:66-68`）

**probe 顺序**（`:1440-1601`）：
1. `iio_channel_get` + `iio_read_channel_raw` 读 **SARADC ch2** → `batid_value`（`:1461-1471`）
2. `cw_config_profile_init`（`:914-946`）：按 `|GF_BAT_ID(1308) − batid| < 200` 选 GF 或 LF profile
3. `cw_init`（`:1037-1068`）：
   - 读 `0x00` 校验 == `0xA0`（`:1041-1049`）
   - `cw221X_get_state`（`:1002-1034`）：`MODE_CONFIG != 0x00` → NOT_ACTIVE；`SOC_ALERT` 的 UPDATE_FLG 未置 → PROFILE_NOT_READY；80 字节 profile 不一致 → NEED_UPDATE
   - 需要更新时走 `cw_config_start_ic`（`:949-996`）
4. `cw_init_data`（`:860`）
5. 注册 `cw221X-bat` power_supply（`POWER_SUPPLY_TYPE_BATTERY`）
6. 建 `cwfg_gauge` 单线程队列，50 ms 后开始周期 `cw_bat_work`

**profile 更新序列（`cw_config_start_ic`，最坏约 5 s）**：
```
1. cw221X_sleep():   0x08 = 0x30; msleep(20); 0x08 = 0xF0; msleep(10)   (:303-320)
2. cw_write_profile(): 0x10..0x5F 逐字节写 80 次                            (:244-258)
3. 0x0B = CONFIG_UPDATE_FLG | 0x00                                          (:968-971)
4. 0x0A = 0x00  (关所有中断)                                                 (:974-977)
5. cw221X_active():  0x08 = 0x30; msleep(20); 0x08 = 0x00; msleep(10)   (:272-289)
6. 轮询 0xA7 等 IC_READY_MARK，每 100 ms 一次，最多 50 次 = 5 s              (:983-993)
```

**怎么读电压 / 电量**（UEFI 唯一可能需要抄的）：
- 电压：读 `0x02/0x03`（大端 16-bit）→ `V_mV = raw × 5 / 16`（`:349-364`）
- SOC：读 `0x04/0x05`（大端 16-bit）→ `ui_soc% = (raw × 100) / (100 × 256)`（`:377-404`）
- 电流：`0x0E/0x0F`，补码（`:430-497`）
- 温度：`0x06` → `T_°C = −40 + raw/2`（`:406-411`）

**是否影响开机判定？——不影响。**
1. 不在任何电源链使能路径上，只是 charger-manager 的 `power_supply_get_by_name` 依赖（`rockchip_charger_manager.c:2572-2575`）
2. 厂商低电判定在 `charge-animation`（v11:131-157），而 **`rockchip,uboot-charge-on = <0>`（`:133`）⇒ U-Boot 阶段不做**；`android-charge-on = <1>`（`:134`）⇒ 全在 Android
3. `poweron-reason-check = 0x80`（`:142`）：只有按 PWRON 才算"用户开机"，插充电器自动上电**不算**

**给 UEFI 的建议**：只读 `0x02/0x03` + `0x04/0x05` 就够；**绝不要**写 80 字节 profile（会触发 5 s 轮询 + SOC 重算）；需要 ACTIVE 态时只写 `0x08 = 0x00`。

---

### 2.9 husb311 —— Type-C PD 控制器（I2C6 0x4E）

**DTS**（v11:1223-1293）：
```
compatible = "hynetek,husb311";  reg = <0x4e>;
interrupt-parent = <&gpio0>; interrupts = <RK_PC4 IRQ_TYPE_LEVEL_LOW>;
int-n-gpios = <&gpio0 RK_PC4 ACTIVE_LOW>;
vbus-supply = <&vbus5v0_typec>;      // ← 指向 sgm41542 的 otg-vbus
ports { port@0 { usbc0_role_sw → &dwc3_0_role_switch } }
usb_con: connector {
  data-role="dual"; power-role="dual"; try-power-role="sink"; op-sink-microwatt=<1000000>;
  sink-pdos = 5V/3A, PDO_VAR(5-9V,5A), PPS(5-12V,5A), PPS(5-14V,3A);
  source-pdos = 5V/3A;
  altmodes { altmode@0 { svid = 0xff01; vdo = 0xffffffff; } }
  ports { port@0 → usbdp_phy0_orientation_switch; port@1 → dp_altmode_mux; }
}
```

**驱动最小序列（`usb/typec/tcpm/tcpci_husb311.c`）**：
```
1. 读 TCPC_VENDOR_ID   == 0x2E99   否则 ENODEV          :124-133
2. 读 TCPC_PRODUCT_ID  == 0x0311                         :135-144
3. 写 0xA0 HUSB311_TCPC_SOFTRESET = 0x01                 :62-66
4. 写 0xA1 TCPC_FILTER   = 0x0F   (≈400 µs 去抖)          :74
5. 写 0xA2 TCPC_TDRP     = 0x04   (≈76.8 ms DRP 占空)     :76
6. 写 0xA3 TCPC_DCSRCDRP = 330    (16-bit, 33 %)          :78
7. 请求 IRQ（GPIO0_C4，低电平）+ enable_irq_wake           :194-203
```
之后是完整 TCPM 状态机（`tcpm.c`）。

`set_vbus`（`:86-111`）：开/关 `vbus5v0_typec` → 实际去开/关 **sgm41542 的 OTG**（`sgm41542_charger.c:1262-1279` 写 `0x01 bit5 OTG_EN` + `set_pfm_dis(1)`）。**跨器件隐式依赖链**：
```
husb311 (PD) → vbus5v0_typec → sgm41542 OTG_EN (0x01 bit5) → VBUS 5V 输出
```

`pm_suspend`（`:218-238`）：读 `0x90 TCPC_POWER`，清 bit0（**关 12 MHz 振荡器省电**）
`pm_resume`（`:240-262`）：若 I2C 读失败 → 软复位 + `tcpm_tcpc_reset`
`shutdown`（`:264-273`）：`0x14` 清 BIT(3)|BIT(2) + `set_vbus(off)`

**UEFI 阶段是否必须？——不必须。**

| UEFI 需要什么 | 需要 husb311 | 替代 |
|---|---|---|
| 知道"有没有插适配器" | **不需要** | `&u2phy0_otg { rockchip,typec-vbus-det; }`（v11:1866-1869）用 USB2 PHY 的 BVALID |
| 充电（5 V 基础） | **不需要** | SGM41542 自己做 BC1.2 D+/D- 检测 |
| PD 取电（9 V/12 V/PPS） | 需要 | 无替代，但要实现完整 tcpm 状态机 |
| USB device/OTG 角色切换 | 需要 | 可固定 `dr_mode`，不做切换 |
| DP altmode 输出 | 需要（+ usbdp_phy0 + mux） | 无替代 |

---

### 2.10 dio4480 —— Type-C 音频开关 + OVP（I2C6 0x43）

**DTS**（v11:1115-1125）：`dioo,dio4480`，中断 GPIO4_B7 低电平，`dio_en_gpio = <&gpio4 RK_PA3 ACTIVE_LOW>`，`extcon = <&usbc0>`。

**驱动 `usb/typec/mux/dio4480.c`**：
- 寄存器（`:27-54`）：`0x00 DEV_ID`、`0x01 OVP_MASK`、`0x02 OVP_INT_CLR`、`0x04 SW_EN`、`0x05 SW_SEL`、`0x06/0x07 SW_STAT`、`0x08/0x09 AS_L/RCH_CTRL`、`0x0A MS_CTRL`、`0x0B SS_CTRL`、`0x0C AGS_CTRL`、`0x11 AUDIO_ACC_STAT`、`0x12 FUNC_EN`、`0x17 JACK_STAT`、`0x1E RESET`
- **`dio4480_init_state`（`:106-118`）只有 4 条写**：
  ```
  0x1E RESET   = 0x01
  0x05 SW_SEL  = 0x18
  usleep(50,55)
  0x04 SW_EN   = 0xF8
  0x12 FUNC_EN = 0x48      // DET 引脚开漏
  ```
- probe（`:388-464`）：`check_dev_id` 读 `0x00`（**不校验值**，只打印，`:287-300`）→ `of_get_named_gpio("dio_en_gpio")` + `devm_gpio_request_one(..., GPIOF_OUT_INIT_LOW, "DIO4480_EN")` + `gpio_set_value(0)`（`:409-423`，DTS 是 ACTIVE_LOW ⇒ 输出低 = **使能**）→ regmap → `init_state` → `extcon_init`（`:303-327`）→ `kthread_create_worker` + `sched_set_fifo` → 有耳机则立即 `audio_work` + 15 s 重报（`:453-458`），否则 3 s 后检查（`:460-462`）

**结论**：耳机/模拟音频，**与电源无关**。EDK2 完全跳过。

---

### 2.11 cps8601 —— 无线充电接收（I2C2 0x41）

**DTS**（v11:1020-1031）：
```
compatible = "cps8601"; reg = <0x41>;
boost-gpios = <&gpio3 RK_PC4 GPIO_ACTIVE_HIGH>;
wake-gpios  = <&aw9110 6 GPIO_ACTIVE_HIGH>;      // ← 被 aw9110 门控
interrupt-parent = <&gpio0>; interrupts = <RK_PC1 IRQ_TYPE_EDGE_FALLING>;
interrupt-names = "cps8601-irq";
pinctrl-0 = <&cps8601_int>;                       // GPIO0_C1
```
（v12 多一行 `support-irq-wake;`，v11 无）

**驱动 `power/supply/cps8601/cps8601_wl_charger.c` 的 probe（`:936-1027`）**：
1. `i2c_check_functionality(I2C_FUNC_SMBUS_BYTE_DATA)`
2. `cps8601_parse_dt`（`:894-928`）：取 boost/wake GPIO
3. `cps8601_request_io_port`
4. `cps8601_init`（`:559-588`）：读 CHIP_ID_L/H，必须 `0x86` / `0x01`；读 FW_VER_L/H
5. **`download_fw_if_need`**（`:601-618`）：比较 `CPS8601_MTP[0xC4/0xC5]`（编译进内核的固件版本，`cps8601_fw_code.h` **1570 行**）与芯片当前版本；版本旧 ⇒ `create_workqueue("download wq")` → `reset_cps8601` + `download_fw`（**大段 I2C 突发，数百 ms 到秒级**）；不需要 ⇒ `cps8601_enter_lpm`（`:261-270`）
6. 注册 **"pen insert event"** input device（`EV_SW / SW_PEN_INSERTED`，`:974-986`）← 触控笔插入检测
7. 请求 IRQ（只接受 `IRQF_TRIGGER_LOW` 或 `FALLING`）
8. `cps8601_create_attr`（sysfs 调试节点）

**结论**：无线充 + 触控笔检测，**与有线启动完全无关**。EDK2 **100 % 跳过**（固件下载会显著拖慢启动）。

---

### 2.12 rockchip-charger-manager + simple-battery —— 充电策略状态机

**DTS**：
```
bat: battery { compatible = "simple-battery"; ... }                    (v11:179-191)
charger-manager { compatible = "rockchip-charger-manager"; ... }       (v11:193-216)
```

`&bat`（v11:179-191）：
| 属性 | 值 |
|---|---|
| `charge-full-design-microamp-hours` | 12 000 000（12 Ah） |
| `precharge-current-microamp` | 180 000 |
| `precharge-upper-limit-microvolt` | 3 600 000 |
| `charge-term-current-microamp` | 300 000 |
| `constant-charge-current-max-microamp` | **10 000 000**（> SGM41542 的 3 A 上限，见 §2.5） |
| `constant-charge-voltage-max-microvolt` | 4 400 000 |
| `factory-internal-resistance-micro-ohms` | 80 |
| `voltage-max-design-microvolt` / `min` | 4.4 V / 3.0 V |

`charger-manager`（v11:193-216）：
| 属性 | 值 | 行 |
|---|---|---|
| `cm-name` | "battery" | 195 |
| `cm-poll-mode` / `cm-poll-interval` | 2 / 1000 ms | 196-197 |
| `cm-chargers` | **"sgm4154x-charger"**（sc89890 那行被注释） | 199-200 |
| `cm-charge-pump` | "sc8551-standalone" | 201 |
| `cm-chargers-phandle` | `<&usbc0>`（husb311） | 202 |
| `cm-fuel-gauge` | "cw221X-bat" | 203 |
| `monitored-battery` | `<&bat>` | 204 |
| `extcon` | `<&u2phy0>` | 205 |
| `cm-jeita-temp-charge-table` | `<0 5 2300000 4400000>, <5 10 3500000 4400000>, <10 15 4500000 4400000>, <15 45 10000000 4400000>, <45 60 6000000 4200000>` | 206-208 |
| `sdp-default-input-current-ua` | **700 000**（注释：默认 500 mA 时系统自身功耗会触发 IINDPM 导致充不满） | 215 |

**驱动 `power/supply/rockchip_charger_manager.c` probe（`:2546-2668`）**：
1. 校验 `desc->psy_charger_stat` 与 `desc->psy_fuel_gauge` 非空，否则 `-EINVAL`（`:2567-2575`）
2. `power_supply_get_battery_info` 读 `&bat`；失败用 `bat_default_info`（`:2589-2595`）
3. `cm->fc_config->sw_charge_current_max = get_sw_charger_current_max(cm)`（`:2598`）
4. 建 `cm-charger-wq` ordered workqueue（`:2619-2625`）
5. `charger_extcon_init` 注册 `u2phy0` extcon notifier（`:2392-2443`）
6. 注册 `ac_chg.psy` / `usb_chg.psy`（`:2648-2662`）

运行时（`_cm_monitor`，`:1955-1961`）：`cm_update_charge_pump_status` → `cm_update_jeita_charge_info` → `cm_charge_limit_update` → `cm_charge_pump_sm`
- 开关充电：`set_sw_charger_enable/disable`（`:688-734`）→ `POWER_SUPPLY_PROP_ONLINE` → 落到 `sgm41542_charger.c:776-784` 写 `0x01 bit4 CHRG_EN` 并**打开 40 s 看门狗**
- 输入限流：`set_sw_charger_input_limit_current`（`:736-760`）→ `POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT` → `sgm41542_charger.c:786-788` 写 `0x00[4:0]`
- SDP 默认 700 mA 在 `of_cm_parse_desc`（`:2530-2534`）读入

**结论**：纯 Linux 策略层（JEITA 温控、快充状态机、SDP/DCP 识别、PPS 调压）。**EDK2 完全不需要复刻**。

---
## 3. 必答问题

### 3.1 启动必需的最小电源集合

#### (a) 必须先于 eMMC / 显示 / USB 就绪的 rail

**eMMC（`&sdhci`，v11:1832-1840）**：节点里**没有** `vmmc-supply`/`vqmmc-supply`（`rk3588s.dtsi:4880-4896` 也没有）⇒ 由 always-on 轨直供：
- `vcc_3v3_s3` = **3.3 V**（eMMC VCC）
- `vcc_1v8_s3` = **1.8 V**（eMMC VCCQ/IO，也是 I2C0/I2C2 的上拉电源）

**显示**：`vcc3v3_ktz8868`（GPIO3_C5）+ `vcc_1v8_s3`（其声明的 vin）+ `vcc_3v3_s3` → 见 §2.4

**USB（Type-C OTG，`&usbdrd3_0`/`&usbdp_phy0`，v11:1872-1920）**：
- `vcc_1v8_s0`、`vcc_3v3_s0`、`avdd_1v2_s0`（USB PHY 三路）

**CPU / DDR（BootROM 阶段就必须在）**：
- `vdd_cpu_lit_s0`（A55 启动核）、`vdd_log_s0`、`vdd_ddr_s0`、`vdd2_ddr_s3`、`vddq_ddr_s0`、`vdd_ddr_pll_s0`、`vdd_0v75_s3`

**PMIC 内部依赖**：
- `vcc_2v0_pldo_s3`（DCDC7，2.0 V）→ **PLDO1~6 的输入**（`rk3588-rk806-single.dtsi:59`）
- `vcc_1v1_nldo_s3`（板级 fixed，1.1 V，v11:286-294）→ **NLDO1~5 的输入**（`:61-62`）

#### (b) 最小集合汇总表

| 优先级 | rail | 源 | 电压 | DTS 约束 | 行 |
|---|---|---|---|---|---|
| **P0** | `vcc5v0_sys` | SGM41542 SYS/VBUS | 5.0 V | always-on | v11:277-284 |
| **P0** | `vdd2_ddr_s3` | RK806 DCDC6 | — | always+boot | rk806:218 |
| **P0** | `vdd_ddr_s0` | RK806 DCDC5 | 675–900 mV | always+boot | rk806:205 |
| **P0** | `vddq_ddr_s0` | RK806 DCDC9 | — | always+boot | rk806:251 |
| **P0** | `vdd_ddr_pll_s0` | RK806 NLDO2 | 850 mV | always+boot | rk806:352 |
| **P0** | `vdd_0v75_s3` | RK806 NLDO1 | 750 mV | always+boot | rk806:340 |
| **P0** | `vdd_cpu_lit_s0` | RK806 DCDC2 | 550–950 mV | always+boot | rk806:167 |
| **P0** | `vdd_log_s0` | RK806 DCDC3 | 675–750 mV | always+boot | rk806:179 |
| **P0** | `vcc_3v3_s3` | RK806 DCDC8 | 3.3 V | always+boot | rk806:239 |
| **P0** | `vcc_1v8_s3` | RK806 DCDC10 | 1.8 V | always+boot | rk806:260 |
| **P0** | `vcc_2v0_pldo_s3` | RK806 DCDC7 | 2.0 V | always+boot | rk806:227 |
| **P0** | `vcc_1v1_nldo_s3` | 板级 fixed | 1.1 V | always+boot | v11:286-294 |
| **P1 eMMC/IO** | `vcc_1v8_s0` | RK806 PLDO2 | 1.8 V | always+boot | rk806:283 |
| **P1 eMMC/IO** | `pldo6_s3` | RK806 PLDO6 | 1.8 V | always+boot | rk806:328 |
| **P1 USB/PHY** | `avcc_1v8_s0` | RK806 PLDO1 | 1.8 V | always+boot | rk806:272 |
| **P1 USB/PHY** | `avdd_1v2_s0` | RK806 PLDO3 | 1.2 V | always+boot | rk806:295 |
| **P1 USB/PHY** | `vcc_3v3_s0` | RK806 PLDO4 | 3.3 V | always+boot | rk806:306 |
| **P1 PHY** | `avdd_0v75_s0` | RK806 NLDO3 | 750 mV | always+boot | rk806:364 |
| **P1 PHY** | `vdd_0v85_s0` | RK806 NLDO4 | 850 mV | always+boot | rk806:375 |
| **P1 PHY** | `vdd_0v75_s0` | RK806 NLDO5 | 750 mV | always+boot | rk806:386 |
| **P1 视频** | `vdd_vdenc_s0` | RK806 DCDC4 | init **750 mV** | always+boot | rk806:192 |
| **P2 SD** | `vccio_sd_s0` | RK806 PLDO5 | 1.8–3.3 V | always+boot | rk806:317 |
| **P2 GPU** | `vdd_gpu_s0` | RK806 DCDC1 | 550–950 mV | **仅 boot** | rk806:155 |
| **显示** | `vcc3v3_ktz8868` | 板级 fixed + GPIO3_C5 | 3.3 V（DTS 声明 vin=vcc_1v8_s3） | always+boot | v11:296-304 |
| **大核** | `vdd_cpu_big0_s0` | rk8602 @I2C0 0x42 | 500 mV + N×6.25 mV | always+boot | v11:982-997 |
| **大核** | `vdd_cpu_big1_s0` | rk8603 @I2C0 0x43 | 同上 | always+boot | v11:999-1014 |
| **NPU** | `vdd_npu_s0` | rk8602 @I2C2 0x42 | 550–950 mV | always+boot | v11:1033-1049 |

#### (c) 上电顺序

DTS **没有**显式描述 rail 之间的时序。可确定的是三层约束：

**第 1 层：PMIC 内部（RK806 OTP 决定，源码里看不到）**
```
vcc5v0_sys 稳定
  → DCDC7 vcc_2v0_pldo_s3   (PLDO 输入)
  → DCDC6/5/9/10 + NLDO1 vdd_0v75_s3   (DDR 组)
  → DCDC2 vdd_cpu_lit_s0, DCDC3 vdd_log_s0   (CPU / 逻辑)
  → DCDC8 vcc_3v3_s3
  → PLDO1..6, NLDO1..5
```
> 依据：`rk3588-rk806-single.dtsi:59,61-62` 的 `vcc11-supply`/`vcc13/14-supply` 声明 + §2.1 rail 表。**具体先后由 RK806 OTP 固化，本仓库无源码。**

**第 2 层：Linux regulator core 的使能顺序**
`regulator_register()` 按 DTS 节点出现顺序注册；`always-on`/`boot-on` 在 `regulator_init_complete()` 阶段统一 `regulator_enable()`。顺序 ≈ `rk3588-rk806-single.dtsi` 的书写顺序（DCDC1→DCDC10→PLDO1-6→NLDO1-5，即 `:155→:386`）。

**第 3 层：板级门控（必须串行）**
```
vcc_1v8_s3 稳定
  → aw9110 (I2C8 0x5B) 初始化，GPIO4_B4 按 v11 的 ACTIVE_LOW 驱动
      → wl2868c RESET 释放 (aw9110 pin7)  → wl2868c LDO 输出（摄像头）
      → cps8601 WAKE 释放 (aw9110 pin6)   → cps8601（无线充）
vcc_1v8_s3 稳定
  → GPIO3_C5 = 1 → vcc3v3_ktz8868 稳定
      → ktz8868 (I2C8 0x11) 可访问 → LCD_VSP/VSN → 面板可点
```

**推断（非本仓库证据，需上板验证）**：RK806 的 OTP 上电序列必须已经提供 DDR/CPU/逻辑/3V3/1V8——否则 BootROM 连 DDR 都初始化不了。因此 **EDK2 不应"重配一遍 PMIC 上电序列"，而应"读回校验 + 只改必要的几路"**。

---

### 3.2 充电芯片初始化（sgm41542 / sc89890）

#### sgm41542（本板唯一在用的充电器）

**A 档 —— 没有它电池会掉电 / 无法开机 / 无法充电**

| 动作 | 寄存器 | 为什么必须 | 行 |
|---|---|---|---|
| 退出 shipmode（BATFET_DIS=0） | `0x07` bit5 = 0 | shipmode 下 BATFET 断开，**电池与 SYS 断开 ⇒ 拔掉适配器立刻断电，按电源键无反应** | 1147 / 636-648 |
| 清 HIZ（HIZ_EN=0） | `0x00` bit7 = 0 | HIZ 下 VBUS→SYS 通路被切断，**只靠电池时无法从适配器取电** | 1088-1091 |
| 设 VINDPM | `0x06`[3:0] + `0x0A`[1:0] | 不设则输入欠压点过低，弱适配器/PC USB 口会被拉垮 → **反复掉电重启** | 1113 / 414-457 |
| 设 IINDPM | `0x00`[4:0] | 同上。SDP 场景必须 ≤ 500 mA（DTS 的 2 A 只在 DCP 下安全） | 1124 / 459-484 |

**B 档 —— 没有它"能开机但充电异常"**

| 动作 | 寄存器 | 后果 | 行 |
|---|---|---|---|
| **关看门狗** | `0x05`[5:4]=00，然后 `0x05` bit6=1 | WDT 超时后**停止充电**（SYS 仍由 VBUS/BATFET 供电，不会掉电） | 1083 / 519-562 |
| 设 VREG | `0x04`[7:3] | 4.4 V → code 17 → 0x88。不设则用默认 4.208 V，**电池充不满** | 1103 / 370-396 |
| 设 ICHRG | `0x02`[5:0] | 3 A 上限（DTS 的 10 A 被 clamp） | 1127 / 348-368 |
| 设 Iprechrg | `0x03`[7:4] | 180 mA | 1099 / 325-346 |
| 设 Iterm | `0x03`[3:0] | 300 mA，否则充电永不终止 | 1108 / 299-323 |
| 设 VRECHARGE | `0x04` bit0 | 200 mV 回充阈值 | 1159 / 668-683 |
| 设 VAC_OVP | `0x06`[7:6] | 14 V | 1138-1141 / 651-666 |

**C 档 —— OTG / 可选**

| 动作 | 寄存器 | 说明 | 行 |
|---|---|---|---|
| OTG 电压 5 V | `0x06`[5:4] BOOSTV | **只写参数，不使能** | 1485 / 1207-1233 |
| OTG 限流 1.2 A | `0x06` bit7 BOOST_LIM | 同上 | 1491 / 1235-1260 |
| 使能 OTG | `0x01` bit5 OTG_EN | 由 `vbus5v0_typec` regulator 的 enable 触发（husb311 调用） | 1262-1279 |
| 关 VINDPM/IINDPM 中断 | `0x0A` bit0/bit1 = 1 | 减少无谓中断 | 1149-1156 |

**一个反直觉的点**：`hw_init` 里**只有在"没插适配器"时才设 IINDPM=500 mA 并关充电**（`:1123-1135`）；如果插着适配器开机，hw_init **完全不设 IINDPM**，留给 charger-manager 运行时设。所以"插着电开机 → 前几百 ms 内 IINDPM 是芯片默认值 2.4 A（`SGM4154x_IINDPM_DEF_uA`，`:159`）"——这对 500 mA 的 PC USB 口是危险的。**这是 EDK2 必须自己补的一步。**

#### sc89890（DTS disabled，不需要）

若启用，`sc89890_hw_init`（`:660-732`）会：芯片复位 → 关 WDT → 写 12 个参数 → 设 ADC 转换率 → 关 AUTO_DPDM → 关 HVDCP。参数全部来自 DTS（v11:1189-1200）。**本板不用，跳过。**

---

### 3.3 电量计 cw221X：怎么读，是否影响开机

**怎么读**（详见 §2.8）：
```
电压  : reg 0x02 (H) / 0x03 (L)  →  V_mV = (H<<8 | L) * 5 / 16
SOC   : reg 0x04 (H) / 0x05 (L)  →  ui_soc% = ((H<<8 | L) * 100) / (100 * 256)
电流  : reg 0x0E (H) / 0x0F (L)  →  16-bit 补码
温度  : reg 0x06                 →  T_°C = -40 + raw/2
```
读之前芯片必须处于 ACTIVE（`MODE_CONFIG(0x08) == 0x00`）；若为 SLEEP（0xF0）或 RESTART（0x30），先写 `0x30` → 20 ms → `0x00` → 10 ms（`cw221X_active`，`:272-289`）。

**是否影响开机判定？——不影响。**
1. 不在任何电源链使能路径上，只是 charger-manager 的 `power_supply_get_by_name` 依赖（`rockchip_charger_manager.c:2572-2575`，拿不到只让 **charger-manager** 失败，不影响内核启动）
2. 厂商"低电不开机"逻辑在 `charge-animation`（v11:131-157），而 **`rockchip,uboot-charge-on = <0>`（`:133`）⇒ U-Boot 阶段不做**；`rockchip,android-charge-on = <1>`（`:134`）⇒ 全在 Android
3. `poweron-reason-check = 0x80`（`:142`）：只有按 PWRON 才算"用户开机"，插充电器自动上电**不算**

**给 UEFI 的建议**：只读 `0x02/0x03` + `0x04/0x05` 就够（2 次 I2C 读）；**绝对不要**写 80 字节 profile（会触发 5 s 轮询 + SOC 重算）；需要 ACTIVE 态时只写 `0x08 = 0x00`，不走完整 active 流程。

---

### 3.4 husb311 PD：最小初始化序列，UEFI 是否必须

**最小序列**（`tcpci_husb311.c`）：
```
1. 读 TCPC_VENDOR_ID   == 0x2E99   (否则 ENODEV)         :124-133
2. 读 TCPC_PRODUCT_ID  == 0x0311                          :135-144
3. 写 0xA0 HUSB311_TCPC_SOFTRESET = 0x01                  :62-66
4. 写 0xA1 TCPC_FILTER   = 0x0F   (≈400 µs 去抖)           :74
5. 写 0xA2 TCPC_TDRP     = 0x04   (≈76.8 ms DRP 占空)      :76
6. 写 0xA3 TCPC_DCSRCDRP = 330    (16-bit, 33 %)           :78
7. 请求 IRQ（GPIO0_C4，低电平）+ enable_irq_wake            :194-203
```
之后是完整 TCPM 状态机（`tcpm.c`），处理 attach/detect、PD 报文、role swap、altmode。

**UEFI 阶段是否必须？——不必须。** 分三个层次：

| UEFI 需要什么 | 需要 husb311 吗 | 替代方案 |
|---|---|---|
| 知道"有没有插适配器" | **不需要** | `&u2phy0_otg { rockchip,typec-vbus-det; }`（v11:1866-1869）用 USB2 PHY 的 BVALID |
| 充电（5 V 基础） | **不需要** | SGM41542 独立工作，BC1.2 D+/D- 检测由它自己做 |
| PD 取电（9 V/12 V/PPS） | 需要 | 无替代；要实现 tcpm 状态机，成本高 |
| USB device/OTG 角色切换 | 需要 | 可固定 `dr_mode`，不做切换 |
| DP altmode 输出 | 需要（+ usbdp_phy0 + mux） | 无替代 |

**结论**：**UEFI 阶段不需要 husb311**。这也解释了 `charge-animation` 的 `uboot-charge-on = 0`——厂商 U-Boot 连充电 UI 都不做，更不会跑 PD 栈。

---

### 3.5 对 EDK2 / Project Mu 的结论

#### 必须在 UEFI 里驱动（否则起不来 / 掉电）

| # | 器件 | 为什么必须 | 最小动作 | 依据 |
|---|---|---|---|---|
| **M1** | **RK806 PMIC**（SPI2，1 MHz，CS0） | 全板电源根 | **不要重写 OTP 序列**。上电后 SPI 读回 `POWER_EN0..5` 校验 always-on 组；只对 `vdd_vdenc_s0`（init 750 mV）等有 init 值的做确认。**使能位语义：使能 = 同时置 BIT(id) 与 BIT(4+id)，禁用 = 只置 BIT(4+id)** | `rk3588-rk806-single.dtsi:11-30,155-386`；`regulator/rk806-regulator.c:44-45,180-226` |
| **M2** | **SGM41542**（I2C6 0x3B）—— 3 个写 | ①BATFET 若被关 ⇒ 电池断开，拔适配器立刻死 ②HIZ 若置位 ⇒ 无法从 VBUS 取电 ③IINDPM 不设 ⇒ 弱源拉垮导致反复重启 | ①`0x07 bit5 = 0` ②`0x00 bit7 = 0` ③`0x00[4:0] = 500 mA` + `0x06[3:0] = 4.5 V` | `sgm41542_charger.c:1088-1091,1113,1124,1147`；v11:1142-1157 |
| **M3** | **关充电看门狗**（同一颗 SGM41542） | 不关则 40/80/160 s 后停止充电 | `0x05[5:4] = 00`，然后 `0x05 bit6 = 1` | `sgm41542_charger.c:519-562` |
| **M4** | **显示电源链**（仅当 UEFI 需要出图） | 不出图就是黑屏；不影响启动 | GPIO3_C5=1 → ktz8868 10 条寄存器写（`:60-71`）→ GPIO0_C3=1 / GPIO3_C6=1 → 面板 reset(GPIO3_B4)/enable(GPIO3_C2) → PWM6 + GPIO1_A1 | `ktz8868-regulator.c:60-71,77-101`；v11:296-304,1441-1460,374-403,61-100 |

> **M1 补充**：RK806 的 OTP 上电序列在本仓库**没有源码**（`drivers/mfd` 不在 checkout）。所以"读回校验"是唯一可静态论证的做法。若实测某路没起来，才需按 `POWER_EN` 逐路补。

#### 可以做（提高体验，但不阻塞启动）

| 器件 | 做什么 | 收益 | 风险 |
|---|---|---|---|
| SGM41542 | 补 VREG 4.4 V（`0x04[7:3]=17`）、ICHG、Iterm、Iprechrg、VRECHARGE | 插电能充 | 低 |
| SGM41542 | 使能 OTG（`0x01 bit5`）供 USB host 供电 | 能给外设供电 | 中（需配合 role 判断，否则可能反灌） |
| cw221X | **只读** `0x02/0x03` + `0x04/0x05` 做低电策略 | 防止低电开机后立刻关机 | 低（纯读） |
| rk8602/rk8603 (I2C0) | 显式设压 + 使能 | 大核可用 | 中（电压写错会不稳/烧） |

#### 可以完全交给 OS（UEFI 跳过）

| 器件 | 理由 | 依据 |
|---|---|---|
| **rk8602@I2C0 0x42 / rk8603@I2C0 0x43**（大核） | A55 小核（`vdd_cpu_lit_s0`，RK806 DCDC2）足够跑完 UEFI | v11:982-1014；`rk860x-regulator.c:469-564` |
| **rk8602@I2C2 0x42**（NPU） | 与启动无关 | v11:1033-1049 |
| **wl2868c**（I2C2 0x2F） | 摄像头专用；7 路 LDO 全部非 boot-on；被 aw9110 门控 | v11:1050-1101；`wl2868c-regulator.c:116-131,200-246` |
| **aw9110 / aw95016**（I2C8 0x5B / 0x20） | 只门控摄像头/马达/无线充/闪光灯 | v11:1412-1439 |
| **dio4480**（I2C6 0x43） | 耳机模拟开关 | `usb/typec/mux/dio4480.c:388-464` |
| **cps8601**（I2C2 0x41） | 无线充 + 触控笔；固件下载是长 I2C 事务 | `cps8601_wl_charger.c:559-618,936-1027` |
| **sc89890**（I2C6 0x6A） | **DTS 已 status="disabled"** | v11:1186 |
| **sc8551**（I2C6 0x66） | 快充电荷泵；POR 默认关闭；误配会灌 VBAT | `sc8551_charger.c:1704-1731,2137-2203` |
| **husb311**（I2C6 0x4E） | 不必须；VBUS 检测走 u2phy0 即可 | `tcpci_husb311.c:62-84,149-206`；v11:1866-1869 |
| **rockchip-charger-manager** | 纯 Linux 策略状态机 | `rockchip_charger_manager.c:2546-2668` |
| **cw221X 的 profile 下载** | 只在 profile 不匹配时做，耗时 5 s | `cw221x_battery.c:949-996` |

#### 一句话总结

> **UEFI 只需要碰 2 颗芯片的 6 个寄存器**：RK806（SPI2，读回校验，必要时补使能位）+ SGM41542（I2C6 0x3B，清 shipmode / 清 HIZ / 设 VINDPM+IINDPM / 关 WDT）。要出图再加 ktz8868（I2C8 0x11）的 10 条寄存器写 + 4 个 GPIO。其余全部交给 Linux。

---

## 4. 时序依赖速查（移植时按此顺序）

```
[T+0]  适配器插入 / 电池接入
         │
         ├─(硬件) SGM41542 BATFET 默认通 → vcc5v0_sys = 5 V（或电池 3.0–4.4 V 经 SYS）
         ▼
[T+1]  RK806 OTP 上电序列（源码不可见）
         DCDC6/5/9/10 + NLDO1  →  DDR 组
         DCDC2/3               →  CPU 小核 + 逻辑
         DCDC7                 →  PLDO 输入 2.0 V
         DCDC8                 →  3.3 V
         PLDO1..6 / NLDO2..5   →  PHY / IO
         ▼
[T+2]  SoC BootROM / miniloader（DDR 训练）   ← 此时 CPU/DDR rail 必须已稳
         ▼
[T+3]  UEFI/MU 启动
         ├─ 必需: SPI2 读回 RK806 POWER_EN0..5 校验
         ├─ 必需: I2C6 0x3B 写 0x07[5]=0, 0x00[7]=0, 0x00[4:0]=IINDPM,
         │                     0x06[3:0]=VINDPM, 0x05[5:4]=00 + bit6=1
         └─ 可选: I2C6 0x64 读 SOC / 电压（低电策略）
         ▼
[T+4]  显示（若需要）
         GPIO3_C5 = 1  (vcc3v3_ktz8868) → 等 vcc 稳定
         I2C8 0x11 写 10 条（ktz8868_en_default_reg）
         GPIO0_C3 = 1 (LCD_VSP)   GPIO3_C6 = 1 (LCD_VSN)
         GPIO3_B4 面板 reset（ACTIVE_LOW，低→高），delay 5 ms
         GPIO3_C2 面板 enable，delay 0
         DSI 初始化序列（panel-init-sequence，v11:404-868）
         背光: PWM6 25 kHz + GPIO1_A1 = 1
         ▼
[T+5]  交给 Linux
         ├─ rk860x (I2C0) 使能大核
         ├─ rk860x (I2C2) 使能 NPU
         ├─ aw9110 → wl2868c（摄像头）/ cps8601（无线充）
         ├─ charger-manager 接管 SGM41542 + sc8551 快充状态机
         └─ cw221X 周期读电量
```

---

## 5. 寄存器速查（EDK2 直接可用）

### 5.1 SGM41542（I2C6，7-bit addr = 0x3B，8-bit reg / 8-bit data）

| Reg | 名称 | 关键位 | 本板目标值 |
|---|---|---|---|
| 0x00 | CHRG_CTRL_0 | bit7 HIZ_EN；bit[4:0] IINDPM（100 mA + N×100 mA，0x1F = 2 A 上限） | HIZ=0；IINDPM 500 mA ⇒ 0x04 |
| 0x01 | CHRG_CTRL_1 | bit4 CHRG_EN；bit5 OTG_EN；bit7 PFM_DIS | 充电时 bit4=1；OTG 时 bit5=1 |
| 0x02 | CHRG_CTRL_2 | bit[5:0] ICHRG（60 mA/step，max 3 A） | 3 A ⇒ 50 ⇒ 0x32 |
| 0x03 | CHRG_CTRL_3 | bit[7:4] Iprechrg；bit[3:0] Iterm（均 60 mA/step） | 180 mA ⇒ 2；300 mA ⇒ 4 ⇒ 0x24 |
| 0x04 | CHRG_CTRL_4 | bit[7:3] VREG（3.856 V + N×32 mV）；bit0 VRECHARGE | 4.4 V ⇒ 17 ⇒ 0x88 + bit0 |
| 0x05 | CHRG_CTRL_5 | bit[5:4] WDT_TIMER；bit6 WDT_RST；bit3 SAFETY_TIMER | WDT 关 ⇒ 0x40（bit6=1，[5:4]=00） |
| 0x06 | CHRG_CTRL_6 | bit[7:6] VAC_OVP；bit[5:4] BOOSTV；bit7 BOOST_LIM；bit[3:0] VINDPM | 14 V OVP + 4.5 V VINDPM |
| 0x07 | CHRG_CTRL_7 | bit5 BATFET_DIS；bit3 BATFET_DLY | **bit5 = 0**（清 shipmode） |
| 0x08 | CHRG_STAT (RO) | bit7 VBUS_GOOD；bit2 PG_STAT；bit[4:3] CHG_STAT；bit[7:5] VBUS_STAT | — |
| 0x09 | CHRG_FAULT (RO) | — | — |
| 0x0A | CHRG_CTRL_a | bit1 VINDPM_INT；bit0 IINDPM_INT（1 = 禁用） | 0x03 |
| 0x0B | CHRG_CTRL_b (RO) | PN_ID = 0x68（`val & 0x78`） | 校验用 |
| 0x0E | INPUT_DET | bit7 DPDM_ONGOING | — |

### 5.2 RK8602 / RK8603（I2C0，7-bit addr 0x42 / 0x43）

| Reg | 用途 | 位 |
|---|---|---|
| 0x00 | VSEL0_A | **bit7 BUCK_EN**；bit6 MODE(FPWM)；bit[5:0] NSEL（仅 chip 00/01） |
| 0x01 | VSEL1_A | sleep 使能（bit7）/ sleep NSEL |
| 0x02 | CONTROL | bit7 OUTPUT_DISCHG；bit[6:4] SLEW；**bit2 CTL_RESET** |
| 0x03 | ID1 | 低 4 位 == 0xA（rk8602/8603） |
| 0x06 | VSEL0_B | **bit[7:0] NSEL（chip 02/03 的有效电压寄存器）** |
| 0x07 | VSEL1_B | sleep NSEL |
| 0x08 | MAX_SET | 电压上限（`limit-microvolt`） |

**VOUT = 0.5 V + NSEL × 6.25 mV**（chip 02/03）
**本板（`suspend-voltage-selector = 1`）**：`en_reg = 0x00`、`vol_reg = 0x06`、`sleep_reg = 0x07`、`sleep_en_reg = 0x01`

### 5.3 ktz8868（I2C8，7-bit addr 0x11）

```
0x0C=0x32  0x0D=0x28  0x0E=0x28  0x09=0x99  0x02=0xBB
0x03=0x8D  0x08=0x3F  0x11=0x77  0x15=0x58  0x01=0x01
```
前置：`GPIO3_C5 = 1`；后置：`GPIO0_C3 = 1`（VSP）、`GPIO3_C6 = 1`（VSN）

### 5.4 cw221X（I2C6，7-bit addr 0x64）—— 只读用法

```
读 0x02..0x03 (大端) → V_mV = raw * 5 / 16
读 0x04..0x05 (大端) → SOC% = raw * 100 / 25600
读 0x00            → 必须 0xA0
读 0x08            → 0x00 = ACTIVE（否则先写 0x30, 20ms, 0x00, 10ms）
```

### 5.5 RK806（SPI2，CS0，1 MHz）—— 使能位语义

```
POWER_EN0 : BUCK1..BUCK4   (bit0..3)
POWER_EN1 : BUCK5..BUCK8   (bit0..3)
POWER_EN2 : BUCK9..BUCK10  (bit0..1)
POWER_EN3 : NLDO1..NLDO4   (bit0..3)
POWER_EN4 : PLDO1,PLDO2,PLDO3,PLDO6   (bit1,2,3,0)
POWER_EN5 : PLDO4,PLDO5,NLDO5         (bit0,1,2)

使能第 n 路 : 写 (BIT(n) | BIT(4+n))
禁用第 n 路 : 写  BIT(4+n)
写 0x00     : 无动作
```

---

## 6. 风险与待验证项

| # | 风险 | 说明 | 建议 |
|---|---|---|---|
| **R1** | **RK806 上电默认状态未知** | `drivers/mfd` 不在 checkout，OTP 序列无源码。EDK2 若假设"某路默认没开"而强行使能，可能与 OTP 冲突 | 上板 SPI 读回 `POWER_EN0..5` + 各 VSEL 寄存器，与实际电压对照，形成基线表 |
| **R2** | **rk8602/rk8603 无 init 电压** | DTS 只有 min/max（550–1050 mV），无 `regulator-init-microvolt`。Linux 只置使能位，电压取芯片默认 VSEL | 上板测 `vdd_cpu_big0_s0` 上电电压；EDK2 若要开大核必须显式写 `0x06` |
| **R3** | **`vcc3v3_ktz8868` 的 vin 声明可疑** | DTS 写 `vin-supply = <&vcc_1v8_s3>`（1.8 V）却叫 "3v3"（v11:303）。`regulator-fixed` 的 `vin-supply` 只影响使能顺序不影响电压，但名称与输入不符值得怀疑是笔误 | 上板测该轨实际电压；不要据名字推断 |
| **R4** | **两颗 ktz8868 同地址** | I2C7 0x11（v11:1387-1403，名字带 `-DUMMY`，无 enable-gpios）与 I2C8 0x11（v11:1441-1460，真节点）都是 `status="okay"`；面板同时引用 `vsp0/vsn0`（i2c8）和 `vsp1/vsn1`（i2c7） | 上板 I2C 扫描两条总线；若只有一颗，删除 dummy 节点 |
| **R5** | **SGM41542 的 IINDPM 在"插电开机"路径下不设** | `hw_init` 只在 `PG_STAT==0` 时设 IINDPM（`:1123-1135`）；插着电开机时用芯片默认 2.4 A（`:159`） | EDK2 必须无条件写 IINDPM（§3.2 A 档） |
| **R6** | **sc8551 误配风险** | 若在 UEFI 里误开 regulation，VBUS 会直灌 VBAT | **不要碰 sc8551** |
| **R7** | **aw9110 shdn_en 极性** | v11 = ACTIVE_LOW，v12 = ACTIVE_HIGH（§0.3）。极性反 ⇒ aw9110 关断 ⇒ wl2868c/cps8601 失控 | 严格按 v11；若移植 v12 需同步改 |
| **R8** | **cps8601 固件下载** | `download_fw_if_need` 会重置芯片并灌 1570 行固件 | UEFI 不要碰 cps8601 |
| **R9** | **`charge-animation` 的 `uboot-charge-on = 0`** | 厂商 U-Boot **不做**充电动画/低电判定 | EDK2 也**不需要**做；若产品要求"充电时不开机只显示电量"，那是新增需求，不是复刻 |
| **R10** | **vcc2v5_pcie20 与 SSD** | `ssd-v11.dts:21-31` 用 GPIO3_C3 使能 2.5 V 给 PCIe（SSD），`startup-delay-us = <5000>`；`&pcie2x1l1` 的 `vpcie3v3-supply` 指向它（`:234`） | 若 UEFI 要支持 SSD 启动，这是**第 4 颗必须驱动的器件**（只需拉一个 GPIO + 等 5 ms） |

---

## 7. 本次未覆盖 / 无源码的部分

| 主题 | 缺什么 | 影响 |
|---|---|---|
| RK806 SPI 协议细节（帧格式、CRC、读写命令） | `drivers/mfd/rk806-core.c` 不在 checkout | EDK2 需从 edk2-rk3588 现有实现或 RK806 datasheet 补齐 |
| aw9110 / aw95016 GPIO 驱动 | `drivers/gpio/` 不在 checkout | 只能确认 DTS 用法，无法确认寄存器初始化序列 |
| `rockchip,typec-vbus-det` 实现 | `drivers/phy/rockchip/` 不在 checkout | VBUS 检测的寄存器级细节未知 |
| `simple-battery` 的 of 解析 | 在 `power_supply_core.c`（本树有文件但未逐行读） | 属性名到 `power_supply_battery_info` 字段的映射是标准 upstream 行为 |
| 面板 NT36532E 的 DSI 初始化序列 | v11:404-868（`panel-init-sequence`）有完整数据，但解码属于显示任务 | 本报告只到"电源就绪"为止 |
| PMIC OTP 上电时序 | 硬件固化，无源码 | 见 R1 |

---

*报告完成时间：2026-12-06 · 基线 v11 · 全部结论来自源码静态阅读，未上板验证*
