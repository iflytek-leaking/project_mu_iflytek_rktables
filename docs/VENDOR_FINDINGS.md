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

### eMMC 的精确序列（EDK2 当前缺的）

原厂 `sdhci-of-dwcmshc.c`：

| 阶段 | 动作 |
|---|---|
| identify | 强制 **375 kHz** |
| ≤ 52 MHz | 关 DLL，预置 `STRBIN = 0x0C100000` |
| > 52 MHz | DLL 软复位 → 写 `5<<16|2<<8|START` → 轮询 LOCKED/TIMEOUT **500 ms** → 写 `ATCTRL(0x540)=0x001D0000` → `TXCLK=0x29000010`、`STRBIN=0x09000004` |
| RESET_ALL | 5 路 CRU reset 先拉低 1 µs 再释放 |

**edk2-rockchip 的差距**：没有写 `ATCTRL(0x540)`；DLL 锁定超时只有 **0.5 ms**（原厂 500 ms）；
STRBIN tapnum 用 **0x3**（原厂 0x4）；没有 CRU 时钟门控与 5 路复位。

### PCIe link 时序（EDK2 要拉长）

PERST 拉低 → 使能 LTSSM → **保持 200 ms** → 释放 → 1 ms → 按 **100 × 20 ms** 轮询
`LTSSM_STATUS(0x300)` 的 BIT16|BIT17 → link up 后再等 50 ms 复检；失败重试 2 轮（含关轨 1 s 后重上电）。

EDK2 现状：100 ms + 1 s 轮询，缺少重试。

### 可以整体省略

`pcie3` PHY 与 `Pcie30PhyLib`（RK3588S 的 DTS 里根本没有该节点）、`suspend-add-ms`、hot-reset、RASDES。

## 二、电源 / 充电

> **⚠️ D9 安全红线：充电链路一律不写。** 下表 M2/M3 已作废，只保留 M1（只读校验）与 M4（显示）。
> 理由与对策见 `docs/DECISIONS.md` 的 D9。

### 必须在 UEFI 里驱动（否则起不来 / 掉电）

| # | 器件 | 为什么 | 最小动作 |
|---|---|---|---|
| M1 | **RK806**（SPI2，1MHz，CS0） | 全板电源根 | **不要重写 OTP 序列**；SPI 读回 `POWER_EN0..5` 校验 always-on 组。使能语义：**使能 = 写 BIT(id)|BIT(4+id)；禁用 = 只写 BIT(4+id)** |
| ~~M2~~ | ~~SGM41542~~ | — | **作废（D9 安全红线）：一个寄存器都不写** |
| ~~M3~~ | ~~充电看门狗~~ | — | **作废（D9）** |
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

## 四、显示（最难的一块）

### 链路

```
VOP2 (VP2) → DSC0 + DSC1（各压一半）→ DSI2 双控制器（dsi0 + dsi1，4+4 lane，1.2 Gbps/lane）→ NT36532E TDDI
```

四路模拟电源 **VSP0/VSN0/VSP1/VSN1** 由 KTZ8868 提供；
背光由 **PWM6 → KTZ8868 内置 LED 驱动**调光。

> **更正**：DTS 里有两个 `ktz8868` 节点，但 **I2C7@0x11 那颗是 DUMMY 芯片，完全不用管**；
> 真正要初始化的只有 **I2C8@0x11**。这是从驱动行为确认的，不是从 DTS 推断的。

### 寄存器基址（可直接抄）

| 资源 | 地址 |
|---|---|
| VOP2 | `0xFDD90000`（gamma LUT `0xFDD95000`） |
| DSI2 #0 / #1 | `0xFDE20000` / `0xFDE30000` |
| DSI GRF | `0xFD5A4000`（DSI0 +0x0000，DSI1 +0x0004） |
| MIPI DCPHY0 / 1 | `0xFEDA0000` / `0xFEDB0000` |
| DCPHY GRF0 / 1 | `0xFD5E8000` / `0xFD5EC000` |
| VOP PLL | `1 187 744 000`；`ACLK_VOP = 800 MHz` |

关键 GPIO：面板复位 `gpio3_PB4`（ACTIVE_LOW）、面板 enable `gpio3_PC2`、
背光使能 `gpio1_PA1`、VSP_EN `gpio0_PC3`、VSN_EN `gpio3_PC6`、PWM6 40 kHz。

### 必须复刻的 8 步（缺一不可）

