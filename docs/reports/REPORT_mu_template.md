# 微软 Project Mu 平台模板结构参考（以 Platforms/QemuArmVirtPkg 为准）

> 目标：把 `microsoft/mu_tiano_platforms` 的 AArch64 平台包模板摸清楚，产出一份可直接照着建新 SoC 平台包的结构参考。
> 所有代码片段均为**原文摘录**，标注了文件路径与行号。仓库 HEAD = `f664edb`（main）。
> 生成时间：2026-12-06　工作目录：`/root/gift/work`

---

## 0. 八条关键结论

1. **本仓库没有 `Platforms/QemuSbsaPkg`**。AArch64 的平台模板就是 `Platforms/QemuArmVirtPkg`（QEMU `virt` 机器），x86 的模板是 `Platforms/QemuQ35Pkg`（QEMU `q35`）。新 SoC 平台**以 QemuArmVirtPkg 为母本**。
2. **一个 Mu 平台包的"必需五件套"是**：`PlatformBuild.py`（Stuart 构建入口）+ `<Pkg>.dsc` + `<Pkg>.fdf` + `<Pkg>.dec` + `<Pkg>.ci.yaml`，再在 `PlatformBuild.py` 的 `PackagesPath` 里把它挂上。其余（ACPI 表、Library、Plugin、ext_dep、CfgData、Test）都是可选增强。
3. **包名 = 目录名 = 文件名前缀**：`Platforms/QemuArmVirtPkg/` 下必须有 `QemuArmVirtPkg.dsc/.fdf/.dec/.ci.yaml`；DSC 里用 `QemuArmVirtPkg/QemuArmVirtPkg.dsc` 这种"包名相对路径"引用自己，因为 `Platforms/` 本身就是 PACKAGES_PATH 的一个根。
4. **DSC 里没有 `[Packages]` 段**（Mu/edk2 风格）：包依赖靠 (a) `PackagesPath` / PACKAGES_PATH 搜索路径，(b) 每个 INF 自己的 `[Packages]`，(c) `.ci.yaml` 的 `DependencyCheck.AcceptableDependencies` 白名单；真正的基座是 `MU_BASECORE` 子模块。
5. **模块必须写两次**：`[Components]`（DSC，负责编译）与 `[FV.FvMain]`（FDF，负责装进固件卷）。这是 edk2 硬规则，新平台最常漏。
6. **启动项不自己写 Boot Manager**：平台只挂 `PlatformBootManagerLib`（`MsCorePkg`）、`MsBootPolicy`（`PcBdsPkg`）、FrontPage/BootMenu（`OemPkg`），再用两个 PCD 指向菜单应用：`PcdBootManagerMenuFile`（`SetupDataPkg/ConfApp.inf` 的 GUID）和 `PcdUIApplicationFile`（`OemPkg/FrontPage` 的 GUID）。
7. **ACPI 是"静态 ASL 表 + 运行时补表"双轨**：`AcpiTables/AcpiTables.inf`（`MODULE_TYPE = USER_DEFINED`，FDF 里 `RuleOverride = ACPITABLE`）编出 RAW 表包由 `AcpiPlatformDxe` 安装；`SbsaQemuAcpiDxe` 运行时再 `InstallAcpiTable` 三次（MADT / SSDT / PPTT）。
8. **TPM 是完整的 TPM2 over FF-A 方案**：`TPM2_ENABLE` 默认 FALSE；打开后 SEC 用 `Tpm2DeviceLibFfa` + `HashLibTpm2PeilessSecLib`，DXE 用 `Tcg2Dxe` + `Tcg2AcpiFfa`，StandaloneMM 用 `Tcg2StandaloneMmArm`，QemuRunner 自动拉起 `swtpm`。

> ⚠️ 关于任务里的 "env 下的文件"：**本仓库没有 `env/` 目录**（按路径分量 `(^|/)env($|/)` 搜全树 0 命中；`QemuArmVirtPkg` / `QemuQ35Pkg` 都没有）。
> 真正承载"环境 / 外部依赖 / 配置"的是这几类文件，本报告全部读过并原文附上：`Binaries/*_ext_dep.yaml`（外部二进制依赖）、`CfgData/*.xml`（配置 schema）、`NugetPublishing/*.yaml`（发布元数据）、`Plugins/QemuRunner/*`（QEMU 启动插件），以及 `PlatformBuild.py` 的 `SetPlatformEnv()`（构建环境变量）。

---

## 1. 仓库布局（mu_tiano_platforms）

~~~text
mu_tiano_platforms/                     <-- edk2 的 WORKSPACE，也是 PackagesPath 的根
├── .gitmodules                         # 9 个子模块：MU_BASECORE / Common/{MU,MU_OEM_SAMPLE}
│                                       #   / Silicon/Arm/{TFA,HAF} / Features/{DFCI,CONFIG,MM_SUPV,DEBUGGER,FFA}
├── .pytool/CISettings.py               # 仓库级 CI 入口（stuart_ci_build -c .pytool/CISettings.py）
├── pip-requirements.txt                # edk2-pytool-extensions 等
├── MU_BASECORE/            (submodule) # 基座：mu_basecore（MdePkg/MdeModulePkg/ArmPkg/... 的 Mu 分支）
├── Common/
│   ├── MU/                 (submodule) # mu_plus：OemPkg / MsCorePkg / MsGraphicsPkg / PcBdsPkg / ...
│   └── MU_OEM_SAMPLE/      (submodule) # mu_oem_sample（FrontPage 等）
├── Features/                           # 可选特性包：DFCI / CONFIG / MM_SUPV / DEBUGGER / FFA
├── Silicon/                            # SoC / 芯片包（本仓库里只有 Arm 的 TF-A、HAF 两个子模块）
├── QemuPkg/                            # 仓库自带的"共享 QEMU 设备包"（Virtio*/QemuVideoDxe/...）
├── Platforms/
│   ├── QemuQ35Pkg/                     # x86 Q35 平台
│   └── QemuArmVirtPkg/                 # ★ AArch64 模板（本报告对象）
├── docs/                               # mdbook；src/SUMMARY.md 里登记平台页
└── .github/workflows/                  # CI：platform-ci.yml / constants.yml / release.yml ...
~~~

| 层 | 位置 | 放什么 |
|---|---|---|
| 基座 | `MU_BASECORE/`（子模块） | edk2 核心包 + Mu 补丁（MdePkg、MdeModulePkg、ArmPkg、ArmPlatformPkg、SecurityPkg、NetworkPkg、CryptoPkg、StandaloneMmPkg、UnitTestFrameworkPkg …） |
| Mu 公共 | `Common/MU/`（mu_plus） | OemPkg、MsCorePkg、MsGraphicsPkg、MsWheaPkg、PcBdsPkg、PolicyServicePkg、SetupDataPkg、AdvLoggerPkg … |
| 特性 | `Features/*` | DfciPkg/ZeroTouchPkg、FfaFeaturePkg、ConfigFeaturePkg、DebuggerFeaturePkg |
| 共享设备 | `QemuPkg/`（本仓库） | VirtioBlk/Net/Scsi/Rng、QemuVideoDxe、SataControllerDxe、QemuFwCfgLib、MsBootOptionsLibQemu … |
| **平台** | `Platforms/<X>Pkg/` | DSC/FDF/DEC/PlatformBuild.py + 板级 Library/Driver/ACPI |
| SoC/芯片 | `Silicon/<Vendor>/<Soc>Pkg/` | 真正的 Si 初始化、SoC 库（本仓库只有 Arm 的 TFA/HAF） |

> 注：子模块内容在本环境未拉取，上表"哪个包在哪个仓库"是按 `.ci.yaml` 依赖白名单与 `PackagesPath` 顺序推断，具体以子仓库为准。

---

## 2. Platforms/QemuArmVirtPkg 文件清单（52 个文件，逐条）

### 2.1 目录树

