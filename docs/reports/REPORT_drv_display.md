# 显示通路拆解报告（RK3588S / 讯飞 SU30 Pro / 3024×2016@60 双通道 DSI + DSC）

**代码基线**：`/root/gift/kernel-rk3588s`（android_12_kernel_RK3588S，HEAD d8dd52a）
**板级 DTS（按要求已全部改用 v11）**：
- `arch/arm64/boot/dts/rockchip/rk3588s-tablet-su30pro-v11.dtsi`（下文简称 **v11.dtsi**）
- `arch/arm64/boot/dts/rockchip/rk3588s-tablet-su30pro-ssd-v11.dts`
- SoC：`arch/arm64/boot/dts/rockchip/rk3588s.dtsi`（下文简称 **soc.dtsi**）

> 行号约定：所有 DTS 行号均为 v11。v11 与 v12 在显示相关节点上**逐字节相同**（diff 仅 4 处：cps8601 `support-irq-wake`、aw9110 `shdn_en` 极性、pwm10 pinctrl 注释、model/compatible），v12 在 1028 行插入了一行，故 v12 行号 = v11 行号 + 1（≥1028 部分）。
> `drivers/phy/rockchip/phy-rockchip-samsung-dcphy.c` 不在 sparse-checkout 内，本报告用 `git show HEAD:...` 只读读取（未改动工作区）。

---

## 0. 一句话结论

面板是 **Novatek NT36532E TDDI**（显示 DSI + 触摸 SPI 同一颗芯片），显示链路为：
**VOP2 VP2 →（DSC0 + DSC1 各压一半）→ DSI2 双控制器（dsi0 + dsi1，4+4 lane，各 1.2 Gbps/lane）→ NT36532E**。
四路模拟电源 VSP0/VSN0/VSP1/VSN1 由**两颗 KTZ8868（I2C7 与 I2C8 上各一颗，同地址 0x11）**提供，背光由 **PWM6 → KTZ8868 内置 LED 驱动**调光。

EDK2/MU 必须复刻的**不可省略序列**见第 9 节（9 步），其余（DRM 框架、IOMMU、色彩管理、gamma、AFBC、writeback、HDR、PSR、VRR…）可全部省略。

---

## 1. 硬件资源速查表（EDK2 直接照抄）

| 资源 | 地址/编号 | 出处 |
|---|---|---|
| VOP2 | `0xFDD90000`（0x4200）+ gamma LUT `0xFDD95000` | soc.dtsi:3894-3897 |
| DSI2 #0 | `0xFDE20000`，64 KiB，IRQ 167 | soc.dtsi:4159-4162 |
| DSI2 #1 | `0xFDE30000`，64 KiB，IRQ 168 | soc.dtsi:4199-4202 |
| DSI GRF（`rockchip,grf`=`vop_grf`） | `0xFD5A4000`，DSI0 用 +0x0000，DSI1 用 +0x0004 | soc.dtsi:2200-2202；dw-mipi-dsi2-rockchip.c:2023-2039 |
| MIPI DCPHY0 / 1 | `0xFEDA0000` / `0xFEDB0000` | soc.dtsi:5927-5929, 5943-5945 |
| DCPHY GRF0 / 1 | `0xFD5E8000` / `0xFD5EC000` | soc.dtsi:2336-2343 |
| 时钟 | `PCLK_DSIHOST0/1`、`CLK_DSIHOST0/1`、`DCLK_VOP2`、`PCLK_MIPI_DCPHY0/1`、`CLK_USBDPPHY_MIPIDCPPHY_REF` | soc.dtsi:4163-4164, 4203-4204, 5931-5933 |
| VOP 关键时钟 | `PLL_V0PLL = 1 187 744 000`，`ACLK_VOP = 800 MHz` | v11.dtsi:1929-1931 |
| 面板复位 | `gpio3 RK_PB4`，**ACTIVE_LOW**，pinctrl 下拉 | v11.dtsi:387, 1632-1634 |
| 面板/背光使能 | `gpio3 RK_PC2`（ACTIVE_HIGH，panel enable-gpios，值为 0） | v11.dtsi:386 |
| 背光 BL_EN | `gpio1 RK_PA1`（ACTIVE_HIGH，pwm-backlight 的 enable-gpios） | v11.dtsi:99 |
| VSP_EN / VSN_EN | `gpio0 RK_PC3` / `gpio3 RK_PC6`（KTZ8868 输出使能） | v11.dtsi:1449-1460, 1622-1629 |
| 背光 PWM | `pwm6` ch0，period 25000 ns，pinctrl `pwm6m1_pins` | v11.dtsi:63, 1738-1741 |
| KTZ8868 | I2C7@0x11（提供 outp1/outn1）、I2C8@0x11（提供 outp0/outn0） | v11.dtsi:1387-1403, 1441-1461 |
| 面板 3.3V | `vcc3v3_ktz8868`：`always-on`+`boot-on`，**enable = gpio3 RK_PC5**（ACTIVE_HIGH），vin=`vcc_1v8_s3` | v11.dtsi:296-304 |

显示子系统路由：`&dsi0` 由 **VP2** 驱动（`dsi0_in_vp2` okay、`dsi0_in_vp3` disabled，v11.dtsi:921-927），`route_dsi0.connect = <&vp2_out_dsi0>`（v11.dtsi:941-946）。VP2 的可用图层被 DTS 限定为 `CLUSTER1|ESMART1`，primary 为 `ESMART1`（v11.dtsi:1953-1956）。

---

## 2. 上电时序（问题 1）

### 2.1 Linux 实际调用链（逐步骤，含毫秒值）

调用顺序（`CONFIG_LCM_NT36532E_SU30PRO=y` 分支，理由见 2.3）：

```
dw_mipi_dsi2_encoder_atomic_enable()            dw-mipi-dsi2-rockchip.c:951-995
 ├─ encoder_mode_set()                          :911-949   (拷贝 mode 到 master+slave, 算 mipi_pixel_rate)
 ├─ get_lane_rate() + set_lane_rate()           :504-580   (算 1200Mbps/lane, phy_configure)
 ├─ drm_panel_prepare()                         :971-974   ← 电源 + 复位在这里
 ├─ dw_mipi_dsi2_pre_enable()                   :830-858   ← DSI2 + DCPHY 起来
 ├─ drm_panel_xfer(panel, true)                 :978-980   ← panel-init-sequence(含 PPS) 在这里发
 ├─ dw_mipi_dsi2_enable()                       :860-884   ← 进 video mode
 └─ drm_panel_enable()                          :988-989   ← backlight_enable()
```

