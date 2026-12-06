# 存储与外设总线（eMMC / SD / PCIe / PHY）驱动拆解 —— 面向 EDK2/MU 移植

> 目标板：RK3588S 讯飞 SU30 Pro 平板（安徽云枢智慧，Anhui Yunshu Zhihui Technology Co., Ltd.）
> 原厂内核：`/root/gift/kernel-rk3588s`（android_12_kernel_RK3588S，HEAD = `d8dd52a` "Yunshu Zhihui kernel changes for develop"）
> 板级 DTS：**v11** = `rk3588s-tablet-su30pro-v11.dtsi` + `rk3588s-tablet-su30pro-ssd-v11.dts`（按 lead 更正，全文以 v11 为准）
> 移植目标：`/root/gift/mu-rk3588`（Project Mu 侧，源自 edk2-rk3588）
> 本报告只读，未修改内核仓库。

---

## 0. 结论速览（先看这张表）

| 项目 | 原厂内核事实 | EDK2/MU 现状 | 移植结论 |
|---|---|---|---|
| eMMC 控制器 | `mmc@fe2e0000`，`rockchip,rk3588-dwcmshc` → **sdhci-of-dwcmshc.c**（不是 dw_mmc） | `DwcSdhciDxe` + `DwcSdhciPlatformLib` | 方向正确，**缺 ATCTRL 写入 + DLL 锁定超时太短 + 时钟/复位门控** |
| eMMC 速度模式 | 仅 **HS200 @200MHz**（DT 无 hs400） | 默认**打开 HS400** | 先按内核关 HS400 验证 |
| eMMC 电压切换 | **不存在**（无 `vmmc/vqmmc`，PMIC 3.3V/1.8V 常开） | 也不需要 | 可省略，但 Host Ctrl2 VDD18 位要对 |
| SD 卡 | **本板没有 SD 槽**：`&sdmmc` 从未 enable | `RkSdmmcDxe` 仍被编译进 FV，且抢 GPIO0_A4 | **应整体裁掉**（GPIO0_A4 是霍尔传感器中断） |
| PCIe SSD | `pcie2x1l1` @0xfe180000（seg3），PERST=**GPIO1_A7**，rail=**GPIO3_C3**(2.5V)，PHY=combphy2_psu | 板级 hook **只实现了 seg4**，seg3 完全空白 | **必须补 seg3 分支** |
| PCIe WiFi | `pcie2x1l2` @0xfe190000（seg4），PERST=GPIO3_PD1，poweren=GPIO0_C7，Gen1 | 有 seg4 分支，但 rail 写成 GPIO1_PD7（本板不对） | 改 rail 为 GPIO0_C7，速度限 Gen1 |
| PHY | naneng combphy（`phy-rockchip-naneng-combphy.c`）；RK3588S **没有** pcie3 PHY | `ComboPhy.c` 已复刻 90% 寄存器序列 | **缺 force_det_out（0x64 bit5）** |
| PCIe link 等待 | 200ms PERST 保持 + 2s 轮询 + 50ms 复检 | 100ms + 1s 轮询 | 建议拉长到内核量级 |

---

## 1. 引用约定

1. 所有行号对 `kernel-rk3588s` 的 HEAD（`d8dd52a`）成立。
2. `drivers/phy/rockchip/` **不在 sparse checkout 内**（`.git/info/sparse-checkout` 只含 dts/mmc/pci/regulator/power/... ）。该目录下的两个文件是我用 `git cat-file -p HEAD:<path>` 从同一 commit 的对象库读出的，**路径与行号有效**，但工作区里直接用编辑器打不开。涉及：
   - `drivers/phy/rockchip/phy-rockchip-naneng-combphy.c`（901 行）
   - `drivers/phy/rockchip/phy-rockchip-snps-pcie3.c`（283 行，本板不用）
3. EDK2 侧路径相对 `/root/gift/mu-rk3588`。
4. 本文只覆盖**存储 + PCIe + PHY**。面板 NT36532E（DSI 显示 + SPI 触摸）与 PMIC/aw9110 属显示/电源报告范围，本文只在 §7 说明 v11/v12 差异时提一句。

---

## 2. 拓扑判定：谁挂在哪

### 2.1 eMMC 走的是 dwcmshc，不是 dw_mmc

`arch/arm64/boot/dts/rockchip/rk3588s.dtsi:4880-4896`：

```
4880  sdhci: mmc@fe2e0000 {
4881      compatible = "rockchip,rk3588-dwcmshc", "rockchip,dwcmshc-sdhci";
4882      reg = <0x0 0xfe2e0000 0x0 0x10000>;
4884      assigned-clocks = <&cru BCLK_EMMC>, <&cru TMCLK_EMMC>, <&cru CCLK_EMMC>;
4885      assigned-clock-rates = <200000000>, <24000000>, <200000000>;
4886      clocks = <&cru CCLK_EMMC>, <&cru HCLK_EMMC>, <&cru ACLK_EMMC>,
4887               <&cru BCLK_EMMC>, <&cru TMCLK_EMMC>;
4889      clock-names = "core", "bus", "axi", "block", "timer";
4890      resets = <&cru SRST_C_EMMC>, <&cru SRST_H_EMMC>, <&cru SRST_A_EMMC>,
4891               <&cru SRST_B_EMMC>, <&cru SRST_T_EMMC>;
4893      reset-names = "core", "bus", "axi", "block", "timer";
4894      max-frequency = <200000000>;
```

板级只做 `status = "okay"` 与 4 个属性（`rk3588s-tablet-su30pro-v11.dtsi:1832-1840`）：

```
1832  &sdhci {
1833      bus-width = <8>;
1834      no-sdio;
1835      no-sd;
1836      non-removable;
1837      max-frequency = <200000000>;
1838      mmc-hs200-1_8v;
1839      status = "okay";
1840  };
```

**判定**：`&sdhci` = `mmc@fe2e0000`，compatible 命中 `rockchip,rk3588-dwcmshc`（`drivers/mmc/host/sdhci-of-dwcmshc.c:414-417`，drvdata 见 `:358-361`）。`dw_mmc-rockchip.c` 在本板**完全不参与 eMMC**。

