# 全量 DEBUG 地图（DEBUG_MAP）

> 目标：**穷举本固件所有可能出错的位置**，并给出每处的症状、观察通道与处置。
> 主观察通道 = **USB 虚拟串口直播**（/dev/ttyACM0，本固件自带）；
> 本板**无串口 TTL 引出**，pstore 未接（vendor DTS 无 ramoops 节点）。

## 1. 启动链总览与观察点

```
BootROM → rkbin DDR → BL31(ATF) → U-Boot → boot_fit(FIT) → 本固件
                                                    ├─ SEC (PeilessSec)
                                                    ├─ DXE 派发（109 模块）
                                                    ├─ BDS (BdsDxe/UiApp)
                                                    └─ ReadyToBoot → OS
```

| 阶段 | 观察通道 | 失败可见性 |
|---|---|---|
| 0-3（BootROM→U-Boot） | 设备侧串口（**本板无 TTL**）；fastboot 命令返回信息 | 间接 |
| 4 FIT 加载 | fastboot 报错 / 重启回 Android | 间接 |
| 5 SEC | **无直接观察**（USB gadget 尚未起）——静默区 | 排除法 |
| 6 DXE 派发 | **/dev/ttyACM0 直播**（USBL 时间线 + 全量 DEBUG） | ✅ 实时 |
| 7 BDS→OS | /dev/ttyACM0 + 屏幕（显示驱动若工作） | ✅ |

## 2. 各阶段可能出错的地方（全量）

### 阶段 4：FIT 加载（U-Boot 侧，不可改）

| 失败点 | 症状 | 处置 |
|---|---|---|
| FIT 签名校验（CONFIG_FIT_SIGNATURE 若开） | fastboot boot 被拒/直接重启回 Android | 查 U-Boot 配置；备用：BootShim ABL 路径（tools/bootshim/） |
| boot 分区内容损坏 | boot_android 兜底进 Android | 重新 dd 写入 |
| kernel_addr_r 冲突 | 加载即挂 | FV 按 0x400000 链接，契约已验证 |

### 阶段 5：SEC（PeilessSec，静默区）

此阶段 USB/屏幕都不可用，**只能排除法**。按 BRINGUP_M1.md §0 的六步：

| 步 | 风险 | 已做防御 |
|---|---|---|
| TransferList 检查 | x1 非签名 → 正常跳过 | 源码级验证 |
| ArmPlatformPeiBootAction | RK3588 实现为 ret | 源码级验证 |
| 栈设置（mSystemMemoryEnd-FdTop） | 内存表错误 → 卡死 | MemoryInitPeiLib 审计过 |
| ArmPlatformInitialize | **时钟/CRU 操作**——最大嫌疑 | 无（真机才能验） |
| SerialPortInitialize | 引脚/时钟（已三方核实） | 已核实 |

### 阶段 6：DXE（109 模块，USB 直播可观测）

全量模块清单见 §4。已知风险（修复历史）：

- 显示链：13 处已修（双通道 ATU/PPS/时序/Prepare 顺序等）——回归点在 Vop2Dxe/DwMipiDsi2Lib
- PCI：3 处已修（PERST 20ms/MEM64 禁用/seg3 seg4 使能）——回归点在 PciHostBridge*
- 变量：NV 在 RAM（0x900000），RkFvbDxe 首启格式化——变量易失为已知设计
- 网络：整个 NetworkPkg 在 FV（DHCP/TLS/HTTP…）——无网口场景为死代码但无害
- 新增：Dwc3GadgetDxe/UsbLogDxe（USB 日志链路本体）——失败表现为 ttyACM0 不枚举

### 阶段 7：BDS → ExitBootServices

- ReadyToBoot 事件后 UsbLog 让位 OS（DEVTEN=0）——**预期行为**，日志停在 ReadyToBoot 是正常的
- 无 TPM：Win11 需绕过——已知限制

## 3. 症状速查表

| 症状 | 最可能阶段 | 动作 |
|---|---|---|
| fastboot boot 直接重启回 Android | FIT 校验/加载 | 查 CONFIG_FIT_SIGNATURE；改走 ABL+BootShim |
| ttyACM0 不枚举 | 死在 SEC~DXE 早期（USB gadget 未起） | 排除法：SEC 六步（无 TTL 时只能二分屏蔽模块） |
| ttyACM0 枚举但无 USBL 行 | UsbLogDxe 后死 | 看 BUILDLOG 模块清单二分 |
| USBL 时间线中断在某个模块后 | 该模块初始化挂死 | 对照 §4 GUID 反查 |
| 日志流停在 ReadyToBoot | **正常**（让位 OS） | 非故障 |
| 屏幕不亮但 USBL 全走完 | 显示链/背光 | PANEL_SPEC §4 九步排查 |