| # | 阶段 | 动作 |
|---|---|---|
| 1 | 供电 | `GPIO3_PC5=1`（vcc3v3_ktz8868）→ **等 ≥10ms** → I2C8@0x11 写 KTZ8868 十条寄存器 `0x0C=32,0x0D=28,0x0E=28,0x09=99,0x02=BB,0x03=8D,0x08=3F,0x11=77,0x15=58,0x01=01`，**`0x01=0x01` 必须最后写** |
| 2 | 面板电源 | VSP_EN(`gpio0_PC3`) → VSN_EN(`gpio3_PC6`) 拉高。**i2c7 那颗 DUMMY 完全不用管** |
| 3 | 面板复位 | 15ms → RESET(`gpio3_PB4`)=1 → 5ms → 0 → 1ms → 1 → 1ms → 0 → 10ms（驱动里硬编码 15ms，不是 DTS 的 10ms） |
| 4 | **面板 enable** | `gpio3_PC2` **必须由 UEFI 自己拉高并保持** —— 该配置下 Linux 从不驱动这个 enable-gpio，**最容易踩的坑** |
| 5 | DCPHY ×2 | bias = **`0x3243`**（SU30PRO 专用值）→ PLL 1.2GHz → lane timing → lock → 4 lane enable → 复位释放 → 100us。1200Mbps < 1500 故**不置 HSTX_CLK_SEL、不写 DESKEW** |
| 6 | DSI2 ×2 | 软复位 → PWR_UP=RESET → `MANUAL_MODE_CFG=0` → PHY 配置 → PWR_UP → COMMAND_MODE。因 DTS 有 `auto-calculation-mode`，**IPI 时序寄存器(0x0304~0x033c)与 PHY ratio 换算可整套省略**，改跑 AUTOCALC 训练 |
| 7 | 面板初始化 | init sequence 发到**两路** CRI FIFO（首条 89 字节 PPS；末两条 sleep-out 103ms + display-on） |
| 8 | VOP2 | VP2 时序 + `dual_channel_en=1` + **DSC0/DSC1 各写 128B PPS**（slice 756×24、k=2 → 每链路 2 slice）+ ESMART1 图层 + `cfg_done` + 最后 `standby=0` |
| 9 | 视频+背光 | DSI2 `VIDEO_MODE`(burst) → PWM6 **40 kHz，duty = level×25000/255** → `BL_EN(gpio1_A1)` **最后**拉高 |

### 可以省略

DRM 框架（atomic/connector/vblank/fbdev/debugfs）、IOMMU、gamma/HDR/BCSH/dither/CSC、
AFBC、缩放、writeback、PSR、VRR、TE 中断、panel sysfs。

### 三个悬念的核查结果

| # | 悬念 | 结论 |
|---|---|---|
| 1 | PPS 结构体字段顺序 | ✅ **已解决**：原厂内核 `include/drm/drm_dsc.h` 与 EDK2 `Silicon/Rockchip/Include/Library/drm_dsc.h` 的 `drm_dsc_picture_parameter_set` **45 个字段、顺序完全一致**（脚本逐字段比对）。EDK2 那份就是从同一份内核代码抄来的 |
| 2 | `target_bits_per_pixel_x16` 真实值 | ✅ **已解决**：解析 DTS 的 PPS 得 `bps_x16 = ((pps_4 & 3) << 8) \| bits_per_pixel_low = ((0x30 & 3) << 8) \| 0x80 = 128`（8.0 bpp）。而 EDK2 原本就硬编码 `8 << 4 = 128` —— **数值一致** |
| 3 | 四路 VSP/VSN 上电顺序 | ⚠️ **未解决**：Linux 是同时上电，无法静态判定是否满足面板 datasheet，只能真机试 |

### PPS 实测解码（供 EDK2 复刻）

| 字段 | 值 |
|---|---|
| `dsc_version` | 0x12 → **DSC 1.2** |
| `bits_per_component` | 0xA → **10 bpc** |
| `linebuf_depth` | 0xB |
| `pic_width` / `pic_height` | 3024 / 2016 |
| `slice_width` / `slice_height` | 756 / 24 |
| `target_bits_per_pixel_x16` | **128**（8.0 bpp） |
| 包长 | 首条 `0x0A` 命令，payload **89 字节**，delay 2 ms |

> 注意：该结构体里 `pic_height` 在 `pic_width` 之前、`slice_height` 在 `slice_width` 之前（顺序特殊），
> 但数值与 DTS 的 `slice-width=756 / slice-height=24` 一致，**没有转置问题**。