### 2.2 `&sdmmc` / `&sdio` 在本板未启用

- `rk3588s.dtsi:4850-4863`（`sdmmc: mmc@fe2c0000`，`status = "disabled"`），`4865-4878`（`sdio`，同样 disabled）。
- 在 `rk3588s-tablet-su30pro-v11.dtsi` 与 `rk3588s-tablet-su30pro-ssd-v11.dts` 中 **没有任何 `&sdmmc` / `&sdio` 节点覆盖**（grep 无命中；v11 dtsi 里唯一出现 "sdio" 字样的是 `:1834` 的 `no-sdio;`，属于 eMMC 节点）。
- 也就是说：**SU30 Pro v11 没有 SD 卡槽**，SD 卡驱动不会被 probe。

### 2.3 PCIe 三段在本板的落位

| SoC 节点 | 地址 | 内核 DT 名字 | MU 侧 segment | 本板用途 | PHY |
|---|---|---|---|---|---|
| `pcie2x1l1` | 0xfe180000 | `rk3588s.dtsi:4648-4700` | `PCIE_SEGMENT_PCIE20L1` = 3（`Rk3588Pcie.h:35`，基址 `0xfe150000+3*0x10000`） | **SSD（NVMe）**，仅 SSD 变体 | `combphy2_psu` |
| `pcie2x1l2` | 0xfe190000 | `rk3588s.dtsi:4702-4754` | `PCIE_SEGMENT_PCIE20L2` = 4 | **WiFi（AP6275P）** | `combphy0_ps` |
| `pcie3x4`/`pcie3x2` | 0xfe150000 / 0xfe160000 | **只在 `rk3588.dtsi:498`/`:553`，本板不 include** | seg0 / seg1 | 不存在（RK3588S） | `pcie30phy`（不存在） |

> 本板 DTS 只 `#include "rk3588s.dtsi"`（`rk3588s-tablet-su30pro-v11.dtsi:17`），而 `pcie3x4`/`pcie3x2`/`pcie30phy` 定义在 `rk3588.dtsi`。**RK3588S 上根本没有 PCIe 3.0 PHY 节点** → `phy-rockchip-snps-pcie3.c` 与 EDK2 的 `Pcie30PhyLib` 在本板**可以整块省略**（含 `PcdPcie30State` 保持 disabled）。
>
> 另注（重要）：`arch/arm64/boot/dts/rockchip/Makefile:142-143` 只编译 `rk3588s-tablet-su30pro-ssd-v11.dtb` 与 `rk3588s-tablet-su30pro-ssd-v12.dtb` —— **出厂只有 SSD 变体**。所以 **seg3（pcie2x1l1 / NVMe）在 EDK2 里是必配项，不是可选项**；不存在"无 SSD 的普通变体"需要兼容。

---

## 3. eMMC 初始化序列（drivers/mmc/host/sdhci-of-dwcmshc.c）

### 3.1 驱动做了什么：probe 阶段（顺序即依赖）

| # | 动作 | 位置 | 关键点 |
|---|---|---|---|
| 1 | `sdhci_pltfm_init()` | `:436` | 建立 `sdhci_host`，ADMA 表额外增加跨 128MB 边界的条目（`:444-447`） |
| 2 | 取 **5 路 CRU reset**（数组） | `:452` | DT `resets` 5 项，名字 core/bus/axi/block/timer（`rk3588s.dtsi:4890-4893`） |
| 3 | 使能 `core`(CCLK_EMMC) | `:454-462` | `pltfm_host->clk` |
| 4 | 使能 `bus`(HCLK_EMMC) | `:464-466` | 可选 |
| 5 | `mmc_of_parse()` | `:468` | 解析 bus-width=8 / non-removable / hs200-1_8v / max-freq |
| 6 | `sdhci_add_host()` | `:478` | 内部做 `SDHCI_RESET_ALL` → 走 `rockchip_sdhci_reset`（`:298-314`）：**assert reset → udelay(1) → deassert**。随后异步 `mmc_rescan` |
| 7 | `rockchip_pltf_init()` | `:483-487` → `:363-403` | 见下 |

`rockchip_pltf_init()` 内（`:367-400`）：
- bulk 取并使能 **axi / block / timer** 三路时钟（`:367-381`）；
- 读 `rockchip,txclk-tapnum`，缺省 **0x10**（`:383-385`）；
- **`DWCMSHC_HOST_CTRL3 (0x508) = 0`**：关闭 cmd conflict check（`:388`）；
- `DLL_TXCLK(0x808)=0`、`DLL_STRBIN(0x80c)=0`，清掉前一阶段残留（`:390-391`）；
- 若 `f_max <= 52MHz` 则摘掉 HS200/HS400 caps（`:397-400`）。本板 f_max=200MHz，不触发。

> ⚠ 注意 6→7 的顺序：**`sdhci_add_host()` 在 `rockchip_pltf_init()` 之前**。卡检测/枚举是异步 work，所以实际不会在 DLL 初始化之前发命令；但移植到 EDK2 时**不能照抄这个顺序**，必须"先关 conflict check、清 DLL，再注册 host 让协议栈发 CMD0"。

### 3.2 时钟档位与每档动作（`dwcmshc_rk_set_clock()`，`:192-296`）