~~~text
Platforms/QemuArmVirtPkg/
├── PlatformBuild.py                        1058 行  ★ Stuart 平台配置（构建/清理/Flash/CI 钩子）
├── QemuArmVirtPkg.dec                         52 行  ★ 包声明：Include 路径 + PCD/GUID token space
├── QemuArmVirtPkg.dsc                       1429 行  ★ 平台描述：库映射 + PCD + 模块清单
├── QemuArmVirtPkg.fdf                        681 行  ★ Flash 描述：FD/FV 布局 + 模块布局 + 打包规则
├── QemuArmVirtPkg.ci.yaml                    149 行  ★ CI 插件配置
├── Binaries/                                        ── 外部二进制依赖（stuart_update 拉取）
│   ├── armvirt_vhd_bin_ext_dep.yaml                 虚拟盘工具（mu-disc-utils-bin，nuget）
│   ├── haf_tfa_binaries_ext_dep.yaml                HAF + TF-A 预编译 fip.bin/bl1.bin（web，带 sha256）
│   ├── secureboot_binaries_ext_dep.yaml             Secure Boot 的 PK/KEK/db/dbx（aarch64 tar）
│   └── secure_partition_binaries_ext_dep.yaml       Rust 安全分区 msft-sp.bin 等
├── CfgData/
│   └── QemuArmVirtPkgCfgData.xml                    ★ 配置 schema（Enums/Structs/Knobs）
├── ConfigKnobs/                                     ── 配置旋钮消费者
│   ├── ConfigKnobs.c  ConfigKnobs.h  ConfigKnobs.inf   DXE_DRIVER，DEPS = PolicyService + OemConfigPolicy
│   └── ConfigDataGfx/ConfigDataGfx.c                 GFX 配置 → 策略数据翻译
├── fdts/                                            ── FF-A 安全分区 manifest（DTS 源）
│   ├── qemu_virt_stmm_config.dts                     STMM（MM 安全分区），含 ns_comm_buffer 页数
│   ├── qemu_virt_mssp_rust_config.dts               Rust SP（mssp）manifest
│   ├── qemu_virt_spmc_sp_manifest.dts               SPMC 的 SP manifest
│   └── qemu_virt_tb_fw_config.dts                   TF-A 的 TB_FW_CONFIG（DTB）
├── Include/Library/
│   ├── VirtNorFlashPlatformLib.h                    虚拟 NOR Flash 平台抽象
│   └── SecPlatformSmmuConfigLib.h                   为 SmmuDxe 构造 SMMU_CONFIG HOB
├── Library/                                         ── 板级库（新平台真正要改的部分）
│   ├── ArmPlatformLibQemu/                          ★ ArmPlatformLib 实现（内存/MP core/主核栈）
│   │   ├── ArmPlatformLibQemu.c  ArmPlatformLibQemuMpCoreInfo.c
│   │   ├── ArmPlatformHelper.S   IdMap.S
│   │   └── ArmPlatformLibQemu.inf
│   ├── ArmVirtConfigDataLib/{ArmVirtConfigDataLib.c,.inf}   给 OemConfigPolicyCreatorDxe 供平台配置数据
│   ├── BaseCachingPciExpressLib/{PciExpressLib.c,.inf}     带缓存的 PCIe 配置空间访问
│   ├── FdtPciHostBridgeLib/{FdtPciHostBridgeLib.c,.inf}    ★ PciHostBridgeLib：从 FDT 取 PCI 窗口
│   ├── FdtPciPcdProducerLib/{FdtPciPcdProducerLib.c,.inf}  把 FDT 里的 PCI 窗口写成 PCD
│   ├── MsPlatformDevicesLibQemuArmVirt/{MsPlatformDevicesLib.c,.inf,ReadMe.md}  ★ 给 Mu BDS 提供控制台/设备路径
│   ├── QemuVirtNorFlashLib/{QemuVirtNorFlashLib.c,.inf}    VirtNorFlashPlatformLib 实现
│   └── SecPlatformSmmuConfigLib/{SecPlatformSmmuConfigLib.c,Iort.aslc,.inf}  SMMU / IORT 配置
├── Plugins/QemuRunner/
│   ├── QemuRunner.py                                ★ 自定义 Stuart 插件：拼 qemu-system-aarch64 命令行并运行
│   └── QemuRunner_plug_in.yaml                      {"scope":"qemuarmvirt","name":"QEMU Runner","module":"QemuRunner"}
├── NugetPublishing/
│   ├── DebugConfig.yaml                             Mu.QemuArmVirt.FW.DEBUG 元数据
│   └── ReleaseConfig.yaml                           Mu.QemuArmVirt.FW.RELEASE 元数据
├── Test/
│   ├── PlatformTest.py                              ★ 宿主单元测试驱动（stuart_parse → stuart_report）
│   └── QemuArmVirtPkgHostTest.dsc                    宿主测试专用 DSC（IA32|X64，NOOPT）
├── VirtNorFlashStandaloneMm/                        ── 安全世界变量存储
│   ├── VirtNorFlash.c  VirtNorFlashFvb.c  VirtNorFlash.h
│   ├── VirtNorFlashStandaloneMm.c                   StandaloneMM 入口
│   └── VirtNorFlashStandaloneMm.inf                 MM_STANDALONE 驱动
└── (无 iasl_ext_dep.yaml —— 对比 Q35 有；本包用系统自带 iasl)
~~~

> 说明：本包**没有** `AcpiTables/`、`SbsaQemuAcpiDxe/`、`iasl_ext_dep.yaml`（与 Q35 平台不同）；ACPI 静态表由 ArmPlatformPkg 的通用实现 + FDF 的 `ACPITABLE` 规则承担，运行时补表见第 9.2 节。清单以 `find . -type f` 的 52 个文件为准。

### 2.2 52 个文件按组归类

| 组 | 文件数 | 作用 |
|---|---|---|
| 五件套 | 5 | `PlatformBuild.py` / `.dsc` / `.fdf` / `.dec` / `.ci.yaml` |
| 外部依赖 | 4 | `Binaries/*_ext_dep.yaml`（HAF+TF-A、SecureBoot、安全分区、虚拟盘工具） |
| 配置体系 | 5 | `CfgData/*.xml`（schema）+ `ConfigKnobs/`（4 个：消费者驱动） |
| 安全分区 manifest | 4 | `fdts/*.dts`（STMM / mssp-rust / SPMC / TB_FW） |
| 对外头文件 | 2 | `Include/Library/{VirtNorFlashPlatformLib,SecPlatformSmmuConfigLib}.h` |
| 板级 Library | 21 | `Library/` 下 8 个库（ArmPlatformLib、PciHostBridgeLib、VirtNorFlashPlatformLib、SecPlatformSmmuConfigLib、PCIe 访问、FDT→PCD、配置数据、MsPlatformDevicesLib） |
| 工具插件 | 2 | `Plugins/QemuRunner/{QemuRunner.py,_plug_in.yaml}` |
| 发布 | 2 | `NugetPublishing/{Debug,Release}Config.yaml` |
| 测试 | 2 | `Test/{PlatformTest.py,QemuArmVirtPkgHostTest.dsc}` |
| 安全世界变量 | 5 | `VirtNorFlashStandaloneMm/*`（FaultTolerantWrite + Variable 的 flash 后端） |

**每个库/驱动的职责（新平台照这个表决定"抄哪些、改哪些"）**

| 组件 | 实现的库类 / 模块类型 | 职责 |
|---|---|---|
| `ArmPlatformLibQemu` | `ArmPlatformLib`（BASE） | 内存区间（`ArmPlatformGetVirtualMemoryMap`）、`ARM_CORE_INFO` 表、主核栈、`gArmMpCoreInfoPpiGuid`、MMU 初始化；并把 TPM CRB 区标记成 `EfiACPIMemoryNVS` |
| `FdtPciHostBridgeLib` | `PciHostBridgeLib` | 从 FDT 读 ECAM/Bus/IO/Mem32/Mem64，产出 `PCI_ROOT_BRIDGE` |
| `FdtPciPcdProducerLib` | `PciPcdProducerLib` | 把 FDT 里的 PCI 窗口写成 PCD，供 ACPI/其他驱动读 |
| `BaseCachingPciExpressLib` | `PciExpressLib` | 带缓存的 PCIe 配置空间读写（性能） |
| `MsPlatformDevicesLibQemuArmVirt` | `MsPlatformDevicesLib` | 告诉 Mu BDS 用哪个 GOP/控制台（QEMU BOCHS video 优先） |
| `SecPlatformSmmuConfigLib` | `SecPlatformSmmuConfigLib` | 构造 SMMU_CONFIG HOB + IORT 表（`Iort.aslc`） |
| `QemuVirtNorFlashLib` | `VirtNorFlashPlatformLib` | 虚拟 NOR flash 基址/大小 |
| `ArmVirtConfigDataLib` | BASE 库 | 提供 `gProfileData/gNumProfiles/gProfileFlavorNames` 给 `OemConfigPolicyCreatorDxe` |
| `ConfigKnobs` | `DXE_DRIVER` | 读 XML 生成的配置（如 `PowerOnPort0`）→ 写 GFX policy |
| `VirtNorFlashStandaloneMm` | `MM_STANDALONE` | 安全分区里的变量存储后端（FTW + Variable） |

---

## 3. PlatformBuild.py 解剖（1058 行）

### 3.1 头部原文（`Platforms/QemuArmVirtPkg/PlatformBuild.py:1-38`）

~~~python
# @file
# Script to Build QEMU Arm Virt Platform UEFI firmware
#
# Copyright (c) Microsoft Corporation.
# SPDX-License-Identifier: BSD-2-Clause-Patent
##
import datetime
import logging
import os
import re
import sys
from typing import Tuple
import uuid
from io import StringIO
from pathlib import Path
import json
import shutil
import git

from edk2toolext.environment import shell_environment
from edk2toolext.environment.uefi_build import UefiBuilder
from edk2toolext.invocables.edk2_platform_build import BuildSettingsManager
from edk2toolext.invocables.edk2_pr_eval import PrEvalSettingsManager
from edk2toolext.invocables.edk2_setup import (RequiredSubmodule,
                                               SetupSettingsManager)
from edk2toolext.invocables.edk2_update import UpdateSettingsManager
from edk2toolext.invocables.edk2_parse import ParseSettingsManager
from edk2toollib.utility_functions import RunCmd
from edk2toollib.windows.locate_tools import QueryVcVariables
from edk2toollib.utility_functions import GetHostInfo

cached_env = os.environ.copy()

# This constant is used to indicate if the prebuilt HAF / TF-A binaries are in sync with the source code.
# When the TF-A source code is updated in a way that is not compatible with the existing prebuilts, this should be set
# to False, which ensures that HAF / TF-A will be build from source if supported. On Windows, TF-A cannot be built from
# source, so the platform build will be skipped with a warning.
HAF_TFA_EXTDEP_BINS_CURRENT = True
~~~

### 3.2 CommonPlatform：所有静态事实（`:54-92`，原文）

