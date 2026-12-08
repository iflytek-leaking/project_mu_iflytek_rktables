# 移植版新增校验审计

## 为什么做这个

前面几轮抓到的 bug 分两类：

- **A 类**：和原厂不一致（120Hz、Prepare 顺序、上下拉）
- **B 类**：移植版**新增了原厂没有的**校验，把合法硬件判成非法

B 类更危险——它不是漏了什么，而是**多做了一件错的事**，而且常以 <BR><BR>ASSERT(FALSE)<BR><BR> 形式出现，
Debug 构建会直接挂住。本文件记录对 B 类的系统排查。

## 已发现的 B 类问题

| # | 位置 | 现象 | 结论 |
|---|---|---|---|
| 1 | <BR><BR>VOP_PIXEL_CLOCK_MAX = 600000<BR><BR>（<BR><BR>RockchipDisplay.h:28<BR><BR>） | 拿**像素时钟**（本板 1,187,744 KHz）去比 **VP 输出 dclk 上限**（600,000 KHz），模式被判不支持并 <BR><BR>ASSERT<BR><BR> | **已修**：放宽到 1,300,000。原厂 VOP2 没有这个比较；权威校验在 <BR><BR>Vop2CalcDclk()<BR><BR>。本板实际 <BR><BR>dclk_out = 148,468 KHz<BR><BR> |

## 排查过、确认没问题的

| 检查点 | 位置 | 结论 |
|---|---|---|
| <BR><BR>ASSERT (CrtcId == 2)<BR><BR> | <BR><BR>Vop2Dxe.c:2076<BR><BR> | **合理**。原厂 DTS 就是 <BR><BR>dsi0_in_vp2<BR><BR>，<BR><BR>LcdGraphicsOutputDxe.c:383<BR><BR> 也硬编码 <BR><BR>CrtcID = 2<BR><BR> |
| <BR><BR>ASSERT (CrtcState->CrtcID == 2)<BR><BR> | <BR><BR>Vop2Dxe.c:2844<BR><BR> | 同上 |
| 连接器冲突断言（HDMI0+EDP0 等） | <BR><BR>RK3588Dxe/Display.c:55,63<BR><BR> | 本板只有 MIPI，不触发 |
| <BR><BR>PcdDisplayModePresetDefault<BR><BR> | <BR><BR>RK3588Base.dsc.inc:306<BR><BR> | **已继承 <BR><BR>DISPLAY_MODE_NATIVE<BR><BR>**，会走面板的 <BR><BR>NativeMode<BR><BR>（<BR><BR>DwMipiDsi2Lib.c:1420<BR><BR> 填 <BR><BR>SinkInfo.PreferredMode<BR><BR>），不是 VESA 预置模式 |
| 模式上限（分辨率） | <BR><BR>RockchipDisplay.h:46-49<BR><BR> | H 640–4096（3024 ✓）、V 480–4320（2016 ✓） |
| <BR><BR>[Defines]<BR><BR> 缺字段 / GUID 重复 | 全部本地 .inf | 无（<BR><BR>tools/check_inf_sources.py<BR><BR>） |
| PCD 跨文件重复定义 | 7 个（与 <BR><BR>RK3588Base.dsc.inc<BR><BR> 重合） | **合法**。上游 ROCK5B 同样覆盖 <BR><BR>PcdPlatformName<BR><BR> 等，DSC 后者生效 |

## 已知限制（不是 bug，但要接受）

| 限制 | 位置 | 影响 |
|---|---|---|
| **不支持旋转** | <BR><BR>LcdGraphicsOutputDxe.c:754-756<BR><BR>（<BR><BR>Rotation != 0<BR><BR> → <BR><BR>ASSERT(FALSE)<BR><BR>） | 若面板物理方向需要 90°，只能改代码或改 PCD，不能靠配置 |
| 只支持 VP2 | <BR><BR>同上 + Vop2Dxe<BR><BR> | 多屏场景受限（本板单屏，无影响） |

## PCIe / SDHCI 审计结果（无 B 类问题）