## 4. FV 模块全量清单（109 个，按类分组；GUID 供崩溃日志反查）

| 模块 | FILE_GUID（崩溃日志反查用） |
|---|---|

**ARM/嵌入式**（10 个）

| ArmCpuDxe | `b8d9777e-d72a-451f-9bdb-bafb52a68415` |
| ArmGicV3Dxe | `953ff472-9b9e-4058-84cf-227daf89dc82` |
| ArmPciCpuIo2Dxe | `168d1a6e-f4a5-448a-9e95-795661bb3067` |
| ArmScmiDxe | `9585984c-f027-45e9-afdf-adaa6dfaaac7` |
| ArmTimerDxe | `49ea041e-6752-42ca-b0b1-7344fe2546b7` |
| EmbeddedMonotonicCounter | `fcabe6a7-7953-4a84-b7ec-d29e89b62e87` |
| MemoryAttributeManagerDxe | `5319346b-66ad-433a-9a91-f7fc286bc9a1` |
| MetronomeDxe | `4c6e0267-c77d-410d-8100-1495911a989d` |
| NonCoherentIoMmuDxe | `7ed510aa-9cdc-49d2-a306-6e11e359f9b3` |
| RealTimeClock | `b336f62d-4135-4a55-ae4e-4971bbf0885d` |

**SoC 库**（2 个）

| DwDpLib | `e495b4c8-4793-429b-a5c5-5e5fd60bf63b` |
| DwMipiDsi2Lib | `aa11f6f3-96a8-45f9-b757-47e1c793d409` |

**SoC 驱动**（20 个）

| AcpiPlatformDxe | `1f7decf3-c2dc-49ee-a932-8074718cdc6d` |
| Dwc3GadgetDxe | `c4620373-4567-4d27-9f68-240322ba0030` |
| DwcSdhciDxe | `4cd3a91b-990e-46a6-b609-9fa5d70d1f5f` |
| ExitBootServicesHookDxe | `6fd64e41-870c-44cd-b8b1-6752255fb399` |
| I2cDxe | `9335a854-4b88-11ec-a8ee-f42a7dcb925d` |
| LcdGraphicsOutputDxe | `eaf89ad8-92e1-11ec-b51d-f42a7dcb925d` |
| NetworkStackConfigDxe | `e82260af-0b20-43ab-8a33-7fd0c0937656` |
| NorFlashDxe | `ce7de226-ae7c-11ec-a154-f42a7dcb925d` |
| OhciDxe | `3914ae34-b946-11ec-9d33-f42a7dcb925d` |
| PlatformSmbiosDxe | `196e5beb-983e-4b58-8292-bc310f6962df` |
| RK3588Dxe | `f6c64348-45ec-11ec-9726-f42a7dcb925d` |
| Rk860xRegulatorDxe | `cd5a650e-20e1-47b4-b33a-5e77bf9be42a` |
| RkFvbDxe | `df325b7e-ae7c-11ec-a154-f42a7dcb925d` |
| RtcPlatformDxe | `b4d6e6b1-b2a0-4c79-8bf1-3af8c485ec3d` |
| RuntimeServicesManagerDxe | `e83cd2ea-e435-48fd-94a8-97005d6296ec` |
| StatusLedDxe | `b1f3fd14-9bd1-48cc-9258-e2807ecb1b84` |
| UsbDpPhyDxe | `6fbd6b56-e302-4560-85f4-0e78fb731922` |
| UsbHcdDxe | `196e7c2a-37b2-4b85-8683-718588952449` |
| UsbLogDxe | `8bd3e3ad-82ef-44ee-8b62-668bb9ac1338` |
| Vop2Dxe | `1cbb3666-99fe-11ec-9927-f42a7dcb925d` |

**上游 (MU basecore)**（7 个）

| AcpiTables | `7e374e25-8e01-4fee-87f2-390c23c606cd` |
| AdcKeysDxe | `5f0c1a94-7d2b-4c6e-9a83-1e4b7c2d5af0` |
| BacklightDxe | `9c4b2e10-6f3a-4d8b-b1c7-2e5a0f9d3c64` |
| Fat | `961578fe-b6b7-44c3-af35-6bc705cd2b1f` |
| MaskromReset | `1f64e768-9f2c-4b39-a54a-f84a31ed6d6b` |
| Shell | `7c04a583-9e3e-4f1c-ad65-e05268d0b4d1` |
| Su30ProPanelDxe | `8c2b7e31-4f6a-4d92-b0a1-3e5c9d7f2b48` |