### 最小可视路径

面板**双通道绑定**，单路 DSI 跑不通，所以最小路径是「双通道 + DSC 一起上」；
但可以先把 PPS 换成 `8bit_3x`（v11.dtsi:412）降低速率压力，先验证链路通不通。

### 一个容易踩的编号陷阱：PWMLib 的 "controller" 不是 DTS 的 pwmN

`Silicon/Rockchip/Include/Library/PWMLib.h` 里：

```c
enum PWM_CONTROLLER_ID { PWM_CONTROLLER0, PWM_CONTROLLER1, PWM_CONTROLLER2, PWM_CONTROLLER3 };
enum PWM_CHANNEL_ID    { PWM_CHANNEL0, PWM_CHANNEL1, PWM_CHANNEL2, PWM_CHANNEL3 };
```

**"Controller" 指的是寄存器组（bank），不是 DTS 里的 pwm 编号**：

| ControllerID | 基址 | 覆盖的 DTS 节点 |
|---|---|---|
| 0 | `0xfd8b0000` | pwm0–pwm3 |
| 1 | `0xfebd0000` | **pwm4–pwm7** |
| 2 | `0xfebe0000` | pwm8–pwm11 |
| 3 | `0xfebf0000` | pwm12–pwm15 |

所以本板的背光 **pwm6 = ControllerID 1 + ChannelID 2**
（`0xfebd0000 + 2×0x10 = 0xfebd0020`，与 DTS 的 `pwm6: pwm@febd0020` 完全对应）。

如果误以为 ControllerID 就是 6，`mPwmControllerBase[6]` 会**越界读**
（表长 `PWM_MAX_CONTROLLER_NUM = 4`），拿到垃圾基址后往任意地址写寄存器。

### 与 EDK2 的关系

原厂 `dw-mipi-dsi2-rockchip.c`（2065 行）的 `dsc_enable / slice_width / version_major` 等字段
与 EDK2 的 `ROCKCHIP_DSI_PANEL_PROTOCOL` **一一对应**——协议结构就是从这份驱动抽出来的。
EDK2 侧的双通道逻辑被 `#if 0` 掉了（`DwMipiDsi2Lib.c:996`），恢复它是 M3 的核心工作。

---

## 五、已实施（Round 2）

| # | 改动 | 文件 | 依据 |
|---|---|---|---|
| 1 | **删除 SD 驱动**（`RK_SD_ENABLE=FALSE`，RkSdmmcDxe/DwMmcHcDxe 都不进 FV） | `Platforms/Rk3588Pkg/Rk3588Pkg.dsc` | D10；storage §0 |
| 2 | **关闭 HS400**（`PcdDwcSdhciDisableHs400=TRUE`） | 同上 | storage §2（原厂只启用 HS200） |
| 3 | **补 PCIe seg3**（SSD）：PERST=GPIO1_A7，rail=GPIO3_C3 | `Platforms/Rk3588Pkg/Library/Rk3588PlatformLib/RockchipPlatformLib.c` | storage §5 |
| 4 | **修正 WiFi poweren**：GPIO1_PD7 → **GPIO0_C7** | 同上 | storage §6 |
| 5 | **eMMC ATCTRL**（`0x540 = 0x001D0000`）+ **DLL 超时 0.5ms → 500ms** | `Silicon/Rockchip/Drivers/DwcSdhciDxe/` | storage §2 |
| 6 | **ComboPhy force_det_out**（`(0x19<<2) bit5`） | `Silicon/Rockchip/RK3588/Drivers/RK3588Dxe/ComboPhy.c` | storage §8；vendor combphy:146-150 |
| 7 | **恢复双通道 DSI**：用 EDK2 实例链接替换 U-Boot 的 `uclass_get_device_by_name` | `Silicon/Rockchip/Library/DisplayLib/DwMipiDsi2Lib.c` | display 报告 §2/§9；D5 |

### 明确**没有**做的事

- ❌ 没有写任何充电芯片寄存器（D9 安全红线）
- ❌ 没有改 STRBIN tapnum（0x3 vs 0x4）—— 缺 datasheet，改了可能反而破坏 eMMC，留 TODO
- ❌ 没有动显示链路（M3）
- ❌ 没有编译（用户要求；本机也缺 mono）

### 待验证

以上 6 项都是「照抄原厂数值」，但**都没有编译验证**。
下次在 x86_64/装了 mono 的主机上，先跑 `tools/check_static.py`，再 `stuart_build`。