| 目标时钟 | 动作 | 行号 |
|---|---|---|
| `clock == 0` | 仅 `sdhci_set_clock(0)`，直接返回 | `:201-205` |
| `<= 400kHz` | **强制改成 375kHz**（Rockchip identify 模式只支持 375k） | `:207-209` |
| 任意 | `clk_set_rate(clk, clock)` + `sdhci_set_clock()` | `:211-215` |
| 任意 | `HOST_CTRL3 &= ~BIT(0)`（再关一次 cmd conflict） | `:218-220` |
| **<= 52MHz** | `DLL_CTRL=0`、`DLL_RXCLK=0`、`DLL_TXCLK=0`、`DLL_CMDOUT=0`；`DLL_STRBIN = DLYENA\|SEL(BIT26)\|(0x10<<16)` = **0x0C100000**（给 HS400ES 预置 strobe 延时） | `:222-237` |
| **> 52MHz** | ① DLL 复位：`DLL_CTRL=BIT(1)` → `udelay(1)` → `DLL_CTRL=0` | `:241-243` |
| | ② `DLL_RXCLK = DLYENA`（rk3588 **不设** NO_INVERTER，flags 里没有 `RK_RXCLK_NO_INVERTER`） | `:249-252`，flags 见 `:358-361` |
| | ③ `DLL_CTRL = (5<<16)\|(2<<8)\|START` = **0x00050201**，然后轮询 `DLL_STATUS0(0x840)`：LOCKED=BIT8 且 TIMEOUT=BIT9==0，**1µs 间隔，超时 500ms** | `:255-265` |
| | ④ `EMMC_ATCTRL(0x540) = (1<<16)\|(2<<17)\|(3<<19)` = **0x001D0000**（tune clock stop en + pre-change delay 2 + post-change delay 3） | `:267-270` |
| | ⑤ HS400 且 `RK_DLL_CMD_OUT`：`DLL_CMDOUT = BIT28\|BIT29\|DLYENA\|0x8\|FROM_SW` = **0x38000008**；tapnum 改用 0x9 | `:274-284` |
| | ⑥ `DLL_TXCLK = DLYENA\|FROM_SW\|NO_INVERTER\|tapnum(0x10)` = **0x29000010** | `:286-290` |
| | ⑦ `DLL_STRBIN = DLYENA\|0x4\|FROM_SW` = **0x09000004** | `:292-295` |

寄存器偏移定义在 `:35-68`（Rockchip 私有区 0x800 起），HS400 的 UHS 编码 `DWCMSHC_CTRL_HS400=0x7` 见 `:26`。

### 3.3 HS200 / HS400 切换

- **本板只跑 HS200**：DT 只有 `mmc-hs200-1_8v`（`v11 dtsi:1838`），**没有 `mmc-hs400-1_8v`** → `mmc_of_parse` 不会置 `MMC_CAP2_HS400`，因此 `:274-284` 的 CMDOUT 分支和 `hs400_enhanced_strobe`（`:177-190`）在本板**永不执行**。
- HS200 的 host 侧动作：`set_uhs_signaling()`（`:144-175`）把 Host Control2 的 UHS 域设成 **SDR104(0x3)**（`:152-154`），HS400 才额外置 0x7。
- HS400 还有一个前置动作：把 `EMMC_CONTROL(0x52c)` 的 `CARD_IS_EMMC(BIT0)` 置 1 以启用 Data Strobe（`:165-169`）。

### 3.4 电压切换：**不存在**

- `&sdhci` 节点**没有 `vmmc-supply` / `vqmmc-supply`**（`v11 dtsi:1832-1840`，`rk3588s.dtsi:4880-4896` 也没有）。
- eMMC 的 3.3V（NAND 阵列）与 1.8V（IO）都来自 RK806 的**常开** DCDC：
  - `vcc_3v3_s3` DCDC_REG8：`regulator-always-on; regulator-boot-on; 3.3V`（`rk3588-rk806-single.dtsi:239-249`）
  - `vcc_1v8_s3` DCDC_REG10：`regulator-always-on; regulator-boot-on; 1.8V`（`:260-270`）
- 所以内核在 HS200 切换时只做**控制器侧的 1.8V  signalling 标志**：`sdhci_start_signal_voltage_switch()` 在 `MMC_SIGNAL_VOLTAGE_180` 分支里因 `vqmmc` 是 `ERR_PTR` 而跳过 `mmc_regulator_set_vqmmc()`，只置 `SDHCI_CTRL_VDD_180`（`drivers/mmc/host/sdhci.c:2570-2601`，跳过 regulator 的判断在 `:2573`）。

**移植含义**：EDK2 完全不需要碰 PMIC；但必须保证 SDHCI Host Control2 的 **VDD18 位**在 HS200 前为 1（见 §6.2 待验证项）。

### 3.5 复位时序 / GPIO

| 复位 | 形态 | 位置 |
|---|---|---|
| 控制器 CRU 复位（5 路） | `SDHCI_RESET_ALL` 时 assert→1µs→deassert | `sdhci-of-dwcmshc.c:298-314` |
| eMMC 器件 RSTN | **无 GPIO**，由 SDHCI/eMMC 引脚 `EMMC_RSTN`（GPIO2_A 复用功能1）承载 | 引脚 mux 见 EDK2 `RockchipPlatformLib.c:67` |
| 卡检测 / 写保护 | 无（`non-removable`，`:1836`） | — |
| 电源控制 GPIO | 无 | — |

---

## 4. SD 卡检测

**结论：本板无 SD 卡，不需要卡检测，也不需要 regulator。**

- `&sdmmc`（`rk3588s.dtsi:4850-4863`）保持 `disabled`，v11 两个 DTS 均未覆盖。
- 若将来真要用（例如改板），`dw_mmc` 的检测路径是：
  - 有 `cd-gpios` → `mmc_gpio_get_cd()`（`drivers/mmc/host/dw_mmc.c:1012-1013`）；
  - 无 `cd-gpios` 且可移除 → 读控制器 `CDETECT` 寄存器（`:1015-1016`）；
  - `non-removable` 或 `broken-cd` → 恒为"在位"（`:996-1011`）；
  - 只有没有 GPIO CD 时才打开 `SDMMC_INT_CD` 中断（`:3275-3293`）。
- SoC 侧 `sdmmc` 节点的 pinctrl 已包含 `sdmmc_det`（`rk3588s.dtsi:4860`）。
- 本板 **没有任何 SD 相关 regulator**（v11 dtsi 中无 `vmmc`/`vqcc` 类节点；RK806 的 s0/s3 轨均非 SD 专用）。

