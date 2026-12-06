# MU 平台包约定（摘自 REPORT_mu_template.md）

以 `Platforms/QemuArmVirtPkg` 为母本，新 SoC 平台必须满足：

## 五件套

| 文件 | 作用 |
|---|---|
| `PlatformBuild.py` | Stuart 构建入口（stuart_setup/update/build 的 `-c` 目标） |
| `<Pkg>.dsc` | 库映射 + PCD + 模块清单 |
| `<Pkg>.fdf` | FD/FV 布局 + 模块装入 + 打包规则 |
| `<Pkg>.dec` | 包声明：Include 路径 + token space |
| `<Pkg>.ci.yaml` | CI 依赖白名单（DependencyCheck 等） |

## 命名约定

- **包名 = 目录名 = 文件名前缀**：`Platforms/Rk3588Pkg/` 下必须是 `Rk3588Pkg.dsc/.fdf/.dec/.ci.yaml`
- DSC 里引用自己用**包名相对路径**（`Rk3588Pkg/Rk3588Pkg.fdf`），因为 `Platforms/` 是 PACKAGES_PATH 的一个根
- **DSC 里没有 `[Packages]` 段**；包依赖靠 PACKAGES_PATH + 每个 INF 的 `[Packages]` + `.ci.yaml` 白名单

## 两个最常漏的坑

1. **模块必须写两次**：`[Components]`（DSC，负责编译）+ `[FV.FvMain]`（FDF，负责装进固件卷）
2. **不要自己写 Boot Manager**：挂 `PlatformBootManagerLib`（MsCorePkg）+ `MsBootPolicy`（PcBdsPkg）+ FrontPage/BootMenu（OemPkg），
   再用 `PcdBootManagerMenuFile` 与 `PcdUIApplicationFile` 指向菜单应用 GUID

## ACPI 双轨

- 静态：`AcpiTables/AcpiTables.inf`（`MODULE_TYPE = USER_DEFINED`，FDF 里 `RuleOverride = ACPITABLE`）→ 由 `AcpiPlatformDxe` 安装
- 运行时：DXE 里再 `InstallAcpiTable`（MADT / SSDT / PPTT）

## TPM（重要更正）

MU 的 QEMU 平台有 **TPM2 over FF-A** 方案（`TPM2_ENABLE`，默认 FALSE）：
SEC 用 `Tpm2DeviceLibFfa`，DXE 用 `Tcg2Dxe` + `Tcg2AcpiFfa`，StandaloneMM 用 `Tcg2StandaloneMmArm`。

**注意区分**：MU 提供的是 **TPM 客户端（FF-A 传输层）**，不是 fTPM 实现本身；
真正的 TPM 服务必须由安全世界（如 OP-TEE 的 TA）提供。
本项目不改 U-Boot → 不加载 BL32 → **没有 FF-A TPM 服务** → 仍然无 TPM。
（这修正了此前"MU 无 fTPM"的粗表述：准确说法是"MU 有客户端、无服务端"。）