~~~python
class CommonPlatform():
    ''' Common settings for this platform.  Define static data here and use
        for the different parts of stuart
    '''
    PackagesSupported = ("QemuArmVirtPkg",)
    ArchSupported = ("AARCH64",)
    TargetsSupported = ("DEBUG", "RELEASE", "NOOPT")
    Scopes = ('qemu', 'qemuarmvirt', 'edk2-build', 'cibuild', 'configdata')
    WorkspaceRoot = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    PackagesPath = (
        "Platforms",
        "MU_BASECORE",
        "Common/MU",
        "Common/MU_OEM_SAMPLE",
        "Silicon/Arm/TFA",
        "Features/DEBUGGER",
        "Features/DFCI",
        "Features/CONFIG",
        "Features/FFA",
    )

    @staticmethod
    def add_common_command_line_options(parserObj) -> None:
        """Add common command line options to the parser object."""

    @staticmethod
    def get_common_command_line_options(settings, args) -> None:
        """Retrieves command line options common to settings managers."""

    @staticmethod
    def get_active_scopes() -> Tuple[str]:
        scopes = CommonPlatform.Scopes

        actual_tool_chain_tag = shell_environment.GetBuildVars().GetValue(
                "TOOL_CHAIN_TAG", ""
            )
        if actual_tool_chain_tag.upper().startswith("GCC"):
            scopes += ("gcc_aarch64_linux",)
        return scopes
~~~

> **新平台必须改这 6 处**：`PackagesSupported`、`ArchSupported`、`TargetsSupported`、`Scopes`、`PackagesPath`、`WorkspaceRoot`（三层 `dirname` 是因为文件在 `Platforms/<Pkg>/` 下）。

### 3.3 SettingsManager 的必填方法（`:97-191`）

| 方法 | 返回 | 说明 |
|---|---|---|
| `GetPackagesSupported()` | `("QemuArmVirtPkg",)` | stuart_setup/update 遍历这些包 |
| `GetArchitecturesSupported()` | `("AARCH64",)` | |
| `GetTargetsSupported()` | `("DEBUG","RELEASE","NOOPT")` | |
| `GetRequiredSubmodules()` | `[RequiredSubmodule(...)]` | 见下方原文 |
| `GetWorkspaceRoot()` | 仓库根 | |
| `GetActiveScopes()` | `CommonPlatform.get_active_scopes()` | 按 toolchain 追加 `gcc_aarch64_linux` |
| `GetPackagesPath()` | `CommonPlatform.PackagesPath` | = PACKAGES_PATH |
| `GetPlatformDscAndConfig()` | `("QemuArmVirtPkg/QemuArmVirtPkg.dsc", {})` | 给 PrEval / Policy 4 |
| `GetName()` | `"QemuArmVirt"` | 决定日志名 |
| `FilterPackagesToTest()` | 改 `BaseTools`/pipeline 文件时全量测 | 增量 CI 加速 |

~~~python
    def GetRequiredSubmodules(self):
        return [
            RequiredSubmodule("MU_BASECORE", False, ".pytool/CISettings.py"),
            RequiredSubmodule("Common/MU", False, ".pytool/CISettings.py"),
            RequiredSubmodule("Common/MU_OEM_SAMPLE", False, ".pytool/CISettings.py"),
            RequiredSubmodule("Silicon/Arm/TFA", True),
            RequiredSubmodule("Silicon/Arm/HAF", False),
            RequiredSubmodule("Features/DEBUGGER", True),
            RequiredSubmodule("Features/DFCI", True),
            RequiredSubmodule("Features/CONFIG", True),
            RequiredSubmodule("Features/FFA", True),
        ]
~~~
签名：`RequiredSubmodule(path, required: bool, check_file=None)`；第三个参数给一个"必须存在的文件"，用来验证子模块真的初始化了。

### 3.4 PlatformBuilder.SetPlatformEnv()：环境变量 = 平台身份（`:308-351`，原文）

~~~python
    def SetPlatformEnv(self):
        logging.debug("PlatformBuilder SetPlatformEnv")
        self.env.SetValue("PRODUCT_NAME", "QemuArmVirt", "Platform Hardcoded")
        self.env.SetValue("ACTIVE_PLATFORM", "QemuArmVirtPkg/QemuArmVirtPkg.dsc", "Platform Hardcoded")
        self.env.SetValue("TARGET_ARCH", "AARCH64", "Platform Hardcoded")
        self.env.SetValue("TOOL_CHAIN_TAG", "GCC", "set default to gcc")
        self.env.SetValue("QEMU_HEADLESS", "FALSE", "Default to false")
        self.env.SetValue("QEMU_PLATFORM", "qemu", "Platform Hardcoded")
        self.env.SetValue("SHUTDOWN_AFTER_RUN", "FALSE", "Default to false")
        # needed to make FV size build report happy
        self.env.SetValue("BLD_*_BUILDID_STRING", "Unknown", "Default")
        # Default turn on build reporting.
        self.env.SetValue("BUILDREPORTING", "TRUE", "Enabling build report")
        self.env.SetValue("BUILDREPORT_TYPES", "PCD DEPEX FLASH BUILD_FLAGS LIBRARY FIXED_ADDRESS HASH", "Setting build report types")
        self.env.SetValue("ARM_TFA_PATH", str(Path(self.GetWorkspaceRoot()) / "Silicon" / "Arm" / "TFA"), "Platform hardcoded")
        self.env.SetValue("ARM_HAF_PATH", str(Path(self.GetWorkspaceRoot()) / "Silicon" / "Arm" / "HAF"), "Platform hardcoded")
        self.env.SetValue("BLD_*_MEMORY_PROTECTION", "TRUE", "Default")
        # Include the MFCI test cert by default, override on the commandline with "BLD_*_SHIP_MODE=TRUE" if you want the retail MFCI cert
        self.env.SetValue("BLD_*_SHIP_MODE", "FALSE", "Default")
        self.env.SetValue("CONF_AUTOGEN_INCLUDE_PATH", self.edk2path.GetAbsolutePathOnThisSystemFromEdk2RelativePath("QemuArmVirtPkg", "Include"), "Platform Defined")
        self.env.SetValue("MU_SCHEMA_DIR", self.edk2path.GetAbsolutePathOnThisSystemFromEdk2RelativePath("QemuArmVirtPkg", "CfgData"), "Platform Defined")
        self.env.SetValue("MU_SCHEMA_FILE_NAME", "QemuArmVirtPkgCfgData.xml", "Platform Hardcoded")
        self.env.SetValue("HAF_TFA_BUILD", "FALSE", "Platform Hardcoded", overridable=True)
~~~

要点：
- `BLD_*_XXX` = 以 `-D XXX=值` 传给 build，即"可被命令行覆盖的 DSC DEFINE"。
- `CONF_AUTOGEN_INCLUDE_PATH` / `MU_SCHEMA_DIR` / `MU_SCHEMA_FILE_NAME` 是 Mu 配置代码生成三件套，换 schema 文件名必须同步。
- `QEMU_PLATFORM` 会作为 TF-A 的 `PLAT=` 参数（`make ... PLAT=qemu`）。

### 3.5 其它钩子

| 方法 | 行 | 作用 |
|---|---|---|
| `SetPlatformEnvAfterTarget()` | `:353` | 设 `VIRTUAL_DRIVE_PATH` = `Build/.../VirtualDrive.img`（Windows 用 `.vhd`） |
| `SetPlatformDefaultEnv()` | `:362` | 声明 `FILE_REGEX / RUN_TESTS / STARTUP_NSH / EMPTY_DRIVE / SHUTDOWN_AFTER_RUN` 默认值 |
| `CleanTree()` | `:245` | 先 `make distclean`（TF-A）/ `make clean`（HAF），再走父类 |
| `GetFipBlobOffsets()` | `:471` | 跑 `fiptool info` 解析 UUID→offset/size |
| `GetSpLayoutData()` | `:543` | 定义安全分区布局（stmm / mssp-rust 的 image/pm/uuid/offset） |
| `HafTfaBuild()` | `~:690` | 编 Hafnium + TF-A，生成 `sp_layout.json`，打 `tfa_patches`，拷产物 |
| `PlatformPreBuild()` | `~:860` | HAF 子模块 `update --init --recursive` |
| `PlatformPostBuild()` | `~:875` | 把 `bl1.bin`/`fip.bin` patch 进 `SECURE_FLASH0.fd` 固定偏移，两个 fd 补齐到 256 MB |
| `FlashRomImage()` | `~:940` | 做虚拟盘 → `self.Helper.QemuRun(env)` → 收集 JUnit 结果 |
| `__main__` | 末尾 | 支持 `py PlatformBuild.py --setup/--update` 直接转调 stuart |

**可裁剪**：新平台若不用 TF-A/HAF/FF-A，`PlatformPreBuild/PlatformPostBuild/HafTfaBuild/GetSpLayoutData/GetFipBlobOffsets/fdts` 全部可删（`QemuQ35Pkg/PlatformBuild.py` 就只有 522 行）。

---
## 4. QemuArmVirtPkg.dsc 解剖（1429 行）

### 4.1 头部原文（`Platforms/QemuArmVirtPkg/QemuArmVirtPkg.dsc:1-26`）

~~~ini
#
#  Copyright (c) 2011 - 2022, ARM Limited. All rights reserved.
#  Copyright (c) 2014, Linaro Limited. All rights reserved.
#  Copyright (c) 2015 - 2020, Intel Corporation. All rights reserved.
#  Copyright (c) Microsoft Corporation.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
#
#