> ⚠️ 上游顺序：DRM helper 先使能 **CRTC（VOP2）** 再使能 **encoder（DSI2）**（drm_atomic_helper.c:1355-1377），所以 `vop2_crtc_atomic_enable` 在整条 DSI/面板序列**之前**就跑完了。但此时 `standby` 尚未释放、像素还没出来，真正出图要等 DSI 进 video mode。EDK2 不必强绑这个顺序，但**建议照抄**（VOP2 先配好时序再放开 DSI）。

**面板 prepare（panel-simple.c:754-835）在 CONFIG_LCM 分支下的精确动作：**

| # | 动作 | 延时 | 出处 |
|---|---|---|---|
| 1 | `regulator_bulk_enable(vsp0, vsn0, vsp1, vsn1)` —— 四路一起上 | — | panel-simple.c:549-563 |
| 2 | `msleep(15)`（**硬编码 15ms，不是 DTS 的 prepare-delay-ms=10**） | 15 ms | panel-simple.c:800-803 |
| 3 | `reset_gpio = 1`（reset 是 ACTIVE_LOW，即**先释放/拉高**） | — | :806 |
| 4 | `msleep(reset-delay-ms = 5)` | 5 ms | :808-809 |
| 5 | `reset_gpio = 0`（**拉低 = 复位有效**） | — | :811 |
| 6 | `msleep(1)` → `reset=1` → `msleep(1)` → `reset=0`（一次额外的 1-0-1-0 抖动脉冲） | 1+1 ms | :813-818 |
| 7 | `msleep(init-delay-ms = 10)` | 10 ms | :820-821 |
| 8 | **不在这里发 init sequence**（CONFIG_LCM 分支把 `panel_simple_xfer_dsi_cmd_seq` 注释掉了） | — | :823-827 |
| 9 | `prepared = true`，`g_if_panel_display_on = true` | — | :829-833 |

**面板 enable（panel-simple.c:837-850）**：只 `msleep(enable-delay-ms = 0)`，然后把 `enabled` 置真；**背光在 `drm_panel_enable()` 里随后打开**（drm_panel.c:152-171：先 `funcs->enable`，再 `backlight_enable(panel->backlight)`，见 drm_panel.c:165）。

**关闭（`atomic_disable`，dw-mipi-dsi2-rockchip.c:462-502，CONFIG_LCM 分支）**：
`drm_panel_disable()`（先 `msleep(disable-delay-ms=60)`，panel-simple.c:626-639，注意**此处并不会关背光**，背光由 `drm_panel_disable` 之外的 backlight 子系统处理）→ `dw_mipi_dsi2_disable()`（IPI 关 + 回 command mode）→ `drm_panel_xfer(panel,false)`（发 exit sequence：`05 00 01 28` 显示关、`05 14 01 10` 睡眠入+20ms）→ `dw_mipi_dsi2_post_disable()`（关中断、`PWR_UP=RESET`、DCPHY power_off）→ `drm_panel_unprepare()`（`msleep(100)` 后按 vsn0→vsp1→vsn1→vsp0 顺序关电源，panel-simple.c:683-687、580-606）。

### 2.2 四路电源的真实来源（KTZ8868 寄存器序列）

KTZ8868 是一个 **LCD bias（VPOS/VNEG）+ 4 串 LED 背光驱动** 的二合一芯片，驱动在 `drivers/regulator/ktz8868-regulator.c`（不是 `drivers/video/backlight/` 下，DTS 里 `compatible="ktz8868"` 只匹配这一个驱动，全树 grep 亦仅此一处 + panel-simple 里的 `shutdown_ktz8868()`）。

`ktz8868_regulator_enable()`（ktz8868-regulator.c:77-101）做的事情，**顺序固定**：

```
读 reg 0x01 (BACKLIGHT_ENABLE)，若 bit0==0，则一次性写入以下 10 个寄存器（ktz8868-regulator.c:60-71, 87-88）：
  0x0C LCD_BOOST_CFG            = 0x32
  0x0D OUT_CFG_VPOS             = 0x28     ← VPOS 电压档位
  0x0E OUT_CFG_VNEG             = 0x28     ← VNEG 电压档位
  0x09 LCD_BIAS_CFG1            = 0x99
  0x02 BL_CFG1                  = 0xBB
  0x03 BL_CFG2                  = 0x8D
  0x08 BL_EN                    = 0x3F     ← 使能 LED 串（背光功率级）
  0x11 BL_OPTION2               = 0x77
  0x15 PWM_UP_DOWN_RAMP_AND_IFS = 0x58
  0x01 BACKLIGHT_ENABLE         = 0x01     ← 最后使能整片
然后 gpiod_set_value(outp/outn 的 enable-gpios, 1)
```

- **VPOS 电压**：`regulator-min/max` 用线性表 4.0V 起、50mV 步进、46 档（ktz8868-regulator.c:39-42），`vsel_reg=OUT_CFG_VPOS/VNEG`（:181）。DTS 未指定电压，故用默认 0x28。
- **两颗芯片的分工**：I2C8 那颗带 `enable-gpios`（VSP_EN=gpio0_PC3 / VSN_EN=gpio3_PC6），I2C7 那颗的 outp1/outn1 是 **"DUMMY"**（只有 vin-supply，没有 enable-gpios，v11.dtsi:1394-1402）。panel-simple 按 `vsp0,vsn0,vsp1,vsn1` 的顺序 bulk_enable（panel-simple.c:1081-1087），因此四路是**几乎同时**上电的，Linux 并没有做 VSP→VSN 的先后错开。
- ⚠️ **EDK2 需要按硬件实际时序验证**：Linux 侧"同时上电"只是 regulator 框架的结果，不等于面板 datasheet 要求。建议按 VSP0/VSP1 先于 VSN0/VSN1（或 datasheet 顺序）加 1-5ms 间隔，并保留回读能力。

### 2.3 关于 CONFIG_LCM_NT36532E_SU30PRO（关键判断）

- Kconfig 选项存在：`drivers/gpu/drm/panel/Kconfig:512-515`（bool）。
- **板级 DTS 无条件定义它**：`rk3588s-tablet-su30pro-ssd-v11.dts` 第 8-10 行
  ```
  #ifndef CONFIG_LCM_NT36532E_SU30PRO
  #define CONFIG_LCM_NT36532E_SU30PRO
  #endif
  ```
  （v12 版本同样如此）——说明厂商确实按"该宏打开"出货。
- 更强证据：该宏还改写了 **DCPHY 的模拟偏置寄存器**（`BIAS_CON2` 0x3223 → **0x3243**，并把 `I_MUX_SEL` 强制为 2=530mV，见 phy-rockchip-samsung-dcphy.c:1273-1306）。这种改动只可能是为这块屏调的。
- ✅ **已确证**：产品 defconfig 就是打开的 —— `arch/arm64/configs/rockchip_su30pro_defconfig:1049 → CONFIG_LCM_NT36532E_SU30PRO=y`（该文件未 materialize 到工作区，用 `git show HEAD:...` 只读读取；同文件 :567 `CONFIG_REGULATOR_KTZ8868=y`、:642 `CONFIG_DRM_PANEL_SIMPLE=y`）。
- 因此 **EDK2 一律按 "=y" 分支实现**；下面"无宏"的差异只作对照。