> **重要板级冲突（EDK2 必须处理）**：`RkSdmmcPlatformLib` 把卡检测写死成 **GPIO0_A4**（`mu-rk3588/Silicon/Rockchip/RK3588/Library/RkSdmmcPlatformLib/RkSdmmcPlatformLib.c:62-67`），并在 `RkSdmmcSetIoMux()` 里把 GPIO0_A4 复用成 `SDMMC_DET`（同文件 `:45-58`）。而 SU30 Pro 的 **GPIO0_A4 是霍尔传感器中断**：`hall_sensor: hall-mh248 { irq-gpio = <&gpio0 RK_PA4 IRQ_TYPE_EDGE_BOTH>; }`（`v11 dtsi:261-268`，pinctrl `:1649-1652`）。因此：
> 1. EDK2 启用 `RkSdmmcDxe` 会把霍尔中断脚改成 SDMMC 功能 → 破坏该 GPIO；
> 2. `RkSdmmcSetIoMux()` 还会写 `SYS_GRF_SOC_CON6`(0xFD58C318) 清 `force_jtag`（`:51-54`，写 0x40000000 → 清 bit14），本板无意义；
> 3. `RkSdmmcDxe.c:150-152` 无条件执行 `RkSdmmcSetIoMux()/RkSdmmcSetClockRate()`。
> → **建议：从 FV 中移除 `RkSdmmcDxe`（`Silicon/Rockchip/FvMainModules.fdf.inc:170`），或至少置空 `PcdRkSdmmcBaseAddress` 并删除 `RkSdmmcSetIoMux()` 的 GPIO0_A4 部分。**

---

## 5. PCIe 最小初始化

### 5.1 板级硬件资源（v11 为准）

**SSD（pcie2x1l1，仅 SSD 变体）** —— `rk3588s-tablet-su30pro-ssd-v11.dts`：

```
 21  vcc2v5_pcie20: vcc2v5-pcie20 {
 23      regulator-name = "vcc2v5_pcie20";
 24      regulator-min-microvolt = <2500000>;
 25      regulator-max-microvolt = <2500000>;
 26      regulator-boot-on;
 27      enable-active-high;
 28      gpio = <&gpio3 RK_PC3 GPIO_ACTIVE_HIGH>;   <-- rail 使能 GPIO3_C3
 29      startup-delay-us = <5000>;                  <-- 上电到稳定 5ms
 30      vin-supply = <&vcc5v0_sys>;
 31  };
 ...
 87  &combphy2_psu { status = "okay"; };
 ...
232  &pcie2x1l1 {
233      reset-gpios = <&gpio1 RK_PA7 GPIO_ACTIVE_HIGH>;   <-- PERST# = GPIO1_A7
234      vpcie3v3-supply = <&vcc2v5_pcie20>;               <-- 属性名 3v3，实际 2.5V
235      rockchip,suspend-add-ms = <200>;                  <-- 仅 S3 resume 用
236      status = "okay";
237  };
```

- 电压是 **2.5V 而不是 3.3V**（`:24-25`），属性名 `vpcie3v3` 是驱动约定的名字（`pcie-dw-rockchip.c:2109` `devm_regulator_get_optional(dev, "vpcie3v3")`），别被名字骗。
- `pcie20x1_1_clkreqn_m1` 只在 pinctrl 里**定义**（`ssd-v11:240-243`），**没有**被 `&pcie2x1l1` 的 `pinctrl-0` 引用，也没有 `supports-clkreq` → 走"无 CLKREQ"路径（见 5.3 的 `PCIE_CLIENT_POWER`）。
- SoC 侧节点：`rk3588s.dtsi:4648-4700`，`max-link-speed = <2>`（`:4676`，Gen2），`num-lanes = <1>`，`phys = <&combphy2_psu PHY_TYPE_PCIE>`（`:4679`），`resets = <&cru SRST_PCIE3_POWER_UP>, <&cru SRST_P_PCIE3>`（`:4688-4689`），`rockchip,pipe-grf = <&php_grf>`（`:4690`）。

**WiFi（pcie2x1l2，所有变体）** —— `rk3588s-tablet-su30pro-v11.dtsi`：

```
1728  &pcie2x1l2 {
1729      reset-gpios = <&gpio3 RK_PD1 GPIO_ACTIVE_HIGH>;  <-- PERST# = GPIO3_D1
1730      rockchip,skip-scan-in-resume;
1731      max-link-speed = <1>;                            <-- Gen1
1732      pinctrl-names = "default";
1733      pinctrl-0 = <&pcie20x1_2_clkreqn_m0>, <&wifi_poweren_gpio>;
1734      supports-clkreq;
1735      status = "okay";
1736  };
...
 320  wireless_wlan: wireless-wlan {
 322      wifi_chip_type = "ap6275p";
 326      WIFI,poweren_gpio = <&gpio0 RK_PC7 GPIO_ACTIVE_HIGH>;  <-- 模组供电使能 GPIO0_C7
 327  };
```

WiFi 的 `poweren` 是 **wlan-platdata 驱动的裸 GPIO**（`v11:326`），不是 regulator；对应的 pinctrl 强制为 GPIO 功能（`:1716-1718`）。PHY 是本节点的 `combphy0_ps`（`rk3588s.dtsi:4733`），板级已 `okay`（`v11:335-337`）。

### 5.2 PHY

| PHY | 节点 | 驱动 | 关键资源 |
|---|---|---|---|
| combphy2_psu（SSD） | `rk3588s.dtsi:5999-6014` @0xfee20000 | `drivers/phy/rockchip/phy-rockchip-naneng-combphy.c`（compatible `rockchip,rk3588-naneng-combphy`，`:884-886`） | clocks refclk/apbclk/phpclk（`:5987-5989`）、`assigned-clock-rates = <100000000>`（`:5990-5991`）、resets `combphy-apb`/`combphy`（`:5992-5993`）、`pipe-grf=php_grf`、`pipe-phy-grf=pipe_phy2_grf`、**`rockchip,pcie1ln-sel-bits = <0x100 1 1 0>`**（`:6012`） |
| combphy0_ps（WiFi） | `rk3588s.dtsi:5983-5997` @0xfee00000 | 同上 | 同上，**无** `pcie1ln-sel-bits` |
| pcie30phy | **本板不存在** | `phy-rockchip-snps-pcie3.c`（`:1-283` 全文件） | 可省略 |

naneng combphy 的 PCIe 上电序列（`phy-rockchip-naneng-combphy.c`）：