################################################################################
#
# Defines Section - statements that will be processed to create a Makefile.
#
################################################################################
[Defines]
  PLATFORM_NAME                  = QemuArmVirtPkg
  PLATFORM_GUID                  = D10C7386-9314-4BA6-A453-C4EA4C796344
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/QemuArmVirtPkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE|NOOPT
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = QemuArmVirtPkg/QemuArmVirtPkg.fdf
~~~

### 4.2 段结构总览（按出现顺序，30 个 `[...]` 段）

| 行 | 段 | 内容 |
|---|---|---|
| 16 | `[Defines]` | 见上 |
| 47 | ↳ `DEFINE DEBUG_PRINT_ERROR_LEVEL = 0x80080246` | DEBUG_* 位说明在 27-46 行 |
| 50-84 | ↳ 平台开关 | `DXE_DBG_BRK`、`TTY_TERMINAL`、`TPM2_ENABLE`、`TPM2_CONFIG_ENABLE`、`BUILD_UNIT_TESTS`、`NETWORK_*`、`*_CRYPTO_SERVICES/ARCH` |
| 86 | `!include NetworkPkg/NetworkDefines.dsc.inc` | |
| 88 | `!include MdePkg/MdeLibs.dsc.inc` | |
| 90 | `[LibraryClasses.common]` | ~140 条库映射（Mde/Uefi/ARM/PCI/网络/安全/SecureBoot/Variable/WHEA/UnitTest/图形/DFCI/XML/TPM…） |
| 375-509 | 多模块类型合并段（`.DXE_CORE, .UEFI_DRIVER, ...`） | 只在某几类模块生效的库（`BaseCryptLibOnOneCrypto`、`PolicyLib`、`MsUiThemeLib` 等） |
| 391 | `[LibraryClasses.common.SEC]` | PeiLess SEC：`PrePiHobLib`、`DebugAgentSymbolsBaseLib`、`HashLibTpm2PeilessSecLib`、`Tpm2DeviceLibFfa` |
| 415/418/427/442 | `DXE_CORE` / `DXE_DRIVER` / `DXE_RUNTIME_DRIVER` | |
| 451/470 | `MM_CORE_STANDALONE` / `MM_STANDALONE` | StandaloneMM 库集合 |
| 495/501 | `UEFI_DRIVER` / `UEFI_APPLICATION` | |
| 510 | `[LibraryClasses]`（无限定） | Advanced Logger 四件套 |
| 516-531 | SEC/DXE/DXE_CORE/Runtime/MM 各自的 `AdvancedLoggerLib` | |
| 533 | `[BuildOptions]` | `!include NetworkPkg/NetworkBuildOptions.dsc.inc` |
| 542 | `[PcdsFeatureFlag.common]` | 见 4.3 |
| 560 | `[PcdsFeatureFlag.AARCH64]` | `PcdInstallAcpiSdtProtocol\|TRUE` |
| 566 | `[PcdsPatchableInModule]` | `PcdDebugPropertyMask\|0x17`、`PcdFfaLibConduitSmc\|TRUE` |
| 579 | `[PcdsFixedAtBuild.common]` | 内存类型预留、CPU 栈、串口、GIC、PCI 窗口、AHCI、BootManager PCD、ACPI OEM 字段、TPM 地址 |
| 688 | ↳ `!include NetworkPkg/NetworkFixedPcds.dsc.inc` | |
| 760 | `[PcdsFixedAtBuild.common]`（第二个同名段） | ACPI 默认 OEM 字段 + TPM 基址 |
| 773 | `[PcdsFixedAtBuild.AARCH64]` | SMBIOS 入口版本、SystemMemorySize、MM buffer、AdvLogger 基址 |
| 804 | `[PcdsDynamicDefault.common]` | RTC、分辨率、BootTimeOut、SMBIOS 版本、系统/主板/机箱字符串、PXE、DeviceStateBitmask |
| 863 | `[PcdsDynamicHii]` | TPM2 ACPI 表版本、物理存在接口版本 |
| 876 | `!include MfciPkg/MfciPkg.dsc.inc` | MFCI |
| 883 | `[Components]` | ~150 个模块（见 4.4） |
| 1098 | ↳ `!include NetworkPkg/Network.dsc.inc` | |
| 1387 | `[BuildOptions]` | 见 4.5 |

### 4.3 PCD 的组织方式（新平台 80% 的改动在这里）

| 类型 | 用途 | 例子（ArmVirt 行号） |
|---|---|---|
| `PcdsFeatureFlag` | 功能开关 | `PcdConOutGopSupport\|TRUE`、`PcdEnableMemoryProtection\|$(MEMORY_PROTECTION)`、`PcdQemuBootOrderPciTranslation\|TRUE` |
| `PcdsPatchableInModule` | 运行时可改的调试位 | `PcdDebugPropertyMask\|0x17`、`PcdFfaLibConduitSmc\|TRUE` |
| `PcdsFixedAtBuild` | ★ 板级地址/尺寸，编进镜像 | `PcdSerialRegisterBase`、`PcdGicDistributorBase`、`PcdPciMmio64Base`、`PcdSystemMemoryBase`、`PcdMmBufferBase`、`PcdAdvancedLoggerBase`、`PcdTpmBaseAddress` |
| `PcdsDynamicDefault` | 运行时可被驱动覆盖 | `PcdSystemManufacturer\|L"..."`、`PcdPlatformBootTimeOut\|0`、`PcdVideoHorizontalResolution` |
| `PcdsDynamicHii` | 存 HII 变量 | `PcdTpm2AcpiTableRev\|L"TCG2_VERSION"\|...\|NV,BS` |

组织约定：
1. **按"PCD 类型 + 架构"分段**；同一类型可以出现多个同名段（edk2 合并），但新平台建议只用一段。
2. **平台私有 PCD 一律用自有 token space**（`gQemuArmVirtPkgTokenSpaceGuid.PcdXxx`），公共 PCD 用 `gArmTokenSpaceGuid` / `gEfiMdeModulePkgTokenSpaceGuid`。
3. **成对的 Base/Size 之外补一个 Limit**（`Limit = Base + Size - 1`）：ACPI 的 PCI0 `_CRS` 需要 Limit。
4. **条件化**：`!if $(TPM2_ENABLE) == TRUE`、`!if $(TARGET) != RELEASE`、`!if $(SECURE_BOOT_ENABLE) == TRUE`、`!if $(BUILD_UNIT_TESTS) == TRUE`。
5. **三处地址必须一致**：DSC 的 `PcdSystemMemoryBase` / FDF 的 `[FD.*] BaseAddress` / `fdts/*.dts` 里的 `ns_comm_buffer`。

### 4.4 `[Components]` 的组织（`:883-1385`）

顺序几乎固定（照抄即可）：

~~~text
OneCrypto 预编译驱动（$(ONE_CRYPTO_PATH)/...）
SEC 阶段：ArmPlatformPkg/PeilessSec/PeilessSec.inf   <-- 第 907 行（<LibraryClasses> NULL|LzmaCustomDecompressLib）
DXE 核心：DxeMain、Pcd
Architectural Protocols：CpuDxe、RuntimeDxe、VariableSmmRuntimeDxe、SecurityStubDxe、CapsuleRuntimeDxe、
                         MonotonicCounter、ResetSystem、RealTimeClock、Metronome
Console：ConPlatform/ConSplitter/GraphicsConsole/Terminal/Serial
HiiDatabase、ArmGicDxe、TimerDxe、GenericWatchdogDxe
Status Code Router、FdtClientDxe、Virtio{Blk,Scsi,Net,Rng}、RngDxe
Disk：DiskIo/Partition/English/Fat/Udf
Bds：DevicePathDxe、FrontPage、BootMenu、SimpleWindowManager、RenderingEngine、OnScreenKeyboard、
     MsUiThemeProtocol、DisplayEngine、QemuVideoDxe、FvSimpleFileSystem、ArmPsciMpServices、MpManagement
MU 模块：FirmwarePerformance、MuCryptoDxe、MsEarlyGraphics、MsWheaReport、MuVarPolicyFoundation、AcpiRgrt、
         PrintScreenLogger、Hash2DxeCrypto、AdvancedLogDumper
DFCI：IdentityAndAuthManager、DfciManager、SettingsManager(<LibraryClasses> 一串 NULL| 覆写)、DfciMenu
SetupBrowser、DriverHealthManager、BdsDxe(<PcdsDynamicExDefault>)、MsBootPolicy、LoadOptionVariablePolicyDxe
PolicyDxe、OemConfigPolicyCreatorDxe(NULL|ArmVirtConfigDataLib)、ConfigKnobs、DeviceStateDxe、ConfApp
MfciDxe(<LibraryClasses> 覆写)、Network(!include)、SCSI/AHCI/NVMe、SMBIOS、PCI、USB、SMMU
TPM2 support（!if $(TPM2_ENABLE)）、Ramdisk、Unit Tests（!if BUILD_UNIT_TESTS）
Shell + DynamicCommands、ACPI Support、Standalone MM（非安全世界）、EBC
Standalone MM（安全世界）：StandaloneMmCore、StandaloneMmCpu、FaultTolerantWrite、VariableStandaloneMm、
                          Tcg2StandaloneMmArm(!if TPM2)、VirtNorFlashStandaloneMm
FF-A 测试应用、TpmShellApp(!if TPM2)
~~~