| 检查点 | 位置 | 结论 |
|---|---|---|
| <BR><BR>ASSERT (PcieNum < NUM_PCIE_CONTROLLER)<BR><BR>、<BR><BR>MuxNum < 3/2<BR><BR> | <BR><BR>PciHostBridgeInit.c:205-216<BR><BR> | 数组边界，安全 |
| <BR><BR>LinkSpeedWidthMap[NUM_MODES][NUM_SEGMENTS]<BR><BR> | 同上 544-570 | **5 模式 × 5 段全部有值**（Speed 2/3，Width 1/2），<BR><BR>EFI_UNSUPPORTED<BR><BR> 分支不可达 |
| <BR><BR>Segment >= NUM_SEGMENTS<BR><BR> | 同上 604 | 参数校验 |
| 段枚举 | <BR><BR>PciHostBridgeLib.c:171<BR><BR> | 有 <BR><BR>IsPcieNumEnabled()<BR><BR> 门控，不存在的控制器会被跳过（RK3588S 少几个控制器是安全的） |
| **seg3 使能条件** | <BR><BR>PciHostBridgeInit.c:126-131<BR><BR> | <BR><BR>PcdComboPhy2Mode == PCIE<BR><BR> —— 我们已设 ✅ |
| **seg4 使能条件** | 同上 133-135 | <BR><BR>PcdComboPhy0Mode == PCIE<BR><BR> —— 我们已设 ✅ |
| SDHCI 断言 | <BR><BR>DwcSdhciDxe.c:122,298,307<BR><BR> | Slot==0 / 协议安装，不变量 |
| eMMC 时钟分频表 | <BR><BR>DwcSdhciPlatformLib.c:29-44<BR><BR> | 覆盖 200/150/100/50/24MHz 档，HS200 走第一档 |
| PCIe 速率 | <BR><BR>PciSetupLinkSpeed<BR><BR> | 支持 Gen2/Gen3 切换；WiFi 要求 Gen1 时链路自然回落到 Gen1，无强制封顶 |

> 附带确认：PCIe 段是否启用来由 PCD 决定，而**这些 PCD 的默认值恰恰是"关闭"**
> （<BR><BR>PcdComboPhy*ModeDefault = 0<BR><BR>）——这正是前面 PCD 审计抓到的第 2 个静默失败。
> 两处审计互相印证。

## USB / DWC3 审计结果（无 B 类问题）

| 检查点 | 结论 |
|---|---|
| <BR><BR>UsbHcdInitDxe<BR><BR> / <BR><BR>UsbDpPhyDxe<BR><BR> 的 ASSERT | **一个都没有** |
| <BR><BR>PcdUsbDpPhy0Supported<BR><BR> 门控 | <BR><BR>UsbDpPhyDxe.c:1236<BR><BR>；我们已设 TRUE ✅ |
| <BR><BR>PcdUsbDpPhy0Usb3State<BR><BR> | 动态 PCD，默认 <BR><BR>USBDP_PHY_USB3_STATE_ENABLED = 1<BR><BR>（<BR><BR>RK3588Base.dsc.inc:47-48,401<BR><BR>），继承即可 |
| <BR><BR>PcdDp0LaneMux<BR><BR> | 透传给 <BR><BR>UsbDpPhySetup()<BR><BR>；我们设 <BR><BR>{0x2,0x3}<BR><BR> |

**三个条件同时满足**（Supported + Usb3State + LaneMux），USBDP PHY 才会真正起来 ——
又是一个"多个默认值为关、必须全部显式打开"的例子。

## 代码评审：BacklightDxe 的 I2C 与派发

子智能体写的驱动需要复核。重点看两处最容易出错的地方：

| 检查点 | 结果 |
|---|---|
| I2C 请求包构造 | <BR><BR>OperationCount=1, Flags=0, [Reg,Value]<BR><BR> —— 与已知可用的 <BR><BR>Pcf8563RealTimeClockLib<BR><BR> 的写路径**逐行一致** ✅ |
| 异步派发 | <BR><BR>RegisterProtocolNotify(gRockchipI2cMasterProtocolGuid)<BR><BR> 等 I2cDxe（其 depex 是 TRUE，可能后派发）✅ |
| 多实例筛选 | <BR><BR>LocateHandleBuffer<BR><BR> 遍历全部 master，按 <BR><BR>Bus == 8<BR><BR> 过滤，不假设设备路径 ✅ |
| 重复触发 | <BR><BR>mBacklightReady / mBacklightFailed<BR><BR> 双标志挡住 stale notification ✅ |
| 资源释放 | 成功/失败/未找到三条路径都会 <BR><BR>CloseEvent<BR><BR>，末尾 <BR><BR>FreePool(Handles)<BR><BR> ✅ |
| 失败可诊断 | 找不到 bus 8 时打印"check PcdI2cSlaveAddresses/PcdI2cSlaveBuses" —— 正是最容易漏的那个配置 ✅ |

**结论：未发现缺陷。**这段代码的防御性比一般移植代码高（考虑了 I2cDxe 后派发、stale 事件、多 master 实例）。

## 函数级对照战役（第 24–27 轮）

三个子智能体按文件分工（DSI / VOP2 / DSC+面板），把移植版和原厂 Linux 驱动**逐函数**对照。
结果：**8 个真问题**，全部是"移植时漏了一行/挪错一行"，编译器与静态检查器都发现不了。