1. `phy_init` → `clk_bulk_prepare_enable(refclk, apbclk, phpclk)`（`:230-234`）
2. `rockchip_combphy_set_mode()` → `rockchip_combphy_pcie_init()`（`:200-221`、`:133-153`）
   - `rk3588_combphy_cfg()` 按 mode 写 GRF（`:644-671`）：`con0_for_pcie=0x1000`、`con1=0x0000`、`con2=0x0101`、`con3=0x0200`（表值见 `:851-854`），写的是 **pipe-phy-grf**，带 bit16+ 写掩码（`:107-117`）
   - 按 refclk 实际频率分支：本板 100MHz → `pipe_clk_100m`（`:775-798`），并额外写 PHY 内部：`0x74=0xc0`（L1SS 用 gate_tx_pck_sel）、`0x20` KVCO 微调=4、`0x1b=0x4c`（rx_trim）、`0xa=0xb0`、`0xb=0x47`、`0xd=0x57`（su_trim T3）
   - **`force_det_out`（RK3588 为 true，`:875`）→ PHY 0x64（`0x19<<2`）置 BIT(5)**（`:146-150`），即 "Tx detect Rx" errata workaround
3. `reset_control_deassert(phy_rst)`（`:240-242`）
4. USB3 才等 `pipe_phy_status`（`:244-251`），PCIe 不等

### 5.3 主机侧最小初始化（`drivers/pci/controller/dwc/pcie-dw-rockchip.c`）

probe 主流程 `rk_pcie_really_probe()`（`:2040-2285`）：

| # | 动作 | 行号 | 备注 |
|---|---|---|---|
| 1 | 映射 `pcie-dbi`(0xa40c00000) / `pcie-apb`(0xfe180000) | `:1286-1314` | |
| 2 | `rst_gpio = gpiod_get_optional("reset", **GPIOD_OUT_LOW**)` | `:1324-1329` | **一拿到就把 PERST# 拉住（低=assert）**，注释说明必须在电源/refclk 之前就处于复位（`:1316-1323`） |
| 3 | `perst_inactive_ms` 缺省 **200** | `:1331-1333` | DT 可用 `rockchip,perst-inactive-ms` 覆盖 |
| 4 | `vpcie3v3` regulator enable | `:2109-2128` | 允许 deferred retry（threaded init 下最多 500×20ms） |
| 5 | `rk_pcie_phy_init()` | `:1342-1387` | `phy_set_mode_ext(PCIE, RC)` → `phy_init` → `phy_power_on` |
| 6 | 控制器 reset 数组 deassert | `:2136-2143` | 2 路（`:4688`） |
| 7 | 屏蔽 misc 中断 | `:2151` | 注释：FW 可能已打开 |
| 8 | 使能 6 路 clock（aclk_mst/slv/dbi, pclk, aux, pipe） | `:2161-2165`、`:1268-1284` | |
| 9 | `dbi_ro_wr_en` | `:2167` | |
| 10 | `rk_pcie_fast_link_setup(dly2_en=1)` | `:2174`、`:1679-1695` | `HOT_RESET_CTRL` 置 `LTSSM_ENABLE_ENHANCE\|APP_DLY2_EN`（带写掩码） |
| 11 | legacy INTx domain + 解除屏蔽 | `:2178-2190` | |
| 12 | `rk_pcie_set_mode()` | `:2193`、`:670-697` | RC 模式：`PCIE_CLIENT_POWER` 与 `GENERAL_CON=0xf00040`；见下 |
| 13 | `dw_pcie_host_init()` → `rk_pcie_host_init()` | `:2241`、`:1154-1171` | `dw_pcie_setup_rc` → 清 BAR0/1（DBI2） → **`rk_pcie_establish_link()`** |

`rk_pcie_set_mode()` 的电源/时钟请求位（`:676-685`）：
- **有** CLKREQ（WiFi）：`PCIE_CLIENT_POWER = 0x00010001` → `APP_CLK_REQ_N(BIT0)=1`，允许参考时钟被移除；
- **无** CLKREQ（SSD）：`PCIE_CLIENT_POWER = 0x30011000` → `CLK_REQ_N_BYPASS(BIT12)=1`、`CLK_REQ_N_CON(BIT13)=0`（把 CLKREQ# 内部拉低去使能板上的 clock gen），并 `disable_aspm_l1ss()`（`:649-665`，清掉 L1SS 的 L1.1/L1.2/PM_SS 能力位）。

**Link training 时序**（`rk_pcie_establish_link()`，`:768-875`）：

```
788  gpiod_set_value_cansleep(rst_gpio, 0)     // PERST# 拉低（assert）
790  rk_pcie_disable_ltssm()                   // APB 0xc0008（:704-707）
791  rk_pcie_link_status_clear()               // GENERAL_DEBUG=0（:699-702）
792  debug fifo 使能
795  PCIE_CLIENT_INTR_MASK = 0x40000
798  rk_pcie_enable_ltssm()                    // APB 0xC000C（:709-712）
823  msleep(perst_inactive_ms)                 // 缺省 200ms
824  gpiod_set_value_cansleep(rst_gpio, 1)     // PERST# 释放
830  usleep_range(1000, 1100)                  // 1ms
832  for (retries = 0; retries < 100; retries++) {
833      if (dw_pcie_link_up()) { msleep(50); if (dw_pcie_link_up()) return 0; }
854      msleep(20);
     }
```

- **link up 判据**：`PCIE_CLIENT_LTSSM_STATUS(0x300)` 的 `RDLH_LINKUP(BIT17)` 与 `SMLH_LINKUP(BIT16)` 均为 1，即 `(val & 0x30000) == 0x30000`（`:714-730`）。
- **超时**：100×20ms = **2s**，且 link up 后要再等 50ms 复检一次（防 Gen1→Gen2 切换期间误判，`:834-846`）。
- **失败重试**：整体最多 2 轮（`:148` `RK_PCIE_ENUM_HW_RETRYIES`），若 LTSSM 值 `>=3` 或 `==0`（连 detect 都没完成）则**关 rail 1s 再开**重试（`:865-872`）。

### 5.4 pcie2x1l1 在 SSD 变体里怎么起来（完整因果链）

