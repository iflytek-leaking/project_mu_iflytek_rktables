# REPORT_adckeys — SU30 Pro ADC 音量键 DXE 驱动

- 目标：无触摸屏时，用音量键在 UEFI 启动菜单 / Setup 里做上下导航
- 产物：`Platforms/Rk3588Pkg/Device/iflytek-su30pro/Drivers/AdcKeysDxe/{AdcKeysDxe.inf,AdcKeysDxe.c}`
- 登记：DXE.dsc.inc [Components.common]、Board.fdf.inc（进 FV.FvMain）
- 校验：`python3 tools/check_static.py` → **OK（exit 0）**；C 源码另用桩头文件做了 `gcc -fsyntax-only`（-Wall -Wextra）无告警。**未编译**（本机无 Mono / MU 构建环境）。

---

## 1. 设计要点

| 项目 | 做法 |
|---|---|
| 协议 | 安装 `EFI_SIMPLE_TEXT_INPUT_PROTOCOL`（Reset / ReadKeyStroke / WaitForKey），不实现 Ex 版本；Ex 由 ConSplitter 聚合生成 |
| 设备路径 | 同时安装 `EFI_DEVICE_PATH_PROTOCOL`（一个 `HW_VENDOR_DP` 节点 + End 节点） |
| WaitForKey | `gBS->CreateEvent (EVT_NOTIFY_WAIT, TPL_NOTIFY, ...)`；notify 里若队列非空则 `SignalEvent`；按键入队后也直接 `SignalEvent`（双保险） |
| 轮询 | `gBS->CreateEvent (EVT_TIMER \| EVT_NOTIFY_SIGNAL, TPL_CALLBACK, ...)` + `SetTimer (TimerPeriodic, 50 ms)` |
| 并发 | 生产者 = 定时器回调（TPL_CALLBACK），消费者 = ReadKeyStroke（内部 RaiseTPL(TPL_NOTIFY)）；环形队列 8 项，二者不会并发 |
| Depex | `gRockchipPlatformConfigAppliedProtocolGuid`（**.inf 里没有写 TRUE**）：SARADC 时钟/CRU 由 RK3588Dxe 初始化，SaradcLib 的构造函数依赖它 |
| LibraryClasses | `SaradcLib`（RK3588Base.dsc.inc:158 已映射），无新增 PCD |

**为什么要设备路径**：ConPlatformDxe 的 `DriverBindingSupported` 先对 handle 做 `gEfiDevicePathProtocolGuid` 的 TEST_PROTOCOL，没有设备路径就直接不支持（ConPlatform.c 该函数注释原文："Test to see if this is a physical device by checking if it has a Device Path Protocol"）。没有它，ConSplitter 不会把本 handle 并进 ConsoleIn，协议装了也没人用。

## 2. 阈值与换算（1.8 V 参考、12-bit）

| 事件 | DTS (uV) | 原始值 | 说明 |
|---|---|---|---|
| keyup | 1800000 | 4095 | 满量程；判"松手" |
| volume-up | 17000 | ≈39 | |
| volume-down | 417000 | ≈949 | |

- 换算：`uV = raw * 1800000 / 4095`（UINT64 中间量，4095×1.8e6 溢 UINT32）。
- **判定用微伏而不是原始值**，与 DTS/adc-keys 单位一致，改阈值不用重算 LSB。
- 松手判定写了 `uV + 20 mV >= 1800000` 的余量：满量程读数带几 LSB 噪声时若不设余量，会被"最近邻"判成 volume-down（最近邻到 417 mV 只有 0.4 V 的距离，到 1.8 V 才 1.8 V）。20 mV ≈ 45 LSB，远高于噪声、又离最近的 press 阈值 1.7 V。
- 按下时"最近邻"选键（与原厂 adc-keys 一致）：raw 0–494 → volume-up，495–4049 → volume-down。

## 3. 去抖与按键策略

- **去抖窗口 = 连续 2 次采样一致**（2 × 50 ms = 100 ms，正好等于原厂 poll-interval）；单次毛刺不会改状态。
- **边沿触发：按下沿报告一次，按住不重复**——`AdcKeysUpdateState()` 只在 stable 状态从 NONE 变为某个键时入队；stable 已经是该键时直接返回。BootManager 需要的是离散的"上/下一条"，自动重复反而会连跳多项。
  - 想改成"按住重复"：在 `Sample == mStableKey` 且 stable != NONE 的分支里按计数再次入队即可，其余逻辑不用动。
- 采样周期 50 ms（DTS 是 100 ms）；缩短是因为 UEFI 菜单要的是手感，100 ms 采样 + 2 次去抖 = 200 ms 延迟太钝。

## 4. `SaradcReadChannel` 失败处理