**安全 (Security/Crypto)**（2 个）

| Hash2DxeCrypto | `63e3bdcf-2ac7-4ac0-9b92-03a7541422ff` |
| RngDxe | `b981a835-6ee8-4f4c-ae0b-210aa0bfbf01` |

**核心 (MdeModulePkg)**（46 个）

| AcpiTableDxe | `9622e42c-8e38-4a08-9e8f-54f784652f6b` |
| AtaAtapiPassThruDxe | `5e523cb4-d397-4986-87bd-a6dd8b22f455` |
| AtaBusDxe | `19df145a-b1d4-453f-8507-38816676d7f6` |
| BdsDxe | `6d33944a-ec75-4855-a54d-809c75241f6c` |
| BootGraphicsResourceTableDxe | `b8e62775-bb0a-43f0-a843-5be8b14f8ccd` |
| BootManagerPolicyDxe | `e622443c-284e-4b47-a984-fd66b482dac0` |
| CapsuleRuntimeDxe | `42857f0a-13f2-4b21-8a23-53d3f714b840` |
| ConPlatformDxe | `51ccf399-4fdf-4e55-a45b-e123f84d456a` |
| ConSplitterDxe | `408edcec-cf6d-477c-a5a8-b4844e3de281` |
| DevicePathDxe | `9b680fce-ad6b-4f3a-b60b-f59899003443` |
| DiskIoDxe | `6b38f7b4-ad98-40e9-9093-aca2b5a253c4` |
| DisplayEngine | `e660ea85-058e-4b55-a54b-f02f83a24707` |
| DxeCore | `d6a2cb7f-6a18-4e2f-b43b-9920a733700a` |
| EhciDxe | `bdfe430e-8f2a-4db0-9991-6f856594777e` |
| EmmcDxe | `2145f72f-e6f1-4440-a828-59dc9aab5f89` |
| EnglishDxe | `cd3bafb6-50fb-4fe8-8e4e-ab74d2c1a600` |
| FaultTolerantWriteDxe | `fe5cea76-4f72-49e8-986f-2cd899dffe5d` |
| GraphicsConsoleDxe | `cccb0c28-4b24-11d5-9a5a-0090273fc14d` |
| HiiDatabase | `348c4d62-bfbd-4882-9ece-c80bb1c4783b` |
| I2cDxe | `eca2ae9e-7594-4901-871c-449da1a11660` |
| NonDiscoverablePciDeviceDxe | `71fd84cd-353b-464d-b7a4-6ea7b96995cb` |
| NvmExpressDxe | `5be3bdf4-53cf-46a3-a6a9-73c34a6e5ee3` |
| PartitionDxe | `1fa1f39e-feff-4aae-bd7b-38a070a3b609` |
| PcdDxe | `80cf7257-87ab-47f9-a3fe-d50b76d89541` |
| PciBusDxe | `93b80004-9fb3-11d4-9a3a-0090273fc14d` |
| PciHostBridgeDxe | `128fb770-5e79-4176-9e51-9bb268a17dd1` |
| RamDiskDxe | `28a03ff4-12b3-4305-a417-bb1a4f94081e` |
| ResetSystemRuntimeDxe | `4b28e4c7-ff36-4e10-93cf-a82159e777c5` |
| RuntimeDxe | `b601f8c4-43b7-4784-95b1-f4226cb40cee` |
| SataController | `820c59bb-274c-43b2-83ea-dac673035a59` |
| SdDxe | `430ac2f7-eec6-4093-94f7-9f825a7c1c40` |
| SdMmcPciHcDxe | `8e325979-3fe1-4927-aae2-8f5c4bd2af0d` |
| SecurityStubDxe | `f80697e9-7fd6-4665-8646-88e33ef71dfc` |
| SerialDxe | `9a5163e7-5c29-453f-825c-837a46a81e15` |
| SetupBrowser | `ebf342fe-b1d3-4ef8-957c-8048606ff671` |
| SmbiosDxe | `f9d88642-0737-49bc-81b5-6889cd57d9ea` |
| TerminalDxe | `9e863906-a40f-4875-977f-5b93ff237fc6` |
| UiApp | `462caa21-7614-4503-836e-8ab6f4662331` |
| UsbBusDxe | `240612b7-a063-11d4-9a3a-0090273fc14d` |
| UsbKbDxe | `2d2e62cf-9ecf-43b7-8219-94e7fc713dfe` |
| UsbMassStorageDxe | `9fb4b4a7-42c0-4bcd-8540-9bcc6711f83e` |
| UsbMouseAbsolutePointerDxe | `4ea43463-747c-46eb-97fb-b0e5c5f05306` |
| UsbMouseDxe | `2d2e62aa-9ecf-43b7-8219-94e7fc713dfe` |
| VariableRuntimeDxe | `cbd2e4d5-7068-4ff5-b462-9822b4ad8d60` |
| WatchdogTimer | `f099d67f-71ae-4c36-b2a3-dceb0eb2b7d8` |
| XhciDxe | `b7f50e91-a759-412c-ade4-dcd03e7f7c28` |