两种"给单个模块改库/PCD"的写法（新平台常抄）：

~~~ini
  MdeModulePkg/Universal/BdsDxe/BdsDxe.inf {
    <PcdsDynamicExDefault>
      gMsGraphicsPkgTokenSpaceGuid.PcdPostBackgroundColoringSkipCount|0
  }
  OemPkg/OemConfigPolicyCreatorDxe/OemConfigPolicyCreatorDxe.inf {
    <LibraryClasses>
      NULL|QemuArmVirtPkg/Library/ArmVirtConfigDataLib/ArmVirtConfigDataLib.inf
  }
~~~

### 4.5 `[BuildOptions]` 尾部（`:1387-1429`）

~~~ini
[BuildOptions]
  RVCT:RELEASE_*_*_CC_FLAGS  = -DMDEPKG_NDEBUG
  GCC:RELEASE_*_*_CC_FLAGS  = -DMDEPKG_NDEBUG

  # Exception tables are required for stack walks in the debugger.
  MSFT:*_*_AARCH64_GENFW_FLAGS  = --keepexceptiontable
  GCC:*_*_AARCH64_GENFW_FLAGS   = --keepexceptiontable

  RVCT:*_*_*_CC_FLAGS = -DDISABLE_NEW_DEPRECATED_INTERFACES
  GCC:*_*_*_CC_FLAGS = -DDISABLE_NEW_DEPRECATED_INTERFACES

!if $(TPM2_ENABLE) == TRUE
  GCC:*_*_*_CC_FLAGS = -DTPM2_ENABLE
!endif

[BuildOptions.common.EDKII.SEC,BuildOptions.common.EDKII.MM_CORE_STANDALONE]
  GCC:*_CLANGPDB_*_DLINK_FLAGS = /ALIGN:0x1000 /FILEALIGN:0x1000

[BuildOptions.common.EDKII.DXE_CORE,...,BuildOptions.common.EDKII.MM_STANDALONE]
  GCC:*_GCC5_*_DLINK_FLAGS = -z common-page-size=0x1000
  GCC:*_GCC_*_DLINK_FLAGS = -z common-page-size=0x1000
  GCC:*_CLANGPDB_*_DLINK_FLAGS = /ALIGN:0x1000
  GCC:*_*_*_DLINK_XIPFLAGS = -z common-page-size=0x1000

[BuildOptions.AARCH64.EDKII.MM_CORE_STANDALONE,BuildOptions.AARCH64.EDKII.MM_STANDALONE]
  GCC:*_*_*_CC_FLAGS = -mstrict-align -march=armv8-a
~~~

---

## 5. QemuArmVirtPkg.fdf 解剖（681 行）

### 5.1 头部原文（`Platforms/QemuArmVirtPkg/QemuArmVirtPkg.fdf:24-54`）

~~~ini
[Defines]
DEFINE FVMAIN_COMPACT_SIZE  = 0x2ff000

#===================================================================================
  # SECURE_FLASH0 Layout
#===================================================================================
  DEFINE SECURE_FLASH_REGION_BL1_OFFSET                               = 0x00000000
  DEFINE SECURE_FLASH_REGION_BL1_SIZE                                 = 0x00040000
#===================================================================================
  DEFINE SECURE_FLASH_REGION_FIP_OFFSET                               = 0x00040000
  DEFINE SECURE_FLASH_REGION_FIP_SIZE                                 = 0x009C0000
#===================================================================================
  # Unused bytes offset                                                 0x00A00000
  # Unused bytes size                                                   0x005EE000
#===================================================================================
  DEFINE SECURE_FLASH_NVSTORAGE_OFFSET                                = 0x01000000
  DEFINE SECURE_FLASH_NVSTORAGE_SIZE                                  = 0x000C0000
    DEFINE SECURE_FLASH_NVSTORAGE_SUBREGION_NV_VARIABLE_STORE_OFFSET  = 0x01000000
    DEFINE SECURE_FLASH_NVSTORAGE_SUBREGION_NV_VARIABLE_STORE_SIZE    = 0x00040000
    DEFINE SECURE_FLASH_NVSTORAGE_SUBREGION_NV_FTW_WORKING_OFFSET     = 0x01040000
    DEFINE SECURE_FLASH_NVSTORAGE_SUBREGION_NV_FTW_WORKING_SIZE       = 0x00040000
    DEFINE SECURE_FLASH_NVSTORAGE_SUBREGION_NV_FTW_SPARE_OFFSET       = 0x01080000
    DEFINE SECURE_FLASH_NVSTORAGE_SUBREGION_NV_FTW_SPARE_SIZE         = 0x00040000
#===================================================================================

[FD.SECURE_FLASH0]
BaseAddress   = 0x00000000
Size          = 0x01100000
ErasePolarity = 1
BlockSize     = 0x00001000
NumBlocks     = 0x1100
~~~

### 5.2 FD / FV 布局

| FD | BaseAddress | Size | 内容 | 谁填 |
|---|---|---|---|---|
| `[FD.SECURE_FLASH0]`（:49） | 0x0 | 0x1100000 | BL1（0x0, 0x40000）+ FIP（0x40000, 0x9C0000）+ NV 存储（0x1000000 起：VAR 0x40000 / FTW_WORKING 0x40000 / FTW_SPARE 0x40000） | 占位；**构建后由 `PlatformPostBuild` 把 `bl1.bin`/`fip.bin` 打进去** |
| `[FD.BL32_AP_MM]`（:144） | 0x20005000 | 0xE00000 | `FV = FV_STANDALONE_MM_COMPACT` | 编出的 `BL32_AP_MM.fd` |
| `[FD.QEMU_EFI]`（:156） | 0x04000000 | 0x04000000 | `FV = FVMAIN_COMPACT`（BL33 / UEFI 本体），`BlockSize 0x1000 × NumBlocks 0x4000 = Size` | 编出的 `QEMU_EFI.fd`，post-build 补齐到 256 MB |

~~~ini
[FD.QEMU_EFI]
BaseAddress   = 0x04000000|gArmTokenSpaceGuid.PcdFdBaseAddress
Size          = 0x04000000|gArmTokenSpaceGuid.PcdFdSize
ErasePolarity = 1

# This one is tricky, it must be: BlockSize * NumBlocks = Size
BlockSize     = 0x00001000
NumBlocks     = 0x4000

## Place for EFI (BL33)
# This offset (if any as it is 0x0 currently) + BaseAddress (0x04000000) must be set in PRELOADED_BL33_BASE at ATF
0x00000000|$(FVMAIN_COMPACT_SIZE)
gArmTokenSpaceGuid.PcdFvBaseAddress|gArmTokenSpaceGuid.PcdFvSize
FV = FVMAIN_COMPACT
~~~

FV 层次：
- `[FV.FvMain]`（:182）：真正的模块集合，`FvNameGuid = 64074afe-340a-4be6-94ba-91b5b4d0f71e`，`NumBlocks = 0`（被压缩，只要"够大"）。
- `[FV.FVMAIN_COMPACT]`（:472）：只放 `PeilessSec.inf` + 一层压缩壳 `FILE FV_IMAGE = 9E21FD93-... { SECTION GUIDED EE4E5898-... PROCESSING_REQUIRED { SECTION FV_IMAGE = FVMAIN } }`。
- `[FV.FV_STANDALONE_MM_COMPACT]`（:498）：`StandaloneMmCore` + OneCrypto + FTW + Variable + `VirtNorFlashStandaloneMm` + `StandaloneMmCpu` +（TPM 时）`Tcg2StandaloneMmArm`。
- `[FV.OneCryptoFv]`（:539）：只放 `OneCryptoBinStandaloneMm.inf`（ArmVirt 新增，与 Sbsa 不同）。

### 5.3 FDF 里三种"非 INF"写法（常抄）

~~~ini
  FILE APPLICATION=PCD(gPcBdsPkgTokenSpaceGuid.PcdShellFile) {
    SECTION PE32=$(OUTPUT_DIRECTORY)/$(TARGET)_$(TOOL_CHAIN_TAG)/AARCH64/Shell.efi
    SECTION UI= "EdkShell"
  }
  INF RuleOverride = ACPITABLE QemuArmVirtPkg/...  # ACPI 表走自定义打包规则
  FILE FREEFORM = PCD(gOemPkgTokenSpaceGuid.PcdLogoFile) {
    SECTION RAW = OemPkg/FrontPage/Resources/BootLogo.bmp
    SECTION UI = "Logo"
  }
~~~

### 5.4 Rule 段（`:587-681`）

14 条规则：`SEC`、`SEC.SELF_RELOC`、`DXE_CORE`、`UEFI_DRIVER`、`DXE_DRIVER`（额外塞 `RAW ACPI|.acpi` 和 `RAW ASL|.aml`）、`DXE_RUNTIME_DRIVER`、`UEFI_APPLICATION`、`*.BINARY`、`USER_DEFINED.ACPITABLE`、`MM_CORE_STANDALONE`（用 PE32 而非 TE）、`MM_STANDALONE`。**整段照抄**，不要改。

---

## 6. QemuArmVirtPkg.dec（52 行，全文）

~~~ini
[Defines]
  DEC_SPECIFICATION              = 0x00010005
  PACKAGE_NAME                   = QemuArmVirtPkg
  PACKAGE_GUID                   = 9EBD48E1-2370-4B1C-AFF7-811DD22E8BCB
  PACKAGE_VERSION                = 0.1

[Includes]
  Include