### 2.4 不启用该宏时的差异（仅作对照）

| 环节 | 无宏 | 有宏（实际） |
|---|---|---|
| prepare 里电源 | `regulator_bulk_enable` + `enable_gpio=1` + `msleep(prepare-delay=10)` | 仅 bulk_enable + `msleep(15)`，**不碰 enable_gpio**（panel-simple.c:765-804） |
| init sequence | 在 prepare 末尾发送（:823-827） | 推迟到 DSI pre_enable 之后由 `drm_panel_xfer` 发送（:726-751） |
| DSI 命令镜像 | 主发完后递归调用 `transfer(slave)`（:1783-1784） | **同一次写操作同时写 master+slave 的 CRI FIFO**（:1702-1708, 1738-1741, 1748-1751, 1764-1766） |
| unprepare | `reset=1, enable=0`，然后关电 | `msleep(100)` 后关电，不动 GPIO（:683-687） |

### 2.5 ★ 面板 enable-gpios（gpio3 RK_PC2）Linux 根本不会拉高——必须由 UEFI 负责

grep 全文可见，`enable_gpio` 只在 `#ifndef CONFIG_LCM_NT36532E_SU30PRO` 的路径里被写过（panel-simple.c:690 `gpiod_direction_output(enable_gpio, 0)`、:772 `... = 1`），**宏打开后这两处都被编译掉**，prepare 只剩电源 + reset（:799-821）。

⟹ **推论（对移植极其重要）**：这块板子上 `gpio3 RK_PC2` 的上电使能是在 **U-Boot/UEFI 里做的**，Linux 从不去驱动它。所以：
1. EDK2 必须自己把 **GPIO3_PC2 拉高并保持**，否则 Linux 启动后屏幕不亮（而 Linux 侧看不出任何报错）；
2. 反过来，若 UEFI 交接时把该脚拉低，会导致 Linux 起来也不亮——交接时务必保持高电平。

### 2.6 KTZ8868 的精确行为（补充）

- `ktz8868_probe()` **完全不发 I2C**：只做 regmap 初始化、取 `power` regulator、注册 outp/outn 两个子 regulator（ktz8868-regulator.c:208-262）。唯一的 I2C 序列是 `ktz8868_en_default_reg[]`，在**第一次 regulator_enable** 时写入（:77-101）。
- 因此 **I2C7 上那颗"DUMMY"芯片即使不存在也能 probe 成功**（这就是它被声明出来的原因：panel 要 bulk_get 四路 supply，缺一路 probe 就 -EPROBE_DEFER，panel-simple.c:1086-1089）。它的 enable 只会往 i2c7@0x11 写失败的 I2C，然后打印错误但返回 0。→ **UEFI 完全不用管 i2c7 和 vsp1/vsn1。**
- 电压档位：`OUT_CFG_VPOS/VNEG = 0x28`，配合驱动线性表（4.0V 起、50mV/档、46 档，:39-42）≈ **±6.0V**（vendored 表含义由寄存器名推断，未见 datasheet）。
- `0x04/0x05 (BL_BRT_LSB/MSB)` 全树从未被写 → **亮度 100% 由 PWM6 决定**。
- enable 顺序：先判 0x01 bit0，未使能才写 10 个寄存器（0x01 最后），然后拉 EN GPIO。所以 **vsp0 那次 enable 才是真正初始化，vsn0 那次只拉 GPIO3_PC6**（因为 0x01 已置位）。
- `shutdown_ktz8868()`（:198-206）只是 `regulator_force_disable(vcc3v3_ktz8868)`（拉低 GPIO3_PC5），**不写寄存器**，且只在触摸挂起路径被调用——EDK2 不需要。

---

## 3. 双通道 DSI（问题 2）

### 3.1 DTS 侧

```
&dsi0 {                                        // v11.dtsi:366-372
    rockchip,lane-rate = <1200>;               // 1200 Mbps/lane（单位见 3.3）
    min-refresh-rate = <60>; max-refresh-rate = <120>;
    auto-calculation-mode;                     // ★ 让控制器自己算 IPI 时序
    rockchip,dual-channel = <&dsi1>;           // ★ 主从绑定
    dsi0_panel: panel@0 { ... dsi,lanes = <8>; ... };   // v11.dtsi:374-397
};
&dsi1 { status = "okay"; };                    // v11.dtsi:929-931（dsi1 上没有 panel 节点！）
```

**dsi1 没有自己的 panel**：panel 只挂在 dsi0 的 `port@1`（v11.dtsi:913-916），dsi1 由 master 直接驱动（`dsi2->slave`）。

### 3.2 驱动侧：lane 数怎么变成 4+4

```
dw_mipi_dsi2_dual_channel_probe()              dw-mipi-dsi2-rockchip.c:1250-1277
  np = of_parse_phandle(dev->of_node, "rockchip,dual-channel", 0);   // &dsi1
  dsi2->data_swap = of_property_read_bool(..."rockchip,data-swap");  // 本板没有 → false
  secondary = of_find_device_by_node(np);
  dsi2->slave = platform_get_drvdata(secondary);   // 拿 dsi1 的 dw_mipi_dsi2
  dsi2->slave->master = dsi2;
  dsi2->lanes /= 2;                                 // ★ 8 → 4
  dsi2->slave->lanes = dsi2->lanes;                 // 4
  slave 继承 auto_calc_mode / channel / format / mode_flags
```

- 调用点：`dw_mipi_dsi2_bind()`，**在 panel/bridge 查找之前**（:1484-1489）；slave 的 bind 会因 `dsi2->master` 非空而直接返回（:1488-1489）。
- `host_attach` 里 dsi2->lanes 来自 panel 的 `dsi,lanes=8`（:1629-1641），随后被除以 2。
- 需要"总 lane 数"的地方再乘回 2：lane rate 计算 `:518`、日志 `:993`。
- 主/从都做 `phy_configure`：`:965-969`（master 一次、slave 一次）。

### 3.3 lane rate 怎么算（DTS 的 1200 是什么单位）