**网络 (NetworkPkg)**（21 个）

| ArpDxe | `529d3f93-e8e9-4e73-b1e1-bdf6a9d50113` |
| Dhcp4Dxe | `94734718-0bbc-47fb-96a5-ee7a5ae6a2ad` |
| Dhcp6Dxe | `95e3669d-34be-4775-a651-7ea41b69d89e` |
| DnsDxe | `b219e140-dffc-11e3-b956-0022681e6906` |
| DpcDxe | `a210f973-229d-4f4d-aa37-9895e6c9eaba` |
| HttpBootDxe | `ecebcb00-d9c8-11e4-af3d-8cdcd426c973` |
| HttpDxe | `2366c20f-e15a-11e3-8bf1-e4115b28bc50` |
| HttpUtilitiesDxe | `22ea234f-e72a-11e4-91f9-28d2447c4829` |
| Ip4Dxe | `9fb1a1f3-3b71-4324-b39a-745cbb015fff` |
| Ip6Dxe | `5bedb5cc-d830-4eb2-8742-2d4cc9b54f2c` |
| MnpDxe | `025bbfc7-e6a9-4b8b-82ad-6815a1aeaf4a` |
| Mtftp4Dxe | `dc3641b8-2fa8-4ed3-bc1f-f9962a03454b` |
| Mtftp6Dxe | `99f03b99-98d8-49dd-a8d3-3219d0ffe41e` |
| SnpDxe | `a2f436ea-a127-4ef8-957c-8048606ff670` |
| TcpDxe | `1a7e4468-2f55-4a56-903c-01265eb7622b` |
| TlsAuthConfigDxe | `7ca1024f-eb17-11e5-9dba-28d2447c4829` |
| TlsDxe | `3aceb0c0-3c72-11e4-9a56-74d435052646` |
| Udp4Dxe | `6d6963ab-906d-4a65-a7ca-bd40e5d6af2b` |
| Udp6Dxe | `d912c7bc-f098-4367-92ba-e911083c7b0e` |
| UefiPxeBcDxe | `b95e9fda-26de-48d2-8807-1f9107ac5e3a` |
| VlanConfigDxe | `e4f61863-fe2c-4b56-a8f4-08519bc439df` |

## 5. 回归风险清单（已修 bug 的回归点）

全部 20+ 修复的完整记录在 PORT_AUDIT.md 与 git log。
最高回归风险（改显示/PCI 代码时）：

1. Vop2Dxe：dual_channel_en/mipi_dual_en、SYS_VAR_FREQ、line flag NUM1、OverScan=100
2. DwMipiDsi2Lib：RGB101010/bpp=30/DSC 8bit 强制/CRI 20ms/序列位置/BTA 清除
3. PciHostBridge*：MEM64 禁用、seg3/seg4 门控、PERST 20ms
4. samsung_mipi_dcphy：BIAS_CON2=0x3243 + I_MUX_SEL(2)（PCD 化）

## 6. 观察通道补遗

- **pstore**：本板 vendor DTS 无 ramoops 节点，内核侧支持未证实——未接（备选）
- **屏幕打印**：MU 原生方案 = mu_plus ColorBarDisplayDeviceStateLib（需 M3 面板先亮，排队 P2）
- **串口 TTL**：本板无引出（UART2 0xFEB50000 配置已核实，若有飞线可用同参数）

## 7. 参考来源

| 来源 | 用途 |
|---|---|
| Project Mu（mu_basecore/mu_plus，release/202608） | 底座 + AdvLoggerPkg |
| edk2-rockchip（Rockchip/Mario Bălănică） | SoC 层移植源 |
| Project-Silicium/Mu-Silicium | BootShim 源 + 库映射参照 |
| microsoft/mu_tiano_platforms | AdvLogger 集成模式参照 |
| Rockchip vendor kernel（rk3588s） | DWC3/VOP2/DSI 寄存器序列 + 板级 DTS（DTB 来源，GPL-2.0） |