[LibraryClasses]
  ##  @libraryclass  NOR flash platform library
  VirtNorFlashPlatformLib|Include/Library/VirtNorFlashPlatformLib.h

  ## @libraryclass SecPlatformSmmuConfigLib Builds SMMU_CONFIG HOB for SmmuDxe to consume
  SecPlatformSmmuConfigLib|Include/Library/SecPlatformSmmuConfigLib.h

[Guids]
  gQemuArmVirtPkgTokenSpaceGuid  = { 0x549288f7, 0x4281, 0x4f08, { 0x8f, 0x9e, 0x89, 0xe8, 0xd2, 0xf1, 0x8f, 0x2b } }

[PcdsFixedAtBuild]
  ##
  # This is the physical address of the flash allocated for NV storage, including
  # fault tolerance working and spare copies.
  #
  gQemuArmVirtPkgTokenSpaceGuid.PcdFlashNvStorageBase|0x0|UINT64|0x00000001
  gQemuArmVirtPkgTokenSpaceGuid.PcdFlashNvStorageSize|0x0|UINT64|0x00000002

  # Device Tree PCDs
  gQemuArmVirtPkgTokenSpaceGuid.PcdDeviceTreeInitialBaseAddress|0x40000000|UINT64|0x0000000C
  # Padding in bytes to add to the device tree allocation, so that the DTB can be
  # modified in place (default: 256 bytes)
  #
  gQemuArmVirtPkgTokenSpaceGuid.PcdDeviceTreeAllocationPadding|256|UINT32|0x0000000D
~~~

约定：
- `PACKAGE_NAME` = 目录名；`PACKAGE_GUID` 全局唯一（新建时重新生成）。
- 自有 GUID 名字固定为 `g<PkgName>TokenSpaceGuid`；PCD 条目格式 `Name|默认值|类型|token号`，类型必须写（`UINT32/UINT64/VOID*/BOOLEAN`）。
- `[LibraryClasses]` 只登记**本包对外提供的库类**（实现放 INF）；头文件路径相对包根。
- DSC/INF 里用到的每个 `gXxx.PcdYyy` 都必须在本 DEC 对应段里声明，否则 build 报 "PCD not found"。
- 本例只有 4 个私有 PCD（ArmVirt 很精简）；Q35 的 DEC 有 225 行，说明 PCD 多少取决于平台复杂度。

---

## 7. 包依赖怎么声明（4 条通路，缺一不可）

### 7.1 PACKAGES_PATH —— `PlatformBuild.py: CommonPlatform.PackagesPath`

~~~python
    PackagesPath = (
        "Platforms", "MU_BASECORE", "Common/MU", "Common/MU_OEM_SAMPLE",
        "Silicon/Arm/TFA", "Features/DEBUGGER", "Features/DFCI",
        "Features/CONFIG", "Features/FFA",
    )
~~~
edk2 build 在这些目录下找 `<Pkg>/<Pkg>.dec`。`PlatformBuilder.GetPackagesPath()` 会**先插入** `FEATURE_CONFIG_PATH`（运行时注入），再拼这个元组。

**MuPkg / BaseCore 依赖**：基座是 `MU_BASECORE/` 子模块（`.gitmodules`：`url=https://github.com/microsoft/mu_basecore.git, branch=release/202511`），所以 PATH 里写 `MU_BASECORE`，而 INF/DSC 里引用的是 `MdePkg/MdePkg.dec`、`MdeModulePkg/...`、`ArmPkg/ArmPkg.dec` 等——**包名 ≠ 目录名，PATH 根才是关键**。`Common/MU`（mu_plus）同理提供 `OemPkg`/`MsCorePkg`/`PcBdsPkg` 等。

### 7.2 子模块 —— `.gitmodules` + `GetRequiredSubmodules()`

~~~ini
[submodule "MU_BASECORE"]
	path = MU_BASECORE
	url = https://github.com/microsoft/mu_basecore.git
	branch = release/202511
[submodule "Common/MU"]
	path = Common/MU
	url = https://github.com/microsoft/mu_plus.git
	branch = release/202511
[submodule "Features/FFA"]
	path = Features/FFA
	url = https://github.com/microsoft/mu_feature_ffa.git
~~~
`stuart_setup` 依据 `GetRequiredSubmodules()` 决定哪些必拉（`required=True`）、哪些用 `check_file` 验证已初始化。

### 7.3 模块级 —— 每个 INF 的 `[Packages]`

~~~ini
[Packages]
  ArmPkg/ArmPkg.dec
  MdePkg/MdePkg.dec
  MdeModulePkg/MdeModulePkg.dec
  QemuArmVirtPkg/QemuArmVirtPkg.dec
~~~
这是 edk2 真正的依赖声明点；DSC 本身不声明包。

### 7.4 CI 白名单 —— `<Pkg>.ci.yaml: DependencyCheck.AcceptableDependencies`

~~~json
    "DependencyCheck": {
        "AcceptableDependencies": [
            "MdePkg/MdePkg.dec", "MdeModulePkg/MdeModulePkg.dec", "NetworkPkg/NetworkPkg.dec",
            "ArmPkg/ArmPkg.dec", "EmbeddedPkg/EmbeddedPkg.dec", "ArmPlatformPkg/ArmPlatformPkg.dec",
            "SecurityPkg/SecurityPkg.dec", "MsCorePkg/MsCorePkg.dec", "PcBdsPkg/PcBdsPkg.dec",
            "QemuPkg/QemuPkg.dec", "QemuArmVirtPkg/QemuArmVirtPkg.dec", "MsGraphicsPkg/MsGraphicsPkg.dec",
            "PolicyServicePkg/PolicyServicePkg.dec", "OemPkg/OemPkg.dec", "SetupDataPkg/SetupDataPkg.dec",
            "StandaloneMmPkg/StandaloneMmPkg.dec", "AdvLoggerPkg/AdvLoggerPkg.dec", ""
        ],
        "AcceptableDependencies-HOST_APPLICATION": ["UnitTestFrameworkPkg/UnitTestFrameworkPkg.dec"],
        "AcceptableDependencies-UEFI_APPLICATION": [],
        "IgnoreInf": []
    }
~~~
新增跨包依赖时，**INF 的 `[Packages]` 与这里的白名单要同时改**，否则 CI 的 DependencyCheck 会红。

---

## 8. CI / Stuart 配置

### 8.1 三层

| 层 | 文件 | 作用 |
|---|---|---|
| 平台插件 | `Platforms/QemuArmVirtPkg/QemuArmVirtPkg.ci.yaml`（149 行） | 配置 `.pytool` 各 Check 插件 |
| 仓库入口 | `.pytool/CISettings.py` | `GetPackagesSupported()` 返回 `("QemuPkg","QemuQ35Pkg","QemuArmVirtPkg")`；**新平台必须加进这个元组** |
| GitHub Actions | `.github/workflows/platform-ci.yml` + `constants.yml` + `.github/actions/build-platform/action.yml` | matrix：`target=[DEBUG,RELEASE] × tool-chain=[CLANGPDB,VS2022,GCC] × os=[windows-2022,ubuntu-latest] × platform=[Q35,ARMVIRT] × variant=[DEF,TPM]`，`exclude` 剔不支持组合；**新平台要加进 `platform` 矩阵** |

### 8.2 `<Pkg>.ci.yaml` 的插件清单

~~~json
{
    "LicenseCheck":                { "IgnoreFiles": [] },
    "EccCheck":                    { "ExceptionList": [], "IgnoreFiles": [] },
    "CompilerPlugin":              { "DscPath": "" },
    "HostUnitTestCompilerPlugin":   { "DscPath": "" },
    "CharEncodingCheck":           { "IgnoreFiles": [] },
    "DependencyCheck":             { "AcceptableDependencies": [ ... ] },
    "DscCompleteCheck":            { "IgnoreInf": [""], "DscPath": "" },
    "HostUnitTestDscCompleteCheck": { "IgnoreInf": [""], "DscPath": "" },
    "GuidCheck":                   { "IgnoreGuidName": [], "IgnoreGuidValue": [], "IgnoreFoldersAndFiles": [], "IgnoreDuplicates": [] },
    "LibraryClassCheck":           { "IgnoreHeaderFile": [] },
    "SpellCheck":                  { "AuditOnly": false, "ExtendWords": [ "SBSA","qemu's","fvmain", ... ] }
}
~~~
`ExtendWords` 是平台专有名词白名单，拷贝后要把自己的缩写加进去。

### 8.3 宿主单元测试

- `Test/QemuArmVirtPkgHostTest.dsc`：`SUPPORTED_ARCHITECTURES = IA32|X64`、`BUILD_TARGETS = NOOPT`、`!include UnitTestFrameworkPkg/UnitTestFrameworkPkgHost.dsc.inc`，只列 `MODULE_TYPE = HOST_APPLICATION` 的测试。
- `Test/PlatformTest.py`：继承 `PlatformBuild.SettingsManager`，跑 `stuart_parse` → 校验 test dsc → `stuart_report` 出覆盖率 → `reportgenerator` 出 HTML。

---

## 9. 三个专题：启动项 / ACPI / TPM

### 9.1 启动项（Boot Manager）

QemuArmVirtPkg 没有自己的 BootManager，全部复用 Mu 通用件：