```
dw_mipi_dsi2_get_lane_rate()                   :504-567
  if (dt 有 "rockchip,lane-rate" = 1200)
      if (value >= 80 && value <= 4500) lane_rate = value * USEC_PER_SEC;   // ★ 1200 → 1200 Mbps
      else if (80000..4500000)          lane_rate = value * MSEC_PER_SEC;   // 单位 kbps
  lanes = (slave||master) ? dsi2->lanes*2 : dsi2->lanes;   // 4*2 = 8
  bpp   = mipi_dsi_pixel_format_to_bpp(RGB101010) = 30
  target_pclk = lane_rate * lanes / bpp;        // 1.2e9*8/30 = 320 MHz
  phy_mipi_dphy_get_default_config(target_pclk, bpp, lanes, &phy_opts)   // 主+从各一次
```

- 换算结果：每 link 4 lane × 1.2 Gbps = **4.8 Gbps/link**，共 9.6 Gbps。
- 若不写 `rockchip,lane-rate`，则按 `crtc_clock*bpp/lanes` 计算并对 burst 模式做 `×10/9` 补偿（:534-559）。
- PHY 侧 `hs_clk_rate = target_pclk*bpp/lanes = 1.2 GHz`，`lane_hs_rate = hs_clk_rate/1000 = 1200`（Mbps，:578-579）。

### 3.4 主/从在 VOP2 侧的体现

`dw_mipi_dsi2_encoder_atomic_check()`（:997-1093）在存在 slave 时：
```
s->output_flags |= ROCKCHIP_OUTPUT_DUAL_CHANNEL_LEFT_RIGHT_MODE;   // :1058
if (data_swap) s->output_flags |= ROCKCHIP_OUTPUT_DATA_SWAP;       // :1060（本板无）
s->output_if |= VOP_OUTPUT_IF_MIPI1;                               // :1062
```
即 **"双通道"这个语义完全由 DSI 驱动塞进 crtc_state，VOP2 只是消费者**。

---

## 4. DSC 1.2（问题 3）

### 4.1 PPS 从哪来：藏在 panel-init-sequence 里

v11.dtsi:404 开始是 `panel-init-sequence`，**第一条命令就是 PPS**（v11.dtsi:407）：

```
0a 02 59 12 00 00 AB 30 80 07 E0 0B D0 00 18 02 F4 02 F4 02 00 02 9A ...
^^ ^^ ^^ ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
|  |  |  └─ payload（89 = 0x59 字节）
|  |  └──── payload_length = 0x59 = 89
|  └─────── delay = 2 ms
└────────── data_type = 0x0A = MIPI_DSI_PICTURE_PARAMETER_SET
```
命令头格式 `{data_type, delay, payload_length}` 定义于 panel-simple.c:56-60；所有序列行的第三字节都是长度（对照 `23 00 02 FF 20`、`29 00 0D EC …` 可验证）。

**PPS 关键字段（按面板/DTS 值反解，字节偏移 0-based）**：

| 偏移 | 值 | 含义 | 与 DTS 对照 |
|---|---|---|---|
| 0 | 0x12 | dsc_version = 1.2 | `version-major=1`、`version-minor=2`（v11.dtsi:400-401） |
| 1 | 0x00 | pps_identifier | — |
| 2 | 0x00 | reserved | — |
| 3 | **0xAB** | bits_per_component=10（高 4 位）、linebuf_depth=11（低 4 位） | `dsi,format = RGB101010`（v11.dtsi:396） |
| 4 | 0x30 | — | — |
| 5 | 0x80 | — | — |
| 6-7 | **0x07E0 = 2016** | 画面高 | `vactive = 2016`（v11.dtsi:879-890） |
| 8-9 | **0x0BD0 = 3024** | 画面宽 | `hactive = 3024` |
| 10-11 | **0x0018 = 24** | slice 高 | `slice-height = <24>`（v11.dtsi:399） |
| 12-13 | **0x02F4 = 756** | slice 宽 | `slice-width = <756>`（v11.dtsi:398） |

> ⚠️ 偏移 6-13 的"高/宽、slice 高/宽"排布是**由数值反推**的（v11/v12 与 rk806 平板屏的 PPS 都满足"6=高、8=宽、10=slice 高、12=slice 宽"）。权威结构体 `struct drm_dsc_picture_parameter_set` 在 `include/drm/drm_dsc.h`，**不在本 sparse checkout 内**，请在主仓 `git show HEAD:include/drm/drm_dsc.h` 复核字段顺序后再硬编码。**EDK2 的最稳妥做法是原样复制这 89 字节**，不要自行重算。

厂商还留了两份被注释掉的备选 PPS（v11.dtsi:409-412）：
- `10bit_3x`（3:1，非 0.75 缩放）
- `8bit_3x`（byte3 = 0x89 → 8bpc/linebuf 9）
当前生效的是 **`10bit_3x75`**。

### 4.2 驱动怎么用这些字段

**(a) panel-simple 侧（发送端）**：识别到 `MIPI_DSI_PICTURE_PARAMETER_SET` 时，把 payload 拷进 128 字节的 `panel->pps`（kzalloc 零填），再 `mipi_dsi_picture_parameter_set(dsi, pps)` 发送（panel-simple.c:264-275）。
→ **注意：实际下发的是 128 字节 PPS（89 字节有效 + 39 字节 0 填充）**，EDK2 应保持同样长度。
→ 该面板的 init 序列里**没有** `MIPI_DSI_COMPRESSION_MODE(0x0B)` 命令（对比 rk3588s-evb4-lp4x.dtsi:307-308 那块屏会先发 `07 10 01 01`），即 NT36532E 不需要显式 "compression enable" 包。

**(b) DSI2 侧（解析端）**：`dw_mipi_dsi2_get_dsc_params_from_sink()`（:1329-1417）在 bind 时二次解析同一段 DTS：
```
dsi2->dsc_enable = of_property_read_bool(np, "compressed-data");          // :1352
if (!dsc_enable) return 0;
slice-width / slice-height / version-major / version-minor 读入            // :1363-1368
扫 panel-init-sequence，找到第一条 0x0A 命令，pps = 该 payload              // :1370-1398
dw_mipi_dsi2_pps_check()：version/slice/bpc 与 DTS 交叉校验（只 warn）       // :1290-1327
if (slave)  pps->pic_width /= 2;   // ★ 3024 → 1512，并打印 "change from 3024 to 1512"  :1408-1414
```

**(c) 传给 VOP2**：`atomic_check` 里把 PPS、slice、版本、bpp 打包进 `rockchip_crtc_state`（:1074-1090）：
```
dsc_bpp_x16 = ((pps->pps_4 & 0x3) << 8) | pps->bits_per_pixel_low;   // :1078-1079
s->dsc_enable = 1; s->dsc_sink_cap.version_major/minor/slice_width/slice_height = ...;
memcpy(&s->pps, dsi2->pps, sizeof(struct drm_dsc_picture_parameter_set));   // 128B 全量
```
> ⚠️ 若 `dg_bpp_x16` 的推导与上述 PPS 偏移假设冲突（本报告按 128B 全量复制、不一致只 warn），**不要依赖它**：把 `pps_4`、`bits_per_pixel_low` 的实际偏移在主仓确认。

