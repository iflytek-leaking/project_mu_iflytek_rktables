# REPORT_drv_input — 输入 / RTC / 按键 / 传感器 驱动拆解（面向 EDK2·Project Mu 移植）

- 基线：/root/gift/kernel-rk3588s，分支 android_12_kernel_RK3588S，HEAD d8dd52a（"Yunshu Zhihui kernel changes for develop"）
- 板级文件（**按 lead 更正，全部以 v11 为准**）：
  - arch/arm64/boot/dts/rockchip/rk3588s-tablet-su30pro-v11.dtsi（下称 **dtsi**）
  - arch/arm64/boot/dts/rockchip/rk3588s-tablet-su30pro-ssd-v11.dts（下称 **ssd.dts**）
- 已核对 v11↔v12 差异 4 处（cps8601 support-irq-wake、aw9110 shdn_en 极性、pwm10 pinctrl 注释、model/compatible），**均不在本文覆盖范围内**；本文所有 DTS 行号已按 v11 重新核对（v11 在 dtsi 第 1027 行处比 v12 少一行，故 1027 行以后的行号 = v12 − 1）。
- 只读约束：未修改内核仓库。drivers/input/sensors/hall/、drivers/iio/、drivers/iio/adc/ 不在 sparse-checkout 内，相关源码用 git show HEAD:<path> 读取，文中行号即 blob 内行号。
- 面板与触摸是同一颗芯片：**NT36532E（Novatek TDDI，显示+触摸一体）**，由 CONFIG_LCM_NT36532E_SU30PRO 选中（ssd.dts:10-12）。MIPI DSI 走显示、SPI0 走触摸，是同一 die 的两条通路（证据：dtsi:374-404 的 simple-panel-dsi 面板节点 + ssd.dts:95-110 的 SPI 触摸节点；触摸驱动 mmap 表中的 NT36532 条目见 nt36xxx_mem_map.h:677）。

---

## 0. 结论速览（给 EDK2/MU 的判决表）

| 子系统 | UEFI 是否必须做 | 结论 |
|---|---|---|
| Novatek NT36532E 触摸（SPI0） | **完全不做** | 不做也不影响 Windows 启动（见 §2.7）。若做，成本极高（需 host 下发固件）。 |
| HYM8563 RTC（I2C6, 0x51） | **要做**（复用现成 PCF8563 库） | Windows 通过 UEFI GetTime/SetTime 取时间；不做则时间归零，但不阻塞启动。 |
| adc-keys 音量键（SARADC ch1） | **要做** | UEFI 里唯一的物理导航键（进 BootManager/Setup）；Mu 已有 SaradcLib，只需加"阈值判定"层。 |
| 霍尔 mh248（GPIO0_A4） | 不做 | 纯 cover-detect / SW_LID，Windows 无消费者。 |
| 接近传感器 vi5300（I2C4, 0x6c） | 不做 | 每次上电需下发固件 + 连续测距，UEFI 无意义。 |
| IMU/磁力计/其它 TOF（I2C4） | 不做 | 且 DTS 里存在同地址互斥节点，属"多 SKU 塞在同一份 dts"，实物需探测确认。 |

**三条最容易踩的坑**：
1. 触摸是 **host-download（无 flash）** 器件：**面板一旦被复位，触摸固件就没了**，要等 OS 驱动重新下发（Linux 在 probe 后 14 s 下发，nt36xxx.c:2409-2410）。UEFI 点屏 = 复位 TDDI = 触摸要等 OS 恢复，这是正常现象，不是 bug。
2. 音量键阈值是 **17 mV / 417 mV**，keyup = **1800 mV**（= VREF 满量程）。EDK2 必须做"最近邻 + keyup 竞争"判定，不能只判"是否小于某值"。
3. HYM8563 的 clock-output-names 在本板 **没有任何消费者**（BT 的 clocks = <&hym8563> 被注释，dtsi:308）。不要为它去配 CRU 的 32k 输入。

---

## 1. 引脚 / 总线 / 地址速查（全部来自 v11 DTS）

| 功能 | 资源 | 位置 |
|---|---|---|
| 触摸 SPI | SPI0 @ 0xfeb00000，CS0，M2 pinmux，9.6 MHz，SPI mode 0 | rk3588s.dtsi:5312-5325；ssd.dts:95-110；rk3588s-pinctrl.dtsi:2583-2598 |
| 触摸 SPI 脚 | SCLK=gpio1_B3, MISO=gpio1_B1, MOSI=gpio1_B2, CS0=gpio1_B4（func 8） | rk3588s-pinctrl.dtsi:2583-2598 |
| 触摸 INT | gpio0_D3（全局 GPIO 27），ACTIVE_HIGH，pinctrl pull_down，驱动用 **EDGE_RISING** | ssd.dts:107、ssd.dts:256-258；nt36xxx.h:64 |
| 触摸 RST | **不存在**（NVT_TOUCH_SUPPORT_HW_RST 0，DTS 也无 novatek,reset-gpio） | nt36xxx.h:101；nt36xxx.c:1382-1385 |
| RTC | I2C6 @ 0xfec80000，slave 0x51，M3 pinmux（SCL=gpio4_B1, SDA=gpio4_B0, func 9） | rk3588s.dtsi:5700-5711；dtsi:1128-1140；rk3588s-pinctrl.dtsi:1047-1052 |
| RTC INT | gpio0_B0（全局 GPIO 8），LEVEL_LOW，pull_up，wakeup-source | dtsi:1137-1139、dtsi:1615-1619 |
| 音量键 | SARADC @ 0xfec10000，**通道 1**，VREF=avcc_1v8_s0（1.8 V），12-bit | dtsi:22-40、dtsi:1827-1830；rk3588s.dtsi:5660-5670 |
| 霍尔 | gpio0_A4（= 4），EDGE_BOTH，pull_up，active=1 | dtsi:261-268、dtsi:1650-1652 |
| 接近 vi5300 | I2C4 @ 0xfeac0000，0x6c，INT=gpio3_C0(112) ACTIVE_LOW，XSHUT=gpio4_A6(134) ACTIVE_HIGH | ssd.dts:218-229、dtsi:1670-1676 |
| 其它 I2C4 传感器 | 400 kHz；0x6a qmi8658、0x37 sh3201、0x6b lsm6dsr、**0x6b lsm6dsow(ifk,hwcimu)**、0x29 vl53l0x、0x38 ucs12cm0、0x10 ak09973 | ssd.dts:112-229 |