1. `&combphy2_psu { status = "okay"; }`（`ssd-v11:87-89`）—— WiFi 变体里这个 PHY 不启用，SSD 变体才启用；
2. `&pcie2x1l1` 从 disabled 变 okay，并给出 PERST GPIO / rail / suspend 延时（`ssd-v11:232-237`）；
3. probe 时先把 **GPIO1_A7 拉低**（`:1324-1329`），保证 rail 上电前芯片已在复位；
4. 打开 `vcc2v5_pcie20`（GPIO3_C3 拉高，硬件 `startup-delay-us=5000`）→ 2.5V 稳定；
5. combphy2 初始化（§5.2）+ `pcie1ln-sel-bits` 把 PIPE lane 选到 1L1（写 `php_grf+0x100` bit1=0，`combphy:335-338`）；
6. 控制器时钟/reset 放开，`fast_link_setup` + RC 模式；
7. **PERST# 保持低 200ms → 释放 → 1ms → 2s 内轮询 link up**；
8. 成功后内核枚举 NVMe（`NvmExpressDxe` 在 EDK2 侧对应）。

> 补充：出货 DTB 只有 SSD 变体（`Makefile:142-143`），所以 EDK2 **应当**默认启用 seg3。但初始化前仍应做"端口存在性"判断（例如读 `prsnt`/PERST 上拉，或按板型 PCD 区分），避免在未贴片 SSD 的工程样机上卡在 2s link 超时。参考 `rk3588s.dtsi:2103`：combphy2_psu 与 `usbhost_dwc3_0` 共用，PHY 模式二选一，**不要**同时把 combphy2 配成 USB3 和 PCIe。

---

## 6. 对 EDK2/MU 的结论：缺什么、能省什么

### 6.1 eMMC（`DwcSdhciDxe` + `DwcSdhciPlatformLib`）

EDK2 现状（`Silicon/Rockchip/Drivers/DwcSdhciDxe/DwcSdhciDxe.c`）与内核逐条对照：

| 内核动作 | 内核行号 | EDK2 对应 | 差距 |
|---|---|---|---|
| 375kHz 起步 | `dwcmshc:207-209` | `DwcSdhciDxe.c:266` `DwcSdhciSetClockRate(375000)` | ✅ |
| 关 cmd conflict（HOST_CTRL3=0） | `:388`、`:218-220` | `DwcSdhciDxe.c:272`（仅初始化时一次） | ⚠ 每次改时钟内核都会再清一次，EDK2 只清一次；功能上可接受 |
| ≤52MHz 关 DLL + STRBIN 预置 | `:222-237` | `:171-182` | ✅ 位值一致（0x0C100000） |
| DLL 软复位（BIT1→0） | `:241-243` | `:188-190` | ✅ |
| DLL 启动（5<<16\|2<<8\|START） | `:255-258` | `:192-196` | ✅ |
| **DLL 锁定轮询** | `:259-265`：1µs 间隔 / **500ms** | `:198-207`：500 次 ×1µs ≈ **0.5ms** | ❌ **超时短 1000 倍**，冷启动/eMMC 慢锁定时可能误判失败 |
| **EMMC_ATCTRL(0x540)** | `:267-270` = 0x001D0000 | **完全没有** | ❌ tune clock stop / pre-post change delay 未配 → 影响 HS200 重调谐与 clock stop |
| HS400 CMDOUT / tapnum 0x9 | `:274-284` | `:211-222` | ✅（但本板用不到） |
| TXCLK = DLYENA\|FROM_SW\|NO_INVERTER\|0x10 | `:286-290` | `:226-231` | ✅ 0x29000010 |
| **STRBIN tapnum** | `0x4`（`:54`、`:292-295`） | `0x3`（`DwcSdhciDxe.h:49`、`:233-237`） | ❌ 值不同（0x09000004 vs 0x09000003），需实测确认 |
| CARD_IS_EMMC | 仅 HS400（`:165-169`） | 所有 >52MHz 都置（`:186`） | ⚠ 通常无害，但对齐更稳 |
| 5 路 CRU reset assert/deassert | `:298-314` | **无** | ❌ 依赖 U-Boot/前级；冷启动 OK，warm reboot 有风险 |
| axi/block/timer 时钟使能 | `:367-381` | **无**（只设 CCLK 分频，`DwcSdhciPlatformLib.c:16-58`） | ❌ 同上 |
| ADMA2 | 用 ADMA + 跨 128MB 拆分（`:102-119`） | **强制关 ADMA2 → SDMA**（`DwcSdhciDxe.c:63-70`） | ⚠ 性能差；要么补拆分，要么接受 SDMA |
| HS400 | DT 未开（`v11:1838`） | 默认开（`PcdDwcSdhciDisableHs400=FALSE`，`RockchipPkg.dec:82`） | ⚠ 建议先设 TRUE 对齐内核 |

**建议的最小补丁清单（按优先级）**：
1. `DwcSdhciDxe.c` 的 `EdkiiSdMmcSwitchClockFreqPost` 分支里，**在 DLL 锁定后补写 `EMMC_ATCTRL(0x540) = 0x001D0000`**（0x540 需在 `DwcSdhciDxe.h` 新加宏）。
2. DLL 轮询次数从 500 提到 **500000**（或改成 `gBS->Stall(1)` × 500 + 每 10 次读一次），对齐内核 500ms。
3. `DwcSdhciDxe.h:49` 的 `EMMC_DLL_STRBIN_TAPNUM_DEFAULT` 由 0x3 改 0x4（或按实测取值）。
4. 在 `DwcSdhciPlatformLib.c` 的 `DwcSdhciSetIoMux()`/初始化里补 CRU：使能 `HCLK_EMMC/ACLK_EMMC/BCLK_EMMC/TMCLK_EMMC` 门控 + 释放 5 路 `SRST_*_EMMC`（名字见 `rk3588s.dtsi:4890-4893`）。**注意**：U-Boot 已经初始化过时，重复 assert 会让在跑的传输中断——只在"未初始化"路径做。
5. `PcdDwcSdhciDisableHs400` 先设 `TRUE`，与内核一致地只跑 HS200；确认稳定后再评估 HS400。
6. **不**需要：PMIC/regulator 操作、卡检测、写保护、`mmc-pwrseq`。