### 4.3 slice 756×24 是怎么用的

```
vop2_crtc_atomic_enable()                      rockchip_drm_vop2.c:7703-7717
  k = (DUAL_CHANNEL_LEFT_RIGHT) ? 2 : 1;
  vcstate->dsc_id       = (output_if & (MIPI0|HDMI0)) ? 0 : 1;      // 本板 = 0 (DSC0/8K)
  vcstate->dsc_slice_num = hdisplay / slice_width / k;              // 3024/756/2 = 2   ← 每 link 2 个 slice
  vcstate->dsc_pixel_num = min(dsc_slice_num, 4);                   // 2
  vop2_calc_dsc_clk():
     dsc_txp_clk_rate = v_pixclk / (pixel_num * k) = 1187744000/4 = 296 936 000
     dsc_pxl_clk_rate = v_pixclk / (slice_num * k) = 同上
     dsc_cds_clk_rate = v_pixclk / (txp==pixclk ? 4 : 8) = 148 468 000
```
（vop2:7146-7180）

VOP2 把 slice 数写进 DSC 控制寄存器的 `dsc_nslc = ilog2(2) = 1`（vop2:7431）。

### 4.4 10bit RGB101010 是在哪设置的（三处，全部要对齐）

1. **面板侧**：`dsi,format = <MIPI_DSI_FMT_RGB101010>`（v11.dtsi:396）→ `dsi->format`（panel-simple.c:5300-5301, 5365）。
2. **DSI2 侧**：`IPI_DEPTH_10_BITS`（0x6）+ `IPI_FORMAT_RGB/DSC`，写 `DSI2_IPI_COLOR_MAN_CFG(0x0300)`，同时通过 GRF 写 `IPI_COLOR_DEPTH` 和 `IPI_FORMAT`（dw-mipi-dsi2-rockchip.c:712-743）。**注意：DSC 使能时 ipi_depth 被强制成 8bit**（:733-734），因为进 DSC 的是压缩后的 8bit 码流。
3. **VOP2 侧**：`output_mode = ROCKCHIP_OUT_MODE_AAAA`（10bpc，dw-mipi-dsi2-rockchip.c:1010-1013）→ 写 `VP2_DSP_CTRL[3:0]`。

---

## 5. VOP2：3024×2016@60 与双通道生效点（问题 4）

### 5.1 时序参数与寄存器值

DTS（v11.dtsi:876-891）：`hactive=3024, hfp=1392, hsync=16, hbp=100 ⇒ htotal=4532`；`vactive=2016, vfp=26, vsync=2, vbp=140 ⇒ vtotal=2184`；hsync/vsync/de/pixelclk 全为负极性（`active=0`）。

```
vop2_crtc_atomic_enable()                      rockchip_drm_vop2.c:7651-7660（取参数）
  htotal_pw      = (htotal << 16) | hsync_len          = (4532<<16)|16      :7947
  hact_st_end    = (hact_st << 16) | hact_end          = (116<<16)|3140     :7949-7951
  vact_st_end    = (vact_st << 16) | vact_end          = (142<<16)|2158     :7953-7955
  dsp_vtotal     = 2184 ; dsp_vs_end = 2                                    :7979-7984
  dsp_background = 0x80000000（强制黑底）                                    :8067-8068
  out_mode       = 0xF (AAAA/10bpc)                                         :9882-9888
```
寄存器映射（RK3588 用 RK3568 的 VP 布局，`rockchip_vop2_reg.c:1272-1365`）：
`VP2_DSP_HTOTAL_HS_END=0xE48`、`VP2_DSP_HACT_ST_END=0xE4C`、`VP2_DSP_VTOTAL_VS_END=0xE50`、`VP2_DSP_VACT_ST_END=0xE54`、`VP2_DSP_CTRL=0xE00`、`VP2_DUAL_CHANNEL_CTRL=0xE04`、`VP2_CLK_CTRL=0xE0C`、`VP2_DSP_BG=0xE2C`。
（`hact_st = htotal - hsync_start = 4532-4416 = 116`；`vact_st = vtotal - vsync_start = 2184-2042 = 142`，均为**推导值**，建议以 Linux 运行时 `/sys/kernel/debug/dri/*/regs` 回读校准。）

### 5.2 极性

```
dclk_inv = (bus_flags & PIXDATA_DRIVE_NEGEDGE) ? 1 : 0;                  :7725
val  = (flags & NHSYNC) ? 0 : BIT(HSYNC_POSITIVE);                        :7726
val |= (flags & NVSYNC) ? 0 : BIT(VSYNC_POSITIVE);                        :7727
```
本板三者皆负 → `val = 0`（全部负极性）、`dclk_inv = 1`，写入 `DSP_IF_POL[18:16]=0`、`[19]=1`（:7801-7815）。

### 5.3 为什么 clock-frequency = 1 187 744 000（= 2×真实 pixel clock）

`4532 × 2184 × 60 = 593 873 280`，DTS 给的是它的 **2 倍**。原因：crtc_clock 是"VOP 内部 core 时钟"，双通道时 1 个时钟出 2 个像素；驱动再按链路折半：
```
dclk_core = crtc_clock >> 2 = 296 936 000                                :7018,7027
(>600MHz 时再 >>2 才写进 DCLK_VOP 寄存器)                                  :7099-7106
dclk_out  = dclk_core / K (K=2 双通道) = 148 468 000                      :7037-7070
```
V0PLL 被 DTS 精确设定为 1 187 744 000（v11.dtsi:1930-1931），所以 **EDK2 必须配 V0PLL/CRU 到同一频率**，否则 DSI 侧节奏全错。

### 5.4 ROCKCHIP_OUTPUT_DUAL_CHANNEL_LEFT_RIGHT_MODE 在哪生效

| 位置 | 作用 |
|---|---|
| `dw-mipi-dsi2-rockchip.c:1057-1063` | **置位**（有 slave 时），并追加 `VOP_OUTPUT_IF_MIPI1` |
| `vop2:7700-7701` | `DUAL_CONNECTOR_SPLIT` 隐含 LEFT_RIGHT |
| `vop2:7706-7711` | DSC slice 计算 k=2 |
| `vop2:7031-7039, 7113-7140` | dclk_out 与两路 DSC 时钟减半 |
| `vop2:7320-7323` | `dsc_man_mode = 0`（双通道时关手动模式） |
| `vop2:7346-7347` | `dsc_hact_end` 用 k=2 |
| `vop2:7451-7473` `vop2_setup_dual_channel_if()` | ★ **写 `VP2_DUAL_CHANNEL_CTRL[20] = 1`**（`dual_channel_en`），必要时 `[21]`=`dual_channel_swap`；MIPI1 分支写 `DSP_IF_CTRL[10]=mipi_dual_en` |
| `vop2:8052-8057, 1513-1519` | 两个 DSC 都要使能 + 各自 `dsc_cfg_done` |