> I2C6 **没有** clock-frequency（dtsi:1110-1113），即跑内核默认 **100 kHz**；I2C4 显式 400 kHz（ssd.dts:116）。EDK2 侧给 I2C6 设 100 kHz 最稳（HYM8563 本身支持 400 kHz，但该总线还有 dio4480/充电器/电量计共用）。

---

## 2. Novatek NT36532E 触摸（SPI0）

### 2.1 DTS 事实

    ssd.dts:95   &spi0 { status = "okay"; pinctrl-0 = <&spi0m2_cs0 &spi0m2_pins>;
    ssd.dts:100      novatek@0 {
    ssd.dts:101          compatible = "novatek,NVT-ts-spi";
    ssd.dts:102          reg = <0>;
    ssd.dts:103          status = "ok";
    ssd.dts:106          spi-max-frequency = <9600000>;
    ssd.dts:107          novatek,irq-gpio = <&gpio0 RK_PD3 GPIO_ACTIVE_HIGH>;
    ssd.dts:108          novatek,pen-support;   /* 手写笔使能 → 每次读点多 14 字节 */

- status = "ok" 是合法值（of_device_is_available() 接受 okay / ok）。
- **没有** interrupts 属性：中断号由驱动用 gpio_to_irq() 从 novatek,irq-gpio 现算（nt36xxx.c:2381）。
- **没有** novatek,reset-gpio：驱动里 NVT_TOUCH_SUPPORT_HW_RST 为 0，nvt_parse_dt() 中这段被 #if 掉（nt36xxx.c:1382-1385），nvt_gpio_config() 只申请 INT 为输入（nt36xxx.c:1437-1444）。**复位全靠 SPI 命令，不靠 GPIO。**

### 2.2 驱动选型与"无 flash"本质

- Kconfig：config TOUCHSCREEN_NT36XXX_HOSTDL_SPI，help 明确写 **"Novatek NT36xxx no flash touchscreen connected to your system by SPI bus"**（Kconfig:4-11）；Makefile 只编 nt36xxx.o（Makefile:6），nt36xxx_bak.c **不参与编译**（老 I2C 变体，勿参考）。
- 这决定了移植结论：**触摸 MCU 没有片上可运行的应用固件**，每次上电/复位后必须由 host 通过 SPI 下载 novatek_ts_fw.bin（nt36xxx.h:113-114）。这就解释了驱动为什么在两处无条件重刷固件：
  - 开机：probe 成功后 **延时 14 s** 排队 Boot_Update_Firmware（nt36xxx.c:2401-2410，注释原文 "please make sure boot update start after display reset(RESX) sequence"）；
  - 每次 resume：nvt_ts_resume() 里 while(i++ < 3) nvt_update_firmware(...) 后再等 RESET_STATE_REK（nt36xxx.c:2916-2941）。

### 2.3 SPI 协议要点（命令字 / 读点格式 / 时序）

**物理层**：SPI mode 0、8 bit/word、单 CS、9.6 MHz（驱动强制 bits_per_word=8; mode=SPI_MODE_0; spi_setup()，nt36xxx.c:2216-2219；频率来自 ssd.dts:106）。必须全双工，SPI_MASTER_HALF_DUPLEX 直接报错退出（nt36xxx.c:2211-2215）。

**帧格式**（nt36xxx.h:256-262 + nt36xxx.c:217-360）：
- 首字节地址/命令，**bit7 = 方向**：SPI_WRITE_MASK(a) = a|0x80、SPI_READ_MASK(a) = a&0x7F（nt36xxx.h:256-257）。
- **读**：一次 spi_sync，tx = [cmd][dummy][x...]，len_rx = len+1；有效数据从 rbuf[2] 拷到 buf[1] → **1 个 dummy 字节**，payload 落在调用者 buffer 的 [1..]（nt36xxx.c:228-232、270）。失败重试 5 次（nt36xxx.c:260-268）。
- **写**：tx = [cmd|0x80][data...]，重试 5 次（nt36xxx.c:285-308）。
- **寻址**：先写 3 字节 {0xFF, addr>>15, addr>>7} 设定 index/page（nt36xxx.c:317-326），随后用 addr & 0x7F 作命令字做单/多字节读写（nt36xxx.c:335-360）。
- **时序**：纯 spi_sync 同步传输，无 CS 间最小间隔要求；唯一硬时序是复位后的等待（见 2.4）。

**关键地址/寄存器（NT36532 单 chip mmap）**：
- EVENT_BUF_ADDR = 0x125800（nt36xxx_mem_map.h:222）
- BOOT_RDY_ADDR = 0x1FB50D（nt36xxx_mem_map.h:254）
- chip_ver_trim_addr = 0x1FB104、swrst_sif_addr = 0x1FB43E（nt36xxx_mem_map.h:112-116）
- 事件缓冲内偏移：HOST_CMD=0x50、HANDSHAKING=0x51、RESET_COMPLETE=0x60、FWINFO=0x78（nt36xxx.h:247-253）
- 复位/唤醒命令：0x69→swrst_sif = **bootloader reset**（nt36xxx.c:639-652）；0x5A→ENG_RST_ADDR=0x7FFF80 = eng reset（nt36xxx.c:120、592-598）；0x55 = sw reset（nt36xxx.c:608-614）；0xAA = sw reset idle（nt36xxx.c:624-630）。

**读点（IRQ 里的那一次事务，重点）**：
- POINT_DATA_LEN = 65（nt36xxx.c:1664）；带笔时读 **65 + 14 + 1 = 80** 字节，不带笔读 66 字节（nt36xxx.c:1720-1723、1523）。
- 命令字为 **0x00**（buffer 清零后未改写，CTP_SPI_READ 只做 buf[0] &= 0x7F）→ 语义是"从事件缓冲区读一帧"；驱动在读点前**不**重设 page（nt36xxx.c:1721-1723）。
- 布局（每指 6 字节，起始 position = 1 + 6*i，nt36xxx.c:1792-1844）：
  - byte0：[7:3] = finger id（1..10），[2:0] = 状态（0x01 = down/enter、0x02 = move、其它 = up）
  - byte1..2 = Y（大端）、byte3..4 = X（大端）、byte5 = W（面积，0 时强制 1）
  - X 需镜像：ABS_MT_POSITION_X = TOUCH_MAX_WIDTH − raw_x（nt36xxx.c:1821）；TOUCH_MAX_WIDTH=20160、TOUCH_MAX_HEIGHT=30240（nt36xxx.h:84-87）
- 校验：buf[65] 是 buf[1..64] 的二进制补码和（checksum = ~sum + 1，nt36xxx.c:1634-1661），不匹配整帧丢弃。
- 笔数据：point_data[66] 为笔 format id（0x01=坐标帧、0xF0=笔 ID、0xFF=无笔），随后 Y/X/压力/倾角/距离/按键/电量共 14 字节（nt36xxx.c:1899-1926）。
- 异常帧：连续 6 字节全 0x77 = fw 握手请求（nt36xxx.c:1473-1487）；连续 0xFD/0xFE 且计数 >10 = WDT 复位征兆 → 重新下固件（nt36xxx.c:1555-1577、1737-1762）。

### 2.4 上电/初始化时序（驱动实际顺序，nt36xxx.c:2153-2530）

1. SPI 参数：mode=0、bits_per_word=8、spi_setup()（2216-2219）。
2. 解析 DT：novatek,irq-gpio、novatek,pen-support、可选 novatek,spi-rd-fast-addr（1377-1401）。
3. 申请 INT 为输入（1437-1444）。
4. **msleep(10) 等 POR**（2263-2264，注释 "need 10ms delay after POR"）。
5. 识别芯片：**最多 3 组 hw_reg 基址 × 每组 5 次重试**，每次先 nvt_bootloader_reset()（写 0x69，mdelay(10)，再清 SPI_RD_FAST），然后读 6 字节 chip id 与 trim_id_table 比对（1983-2118、639-652）。NT36532 命中 {.., .., .., 0x32, 0x65, 0x03} 掩码项（nt36xxx_mem_map.h:677），并读 ENB_CASC_REG 判单/级联（2047-2059）。
6. 注册 input（MT-B、10 指）、笔 input（2338-2378）。
7. request_threaded_irq(EDGE_RISING | IRQF_ONESHOT)，申请后先 disable_irq（2381-2394）。
8. 建 nvt_fwu_wq，**14 s 后**下发固件（2401-2410）。
9. bTouchIsAwake=1，enable_irq（2513、2528）。

> 也就是说：**"上电 → 触摸可用" 中间必有一次 host 固件下载**；下载流程是 eng reset(0x5A) → bootloader reset(0x69) → 清 RESET_COMPLETE → 按 32 字节块写 SRAM（NVT_TRANSFER_LEN=63 KB 缓冲）→ nvt_boot_ready() 写 BOOT_RDY=1、5 ms 后按 hw_crc 能力再写 0 与 POR_CD=0xA0 → 轮询 RESET_COMPLETE ≥ 0xA0 → 校验 fw checksum（nt36xxx_fw_update.c:781-843；nt36xxx.c:447-461、740-773）。

### 2.5 挂起/恢复（TDDI 与面板的耦合）

- suspend：nvt_cmd_store(0x11) 进 deep sleep，或 0x13 进手势模式（写 HOST_CMD，nt36xxx.c:2859-2868）。
- resume：**先等面板 "prepared"**（while(false == if_panel_simple_prepared()) msleep(1); msleep(10);，nt36xxx.c:2924-2927），注释 "please make sure display reset(RESX) sequence and mipi dsi cmds sent before this"（2930），然后重刷固件。
- shutdown：把 SPI0 四根脚（全局 GPIO 41/42/43/44 = gpio1_B1/B2/B3/B4，与 M2 pinmux 完全对应）拉成 GPIO 输出 0，再 panel_shutdown_by_tp()（nt36xxx.c:2796-2810；引脚对照 rk3588s-pinctrl.dtsi:2583-2598）。

### 2.6 EDK2/MU 里需要复刻什么

**结论：一行都不用写。** 唯一要做的是"别添乱"：

- **不要**初始化 SPI0（0xfeb00000）：不开 CLK_SPI0/PCLK_SPI0、不配 M2 pinmux、不拉 CS。让 SPI0 保持 reset 状态（CCU SRST_SPI0）。
- **不要**把 gpio0_D3 配成输出；按 DTS 配成输入 + pull_down（ssd.dts:256-258），避免悬空漏电/误触发。
- 若 UEFI 点屏（GOP）：面板 RESX 会连带复位 TDDI，触摸固件随之失效（TDDI 单 die）。**这是预期行为**，OS 侧驱动会自行重刷。不要试图在 UEFI 里"顺手把触摸也点亮"——那等于实现 SPI 主机 + 80 字节读点 + 63 KB 固件下载 + 校验状态机，收益为零。

### 2.7 （明确回答）UEFI 阶段不驱动触摸，对 Windows 启动有没有影响？

**没有影响。** 依据：

1. **Windows/ARM64 没有 Novatek SPI 触摸的 inbox 驱动**。该器件是 Android/Linux 生态的 novatek,NVT-ts-spi 私有协议（非 HID-over-I2C、非 ACPI HID 设备），Windows 侧本来就不会枚举它。UEFI 驱动与否不改变这一点。
2. **触摸不在启动路径上**：没有 Option ROM、没有 BootManager 依赖、没有 ACPI 表依赖。
3. **不会留下副作用**：SPI0 是纯 slave 侧外设，TP 从不当总线主；只要 UEFI 不把 CS 常拉低、不把 INT 脚驱动成输出，OS 探测不受影响。
4. 唯一"体感"影响：若将来在 Windows 上装第三方 Novatek 驱动，它 probe 时会发现 TP 处于 bootloader（因为 UEFI 点屏复位过），需要它自己完成固件下发——这是驱动责任，不是 UEFI 责任。
5. **对 UEFI 自身的真实影响**：UEFI Setup 没有触摸输入，所以 **必须** 有音量键（§4）+ USB 键盘作为导航手段。这是"必须做 adc-keys"的直接理由。

---

## 3. HYM8563 RTC（I2C6, 0x51）

### 3.1 DTS 事实

    dtsi:1128   hym8563: hym8563@51 {
    dtsi:1129       compatible = "haoyu,hym8563";
    dtsi:1130       reg = <0x51>;
    dtsi:1131       #clock-cells = <0>;
    dtsi:1132       clock-frequency = <32768>;
    dtsi:1133       clock-output-names = "hym8563";
    dtsi:1135       pinctrl-0 = <&rtc_int>;            /* gpio0_B0, pull_up */
    dtsi:1138       interrupts = <RK_PB0 IRQ_TYPE_LEVEL_LOW>;
    dtsi:1139       wakeup-source;

- 挂在 &i2c6（dtsi:1110-1113），**clock-frequency 缺省 → 100 kHz**。
- 同总线还有 dio4480@0x43（dtsi:1115-1125）、sgm41542@0x3b（dtsi:1142 起）、cw221X@0x64（dtsi:1158 起）——EDK2 若要读电量/充电器，I2C6 控制器是共用的。
- #clock-cells / clock-output-names 说明它**在 DTS 上被声明为时钟提供者**，但**本板无任何消费者**：唯一潜在用户蓝牙的 clocks = <&hym8563> 被注释（dtsi:308-309，对照能用它的 rk3588-evb1-lp4.dtsi:209）。

### 3.2 初始化寄存器序列（驱动 probe 实际写入）

hym8563_init_device()（rtc-hym8563.c:483-514）：
1. CTL1(0x00) = 0x00 —— **清 STOP(bit5)**，让 RTC 计数运行；同时清 TEST(bit7)/TESTC(bit3)。
2. 读 CTL2(0x01) → 清 AIE(bit1)、TIE(bit0)、AF(bit3)、TF(bit2)、TI_TP(bit4)。
3. TMR_CNT(0x0F) = 0；TMR_CTL(0x0E) = 0x82（= ENABLE(0x80) | 0b10，即 **1 Hz 倒计时源**，注释见 rtc-hym8563.c:509-511）。
4. 回写 CTL2。

随后 probe（rtc-hym8563.c:546-626）：
5. 读 SEC(0x02) 检查 VL(bit7)：若 VL=1 或年份非法（<70 或 >200）或 rtc_valid_tm() 失败 → **写默认时间 2021-01-01 12:00:00**（rtc-hym8563.c:551-563、595-606）。
6. 注册 clkout（CLK_IS_CRITICAL，rtc-hym8563.c:415-439、424）。
7. 读 CLKOUT(0x0D)：**仅当 != 0x80 时** 清零低 2 位（=32.768 kHz）后回写；注意这段 **不会主动置 EN(bit7)**（rtc-hym8563.c:617-623）。所以"是否输出时钟"取决于芯片内原值，**驱动并没有强行打开 32k 输出**。

### 3.3 时间读写（可直接照抄到 EDK2）

- 读：i2c_smbus_read_i2c_block_data(0x02, 7) 一次突发读 7 字节 → sec/min/hour/day/weekday/month/year，全部 **BCD**，掩码分别为 0x7f/0x7f/0x3f/0x3f/0x07/0x1f/0xff（rtc-hym8563.c:96-118）。
- 写：CTL1 = STOP(0x20) → 突发写 0x02..0x08 7 字节 → CTL1 = 0（rtc-hym8563.c:148-165）。**写秒字节同时会清 VL**。
- 世纪：驱动**忽略** month 的 CENTURY(bit7)，年份固定 2000+BCD，并注释说明 "HYM8563 的 century 位不会跨读写保持"（rtc-hym8563.c:130-146）。→ EDK2 侧把年份限制在 2000..2099 最安全。
- 告警：ALM_MIN/HOUR/DAY/WEEK(0x09..0x0C)，每项 bit7=1 表示"不比较"；CTL2 的 AIE/TIE 使能；IRQ 用 **LEVEL_LOW + IRQF_ONESHOT**，handler 清 AF/TF 并把 TMR_CNT 清 0（rtc-hym8563.c:442-481）。短延时（< 255 s）走 **1 Hz 定时器**而非闹钟（rtc-hym8563.c:265-276）。

### 3.4 它是不是系统时钟源？会影响 EDK2 的 RTC 实现吗？

- **不是**。全板没有 clocks = <&hym8563> 的消费者（dtsi:308 被注释）；SoC 侧 32k 时钟来自 PMIC/RK806（rk3588-rk806-single.dtsi）而非 HYM8563。所以**不需要**在 EDK2 里为它配 CRU 的 CLK32K 输入，也不需要关心 CLKOUT 引脚。
- **但它是"墙钟时间"的唯一来源**（RK3588 无片内 RTC）。EDK2 必须通过 I2C 读它来回答 GetTime()。

### 3.5 EDK2/MU 里需要做什么

**好消息：Mu 仓库里已有现成实现，且寄存器级完全兼容。**

- Silicon/Rockchip/Library/Pcf8563RealTimeClockLib/Pcf8563RealTimeClockLib.c
  - 默认从 **0x51** 读（DEC 中 PcdI2cSlaveAddress|0x51，Pcf8563RealTimeClockLib.dec:23；默认 PcdI2cBusFrequency=400000 见 .dec:26），从 **0x02** 起读 7 字节（:104-122），**已处理 VL**（:129-133，VL 时回落 BUILD_EPOCH 并回写），**已处理 century**（:141-143）。
  - LibSetTime() 直接一次 I2C 写 0x02..0x08（:180-208），**不碰 CTL1/STOP** → 不会误停振。
- Silicon/Rockchip/Drivers/Rtc8563PlatformDxe/Rtc8563PlatformDxe.c 负责在 gRockchipI2cMasterProtocolGuid 出现后把总线交给该库（:15-60）。

**因此只需要 4 件事**：
1. **把 RTC 绑到 I2C6**：PcdI2cSlaveAddress = 0x51 已默认正确（.dec:23），需把 PcdI2cBusFrequency 从默认 400000（.dec:26）改为 100000（DTS 未设 400k），并让 Rockchip I2C DXE 枚举出 0xfec80000 实例、把它与 gPcf8563RealTimeClockLibI2cMasterProtocolGuid 对应上（pinmux：SCL=gpio4_B1、SDA=gpio4_B0，func 9，rk3588s-pinctrl.dtsi:1047-1052）。
2. **不要写 CTL1 的 STOP/TEST 位**（内核靠 CTL1=0 启动；UEFI 若写 CTL1=0x20 会把 RTC 停掉 → 关机后时间不走）。
3. **（可选）实现 LibSetWakeupTime()**：现库直接返回 EFI_UNSUPPORTED（:240-248）。若需 RTC 唤醒（S3/关机闹钟），用 0x09..0x0C + CTL2.AIE 实现，并把 gpio0_B0（LEVEL_LOW）配成 wake 源。**不做也完全能启动**。
4. **注意两个坑**：(a) LibGetTime 的 VL 分支会**回写 BUILD_EPOCH**（编译时间）→ 电池耗尽后时间变成固件编译时刻，建议改成返回 2000-01-01 或 EFI_DEVICE_ERROR；(b) BUILD_EPOCH 依赖构建环境 SOURCE_DATE_EPOCH（Pcf8563RealTimeClockLib.inf:52 的 BuildOptions 里有 printenv/date +%s），会导致**不可复现构建**，建议移除。
5. **对 Windows 的影响**：Windows 启动不依赖 RTC 正确（时间错只影响日志/证书/激活计时），但 GetTime/SetTime 必须"能返回成功"，否则启动日志会出现 runtime service 失败。因此**要做、而且要做对**，优先级低于"能启动"。

---

## 4. adc-keys 音量键（SARADC ch1）

### 4.1 DTS 事实与阈值表

    dtsi:22    adc_keys: adc-keys {
    dtsi:23        compatible = "adc-keys";
    dtsi:24        io-channels = <&saradc 1>;               /* 通道 1 */
    dtsi:26        keyup-threshold-microvolt = <1800000>;   /* 松开 = VREF 满量程 */
    dtsi:27        poll-interval = <100>;                   /* 100 ms 轮询 */
    dtsi:29        vol-up-key   { linux,code = <KEY_VOLUMEUP>;   press-threshold-microvolt = <17000>;  };
    dtsi:35        vol-down-key { linux,code = <KEY_VOLUMEDOWN>; press-threshold-microvolt = <417000>; };
    dtsi:1827  &saradc { status = "okay"; vref-supply = <&avcc_1v8_s0>; };

| 按键 | 阈值 (mV) | 12-bit raw（1.8 V/4096 ≈ 0.4395 mV/LSB） | Linux keycode |
|---|---|---|---|
| （松开） | 1800 | **4095** | — |
| vol-up | 17 | **≈ 39** | KEY_VOLUMEUP (115) |
| vol-down | 417 | **≈ 949** | KEY_VOLUMEDOWN (114) |

- 分压结构决定 vol-up 把节点几乎拉到 GND（17 mV），vol-down 走中间抽头（417 mV）；两者相差 400 mV，余量很大。
- vref-supply = avcc_1v8_s0（dtsi:1829）：VREF 由 PMIC 的 **always-on 1.8 V** 供电，UEFI 阶段无需额外开电。
- 全板**没有** gpio-keys 节点（已 grep 确认），音量键**只有**这一条 ADC 路径；电源键走 PMIC（rk3588-rk806-single.dtsi:65-67 的 pwrkey { status = "okay" }，驱动 drivers/input/misc/rk805-pwrkey.c）。

### 4.2 驱动算法（必须照抄，否则会误判）

adc_keys_poll()（drivers/input/keyboard/adc-keys.c:32-64）：
1. 读 processed 值（mV）；读失败 → 强制当作 keyup（:39-42）。
2. 遍历 keymap 取 **|threshold − value| 最小** 的项作为候选（:44-50）。
3. **关键**：若 **|keyup − value| 比候选的差值更小**，判定为"无键"（:53-54）。→ "最近邻 + keyup 也参与竞争"，不是简单大小比较。
4. 状态机：先上报旧键 release，再上报新键 press，最后 input_sync（:56-63）。
5. keymap 里 uV 统一 /1000 转 mV（:90、:140），阈值实际以 **mV** 参与比较。
6. 轮询间隔来自 poll-interval（:176-177），本板 100 ms。

### 4.3 SARADC 硬件序列（RK3588 "v2" 控制器，可直接落到寄存器）

驱动 rockchip_saradc_start_v2()（drivers/iio/adc/rockchip_saradc.c，git blob:98-115）：

    BASE = 0xfec10000
    0x00C (T_DAS_SOC)       = 0x0c
    0x004 (T_PD_SOC)        = 0x20
    0x104 (END_INT_EN)      = 0x0001_0001    /* 写使能 bit16 + 值 bit0 */
    0x108 (ST_CON/CONV_CON) = 0x0030_0030 | ch ; ch = 1
                              /* BIT4 START | BIT5 SINGLE_PD | ch，高 16 位为写使能 */
    0x110 (END_INT_ST)      = 0x1            /* W1C */
    DATA  = 0x120 + ch*4                     /* 12-bit，& 0xFFF */

依赖 CLK_SARADC / PCLK_SARADC、SRST_P_SARADC；驱动每次换通道**先 assert 一次 reset**（注释：不 reset 会 glitch）。

> **Mu 侧已实现**：Silicon/Rockchip/RK3588/Library/SaradcLib/SaradcLib.c 的寄存器序列与内核**逐条一致**（:16 BASE、:25-48 偏移、:65-82 start、:85-117 读+超时 100 ms），可直接调用 SaradcReadChannel(1, &Raw)。

### 4.4 EDK2/MU 里需要做什么（必做）

1. **新建按键解码层**（建议 Silicon/Rockchip/Drivers/AdcKeysDxe，或并入 PlatformBootManagerLib）：
   - 常量表：{17 mV, VOLUME_UP}、{417 mV, VOLUME_DOWN}、{1800 mV, 0}；
   - 判定逻辑照抄 §4.2 的"最近邻 + keyup 竞争"（建议用 raw：RawUp=39、RawDown=949、RawKeyUp=4095，比较 abs() 即可，省掉除法）；
   - 轮询 100 ms（与 poll-interval 一致），连续 2~3 次相同结果才算稳定（内核靠 100 ms 轮询天然去抖；UEFI 若 10 ms 采样必须自己加）。
2. **接到 BootManager**：在 PlatformBootManagerAfterConsole()（或 BDS 之前的平台钩子）采样一次——
   - 上电时 vol-up 按住 → 直接 EfiBootManagerDisplayBootOptionMenu() / 进 Setup（"无触摸、无键盘"场景下的可维护性直接依赖它，**必须做**）；
   - vol-down 按住 → 可留给"进 Recovery/刷机"，非必须。
3. **不要**照搬内核的 autorepeat（本板未启用）；不需要中断（SARADC 的 END_INT 只是转换完成，不是按键事件）。
4. **注意** SaradcLib 每次读都 assert reset（SaradcReset()，:54-61）：100 ms 一次开销可忽略，但不要放在高频路径。

---

## 5. 霍尔传感器 hall-mh248（GPIO0_A4）

**驱动实际做了什么**（drivers/input/sensors/hall/mh248.c，git blob）：
- probe：of_get_named_gpio_flags("irq-gpio") → gpio_to_irq → devm_gpio_request_one(GPIOF_DIR_IN)（:100-118）；hall-active = 1 存为 active_value（:108-109）。
- 申请 **threaded IRQ，flags 直接取 DT 的 irq_flags（EDGE_BOTH）+ IRQF_NO_SUSPEND | IRQF_ONESHOT**（:120-123）。
- 中断里**读 GPIO 电平做二次判定**：if (gpio_value != active_value) SW_LID=1（合盖/贴近）else SW_LID=0（:65-84）。→ 极性是"**不等于** active 才算 near"，与字段名相反，别照字面理解。
- 只上报 **EV_SW / SW_LID**（:138），**不上报 KEY_POWER**（:136-137 被注释）；另注册 fb notifier 记录 is_suspend（:40-63）、enable_irq_wake（:146）。
- 板级：gpio0_A4、EDGE_BOTH、pull_up、hall-active=1（dtsi:261-268、1650-1652）。

**EDK2/MU 结论：不做。**
- 唯一作用是"合盖休眠/唤醒"的输入事件，Windows 无消费者（无 ACPI 描述、无 inbox 驱动）；UEFI 也没有 lid 语义。
- 唯一"顺手"建议：**别把这个脚配成输出**，保持输入 + pull-up（DTS 就是 pull_up），避免合盖时漏电。默认上电态即可，无需代码。
- 若将来要做"合盖进 S3"，那是 ACPI/PM 的活，不是这个驱动的事。

---

## 6. 接近传感器 vi5300（I2C4, 0x6c）

**DTS**（ssd.dts:218-229）：evisionics,vi5300 @0x6c，INT=gpio3_C0 ACTIVE_LOW，XSHUT=gpio4_A6 ACTIVE_HIGH，vi5300,program-version="Program_Version_3.2"、integral-counts=131072、frame-counts=30；pinctrl vi5300_irq(pull_up)/vi5300_xshut(pull_none)（dtsi:1670-1676）。

**驱动做了什么**（drivers/iio/proximity/vi5300/*，git blob）：
1. vi5300_parse_dt()：读两个 GPIO + 三个 DT 属性，缺省 integral=131072 / frame=30（vi5300_module.c:1707-1744）。注意 **program-version 只被打印**（:1966），真正选 API 版本靠 /mnt/vendor/productinfo/tof_* 标定文件是否存在（:203-225）。
2. vi5300_setup()：申请 GPIO、INT 配输入、request_threaded_irq(IRQF_TRIGGER_FALLING | IRQF_ONESHOT) 后**先 disable_irq**（:1746-1781）；然后 Power_ON → Chip_Register_Init → 读 DEV_ADDR(0x06) 校验 == 0xD8 → Power_OFF 作为存在性探测（:1783-1794）。
3. 电源时序：XSHUT=1 后 mdelay(5)（vi5300_api.c:59-72）；掉电 XSHUT=0（:74-84）。
4. 寄存器初始化：固定 18 条 write_byte 序列（MCU_CFG=0x00、SYS_CFG=0x0C、PW_CTRL 0→1→0、INTR_MASK=0x21 … PW_CTRL=0x0E→0x0F，vi5300_api.c:86-107）。
5. **固件下载**：request_firmware("VI5300_Firmware_R03_V5.9.bin")（v3.2 API）或 "…_V5.28.bin"（v3.3）（vi5300_firmware.c:23-60）；按 32 字节块写 SCRATCH_PAD_BASE(0x0C)，CMD=0x03（WRITEFW），末尾读 SPCIAL_PURP(0x08) 必须 == 0x66（vi5300_api.c:133-183）。
6. 测距参数：inte_time = inte*1463/10 ns、delay_counts = (1/fps − inte_time − 1.6 ms)/40.9 µs，再写积分/延时（vi5300_api.c:185-239）。
7. 中断：INTR_MASK |= 0x01 轮询确认（vi5300_api.c:440-459），INTR_STAT & 0x01 表示有结果（:432-437）。

**EDK2/MU 结论：不做。** 理由：需每次上电下载固件 + 依赖标定文件 + 连续测距状态机，而 UEFI 阶段没有任何消费者。**不需要**在 UEFI 里拉 XSHUT；保持高阻/默认即可，OS 驱动自己上电。
- 提醒：XSHUT=gpio4_A6 若在 UEFI 被误配成输出低，器件会一直掉电；**别碰**（dtsi:1674-1676 是 pull_none，默认态安全）。

---

## 7. I2C4 上的其它传感器（同总线、多 SKU 混排）

ssd.dts:112-229 在**同一条 I2C4（400 kHz）** 上并列挂了：
qmi8658@0x6a（qst 六轴，IRQ gpio3_A3）、sh3201@0x37（senodia，IRQ gpio3_B7）、lsm6dsr@0x6b（ST 六轴）、lsm6dsow@0x6b（ifk,hwcimu，**与 lsm6dsr 同地址**）、vl53l0x@0x29（ST TOF，XSHUT gpio3_A5）、ucs12cm0@0x38（超声，IRQ gpio4_A5 下降沿）、ak09973@0x10（磁力计），外加 §6 的 vi5300@0x6c。

结论与提示（对移植很重要）：
- **0x6b 同时存在 lsm6dsr 与 lsm6dsow 两个驱动/节点**，这是"一份 DTS 覆盖多个硬件版本"的典型写法；同理 0x29（vl53l0x）与 0x6c（vi5300）是**互斥的接近方案**。→ **不能**据此断言实物一定有哪颗；UEFI 若真要用，必须先 I2C 探测（读 chip-id）。
- 对 UEFI：**全部不做**。传感器不是启动依赖，Windows 也没有这些器件的 ACPI 描述。
- 唯一需防的副作用：这几颗的 INT/XSHUT 脚（gpio3_A3/A4/A5、gpio3_B7、gpio3_C0、gpio4_A5/A6）**不要配成输出**，避免把某颗器件按住复位/掉电；保持输入 + DTS 给定的 pull。

---

## 8. 对 EDK2 / Project Mu 的落地清单

### 8.1 必须做（阻塞可用性/可维护性）

| # | 事项 | 落点（Mu 现有代码） | 关键参数 |
|---|---|---|---|
| 1 | **RTC**：HYM8563 挂到 I2C6 | Silicon/Rockchip/Library/Pcf8563RealTimeClockLib（已有，寄存器兼容）+ Silicon/Rockchip/Drivers/Rtc8563PlatformDxe | 0x51；I2C6 0xfec80000；SCL/SDA = gpio4_B1/B0 func9；100 kHz；**禁写 CTL1.STOP**；VL → 无效时间 |
| 2 | **音量键**：SARADC ch1 解码 + 接 BDS | Silicon/Rockchip/RK3588/Library/SaradcLib（已有 SaradcReadChannel）+ 新增解码层/并入 PlatformBootManagerLib | ch1；raw 39 / 949 / 4095；最近邻 + keyup 竞争；100 ms 轮询 + 去抖；vol-up 按住进 BootManager |
| 3 | **I2C6 控制器 bring-up** | Mu 的 Rockchip I2C DXE 增加/启用 I2C6 实例 | 0xfec80000；CLK_I2C6/PCLK_I2C6；SRST_P_I2C6；m3 pinmux |

### 8.2 明确不做（并说明"为什么不做不亏"）

| 子系统 | 省略理由 |
|---|---|
| Novatek NT36532E 触摸 | Windows 无 inbox 驱动，本来就不工作；实现需 SPI host + 80 B 读点 + 63 KB host-download 固件 + 状态机。**对 Windows 启动零影响**（§2.7）。 |
| 霍尔 mh248 | 只上报 SW_LID，Windows/UEFI 均无消费者。 |
| vi5300 接近 | 每次上电需下发固件 + 标定文件依赖，UEFI 无消费者。 |
| IMU / 磁力计 / 其它 TOF | 非启动依赖；DTS 中还存在同地址冲突，实物需探测。 |
| HYM8563 CLKOUT / 32k 时钟树 | 本板无消费者（dtsi:308 注释）；不要配 CRU 32k 输入。 |

### 8.3 建议的 UEFI 阶段"卫生动作"（防止给 OS 挖坑）

1. SPI0 保持 reset，不开时钟、不配 M2 pinmux（不碰 0xfeb00000）。
2. gpio0_D3（TP INT）= 输入 + pull-down；**禁止**输出。
3. gpio0_A4（hall）、gpio3_C0/gpio4_A6（vi5300）、gpio3_A3/A4/A5/B7、gpio4_A5 = 保持输入 + 各自 pull；**禁止**输出低（否则可能把器件按住）。
4. gpio0_B0（RTC INT）= 输入 + pull-up；若实现 RTC 唤醒再配成 wake 源。
5. 面板 RESX（gpio3_B4）/EN（gpio3_C2）按显示子系统时序走；**须知**：RESX 会连带复位 TDDI 的触摸核，触摸要到 OS 驱动重下固件才恢复（§2.5）。

---

## 9. 附录：本文引用清单（v11 基线）

**DTS**
- arch/arm64/boot/dts/rockchip/rk3588s-tablet-su30pro-v11.dtsi：22-40（adc-keys）、261-268（hall）、306-318（BT，308 行注释掉 hym 时钟）、1110-1140（i2c6 + hym8563）、1615-1619（rtc_int）、1649-1685（sensor pinctrl）、1827-1830（saradc）、374-404 / 869（dsi0_panel + init/exit sequence）
- arch/arm64/boot/dts/rockchip/rk3588s-tablet-su30pro-ssd-v11.dts：10-12（CONFIG_LCM_NT36532E_SU30PRO）、95-110（spi0 + novatek）、112-229（i2c4 + 传感器 + vi5300）、255-259（novatek_tp_irq）
- arch/arm64/boot/dts/rockchip/rk3588s.dtsi：5269-5280（i2c4）、5312-5325（spi0）、5660-5670（saradc）、5700-5711（i2c6）
- arch/arm64/boot/dts/rockchip/rk3588s-pinctrl.dtsi：971-977（i2c4m3）、1047-1052（i2c6m3）、2583-2598（spi0m2）
- arch/arm64/boot/dts/rockchip/rk3588-rk806-single.dtsi：65-67（pwrkey）

**驱动（sparse 内，已 checkout）**
- drivers/input/touchscreen/novatek_nt36xxx/：Kconfig:4-11、Makefile:6、nt36xxx.h:64 / 84-87 / 95-98 / 101 / 109 / 113-117 / 247-262、nt36xxx.c:217-360、447-461、592-652、740-829、1377-1401、1422-1444、1473-1487、1523-1577、1633-1664、1672-1973、1983-2118、2153-2530、2734-2811、2820-2964；nt36xxx_fw_update.c:47-74、781-843、912-916；nt36xxx_mem_map.h:112-128、166-254、604-608、677
- drivers/rtc/rtc-hym8563.c：20-80、96-166、192-303、415-439、442-514、546-626
- drivers/input/keyboard/adc-keys.c：32-64、66-104、106-186

**驱动（sparse 外，git show HEAD:<path>）**
- drivers/input/sensors/hall/mh248.c：65-84、100-153、156-170
- drivers/iio/proximity/vi5300/vi5300_module.c：203-225、1707-1744、1746-1794、1928-1974
- drivers/iio/proximity/vi5300/vi5300_api.c：59-107、116-131、133-183、185-239、440-497
- drivers/iio/proximity/vi5300/vi5300_firmware.c：23-60
- drivers/iio/proximity/vi5300/vi5300.h：25-67
- drivers/iio/adc/rockchip_saradc.c：23-52、98-115、335-352
- drivers/input/misc/rk805-pwrkey.c（电源键，非 ADC 键）

**Mu 现状（可直接复用）**
- Silicon/Rockchip/Library/Pcf8563RealTimeClockLib/Pcf8563RealTimeClockLib.c（.dec 中 0x51 / 400k）
- Silicon/Rockchip/Drivers/Rtc8563PlatformDxe/Rtc8563PlatformDxe.c
- Silicon/Rockchip/RK3588/Library/SaradcLib/SaradcLib.c
- Silicon/Rockchip/Library/PlatformBootManagerLib（接音量键的位置）

---

## 10. 一页备忘（可直接贴到 PR 描述里）

1. 触摸：novatek,NVT-ts-spi on SPI0 M2 @9.6 MHz mode0，INT=gpio0_D3(27) rising，**无 RST GPIO**，复位靠 SPI 0x69/0x5A；点报 65 B（+14 B 笔），[id<<3|status] Y(2) X(2) W(1)，X 镜像，byte65 为补码和；**无 flash**，固件由 host 下发（probe+14 s、每次 resume）。UEFI **不做**，不影响 Windows 启动。
2. RTC：HYM8563 @0x51 on I2C6（100 kHz），7 B BCD @0x02；CTL1.STOP 必须为 0；VL=1 表示时间无效；**不是**系统时钟源（CLKOUT 无消费者）。EDK2 直接复用 PCF8563 库。
3. 音量键：SARADC ch1，VREF 1.8 V，12-bit；vol-up ≈ 39 raw（17 mV）、vol-down ≈ 949 raw（417 mV）、keyup 4095；**最近邻 + keyup 竞争**；100 ms 轮询。UEFI 必做，用于进 BootManager。
4. 霍尔 gpio0_A4（EDGE_BOTH，active=1，SW_LID）、vi5300 @0x6c（需固件）、IMU/磁力计：**UEFI 全部不做**，只要别把这些脚配成输出。