- 返回非 `RETURN_SUCCESS` 时**只丢弃这一次采样**：保持现有去抖状态，不重试、不循环。库内部本身已有 100 ms 忙等超时（SaradcLib.c:99-109），在定时器回调里再套一层重试只会把定时器拖死。
- 错误日志按 128 次节流（`mAdcErrorCount % 128 == 0`），ADC 挂掉时不会以 20 条/秒刷屏；成功一次即清零。

## 5. 为什么用 ScanCode 而不是 UnicodeChar

1. **启动菜单就是按 ScanCode 判的**。pinned edk2 的 `MdeModulePkg/Application/BootManagerMenuApp/BootManagerMenu.c:1117-1128`：
   ```c
   switch (Key.UnicodeChar) {
     case CHAR_NULL:
       switch (Key.ScanCode) {
         case SCAN_UP:   ... SelectItem - 1 ...
         case SCAN_DOWN: ... SelectItem + 1 ...
   ```
   只有 `UnicodeChar == CHAR_NULL` 时才看 ScanCode；我们正是 `UnicodeChar = CHAR_NULL` + `ScanCode = SCAN_UP/SCAN_DOWN`。
2. **UnicodeChar 会被当成字符输入**：HII 菜单（UiApp）用 UnicodeChar 做热键匹配、文本控件会直接吃字符；塞 `'u'`/`'d'` 之类将同时触发别的行为。
3. **不可打印键本来就没有字符表示**：音量键不是键盘字符，用 ScanCode 是唯一语义正确的表达；ConSplitter 聚合后仍会保留 ScanCode。

## 6. 未验证项（按风险排序）

1. **未编译、未上机**。只做了 `check_static.py` 与桩头文件语法检查；真机需确认 ConIn 里出现本设备（`drivers`/串口日志看 `AdcKeysDxe: SARADC channel 1, poll 50 ms ...`）。
2. **松手读数是否真的贴满量程**。DTS 的 keyup-threshold = 1.8 V 说明按键矩阵无键时把 ADC 拉到 VREF；若实测松手只有 ~1.7 V，20 mV 余量不够，需要调 `ADC_KEYS_KEYUP_MARGIN_UV`（或改成"离两个 press 阈值都远即松手"）。
3. **最坏 100 ms 阻塞**：`SaradcReadChannel` 内部 `MicroSecondDelay` 忙等，ADC 异常时定时器回调可能阻塞 100 ms（> 50 ms 周期），会推迟 BDS 的其它 TPL_CALLBACK 事件。库接口无异步版本，未实测影响。
4. **ConPlatform/ConSplitter 的接入时机**：依赖 ConIn 变量写入成功（BDS 前 variable 服务可用）。若启动菜单在变量写失败时枚举不到，需改用 ConIn 的 DevicePath PCD 或显式 `gRT->SetVariable`。
5. **最近邻的宽区间**：raw 495–4049 都会被判成 volume-down；若 ADC 悬空读到中位电压并持续 2 次，会被当成"按住音量下"。原厂逻辑同样如此，故未加额外上界；需要时可在 `AdcKeysClassify` 加 600 mV 上限。
6. **两个键同时按**（SARADC 分压决定，物理上不可能同时命中两个阈值）：按最近邻只报一个，未定义优先级。

## 7. API 核对来源

全部对照 pinned commit `2970e5699ba6267f3384ffab20f96647578aebc8`（= 本地 `/root/gift/edk2` 的 HEAD，稀疏检出故用 raw 拉取）：
- `MdePkg/Include/Protocol/SimpleTextIn.h`：`EFI_INPUT_KEY{ScanCode,UnicodeChar}`、`SCAN_UP=0x0001`/`SCAN_DOWN=0x0002`、协议结构三成员
- `MdePkg/Include/Protocol/SimpleTextInEx.h`：Ex 结构（本驱动不实现，仅确认 ConSplitter 会聚合）
- `MdePkg/Include/Uefi/UefiSpec.h`：`EFI_EVENT_NOTIFY`、`EFI_TIMER_DELAY{TimerCancel,TimerPeriodic}`、`EVT_TIMER/EVT_NOTIFY_SIGNAL/EVT_NOTIFY_WAIT`、`TPL_NOTIFY=16`、`EFI_BOOT_SERVICES` 字段名
- `MdePkg/Include/Protocol/DevicePath.h`：`VENDOR_DEVICE_PATH`、`HARDWARE_DEVICE_PATH`、`HW_VENDOR_DP`、End 节点宏
- `MdePkg/Include/Library/UefiBootServicesTableLib.h`：`gBS`
- 本地 `Silicon/Rockchip/Include/Library/SaradcLib.h` / `SaradcLib.c`（超时与 100 ms 忙等）
