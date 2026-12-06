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
> ```
> htotal = 3024 + 1392 + 16 + 100 = 4532
> vtotal = 2016 +  26 +  2 + 140 = 2184
> refresh = 1,187,744,000 / (4532 × 2184) = **120.000 Hz**
> ```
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

## 6. EDK2 集成点（已核实）

面板协议由 `Su30ProPanelDxe<BR><BR> 安装，`DwMipiDsi2Lib<BR><BR> 的
`DsiPanelRegistrationEventHandler<BR><BR> 按 <BR><BR>dsi2->id == DsiPanel->DsiId<BR><BR> 匹配后消费。

| 集成点 | 位置 | 结论 |
|---|---|---|
| `Prepare()<BR><BR> 调用时机 | <BR><BR>dw_mipi_dsi2_connector_prepare()<BR><BR>，<BR><BR>pre_enable()<BR><BR> 之前 | **已修正**：原本在 <BR><BR>rockchip_panel_init()<BR><BR> 里（DSI 起来之后），与原厂顺序相反 |
| init sequence 下发 | <BR><BR>rockchip_panel_init()<BR><BR> → <BR><BR>rockchip_panel_send_dsi_cmds()<BR><BR> | **自动覆盖两路**：<BR><BR>dw_mipi_dsi2_transfer()<BR><BR> 在 <BR><BR>dsi2->slave<BR><BR> 存在时会递归转发（<BR><BR>DwMipiDsi2Lib.c:674-675<BR><BR>），不需要手动发两遍 |
| 双通道配对 | <BR><BR>DsiPanelRegistrationEventHandler<BR><BR> | 面板 <BR><BR>DsiLanes > 4<BR><BR> 时把另一个 DSI2 实例链成 slave |
| <BR><BR>PcdDisplayConnectors<BR><BR> | 板级 PCD | 必须含 <BR><BR>MIPI0 | MIPI1<BR><BR>，否则 mask=0 连 master 都不会注册 |

### DSC 通路（已核实完整）

| 环节 | 位置 | 结论 |
|---|---|---|
| 面板提供 DSC 参数 | `Panel->DscEnable / SliceWidth / VersionMajor<BR><BR> | <BR><BR>Su30ProPanelDxe<BR><BR> 填 |
| DSI 侧收集到 CRTC 状态 | <BR><BR>dw_mipi_dsi2_connector_init()<BR><BR> 填 <BR><BR>cstate->dsc_sink_cap<BR><BR> + PPS | <BR><BR>DwMipiDsi2Lib.c:1033-1041<BR><BR> |
| **VOP2 DSC 硬件编程** | <BR><BR>Vop2Dxe.c:2190+<BR><BR>（PPS 逐字写、linebuf 裁剪） | **已实现，不是桩** |
| slice 计算 | <BR><BR>dsc_slice_num = HDisplay / slice_width / K<BR><BR> | 本板：3024/756/2 = **2 slice/链路**，与报告一致 |
| 像素时钟 | <BR><BR>dsc_cds_clk_rate / 2<BR><BR> | 与原厂同式 |

### 一个会直接拒绝模式的检查（已修）

<BR><BR>LcdGraphicsOutputDxe.c:1020<BR><BR> 用 <BR><BR>OscFreq > VOP_PIXEL_CLOCK_MAX (600000)<BR><BR> 拒绝模式，
再 <BR><BR>ASSERT(FALSE)<BR><BR>。而本板 <BR><BR>OscFreq = 1,187,744 KHz<BR><BR>（= 原始像素时钟），
**会被判为不支持**。

**为什么 600000 不该挡住它**：600000 是 RK3588 每个 VP 的 <BR><BR>MaxDclk<BR><BR>（输出 dclk），
不是内部像素率。原厂 <BR><BR>rockchip_drm_vop2.c:7060<BR><BR>：

<BR><BR><BR>c
dclk_out = v_pixclk >> 2;      // DSC 使能
dclk_out = dclk_out / K;       // K = 2（双通道）
<BR><BR><BR>

本板算出 <BR><BR>dclk_out = 1,187,744 / 4 / 2 = 148,468 KHz<BR><BR>，离 600 MHz 很远。
原厂 VOP2 **没有** mode->clock 与 max_dclk 的比较；权威校验在 <BR><BR>Vop2CalcDclk()<BR><BR>。

已把 <BR><BR>VOP_PIXEL_CLOCK_MAX<BR><BR> 放宽到 <BR><BR>1300000<BR><BR>，并注明理由。

### 关屏路径（已核实等价）

| 函数 | 原厂 | EDK2 |
|---|---|---|
| <BR><BR>disable<BR><BR> | IPI_PIX_PKT_CFG=0 → set_cmd_mode → 递归 slave | **完全一致** |
| <BR><BR>post_disable<BR><BR> | irq 关 → PWR_UP=RESET → phy power_off → pm_runtime_put → 递归 slave | 保留 PWR_UP/phy/递归，**省掉两个 Linux 专有项**（irq_enable、pm_runtime） |

> 注：EDK2 的 <BR><BR>ROCKCHIP_DSI_PANEL_PROTOCOL<BR><BR> 只有 <BR><BR>Prepare<BR><BR> 没有 <BR><BR>Unprepare<BR><BR>，
> 所以 VSP/VSN 在固件里**永不下电**。对固件来说这是合理的（交给 OS 时不闪屏）。

**原厂顺序 vs EDK2（修正前）**：

<BR><BR><BR>
原厂: drm_panel_prepare()      → dw_mipi_dsi2_pre_enable() → 发 init sequence
EDK2(改前): dw_mipi_dsi2_pre_enable() → 发 init sequence + Prepare()（顺序颠倒）
EDK2(改后): Prepare() → dw_mipi_dsi2_pre_enable() → 发 init sequence   ✅
<BR><BR><BR>

## 7. 已知风险

| 风险 | 说明 |
|---|---|
| VSP/VSN 上电顺序 | Linux 四路同时上电，是否满足 datasheet 未知 → 若半边黑先怀疑这里 |
| PPS 字段顺序 | 已核实与原厂内核结构体 45 字段一致 ✅ |
| `bpp_x16` | 已算出 = 128，与 EDK2 硬编码 `8<<4` 一致 ✅ |
| 面板旋转 | PPS 里 3024×2016 横向，与 DTS timings 一致；物理朝向未验证 |
