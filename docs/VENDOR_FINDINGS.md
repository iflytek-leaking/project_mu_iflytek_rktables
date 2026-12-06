# 原厂驱动研究结论（v11）

来源：原厂内核 `kernel-rk3588s`（HEAD `d8dd52a`），基线 DTS 为 **v11**。
三份深度报告见 `work/REPORT_drv_{power,storage,input}.md`。

---

## 一、存储 / PCIe（会直接导致 bring-up 失败）

| 项 | 原厂事实 | edk2-rockchip 现状 | 必须做什么 |
|---|---|---|---|
| eMMC 控制器 | `mmc@fe2e0000`，`rockchip,rk3588-dwcmshc` → `sdhci-of-dwcmshc.c` | `DwcSdhciDxe` + `DwcSdhciPlatformLib` | 方向对，缺 **ATCTRL 写入**、DLL 锁定超时太短 |
| eMMC 速度 | **仅 HS200 @200MHz**（DT 无 hs400） | 默认**开了 HS400** | **先关 HS400** 验证 |
| eMMC 电压切换 | 不存在（PMIC 常开 3.3/1.8V） | 也不需要 | 可省略，但 Host Ctrl2 的 VDD18 位要对 |
| **SD 卡槽** | **本板没有**（`&sdmmc` 从未 enable） | `RkSdmmcDxe` 仍编进 FV，且**抢 GPIO0_A4** | **整体裁掉**（GPIO0_A4 是霍尔中断） |
| PCIe SSD | `pcie2x1l1` @0xfe180000（**seg3**），PERST=GPIO1_A7，rail=GPIO3_C3，PHY=combphy2_psu | 板级 hook **只实现 seg4** | **必须补 seg3 分支** |
| PCIe WiFi | `pcie2x1l2`（seg4），PERST=GPIO3_PD1，poweren=GPIO0_C7，Gen1 | seg4 有，但 rail 写成 GPIO1_PD7 | 改 rail 为 **GPIO0_C7**，限 Gen1 |
| combo PHY | naneng（`phy-rockchip-naneng-combphy.c`） | 已复刻 ~90% | 补 `force_det_out`（0x64 bit5） |
| link 等待 | 200ms PERST + 2s 轮询 | 100ms + 1s | 拉长到内核量级 |

> **最危险的一条**：`RkSdmmcDxe` 占用了 GPIO0_A4 —— 而它是霍尔传感器的中断脚。
> 本板没有 SD 槽，这个驱动纯属负资产，M3 之前就该裁掉。

## 二、电源 / 充电

### 必须在 UEFI 里驱动（否则起不来 / 掉电）

| # | 器件 | 为什么 | 最小动作 |
|---|---|---|---|
| M1 | **RK806**（SPI2，1MHz，CS0） | 全板电源根 | **不要重写 OTP 序列**；SPI 读回 `POWER_EN0..5` 校验 always-on 组。使能语义：**使能 = 写 BIT(id)|BIT(4+id)；禁用 = 只写 BIT(4+id)** |
| M2 | **SGM41542**（I2C6 0x3B） | ①BATFET 关 ⇒ 拔适配器即死 ②HIZ 置位 ⇒ 无法取电 ③IINDPM 不设 ⇒ 弱源反复重启 | ①`0x07 bit5=0` ②`0x00 bit7=0` ③`0x00[4:0]=500mA` + `0x06[3:0]=4.5V` |
| M3 | 同上 | 充电看门狗 40/80/160s 会停充 | `0x05[5:4]=00`，然后 `0x05 bit6=1` |
| M4 | 显示电源链（仅在要出图时） | 不出图只是黑屏，不阻塞启动 | GPIO3_C5=1 → ktz8868 十条寄存器 → GPIO0_C3=1 / GPIO3_C6=1 → 面板 reset(GPIO3_B4)/enable(GPIO3_C2) → PWM6 + GPIO1_A1 |

### 可以完全交给 OS

`rk8602/rk8603`（大核与 NPU 供电，A55 小核跑 UEFI 足够）、`wl2868c`（摄像头）、
`aw9110/aw95016`（只门控摄像头/马达/无线充）、`dio4480`（耳机模拟开关）、`cw221X`（只读低电判断）。

### 两处归类更正

- `cps8601` **不是稳压器**，是**无线充电接收端**（`power/supply/cps8601/`），不产生任何 RK3588 电源轨
- `dio4480` **不是稳压器**，是 **USB-C 模拟音频开关 + OVP**（`usb/typec/mux/dio4480.c`）

### v11 的坑

`aw9110.shdn_en = gpio4 RK_PB4 GPIO_ACTIVE_LOW`（v12 是 ACTIVE_HIGH）。
**极性搞反 → aw9110 被关断 → 挂在它上面的 wl2868c reset 与 cps8601 wake 全部失效。**

## 三、输入 / RTC / 按键

| 器件 | 原厂事实 | UEFI 结论 |
|---|---|---|
| **触摸 NT36532E**（SPI0） | 无 RST GPIO，复位走 SPI 命令（0x69/0x5A）；读点 cmd=0x00+1 dummy，每指 6B `[id<<3|status] Y X W`，**X 镜像**；INT=GPIO0_D3 上升沿；**必须 host 下发固件**（probe 后 ~14s，resume 重刷） | ❌ **不驱动**。Windows 无 inbox Novatek SPI 驱动，触摸不在启动路径。UEFI 点屏会复位 TDDI，OS 重下固件——属预期行为 |
| **HYM8563** | I2C6 / 0x51 / **100kHz**；初始化 CTL1=0（清 STOP）、CTL2 清中断、TMR_CNT=0、TMR_CTL=0x82；BCD 7B@0x02；VL=1 表示时间无效；CLKOUT 未打开 | ✅ **建议做**。可直接复用 MU 的 `Pcf8563RealTimeClockLib`（地址/寄存器全兼容），只需 BusFrequency=100k、绑 I2C6；勿写 CTL1.STOP |
| **adc-keys** | SARADC **ch1**，VREF 1.8V 12bit；vol-up≈39、vol-down≈949、keyup=4095；最近邻 + keyup 竞争，100ms 轮询 | ✅ **UEFI 必做**（无触摸时唯一导航手段，进 BootManager）。MU 已有 `SaradcLib`，加解码层 + 去抖即可 |
| 霍尔 mh248 | GPIO0_A4，EDGE_BOTH | ❌ |
| vi5300 接近传感器 | 0x6c，上电 5ms + 18 条初始化 + **每次上电下固件** | ❌ |
| I2C4 传感器 | 多 SKU 混排（lsm6dsr / lsm6dsow 同地址），不能据 DTS 断言实物 | ❌ |

> **卫生要求**：SPI0 保持 reset；TP INT、hall、vi5300 XSHUT、各 sensor INT **都不能配成输出**（XSHUT 拉低会让器件掉电）。

## 四、显示

待 `REPORT_drv_display.md` 汇总（VOP2 / DSI2 双通道 / DSC 1.2 / NT36532E 时序 / ktz8868 背光）。

已知：原厂 `dw-mipi-dsi2-rockchip.c`（2065 行）的 `dsc_enable/slice_width/version_major` 等字段
与 EDK2 的 `ROCKCHIP_DSI_PANEL_PROTOCOL` **一一对应**，说明协议结构就是从这份驱动抽出来的；
EDK2 侧的双通道逻辑被 `#if 0` 掉了（`DwMipiDsi2Lib.c:996`），需要恢复。
