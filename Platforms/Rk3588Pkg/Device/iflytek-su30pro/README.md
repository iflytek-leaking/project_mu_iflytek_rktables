# iflytek-su30pro 设备包

目录结构对齐 Project Aloha 的 `Platforms/<Pkg>/Device/<brand>-<codename>/` 约定。

| 文件 | 作用 | 状态 |
|---|---|---|
| `Defines.dsc.inc` | 板级宏（SSD、面板、触摸） | 已建，未接入 DSC |
| `PcdsFixedAtBuild.dsc.inc` | 板级 PCD（分辨率、SMBIOS 名） | 已建，未接入 DSC |
| `DXE.dsc.inc` | 板级驱动清单 | 空，待 M2 |
| `APRIORI.inc` | 驱动加载顺序 | 暂不需要 |
| `AcpiTables/` | DSDT | 待 M5 |
| `DeviceTree/` | 板级 DTB | 待 M2 |
| `Library/` | 板级库（电源轨、面板） | 待 M3 |

## 与 Aloha 模型的关键差异

Aloha 的设备移植之所以"轻"，是因为它**复用高通在 XBL 里预编译的 DXE 驱动**（`Binaries/`），
必要时用 `PatchedBinaries/` 做二进制打补丁（UFSDxe / UsbConfigDxe / ButtonsDxe）。

**RK3588 没有对应的东西**：Rockchip 的启动链是 BL31→BL33，没有内含 UEFI DXE 的 XBL。
所以本项目的设备包必须**从源码移植**驱动，工作量落在 B 类 11 个模块（7,886 行）上。
Aloha 的三件套（`Binaries` / `PatchedBinaries` / `APRIORI.inc`）在这里基本用不上。