**VP 的 DSP 时序寄存器只有一份（不折半）**，折半发生在 (a) DSI 接口把左半送 MIPI0、右半送 MIPI1；(b) 两个 DSC 各编码 1512 像素。

### 5.5 VOP2 最小 bring-up 顺序（`vop2_initial()` + enable）

1. `pm_runtime` / PD_VOP 上电（:3836）。
2. 核心时钟 **hclk → aclk → pclk**（:3672-3690, 3842）。
3. `cfg_done_en=1`（REG_CFG_DONE 0x000[15]）、`auto_gating_en=0`（0x008[31]）、`aclk_pre_auto_gating_en=0`（:3875-3882）。
4. `OVL_CTRL[28]=1`、`DSP_IF_POL[28]=1`（imd 立即生效）（:3889-3894）。
5. PD_ESMART / PD_DSC 上电（:3897-3929）。
6. `vop2_layer_map_initial()`（:3930）。
7. `clk_prepare_enable(vp->dclk)`（:3939）。
8. 接口：`DSP_IF_EN[6]=mipi0_en`、`[20]=mux`、`DSP_IF_CTRL[25:24]=pixclk_div`、`DSP_IF_POL[19:16]`（:7801-7819）。
9. `dual_channel_en`（:7451-7473）。
10. DSP 时序块（5.1）。
11. dclk 分频/父钟（:8013-8044，`rockchip_drm_clk.c:200-255`）。
12. DSC 使能（§4.4 序列）。
13. `dsp_background`、`vop2_cfg_done()`（写 0x000 = `GLB_CFG_DONE_EN|BIT(2)|BIT(2)<<16`）。
14. **最后** `standby=0`（:8089，注释明确要求时序有效后再放开）。
15. 平面：`OVL_PORT_SEL/OVL_LAYER_SEL` 映射 → WIN 寄存器（`ESMART1` base 0x200+0x18xx）→ `enable=1` → `cfg_done`。

---

## 6. DSI2 控制器寄存器序列（`auto-calculation-mode` 大幅简化工作量）

DTS 打开了 `auto-calculation-mode`（v11.dtsi:370），这改变了三处行为：

```
pre_enable()                                   dw-mipi-dsi2-rockchip.c:830-858
 1. pm_runtime_get_sync
 2. host_softrst: assert apb reset, 10-20us, deassert;                    :582-595
    REG 0x0000 SOFT_RESET = 0x0; udelay(100); = SYS_RSTN|PHY_RSTN|IPI_RSTN
 3. REG PWR_UP = RESET
 4. MANUAL_MODE_CFG = 0（★ auto 模式，自动算时序）                        :839
 5. phy_init：只写 PHY_MODE_CFG(0x0100: PPI 16bit + lane 数 + DPHY)、
    PHY_CLK_CFG(0x0104: NON_CONTINUOUS + esc_clk_div)，auto 模式下
    ★跳过 PHY_IPI_RATIO / PHY_SYS_RATIO / LP2HS / HS2LP                   :681-693
 6. tx_option: GENERAL_CFG(0x0200)=BTA_EN|EOTP_TX_EN，VCID(0x0204)；
    若 mode_flags 含 MIPI_DSI_MODE_EOT_PACKET → 清 EOTP_TX_EN（本板会清）  :695-710
 7. 中断 mask 全开（PHY/TO/ACK/IPI/FIFO/PRI/CRI）                          :342-361
 8. DCPHY phy_power_on()                                                  :363-372
 9. 若 !MIPI_DSI_CLOCK_NON_CONTINUOUS → PHY_CLK_CFG 改为 CONTINUOUS_CLK     :849-851
10. PWR_UP = POWER_UP；进 COMMAND_MODE（轮询 MODE_STATUS）                   :853-854
11. 递归对 slave 做同样 11 步                                               :856-857

enable()                                       :860-884
 1. GENERAL_CFG 清 BTA_EN
 2. ipi_set(): PIX_PKT_CFG(0x0344) = hdisplay/2 (双通道)                   :754-759
    颜色编码（0x0300 + GRF）
    auto 模式 → ★这里就返回，不写 HSA/HBP/HACT/HLINE/VSA/VBP/VACT/VFP      :763-764
 3. auto 模式：MODE_CTRL=AUTOCALC_MODE，轮询直到 IDLE_MODE（训练完成）      :868-875
 4. VIDEO_MODE：VID_TX_CFG(0x020c) = BLK_*_HS_EN | VID_MODE_TYPE_BURST(2)
    （DTS flags 含 MIPI_DSI_MODE_VIDEO_BURST）；轮询 MODE_STATUS             :385-414
 5. 递归 slave
```

**给 EDK2 的结论**：
- 因为用了 `auto-calculation-mode`，**可以完全不写** `IPI_VID_*` 这一整套时序寄存器（0x0304/0x030c/0x0314/0x031c/0x0324/0x032c/0x0334/0x033c）以及 PHY ratio/lp2hs/hs2lp 的换算式。这是本项目最大的"抄近路"点。
- 但**必须**保留：软复位 → PWR_UP=RESET → MANUAL_MODE_CFG=0 → PHY_MODE_CFG → PHY_CLK_CFG → GENERAL_CFG/VCID → PWR_UP=POWER_UP → AUTOCALC 训练 → VIDEO_MODE(0x020c burst)。
- 命令通道写寄存器：`CRI_TX_PLD(0x02c4)` 逐 4 字节、`CRI_TX_HDR(0x02c0)` 带 `CMD_TX_MODE` 位（LPM=1）；发送前轮询 `CORE_STATUS` 的 `CRI_BUSY|CRT_FIFOS_NOT_EMPTY`（:325-340, 1689-1788）。
- **双通道命令镜像**：一次写同时写 master 和 slave 的 `CRI_TX_PLD`/`CRI_TX_HDR`（:1738-1766）。EDK2 要么照做，要么对两路各发一遍。

---

## 7. MIPI DCPHY（相位/时序最麻烦的一块）

文件：`drivers/phy/rockchip/phy-rockchip-samsung-dcphy.c`（**不在 sparse checkout，用 `git show` 读**）。寄存器基址 `0xFEDA0000/0xFEDB0000`，GRF `0xFD5E8000/0xFD5EC000`。