| # | 问题 | 后果 | 位置 |
|---|---|---|---|
| 1 | 缺 <BR><BR>MIPI_DSI_FMT_RGB101010<BR><BR> 枚举 | 编译错误 | <BR><BR>drm_mipi_dsi.h<BR><BR> |
| 2 | <BR><BR>mipi_dsi_pixel_format_to_bpp()<BR><BR> 缺 case，返回 -EINVAL | 负码率 → 链路失败 | 同上 |
| 3 | DSC 时没把 IPI 深度强制 8bit | 花屏/黑屏 | <BR><BR>DwMipiDsi2Lib.c:709<BR><BR> |
| 4 | <BR><BR>AutoCalcMode<BR><BR> 从未赋值（永远 manual） | 与原厂选择的模式不符 | 协议 + 驱动 |
| 5 | 初始化序列发在 <BR><BR>enable()<BR><BR> 之后 | video mode 下 LPDT 无隙可用 | <BR><BR>:1400<BR><BR> |
| 6 | CRI 等待超时 1ms（原厂 20ms） | 429 条命令开头即超时 | <BR><BR>:180<BR><BR> |
| 7 | 输出模式硬编码 P888 | 10bpc 面板丢 2bit 色深 | <BR><BR>:1000<BR><BR> |
| 8 | <BR><BR>OutputInterface<BR><BR> 用 <BR><BR>==<BR><BR> 比较 | 双通道两 bit → 永远不匹配 → **面板根本不初始化** | <BR><BR>LcdGraphicsOutputDxe.c:183<BR><BR> |
| 9 | 双通道使能位从未写入 | dsi1 无有效像素 → 黑屏 | <BR><BR>Vop2Dxe.c:1223<BR><BR> |
| 10 | <BR><BR>OverScan<BR><BR> 四边 margin 为 0 | 有效区宽 0、起点偏半屏、开 scale-down | <BR><BR>LcdGraphicsOutputDxe.c:172<BR><BR> |
| 11 | <BR><BR>enable()<BR><BR> 没清 <BR><BR>BTA_EN<BR><BR> | 视频模式下主机错误交还总线 | <BR><BR>:867<BR><BR> |

（11 条，其中 1–3 是第 24 轮发现，4–5 + 7 在第 26 轮，8–11 在第 27 轮。）

### 有价值但**不是** bug 的结论

- <BR><BR>drm_dsc.c<BR><BR> 与原厂逐字节相同，且**全树无调用者**（PPS 全靠 <BR><BR>PanelInitSeq.h<BR><BR> 硬编码）
- <BR><BR>PanelInitSeq.h<BR><BR> 与 v11 DTS 的 2470B/429 条完全一致
- <BR><BR>SYS_CLK<BR><BR> 硬编码 351MHz 只在 <BR><BR>phy_ratio_cfg<BR><BR> 里用，而该函数在 auto 模式下被跳过 → 打开 <BR><BR>AutoCalcMode<BR><BR> 后此问题消失
- dclk 链数值验算：core 296.936 / out 148.468 / mipi 74.234 MHz，与 Linux 完全一致

### 已知未做

- <BR><BR>host_softrst<BR><BR> 少了 APB 复位（原厂有 <BR><BR>reset_control_assert<BR><BR>，UEFI 侧没有 reset framework，需直接动 CRU）
- PHY clk_type 两段式、<BR><BR>DSP_BG 0x80000000<BR><BR>、standby/cfg_done 顺序：需真机确认

## PCIe 复位极性三方验证（第 35 轮）

**疑点**：板级 DTS 把两个 PCIe reset 都声明成 <BR><BR>GPIO_ACTIVE_HIGH<BR><BR>
（SSD <BR><BR>ssd-v11.dts:233<BR><BR>、WiFi <BR><BR>v11.dtsi:1729<BR><BR>），
而我们代码按上游通用约定 <BR><BR>GpioPinWrite(pin, !Enable)<BR><BR> 写物理电平。
表面看极性相反。

**三方证据**：

| 参照 | 写法 | 结论 |
|---|---|---|
| 内核 <BR><BR>pcie-dw-rockchip.c:788/810/824<BR><BR> | 逻辑 0 = 进复位，**1 = 释放**（写 1 之后才训链） | 驱动的逻辑约定是**反常**的（通常 1=asserted） |
| DTS <BR><BR>GPIO_ACTIVE_HIGH<BR><BR> | 逻辑 1 → 物理高 | 恰好把驱动的反常约定**抵消**回标准 PERST# 物理行为 |
| U-Boot <BR><BR>pcie_dw_rockchip.c:527<BR><BR> | <BR><BR>dm_gpio_set_value(&rst_gpio, 1)<BR><BR> 后训链 | 与内核一致 |
| EDK2（本仓库） | assert → 物理 LOW，deassert → 物理**高**，训链前最终态 = 高 | **与两份参照的最终物理状态一致** ✅ |

**结论**：<BR><BR>ACTIVE_HIGH<BR><BR> 是配合内核驱动"1=释放"的约定，不是板子反接。
我们按物理电平直写，正确。**不是 bug。**

