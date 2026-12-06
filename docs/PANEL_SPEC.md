# 面板规格（NT36532E / SU30 Pro v11）

> 本文是写 `ROCKCHIP_DSI_PANEL_PROTOCOL` 实现所需的一手参数，
> 全部来自原厂 DTS 与原厂驱动，**非推测**。

## 1. 基本信息

| 项 | 值 | 来源 |
|---|---|---|
| 面板 IC | **NT36532E**（Novatek TDDI，显示+触摸同芯片） | `CONFIG_LCM_NT36532E_SU30PRO` |
| 分辨率 | **3024 × 2016** | DTS display-timings |
| 刷新率 | **120 Hz** | 由时序反算（见下），**DTS 注释的 "60" 是过期的** |
| 像素时钟 | 1 187 744 000 Hz（VOP PLL） | v11.dtsi:1929-1931 |

> ⚠️ **DTS 注释 `/* 3024x2016@60 */` 是错的（或过期）**，必须按时序参数反算：
>
> `<BR>
> htotal = 3024 + 1392 + 16 + 100 = 4532
> vtotal = 2016 +  26 +  2 + 140 = 2184
> refresh = 1,187,744,000 / (4532 × 2184) = **120.000 Hz**
> `<BR>
>
> 佐证：120 Hz 的理论像素时钟是 `4532 × 2184 × 120 = 1,187,746,560`，
> 与 DTS 的 `1,187,744,000` 只差 2560 Hz（0.0002%）；
> 而 60 Hz 需要 `593,873,280` —— 差了整整一倍。
>
> 结论：**这是一块 120 Hz 面板**。`clock-frequency` 是给定值，配置 VOP2 时以它为准，
> 不要用注释里的帧率反推任何东西。
| DSI 控制器 | **dsi0（master, id=0）+ dsi1（slave, id=1）** | `rockchip,dual-channel = <&dsi1>` |
| lane 数 | **8（4 + 4）** | `dsi,lanes = <8>` |
| lane 速率 | 1.2 Gbps/lane | 报告推算 + 驱动 `set_lane_rate` |
| 像素格式 | **RGB101010**（10bpc） | `dsi,format = <MIPI_DSI_FMT_RGB101010>` |
| DSI 模式 | video + burst + LPM + EOT | `dsi,flags` |

## 2. DSC 参数

| 项 | 值 |
|---|---|
| 版本 | **1.2**（PPS`[0] = 0x12） |
| bpc | **10** |
| slice | **756 × 24** |
| `target_bits_per_pixel_x16` | **128**（8.0 bpp） |
| PPS 长度 | **89 字节**（第一条 `0x0A` 命令） |
| 初始化序列 | **2470 字节 / 429 条命令** → 已生成 `Drivers/Su30ProPanel/PanelInitSeq.h` |

> 重新生成：`python3 tools/gen_panel_seq.py`（`--check` 可用于 CI 校验是否过期）

## 3. 时序（VOP2 / DSI）

| 参数 | 值 |
|---|---|
| hactive / vactive | 3024 / 2016 |
| hfront-porch | 1392 |
| hsync-len | 16 |
| hback-porch | 100 |
| vfront-porch | 26 |
| vsync-len | 2 |
| vback-porch | 140 |
| hsync / vsync / de / pixelclk active | 0 / 0 / 0 / 0（均低有效） |

## 4. 上电时序（9 步，来自原厂驱动的实际调用链）

| # | 动作 | 关键值 |
|---|---|---|
| 1 | `GPIO3_PC5 = 1`（vcc3v3_ktz8868） | 之后 **≥10 ms** |
| 2 | KTZ8868@I2C8/0x11 写 10 条寄存器 | `0x0C=32,0x0D=28,0x0E=28,0x09=99,0x02=BB,0x03=8D,0x08=3F,0x11=77,0x15=58,0x01=01`（**0x01 最后**） |
| 3 | VSP_EN(`GPIO0_PC3`) = 1 → VSN_EN(`GPIO3_PC6`) = 1 | 建议间隔 1–5 ms |
| 4 | 面板复位 `GPIO3_PB4`（低有效） | `15ms → 1 → 5ms → 0 → 1ms → 1 → 1ms → 0 → 10ms`（驱动硬编码 15ms，不是 DTS 的 10ms） |
| 5 | **面板 enable `GPIO3_PC2` 必须由 UEFI 自己拉高并保持** | 该配置下 Linux 从不驱动它 —— **最易漏** |
| 6 | DCPHY ×2 | bias = **0x3243**（SU30PRO 专用）→ PLL 1.2GHz → lock → 4 lane → 复位释放 → 100us。1200Mbps < 1500 → **不置 HSTX_CLK_SEL、不写 DESKEW** |
| 7 | DSI2 ×2 | 软复位 → PWR_UP=RESET → `MANUAL_MODE_CFG=0` → PHY 配置 → PWR_UP → COMMAND_MODE。有 `auto-calculation-mode`，**IPI 时序寄存器可整套省略** |
| 8 | 下发 429 条 init sequence 到**两路** CRI FIFO | 末两条：sleep-out(103ms)、display-on |
| 9 | VOP2 时序 + `dual_channel_en=1` + 两个 DSC（各 128B PPS）→ PWM6 → **BL_EN 最后** | PWM 40kHz，duty = level×25000/255 |

## 5. 关键资源地址

| 资源 | 地址 |
|---|---|
| VOP2 | 0xFDD90000 |
| DSI2 #0 / #1 | 0xFDE20000 / 0xFDE30000 |
| DSI GRF | 0xFD5A4000（DSI0 +0x0，DSI1 +0x4） |
| MIPI DCPHY0 / 1 | 0xFEDA0000 / 0xFEDB0000 |
| DCPHY GRF0 / 1 | 0xFD5E8000 / 0xFD5EC000 |

## 6. 已知风险

| 风险 | 说明 |
|---|---|
| VSP/VSN 上电顺序 | Linux 四路同时上电，是否满足 datasheet 未知 → 若半边黑先怀疑这里 |
| PPS 字段顺序 | 已核实与原厂内核结构体 45 字段一致 ✅ |
| `bpp_x16` | 已算出 = 128，与 EDK2 硬编码 `8<<4` 一致 ✅ |
| 面板旋转 | PPS 里 3024×2016 横向，与 DTS timings 一致；物理朝向未验证 |