`phy_power_on` 顺序（:1709-1726）：
```
 1. reset assert（m_phy）                                                   :1711
 2. bias 上电：BIAS_CON0(0x0000)=0x0010, BIAS_CON1(0x0004)=0x0110,
    BIAS_CON2(0x0008)=0x3243（★ CONFIG_LCM_NT36532E_SU30PRO 专用值，
    无宏时为 0x3223）; BIAS_CON4(0x0010) I_MUX_SEL=2 (530mV)              :1273-1306
 3. PLL 配置：CON0(0x0100)=S(scaler)|P(prediv); CON1=dsm（负数取补）;
    CON2(0x0108)=M(fbdiv); [SSC 使能时 CON3/CON4]
    CON5(0x0114)=RESET_N_SEL|PLL_ENABLE_SEL; CON7=PLL_LOCK_CNT(0xf000);
    CON8=PLL_STB_CNT(0xf000)                                              :1377-1406
 4. 时钟 lane 时序：DPHY_MC_GNR_CON0(0x0300)=0xf000,
    DPHY_MC_ANA_CON0(0x0308)=0x7133,
    DPHY_MC_TIME_CON0(0x0330)=HSTX_CLK_SEL(<1500Mbps 才置位)|T_LPX,
    TIME_CON1=0x0334(T_CLK_ZERO/T_CLK_PREPARE), TIME_CON2=0x0338,
    TIME_CON3=0x033c, TIME_CON4=0x0340=0x1f4(20MHz esc),
    速率>1500Mbps 时 DESKEW_CON0(0x0350)=0x9cb1                            :1598-1641
 5. 数据 lane 时序：COMBO_MD0..MD2 / DPHY_MD3 的 ANA_CON0=0x7133、
    TIME_CON0..CON4（每 lane 一套）                                       :1643-1701
 6. PLL 使能 + 轮询 PLL_STAT0(0x0140) 的 PLL_LOCK（1ms×20）                 :1408-1419
 7. lane 使能：DPHY_MC_GNR_CON1(0x0304)=T_PHY_READY(0x2000) + GNR_CON0
    PHY_ENABLE；4 lane 时 COMBO_MD0/1/2 + DPHY_MD3 全部 enable            :1312-1345
 8. reset deassert；usleep_range(100,110)（TSKEWCAL 最大 100us）            :1720-1725
```

- **本板速率 1200 Mbps/lane < 1500 → 不置 `HSTX_CLK_SEL`、不写 `DESKEW_CON0`**（:1616, 1639）。
- PLL 由 `phy_configure` 传入的 `hs_clk_rate`（= 1.2 GHz）反算 prediv/fbdiv/dsm/scaler（:1836-1876, 1878-1893）；参考时钟来自 `CLK_USBDPPHY_MIPIDCPPHY_REF`（soc.dtsi:5932）。
- ⚠️ EDK2 里这块必须逐个寄存器复刻；**没有 `auto-calculation-mode` 兜底**（那只管 DSI2 控制器，不管 PHY）。

---

## 8. 背光：PWM6 + KTZ8868（问题 5）

### 8.1 亮度表映射

DTS（v11.dtsi:61-100）：
```
pwms = <&pwm6 0 25000 0>;          // 40 kHz，polarity=0（正）
brightness-levels = <0 20 20 21 21 ... 254 255>;   // 256 项（v11.dtsi:64-96）
default-brightness-level = <200>;                   // v11.dtsi:98
enable-gpios = <&gpio1 RK_PA1 GPIO_ACTIVE_HIGH>;    // v11.dtsi:99
```
驱动（`drivers/video/backlight/pwm_bl.c`，注意**不是** `pwm-backlight.c`）：
```
max_brightness = 项数 - 1 = 255                                          pwm_bl.c:269-273, 374
scale = max(levels) = 255                                                :572-574
duty  = levels[brightness] * (period - lth) / scale + lth  （lth=0）     :90-107
      = level × 25000ns / 255
```
即 **亮度 n → PWM 占空比 = levels[n]/255 × 25000ns**（默认 200 档 = **19607 ns / 78.4%**；满档 255 = 25000 ns），0 档关背光（并且带一个厂商补丁：首次 unblank 时若 brightness==0 会强制 100，pwm_bl.c:119-122）。

### 8.2 开/关顺序

`backlight_enable()` → `pwm_backlight_update_status()`（pwm_bl.c:109-140）→
```
pwm_apply_state(enabled=1, duty=...)      :126-128
→ pwm_backlight_power_on(): regulator_enable（DTS 无 power-supply，dummy）
                            → post_pwm_on_delay（0）
                            → enable_gpio = 1（GPIO1_A1）                 :55-65
```
关闭反向：`enable_gpio=0` → PWM 停 → regulator off（:68-87）。

**注意顺序：PWM 先起、BL_EN（GPIO1_A1）后拉高**（pwm_bl.c:126-129：先 `pwm_apply_state(duty)` 再 `pwm_backlight_power_on()`，而 power_on 内部是先 `state.enabled=true + pwm_apply_state`、再 `gpiod_set_value(enable,1)`，:55-65）。EDK2 照抄即可，避免亮屏瞬间的闪白。

**寄存器级换算**（pwm-rockchip 驱动）：`period_reg = clk_rate*25000/1e9`、`duty_reg = clk_rate*duty_ns/1e9`；CLK_PWM1 默认 100 MHz 时 = **period 2500 / duty 1961**（默认亮度 200）。极性 NORMAL → `PWM_DUTY_POSITIVE|PWM_INACTIVE_NEGATIVE`。
（`drivers/pwm/pwm-rockchip.c` 未在本 checkout 内，上述换算由 pwm_bl.c:90-107 的 duty 值与 DTS 周期推得，寄存器名待复核。）

与面板的配合：`drm_panel_enable()` 先 `funcs->enable`（空延时 0ms）再 `backlight_enable()`（drm_panel.c:159-168），也就是说 **背光在 video mode 已经开始后才亮**（DSI2 `enable()` 在 `drm_panel_enable` 之前完成，dw-mipi-dsi2-rockchip.c:986-989）。

### 8.3 KTZ8868 与 PWM 的关系

KTZ8868 自带 4 串 LED 驱动，寄存器 `BL_CFG1/2`、`BL_EN=0x3F`、`BL_OPTION2=0x77`、`PWM_UP_DOWN_RAMP_AND_IFS=0x58` 在**第一次 enable 时**一次写好（ktz8868-regulator.c:60-71）；**内核从不写 `BL_BRT_LSB/MSB(0x04/0x05)`**，调光完全靠 PWM6 进芯片的 PWM 输入脚（`PWM2DIG` 相关寄存器也用默认值）。
→ **EDK2 里"亮度"= 只调 PWM6 占空比；I2C 只需上电时写那 10 个寄存器一次。**

⚠️ 待硬件确认：`BL_EN gpio1_A1` 与 KTZ8868 的 `BL_EN` 寄存器是两条独立通路（前者在 pwm_bl 驱动里，后者在 ktz8868 的 I2C 初始化里），二者都必须为高/使能，背光才亮。