**附带发现**：

- WiFi（seg4）在内核 DTS 里 <BR><BR>max-link-speed = <1><BR><BR>（限 Gen1）；
  EDK2 按映射表以 Gen2 为目标训练。Gen1-only 设备会自动降速协商，安全。
  U-Boot 里**没有本板 DTS**（原厂没在 U-Boot 起过这块板的 PCIe），内核是唯一参照。
- SSD 供电 <BR><BR>vcc2v5_pcie20<BR><BR> 的 <BR><BR>startup-delay-us = 5000<BR><BR>
  被链路训练前的 100ms stall 覆盖（<BR><BR>PciHostBridgeInit.c:699<BR><BR>），时序满足。



## 构建期修复记录（M1，2026-12-08）

首次构建（本地 aarch64 原生 + CI x86_64）暴露并修复的 12 类问题。
完整清单见 git log `M1` 标签段；此处记录与**本审计文档条目的对应关系**：

| M1 修复 | 对应审计条目 |
|---|---|
| DSC 位运算条件 5 处预计算（`&` 不被 stuart 支持） | 新增：B 类变体（工具链限制，非移植错误） |
| `DEBUG_PRINT_ERROR_LEVEL_NO_INFO` 预计算 | 同上 |
| `ACTIVE_PLATFORM/TARGET_ARCH` 被 `target.template` 模板默认值接管 | 新增：BaseTools 模板陷阱 |
| `TOOL_CHAIN_TAG<BR><BR> GCC5→GCC（MU tools_def 3.06 删除 GCC5） | 新增：工具链版本差异 |
| OpensslLib/BaseCryptLib/TlsLib → Null（MU basecore 无前两者） | 移植分类修正：这些类 MU 本就没有 |
| PeilessSec 补 `Tpm2StartupLibNull` + Pei 版 ReportStatusCodeLib（SEC 兼容） | MU_CHANGE 适配 |
| `DxeMemoryProtectionHobLib<BR><BR>/<BR><BR>PcdDatabaseLoaderLib<BR><BR>/<BR><BR>SecurityLockAuditLib<BR><BR>/<BR><BR>Hash2CryptoLib<BR><BR>/<BR><BR>MemoryTypeInfoSecVarCheckLib<BR><BR>/<BR><BR>DeviceStateLib<BR><BR>/<BR><BR>MemoryTypeInformationChangeLib<BR><BR>/<BR><BR>IoMmuLibNull` | MU 新增库类映射（8 个） |
| `RegisterNonDiscoverableMmioDevice<BR><BR> 加 UniqueId 首参（4 处） | MU API 变更 |
| `DmaMap<BR><BR> 5参→7参（EmbeddedPkg DmaLib，6 处） | MU API 变更 |
| PlatformBm.c 补 3 个 MU BDS 钩子 | MU API 变更 |
| FDF 注释 include 去除 `!` 字样 | 新增：FDF 解析器怪癖 |
| Mu-nasm/iasl ext_dep 移除（feed 不可达，apt 替代） | CI 环境专属 |

## tri-pcie 报告条目最终状态

| # | 条目 | 最终处置 |
|---|---|---|
| 1 | 无 MEM64 ATU | **已修**：禁用 MemAbove4G 窗口声明 + 摘 MEM64_DECODE（强制分配器用已路由的 128MB MEM32） |
| 2 | U-Boot 64-bit prefetch 窗不编 ATU | N/A（我们的 MEM64 已随 #1 关闭，行为与基线一致且无歧义） |
| 3 | 链路 up 后无稳定等待 | **已修**：PERST 释放后 20ms（U-Boot :532 同值） |
| 4 | 训练窗 1s vs 500ms、无重试 | 维持现状（双方都无重试+电源循环；上板后若见慢盘失败再加） |
| 5 | aclk_dbi 门兜底存疑 | 维持现状（CON32 全开兜底；上板后用 link up 日志验证） |

## 未覆盖

- <BR><BR>RK3588Dxe/Display.c<BR><BR> 的 20 个断言只抽查了与模式相关的部分
- 非显示子系统（PCIe / SDHCI / USB）没有做同类系统排查，只确认了 ASSERT 数量分布

## 方法备忘（下次继续时用）

1. <BR><BR>grep -n -B6 'ASSERT' <文件><BR><BR> —— 看每个断言前面的条件
2. 区分三类：
   - **编程不变量**（分配失败、参数 NULL）→ 安全
   - **配置冲突**（HDMI+EDP 同时开）→ 看本板是否触发
   - **硬件上限比较**（时钟/分辨率/尺寸）→ **重点怀疑对象**
3. 对第三类，去原厂同名驱动里找是否有对应检查。**原厂没有而移植版有的，一律怀疑。