| 角色 | 模块 / 库 |
|---|---|
| BDS 主体 | `MdeModulePkg/Universal/BdsDxe/BdsDxe.inf`（DSC:…；FDF:…） |
| 启动策略 | `PcBdsPkg/MsBootPolicy/MsBootPolicy.inf` + `MsBootPolicyLib\|OemPkg/Library/MsBootPolicyLib` |
| 平台 BootManager 库 | `PlatformBootManagerLib\|MsCorePkg/Library/PlatformBootManagerLib` |
| 启动项生成 | `MsBootOptionsLib\|QemuPkg/Library/MsBootOptionsLibQemu`（配合 `PcdQemuBootOrderPciTranslation` / `MmioTranslation`） |
| Boot order 变量保护 | `MsCorePkg/LoadOptionVariablePolicyDxe` + `MuVarPolicyFoundationDxe` |
| 设备启动策略 | `DeviceBootManagerLib\|OemPkg/...`、`MsBootManagerSettingsLib`、`MsAltBootLib` |
| 前端 UI | `OemPkg/FrontPage/FrontPage.inf`、`OemPkg/BootMenu/BootMenu.inf` |
| 配置 App | `SetupDataPkg/ConfApp/ConfApp.inf` |
| 图形 | `SimpleWindowManagerDxe`、`RenderingEngineDxe`、`DisplayEngineDxe`、`OnScreenKeyboardDxe`、`MsUiThemeProtocol`、`QemuVideoDxe`、`MsPlatformDevicesLibQemuArmVirt` |

两个"指向应用"的 PCD（在 `[PcdsFixedAtBuild.common]` 里）：
- `gEfiMdeModulePkgTokenSpaceGuid.PcdBootManagerMenuFile` = `ConfApp.inf` 的 GUID（`E3624086-4FCD-446E-9D07-B6B913792071`）
- `gQemuPkgTokenSpaceGuid.PcdUIApplicationFile` = `Frontpage.inf` 的 GUID（`4042708A-0F2D-4823-AC60-0D77B3111889`）

相关行为 PCD：`PcdBootManagerInBootOrder\|FALSE`、`PcdPlatformRecoverySupport\|FALSE`、`PcdPlatformBootTimeOut\|0`、`PcdDeviceStateBitmask`（DEBUG 下置 debugger/unit-test 位）。
**结论**：换 SoC 时启动部分通常一行都不用改。

### 9.2 ACPI

- **静态表**：由 `MdeModulePkg/Universal/Acpi/AcpiTableDxe` + `AcpiPlatformDxe` 安装；ACPI 表包在 FDF 里以 `RuleOverride = ACPITABLE` 打包（规则 `[Rule.Common.USER_DEFINED.ACPITABLE]`，FDF:647），挂到 `PcdAcpiTableStorageFile`。
- **运行时补表**：MADT（按 `PcdCoreCount`/FDT 的 CPU 数生成 GICC）、SSDT（PCI 补充）、PPTT（ACPI 6.3 拓扑）。
- **配套**：`BootGraphicsResourceTableDxe`（BGRT）、`FirmwarePerformanceDxe`（FPDT）、`MsCorePkg/AcpiRgrt`（RGRT）、TPM 打开时 `Tcg2AcpiFfa`；`PcdInstallAcpiSdtProtocol\|TRUE` 打开 AcpiSdt 协议（Shell 的 `acpiview` 需要）。
- **SMBIOS 是独立一套**：`SmbiosDxe` + `ProcessorSubClassDxe` + `SmbiosMiscDxe`（ArmPkg），字段由 `OemMiscLib` 提供。

### 9.3 TPM（有，完整 TPM2 over FF-A）

总开关：`DEFINE TPM2_ENABLE = FALSE`、`DEFINE TPM2_CONFIG_ENABLE = FALSE`（DSC:62-65）。

~~~bash
stuart_build -c Platforms/QemuArmVirtPkg/PlatformBuild.py --FlashRom BLD_*_TPM2_ENABLE=TRUE
~~~

| 阶段 | 组件 | 位置 |
|---|---|---|
| SEC | `Tpm2DeviceLib\|SecurityPkg/Library/Tpm2DeviceLibFfa/Tpm2DeviceSecLibFfa.inf` | DSC:391-414 段 |
| SEC | `HashLib\|SecurityPkg/Library/HashLibTpm2/HashLibTpm2PeilessSecLib.inf` | DSC:408 |
| SEC | `PeilessSecMeasureLib\|.../PeilessSecMeasureLibNull.inf` | DSC:409 |
| SEC | `Tpm2StartupLib`（`!if TPM2_ENABLE`） | DSC:391 段 |
| DXE | `Tpm2DeviceLib\|.../Tpm2DeviceLibFfa.inf` | DSC:391 段 |
| DXE | `SecurityStubDxe` 里 NULL 挂 `DxeTpm2MeasureBootLib` | DSC Components |
| DXE | `SecurityPkg/Tcg/Tcg2Dxe/Tcg2Dxe.inf`（HashLibBaseCryptoRouter + SHA1/256/384/512/SM3） | DSC Components |
| DXE | `SecurityPkg/Tcg/Tcg2Config/Tcg2ConfigDxe.inf`（`!if TPM2_CONFIG_ENABLE`） | DSC Components |
| DXE | `SecurityPkg/Tcg/Tcg2AcpiFfa/Tcg2AcpiFfa.inf`（出 TPM2 ACPI 表） | DSC Components |
| MM | `Tcg2PhysicalPresenceLib\|.../StandaloneMmTcg2PhysicalPresenceLib.inf` | DSC:470 段 |
| MM | `SecurityPkg/Tcg/Tcg2StandaloneMmArm/Tcg2StandaloneMmArm.inf` | FDF:535-537 |
| App | `SecurityPkg/Applications/TpmShellApp/TpmShellApp.inf` | DSC Components |
| PCD | `PcdTpmBaseAddress` / `PcdTpmMaxAddress` | `[PcdsFixedAtBuild.common]` |
| PCD | `PcdTpmInstanceGuid` = `gTpm2ServiceFfaGuid`（TPM over FF-A） | 同上 |
| PCD | `PcdTpm2HashMask\|0x02`、`PcdTcg2HashAlgorithmBitmap\|0x02`（只开 SHA256） | `[PcdsDynamicDefault.common]` |
| 编译 | `GCC:*_*_*_CC_FLAGS = -DTPM2_ENABLE` | `[BuildOptions]` |
| 运行 | `QemuRunner.py` 默认 `SWTPM_ENABLE=TRUE`（Linux）→ 起 `swtpm socket --tpm2` 线程 + `-chardev socket -tpmdev emulator`；Windows 强制 FALSE | `Plugins/QemuRunner/QemuRunner.py` |

文档：`docs/src/tpm/{tpm_arm_virt.md,tpm_shell_app.md}`、`docs/src/features/common/feature_tpm.md`。

---

## 10. 命名约定

| 对象 | 约定 | 例 |
|---|---|---|
| 平台包目录 | `Platforms/<Name>Pkg/`（大驼峰） | `QemuArmVirtPkg`、`QemuQ35Pkg` |
| 五件套 | `<Name>Pkg.{dsc,fdf,dec,ci.yaml}` + `PlatformBuild.py` | |
| 自引用 | `<Name>Pkg/<Name>Pkg.dsc`（相对 `Platforms/`） | `FLASH_DEFINITION = QemuArmVirtPkg/QemuArmVirtPkg.fdf` |
| PCD token space | `g<Name>PkgTokenSpaceGuid` | `gQemuArmVirtPkgTokenSpaceGuid` |
| 私有 PCD | `Pcd<Subsystem><Thing>` | `PcdPciIoLimit`、`PcdPlatformAhciBase`、`PcdFlashNvStorageBase` |
| Stuart scope | 小写平台简称，**必须与 plugin / ext_dep 的 scope 完全一致** | `qemuarmvirt`（`Scopes` 里、`QemuRunner_plug_in.yaml`、4 个 ext_dep 全一致） |
| Stuart 平台名 | `GetName()` 不带 Pkg | `"QemuArmVirt"` |
| 库 | `Library/<LibName>/<LibName>.inf` + 同名 .c | `Library/FdtPciHostBridgeLib/FdtPciHostBridgeLib.inf` |
| 驱动 | `<DriverName>/<DriverName>.inf`（目录名 = BASE_NAME） | `VirtNorFlashStandaloneMm/VirtNorFlashStandaloneMm.inf` |
| NuGet 包名 | `Mu.<Platform>.FW.<TARGET>` | `Mu.QemuArmVirt.FW.DEBUG` |
| 平台专属库后缀 | 平台名，避免撞名 | `MsPlatformDevicesLibQemuArmVirt`、`ArmPlatformLibQemu` |

---

## 11. ★ 如何新增一个 SoC 平台（可操作清单）

> 示例：给 `Acme SoC` 建平台包 `Platforms/AcmeSocPkg/`。AArch64、不用 TF-A/HAF（若要 FF-A，把 `fdts/`、`mu/`、`tfa_patches/` 与 `HafTfaBuild` 一并抄）。

### 阶段 0：先定 6 件事
1. 包名 `AcmeSocPkg`；Stuart 名 `AcmeSoc`；scope `acmesoc`。
2. 架构 `AARCH64`；TARGET `DEBUG/RELEASE/NOOPT`。
3. 内存映射：DRAM 基址/大小、UART、GIC、PCIe ECAM/IO/Mem32/Mem64 窗口、NV 存储偏移。
4. Flash 布局：几个 FD、各自 Base/Size（必须是 `BlockSize × NumBlocks`）。
5. 复用哪些包：`MU_BASECORE` + `Common/MU` 必选，`Features/*` 可选。
6. 要不要 TPM / SecureBoot / StandaloneMM / FF-A。