### 6.2 eMMC 待验证项（无法从代码断言）

- `SdMmcPciHcDxe` 在 HS200 前是否真的把 `HOST_CTRL2` 的 **VDD18(BIT3)** 置 1。MU 的 override 只在 `EdkiiSdMmcUhsSignaling` 里对 **HS400** 写 `HOST_CTRL2_HS400 = 0x7`（`DwcSdhciDxe.c:136-147`），HS200 依赖 core 的 SDR104 设置。若 VDD18 未置位，eMMC 在 1.8V IO 下用 3.3V 阈值采样会不稳。
- `DwcSdhciSetClockRate()` 假定 `CCLK_EMMC` 父钟为 GPLL(1188MHz)（`DwcSdhciPlatformLib.c:29-48` 的 Div=6→198MHz）。若前级把 CCLK 父钟切到 CPLL，实际频率会偏。上板用示波器/读 `CLKSEL_CON77` 确认。

### 6.3 PCIe（`Rk3588PciHostBridgeLib` + `ComboPhy` + `RockchipPlatformLib`）

EDK2 已经把**控制器内部**流程做得相当完整（`Rk3588PciHostBridgeLib/PciHostBridgeInit.c`）：

| 内核动作 | EDK2 对应 | 评价 |
|---|---|---|
| 时钟门控 6 路 | `PciSetupClocks()` `:229-277`（seg3: `:266-273`） | ✅ 位定义与 RK3588 CRU 一致 |
| RC 模式 + CLKREQ 处理 | `PciSetRcMode()` `:280-304` | ✅ 与内核 `PCIE_CLIENT_POWER` 两分支等价；**但 L1SS 只留了 TODO 注释**（`:297`） |
| iATU/ECAM/IO/MEM32 | `PciSetupAtu()` `:455-502` | ✅（每区域 10ms stall） |
| 目标速率/宽度 | `PciSetupLinkSpeed()` `:330-355` + 表 `:541-580` | ✅，但 seg4 表值是 **Gen2**（`:550`），内核限 Gen1（`v11:1731`） |
| LTSSM 使能 | `PciEnableLtssm()` `:411-427` | ✅ |
| link up 判据 | `PciIsLinkUp()` `:429-453`（RDLH/SMLH + LTSSM state 0x11） | ✅ 比内核更严（多查 state==0x11） |
| PERST 时序 | `PciePeReset(TRUE)` → 使能 LTSSM → **100ms** → `PciePeReset(FALSE)` → 10×100ms 轮询 | ⚠ 保持时间 100ms vs 内核 200ms；总等待 1s vs 2s |
| rail 上电 | `PciePowerEn(seg, TRUE)` + 100ms stall（`:625-626`） | ⚠ 只对 seg4 生效，且 GPIO 不对 |
| COMBO PHY 寄存器 | `RK3588Dxe/ComboPhy.c:39-150` + `ApplyComboPhyVariables()` `:152-182` | ✅ GRF con0..3、0x74、0x20、0x1b、0xa/b/d、pcie1ln-sel **全部与内核一致**；refclk 用 `HAL_CRU_ClkSetFreq(CLK_REF_PIPE_PHYx, 100MHz)`（`:167-170`） |

**必须补的（按优先级）**：

1. **🔴 seg3（PCIE20L1 / SSD）板级 hook 完全缺失**
   `Platforms/Rk3588Pkg/Library/Rk3588PlatformLib/RockchipPlatformLib.c`：
   - `PcieIoInit()` `:276-290` —— 只判断 `PCIE_SEGMENT_PCIE20L2`：GPIO3_PD1 输出、GPIO1_PD7 输出；
   - `PciePowerEn()` `:292-303` —— 只对 seg4 写 GPIO1_PD7；
   - `PciePeReset()` `:305-315` —— 只对 seg4 写 GPIO3_PD1（`!Enable`，即 assert=低）。
   需要新增/改写：
   ```c
   // SU30 Pro v11:
   //   SSD  = seg3 (0xfe180000): PERST = GPIO1_A7, rail = GPIO3_C3 (2.5V, active high)
   //   WiFi = seg4 (0xfe190000): PERST = GPIO3_D1, poweren = GPIO0_C7 (active high)
   case PCIE_SEGMENT_PCIE20L1:  GpioPinSetDirection(1, GPIO_PIN_PA7, OUTPUT);
                                GpioPinSetDirection(3, GPIO_PIN_PC3, OUTPUT); break;
   case PCIE_SEGMENT_PCIE20L2:  GpioPinSetDirection(3, GPIO_PIN_PD1, OUTPUT);
                                GpioPinSetDirection(0, GPIO_PIN_PC7, OUTPUT); break;
   ```
   **注意 seg4 现有代码的 GPIO1_PD7 在本板无此用途**——照抄会在别的引脚上乱拉电平。

2. **🔴 WiFi 模组 poweren（GPIO0_C7）无人驱动**：内核由 wlan-platdata 拉高（`v11:326`）+ pinctrl 强制 GPIO（`:1716-1718`）。EDK2 要枚举 WiFi 必须自己拉高，并保证 **上电到 PERST 释放 ≥ 模组要求（AP6275P 一般 >10ms）**；同时 `supports-clkreq`（`v11:1734`）要保持 `PcieSupportClkreq[4]=TRUE`（由 `PciePinmuxInit()` 设置，`:199-225`），否则 EDK2 会走 bypass 分支（`:295-297`）。

3. **🟠 COMBO PHY 缺 `force_det_out`**：内核 RK3588 的 `force_det_out=true`（`combphy:875`），在 PCIe 初始化时置 PHY `0x64` 的 BIT5（`:146-150`）。EDK2 `InitComPhyConfig()` 的 PCIe 分支（`:50-82`）没有这一步。建议在 `MmioWrite32(PhyBaseAddr + 0x74, 0xc0)` 附近补 `MmioOr32(PhyBaseAddr + 0x64, BIT5)`。

4. **🟠 L1SS 未按内核关闭**：`PciHostBridgeInit.c:297` 有 `// Maybe also disable PCIe L1SS capabilities here?`。内核在无 CLKREQ 的端口会清 L1SS cap（`pcie-dw-rockchip.c:649-665`，调用点 `:683`）。SSD 端口属此类，建议复刻（否则部分 NVMe 在 L1.2 下掉链路）。