### 8.4 `rockchip_drm_backlight.c` 的定位

该文件是 Rockchip 的 DRM 背光抽象（把 backlight 设备挂到 drm_connector 上，支持多屏/分区背光）。本板 DTS **没有** `rockchip,backlight` 之类的引用，背光走标准 `pwm-backlight` + `drm_panel` 的 `panel->backlight` 路径。**EDK2 完全不需要它。**

---

## 9. EDK2 / Project Mu 最小复刻清单

### 9.1 必须复刻（按顺序，缺一不可）

| # | 阶段 | 具体动作 | 依据 |
|---|---|---|---|
| 1 | 供电 | `vcc3v3_ktz8868`：**GPIO3_PC5=1**（等 ≥10ms）→ I2C8@400kHz addr 0x11 → 写 0x0C=0x32, 0x0D=0x28, 0x0E=0x28, 0x09=0x99, 0x02=0xBB, 0x03=0x8D, 0x08=0x3F, 0x11=0x77, 0x15=0x58, **0x01=0x01（必须最后）**。**不要碰 i2c7 那颗 DUMMY 芯片** | ktz8868-regulator.c:60-71, 77-101；v11.dtsi:296-304 |
| 2 | 面板电源 | VSP_EN(gpio0_PC3)=1 → VSN_EN(gpio3_PC6)=1（Linux 同时，建议按 datasheet 加 1-5ms） | v11.dtsi:1449-1460 |
| 3 | 面板复位 | `msleep(15)` → RESET(gpio3_PB4)=1 → 5ms → 0 → 1ms → 1 → 1ms → 0 → 10ms | panel-simple.c:800-821 |
| 4 | DCPHY（两路） | bias(0x3243) → PLL(1.2GHz) → clk/data lane timing → PLL lock → lane enable → reset deassert → 100us | dcphy:1709-1726 |
| 5 | DSI2（两路） | 软复位 → PWR_UP=RESET → MANUAL_MODE=0 → PHY_MODE/CLK → GENERAL/VCID → DCPHY power_on → CONTINUOUS_CLK → PWR_UP=POWER_UP → COMMAND_MODE | dsi2:830-858 |
| 6 | 面板初始化 | 把 `panel-init-sequence`（v11.dtsi:404-866，**第一条就是 89 字节 PPS**）逐条发到两路 CRI FIFO，每条按 header.delay 延时；末两条是 `05 67 01 11`(sleep out,103ms)、`05 00 01 29`(display on) | panel-simple.c:228-321；v11.dtsi:865-866 |
| 7 | VOP2 | VP2 时序寄存器 + `dual_channel_en=1` + 两个 DSC（PPS 128B 写 DSC0/1）+ ESMART1 图层 + `cfg_done` + `standby=0` | §5.5 |
| 8 | 面板使能引脚 | **GPIO3_PC2 = 1 并保持**（Linux 从不碰它，见 §2.5） | v11.dtsi:386 |
| 9 | 视频模式 + 背光 | DSI2 `AUTOCALC` 训练 → `VIDEO_MODE`(burst) → PWM6 使能(40kHz, duty=level*25000/255) → BL_EN(gpio1_A1)=1（GPIO 一定最后） | dsi2:860-884；pwm_bl.c:55-65, 126-129 |

### 9.2 可以省略（Linux 框架/未使用特性）

- DRM 全套：atomic、connector/encoder/bridge、vblank、fbdev、logo/loader_protect、debugfs、CRC、self-test、display-pattern。
- IOMMU（VOP MMU）：线性 framebuffer 用物理地址 + IOMMU bypass 即可；`dma_stop` 流程可省。
- 色彩管理：gamma/cubic LUT、HDR10/SDR2HDR、BCSH、dither、CSC、色彩空间。
- AFBC/tiled 格式、缩放/多区域/镜像/splice、writeback、PSR、VRR/dclk-mode、MCU/EDPI hold、TE 中断。
- 面板的 sysfs 调试入口（`xfer_dsi_cmd_sysfs_node_add`, panel-simple.c:5341）、`shutdown_ktz8868()`、手势/关机钩子。
- `rockchip_drm_backlight.c`、`rockchip_drm_direct_show`、`rockchip_drm_logo`。
- **DSI2 的 IPI 时序寄存器与 PHY ratio/lp2hs/hs2lp 计算**（因为 `auto-calculation-mode`）。

### 9.3 风险点 / 必须先验证的三件事

1. **PPS 结构体字段顺序**（§4.1 的偏移是反推的）。在 `include/drm/drm_dsc.h` 确认，或直接从 Linux 运行时 `/sys/kernel/debug/dri/*/regs` 抓 VOP2 DSC 的 PPS0..PPS31 寄存器原值。
2. **`target_bits_per_pixel_x16` 的实际值**（§4.2(c) 的 `pps_4 & 0x3` + `bits_per_pixel_low` 读法与"10bit_3x75"命名可能有出入）。这个值影响 `dsc_hact_end` 与两路 DSC 时钟，错了会花屏/黑屏。
3. **四路 VSP/VSN 的真实上电顺序**（Linux 是"同时"，可能不满足面板 datasheet）。

### 9.4 建议的调试顺序（最小可视）

先只点亮"黑底 + 一个纯色层"：跳过 DSC（`compressed-data` 关掉、`dsi,format=RGB888`），用单路 DSI 3024 宽跑不通（面板是双通道绑定），所以最小路径其实是：**双通道 + DSC 一起上**，但可以把 PPS 换成 `8bit_3x` 那份（v11.dtsi:412）降低速率压力先验证链路。

---

## 10. 附：关键文件索引

| 内容 | 文件 |
|---|---|
| DSI2 控制器 | `drivers/gpu/drm/rockchip/dw-mipi-dsi2-rockchip.c`（2065 行） |
| VOP2 | `drivers/gpu/drm/rockchip/rockchip_drm_vop2.c`（12086 行）、`rockchip_vop2_reg.c`、`rockchip_vop_reg.h` |
| 面板 | `drivers/gpu/drm/panel/panel-simple.c`（`simple-panel-dsi`，5256-5376） |
| DSC 下发 | 无独立 `drm_dsc.c`；PPS 由 panel-simple（发送）+ VOP2 `vop2_crtc_load_pps`（寄存器）完成 |
| DCPHY | `drivers/phy/rockchip/phy-rockchip-samsung-dcphy.c`（2463 行，**未 checkout**） |
| 背光 | `drivers/video/backlight/pwm_bl.c`、`drivers/regulator/ktz8868-regulator.c` |
| 板级 | v11.dtsi（显示：61-100, 366-946, 1387-1461, 1622-1634, 1738-1741, 1929-1956） |