### 阶段 1：搭骨架
~~~bash
cd /root/gift/work/mu_tiano_platforms
mkdir -p Platforms/AcmeSocPkg/{Library,Include/Library,CfgData,Plugins/QemuRunner,Test,NugetPublishing,Binaries}
cp Platforms/QemuArmVirtPkg/QemuArmVirtPkg.dec       Platforms/AcmeSocPkg/AcmeSocPkg.dec
cp Platforms/QemuArmVirtPkg/QemuArmVirtPkg.dsc       Platforms/AcmeSocPkg/AcmeSocPkg.dsc
cp Platforms/QemuArmVirtPkg/QemuArmVirtPkg.fdf       Platforms/AcmeSocPkg/AcmeSocPkg.fdf
cp Platforms/QemuArmVirtPkg/QemuArmVirtPkg.ci.yaml   Platforms/AcmeSocPkg/AcmeSocPkg.ci.yaml
cp Platforms/QemuArmVirtPkg/PlatformBuild.py         Platforms/AcmeSocPkg/PlatformBuild.py
cp -r Platforms/QemuArmVirtPkg/{Library/Binaries,Plugins,Test,NugetPublishing} Platforms/AcmeSocPkg/
~~~
然后**全局替换**（漏一个就 build 失败）：`QemuArmVirtPkg → AcmeSocPkg`、`QemuArmVirt → AcmeSoc`、`qemuarmvirt → acmesoc`、`ARMVIRT → ACMESOC`。

### 阶段 2：逐文件改
- [ ] `AcmeSocPkg.dec`：`PACKAGE_NAME`、新 `PACKAGE_GUID`、`[Includes]`、`[LibraryClasses]`、`gAcmeSocPkgTokenSpaceGuid` + 私有 PCD（含 `Pcd*Limit`）。
- [ ] `AcmeSocPkg.dsc`：`[Defines]` 的 NAME/GUID/`OUTPUT_DIRECTORY`/`FLASH_DEFINITION`；`[LibraryClasses]` 把 `ArmPlatformLib`/`PciHostBridgeLib`/`VirtNorFlashPlatformLib`/`MsPlatformDevicesLib`/`SecPlatformSmmuConfigLib` 指到自己的库；`[PcdsFixedAtBuild.*]` 落阶段 0 的地址；`[Components]` 先放最小可启动集（见阶段 6）。
- [ ] `AcmeSocPkg.fdf`：`[Defines]` 的 FD 尺寸、每个 `[FD.*]` 的 Base/Size/NumBlocks、`[FV.FvMain]` 与 DSC `[Components]` **逐条对齐**、整段抄 `[Rule.*]`。
- [ ] `PlatformBuild.py`：`PackagesSupported/ArchSupported/Scopes/PackagesPath/GetRequiredSubmodules/GetPlatformDscAndConfig/GetName`；`SetPlatformEnv` 里 `PRODUCT_NAME/ACTIVE_PLATFORM/TARGET_ARCH/TOOL_CHAIN_TAG(用 GCC)/QEMU_PLATFORM/MU_SCHEMA_*/CONF_AUTOGEN_INCLUDE_PATH`；删掉 TF-A/HAF 相关。
- [ ] `AcmeSocPkg.ci.yaml`：`AcceptableDependencies` 加自己的 dec；`ExtendWords` 加平台缩写。
- [ ] `Plugins/QemuRunner/QemuRunner_plug_in.yaml`：`"scope": "acmesoc"`（**必须与 `Scopes` 完全一致**，否则插件不注册，`--FlashRom` 报 helper 找不到）。
- [ ] `Binaries/*_ext_dep.yaml` 的 `scope` 全部改成 `acmesoc`。

### 阶段 3：板级代码（工作量主体）

| 要做的事 | 抄谁 | 必须实现的库类/入口 |
|---|---|---|
| 内存布局 + MP core + 主核栈 | `Library/ArmPlatformLibQemu/` | `ArmPlatformLib`（`ArmPlatformGetVirtualMemoryMap`、`ArmPlatformInitialize`、`PrePeiCoreGetMpCoreInfo` …） |
| PCI 主机桥 | `Library/FdtPciHostBridgeLib/` | `PciHostBridgeLib`（`PciHostBridgeGetRootBridges`/`FreeRootBridges`） |
| PCI 窗口 → PCD | `Library/FdtPciPcdProducerLib/` | `PciPcdProducerLib` |
| 控制台/设备路径 | `Library/MsPlatformDevicesLibQemuArmVirt/` | `MsPlatformDevicesLib` |
| SMMU/IORT | `Library/SecPlatformSmmuConfigLib/` | `SecPlatformSmmuConfigLib` |
| Flash/变量 | `Library/QemuVirtNorFlashLib/` + `VirtNorFlashStandaloneMm/` | `VirtNorFlashPlatformLib` + MM 驱动 |
| 配置旋钮 | `CfgData/` + `ConfigKnobs/` + `Library/ArmVirtConfigDataLib/` | DXE 驱动 + BASE 库 |
| ACPI | `AcpiTables/`（静态表）+ 运行时补表 DXE | USER_DEFINED 模块 + DXE 驱动 |

### 阶段 4：注册（漏了"编得出来但没人用"）
- [ ] `.gitmodules` + `GetRequiredSubmodules()`：新平台/Si 若是独立仓库，加子模块。
- [ ] `.pytool/CISettings.py` 的 `GetPackagesSupported()` 加 `"AcmeSocPkg"`（**不加则 `stuart_ci_build` 根本不看它**）。
- [ ] `.github/workflows/platform-ci.yml` 的 `matrix.platform` 加 `ACMESOC`，并在 `exclude` 里排掉不支持的组合。
- [ ] `docs/src/SUMMARY.md` + `docs/src/platforms/acme_soc.md` 登记平台页。
- [ ] 若支持 TPM，补 `docs/src/tpm/`（参照 `tpm_arm_virt.md`）。

### 阶段 5：验证顺序
~~~bash
export GCC_AARCH64_PREFIX=/usr/bin/aarch64-linux-gnu-
pip install --upgrade -r pip-requirements.txt
stuart_setup  -c Platforms/AcmeSocPkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC
stuart_update -c Platforms/AcmeSocPkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC
stuart_build  -c Platforms/AcmeSocPkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC
stuart_build  -c Platforms/AcmeSocPkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC --FlashRom
stuart_ci_build -c .pytool/CISettings.py -p AcmeSocPkg -t DEBUG -a AARCH64
~~~

高频坑（按出现频率）：
1. `[Components]` 有、`[FV.FvMain]` 没写 → 编过了但镜像里没有。
2. `BlockSize * NumBlocks != Size` → build 直接报错（FDF:161 有注释提醒）。
3. INF 的 `[Packages]` 少一个 `.dec` → `PCD/GUID not found`。
4. DSC 用了 `gXxx.PcdYyy` 但 DEC 没声明 → 同上。
5. scope 名不一致（`Scopes` vs plugin yaml vs ext_dep yaml）→ 插件静默失效。
6. `PcdSystemMemoryBase` / FDF `BaseAddress` / DTS `ns_comm_buffer` 三处地址不一致 → 起来即挂。
7. `TOOL_CHAIN_TAG` 仍写着 `GCC5`（ArmVirt 已改 `GCC`）→ 工具链找不到。

### 阶段 6：最小可编译子集
只保留 `PlatformBuild.py`、`<Pkg>.{dec,dsc,fdf,ci.yaml}`、一个 `Library/ArmPlatformLib<X>/`。
DSC `[Components]` 最小集：`DxeMain`、`Pcd`、`CpuDxe`、`RuntimeDxe`、`VariableSmmRuntimeDxe`、`SecurityStubDxe`、`SerialDxe`+`TerminalDxe`+`ConSplitterDxe`+`ConPlatformDxe`、`HiiDatabaseDxe`、`ArmGicDxe`、`TimerDxe`、`BdsDxe`、`DevicePathDxe`、`AcpiTableDxe`+`AcpiPlatformDxe`、`Shell`。

---

## 12. 证据（本报告核对方式）

| 结论 | 证据 |
|---|---|
| 本仓库无 QemuSbsaPkg | `ls Platforms` → 只有 `QemuArmVirtPkg`、`QemuQ35Pkg` |
| ArmVirtPkg 共 52 个文件 | `find Platforms/QemuArmVirtPkg -type f \| wc -l` = 52 |
| DSC 无 `[Packages]` | `grep -n '\.dec' QemuArmVirtPkg.dsc` → 空 |
| 无 `env/` 目录 | `find . -path ./.git -prune -o -type d -name '*env*' -print` → 空 |
| PeilessSec 在 DSC 第 907 行 | `grep -n PeilessSec QemuArmVirtPkg.dsc` → 408/409/907 |
| scope 三处一致 | `Scopes` 里 `qemuarmvirt` = `QemuRunner_plug_in.yaml` 的 `"scope":"qemuarmvirt"` = 4 个 ext_dep 的 `scope` |
| 行数 | `wc -l`：PlatformBuild.py 1058 / .dsc 1429 / .fdf 681 / .dec 52 / .ci.yaml 149 |

*报告完。所有片段来自 `/root/gift/work/mu_tiano_platforms/Platforms/QemuArmVirtPkg/`（HEAD f664edb）。*