5. **🟡 link 等待时长**：EDK2 10×100ms=1s（`:708-714`）；内核 200ms 保持 + 2s 轮询 + 50ms 复检。NVMe 上电/自检慢时 1s 可能不够，建议改为 20×100ms 或加"up 后 50ms 复检"。

6. **🟡 seg4 速率**：表 `:550` 给 `{2,1}`（Gen2 x1），内核 `max-link-speed = <1>`（`v11:1731`）。若 WiFi 在 Gen2 下不稳，改表或改 PCD。

7. **🟡 板级 PCD 必须显式设置**：默认全 0（`RK3588.dec:114-116`），意味着什么都不启用。本板需要
   - `PcdComboPhy2Mode = COMBO_PHY_MODE_PCIE(1)` → 打开 seg3（映射关系见 `FdtPlatformDxe.c:193`：ComboPhy2 ↔ `/pcie@fe180000`）
   - `PcdComboPhy0Mode = COMBO_PHY_MODE_PCIE(1)` → 打开 seg4（`FdtPlatformDxe.c:184`）
   - `PcdComboPhy1Mode` 保持 0（0xfe170000 本板未用）
   - `PcdPcie30State` 保持 disabled（RK3588S 无 pcie3）

**可以省略的**：
- `Pcie30PhyLib` / `pcie30phy` 全部（本板无该 PHY，DT 都不 include）；
- `rockchip,suspend-add-ms`（`ssd-v11:235`）—— 只在 S3 resume 用（`pcie-dw-rockchip.c:2505-2507`），UEFI 无 S3；
- `rockchip,skip-scan-in-resume`（`v11:1730`）、hot-reset workqueue、RASDES/debugfs、DMA 扩展（`:883-912` 等，EDK2 无对应概念）；
- `prsnt-gpios`（内核可选，`:1335-1337`；本板 DT 未给）；
- `vpcie3v3` 的 regulator 框架 —— EDK2 直接 GPIO 即可，但**要保留"先上电、再 PHY、再放 PERST"的顺序**。

### 6.4 现有 EDK2 库的定位小结

| 库 | 覆盖了什么 | 本板还缺什么 |
|---|---|---|
| `RkSdmmcPlatformLib`（`.../Library/RkSdmmcPlatformLib/RkSdmmcPlatformLib.c`） | SD 的 SCMI 时钟、SDMMC 引脚 mux、GPIO0_A4 卡检测 | **本板应整体禁用**（无 SD 槽 + GPIO0_A4 是霍尔 IRQ） |
| `DwcSdhciPlatformLib`（`.../DwcSdhciPlatformLib.c`） | CCLK_EMMC 分频（`CLKSEL_CON77`）、eMMC 引脚 mux | CRU 门控/复位；ATCTRL 属驱动层 |
| `DwcSdhciDxe` | SDHCI 非可发现设备注册 + capability override + HS200/HS400 DLL 序列 | ATCTRL、DLL 超时、STRBIN tapnum、HS400 默认值 |
| `Rk3588PciHostBridgeLib` | 时钟/RC/iATU/速率/PERST/LTSSM 全流程 | seg3 的 PERST/rail 引脚、WiFi poweren、L1SS、时序时长 |
| `ComboPhy.c`（RK3588Dxe） | combphy 全部 GRF/PHY 调参 + refclk 100MHz + reset 释放 | `force_det_out`(0x64 BIT5)；apb/php clock gate 需实测确认 |

---

## 7. 附：v11 ↔ v12 差异（按 lead 更正）

`diff -u rk3588s-tablet-su30pro-v11.dtsi rk3588s-tablet-su30pro-v12.dtsi` 实际只有 4 处：

| # | 位置（v12 行号） | 差异 | 是否影响本文 |
|---|---|---|---|
| 1 | `:142`（v11 同） | 注释空格（`poweron-reason-check` 后的制表符） | 否 |
| 2 | `:1030` | v12 给 `cps8601` 加 `support-irq-wake;` | 否 |
| 3 | `:1424` | **aw9110 `shdn_en` 极性：v11=`GPIO_ACTIVE_LOW`，v12=`GPIO_ACTIVE_HIGH`** | **不直接影响存储/PCIe**，但属整机上电时序（I2C 扩展器关断脚），需在电源/显示报告里按 v11 修正 |
| 4 | `:1745` | `&pwm10 { pinctrl-0; }` 的注释被删 | 否 |

- `rk3588s-tablet-su30pro-ssd-v11.dts` 与 `-v12.dts` 的差异仅 `include` 的 dtsi 名与 `model/compatible` 字符串（`ssd-v11:18-19` vs ssd-v12 对应行）。
- **存储与 PCIe 相关的所有节点内容、引脚、电平在 v11/v12 完全一致**，本文结论对两版都成立；行号已统一按 v11 重新核对（差异点：v12 因多一行，`&pcie2x1l2` = 1729 / `&sdhci` = 1833，v11 分别为 **1728 / 1832**）。

---

## 8. 未决 / 需上板确认

1. `CCLK_EMMC` 的实际父钟与频率（EDK2 表假定 GPLL 1188MHz）。
2. SDHCI Host Control2 **VDD18** 在 EDK2 HS200 路径是否确实置位。
3. EDK2 combphy 的 `refclk/apbclk/phpclk` 门控是否真的打开（内核是显式 `clk_bulk_prepare_enable`，EDK2 靠 `HAL_CRU_ClkSetFreq` + 少量 GATE 写）。
4. SSD 端 2.5V rail 的**上升时间**是否满足 200ms PERST 保持（当前 `startup-delay-us=5000` 只是 regulator 框架的软件延时）。
5. WiFi（AP6275P）从 GPIO0_C7 拉高到可以放 PERST 的最小时间；EDK2 当前只有固定 100ms。
6. 是否需要在 EDK2 里复刻内核的"link 失败则关 rail 1s 重试"（`pcie-dw-rockchip.c:865-872`）——若 SSD 冷启动偶发不枚举，这是最有效的兜底。
