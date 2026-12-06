# Project Mu 构建主机 — 补充报告（aarch64）

> 本文件是 `/root/gift/mu-rk3588/docs/BUILD_HOST.md` 的**补充**，不重复其中的环境实测表与"不能构建"的总体结论。
> 这里只回答两个在本轮查证中新得到、且会改变行动方案的问题：
> **(A) BaseTools 本身是否有 x86 硬绑定；(B) stuart 的确切 NuGet 依赖在 aarch64 上到底能不能满足。**
>
> 查证方式：GitHub API / raw.githubusercontent.com / 实际下载并解包 NuGet 包，**未克隆任何大仓库**。
> 复查时间基准：mu_basecore `release/202608`，mu_tiano_platforms `main`。

---

## 0. 结论摘要

| 问题 | 结论 |
|---|---|
| BaseTools 能否在 aarch64 原生构建 | **能**。宿主工具是纯 C/C++，`HOST_ARCH=AARCH64` 是一等公民，不需要任何 x86 汇编或 32/64 位寄存器假设 |
| stuart 的 NuGet 依赖是否卡架构 | **不卡**。三个 ext dep 的 payload 全都有 aarch64 原生二进制（已实测执行） |
| 那本机到底差什么 | **只差 mono**（NuGet 客户端）。这不是架构限制，是缺包 |
| 本机能否直接构建 | 原报告结论仍成立：**当前不能**，但原因是"缺 3 个 apt 包 + 无容器运行时"，**不是"aarch64 不被支持"** |
| 容器方案 | 本机无 docker/podman，**本轮无法执行**；镜像已确认为 `ghcr.io/microsoft/mu_devops/ubuntu-24-dev:latest` |

**一句话**：aarch64 是 Project Mu 的受支持宿主架构；本机的阻塞点是可修复的软件缺失，而非架构不兼容。

---

## 1. 证据 A：BaseTools 宿主工具无 x86 硬绑定

### A.1 源码清单（实测，GitHub trees API）

`BaseTools/Source/C` 全树（tree sha `69a7b95e552d0bcde236e6f775110d9e68dece57`，`release/202608`）：

- 文件总数 **296**
- `.c` **83** 个，`.cpp` **11** 个，`.h` **114** 个
- `.asm` / `.nasm` / `.S` 文件：**0 个**

即：宿主侧工具（GenFw、GenFfs、GenFv、GenSec、GenCrc32、VfrCompile、VolInfo、DevicePath、EfiRom、GenStm、Brotli/Lzma/TianoCompress）**不含任何汇编源文件**。x86 汇编只存在于**目标代码**（`MdePkg/Library/BaseLib/Ia32|X64/*.asm` 这类），与"用什么机器编译"无关。

### A.2 构建系统显式支持 AARCH64 宿主

`BaseTools/Source/C/Makefiles/header.makefile`：

```make
ifeq ($(HOST_ARCH), IA32)
ARCH_INCLUDE = -I $(EDK2_PATH)/MdePkg/Include/Ia32/
else ifeq ($(HOST_ARCH), X64)
ARCH_INCLUDE = -I $(EDK2_PATH)/MdePkg/Include/X64/
else ifeq ($(HOST_ARCH), AARCH64)
ARCH_INCLUDE = -I $(EDK2_PATH)/MdePkg/Include/AArch64/
else ifeq ($(HOST_ARCH), RISCV64)
...
```

宿主架构探测 `BaseTools/Source/C/Makefiles/GnuMakeUtils.py`：

```python
elif 'aarch64' in uname_m or 'arm64' in uname_m:
    host_arch = ARCH_AARCH64
```

→ 本机 `uname -m` = `aarch64`，会被正确识别。

- <https://raw.githubusercontent.com/microsoft/mu_basecore/release/202608/BaseTools/Source/C/Makefiles/header.makefile>
- <https://raw.githubusercontent.com/microsoft/mu_basecore/release/202608/BaseTools/Source/C/Makefiles/GnuMakeUtils.py>
- <https://raw.githubusercontent.com/microsoft/mu_basecore/release/202608/BaseTools/Source/C/GNUmakefile>

### A.3 目标工具链侧：GCC AARCH64 段只依赖环境变量前缀

`BaseTools/Conf/tools_def.template`（1624 行）中：

```
*_GCC_AARCH64_CC_PATH   = ENV(GCC_AARCH64_PREFIX)gcc
*_GCC_AARCH64_RC_PATH   = ENV(GCC_AARCH64_PREFIX)objcopy
*_GCC_AARCH64_SLINK_PATH= ENV(GCC_AARCH64_PREFIX)gcc-ar
```

→ **原生 aarch64 宿主只需 `GCC_AARCH64_PREFIX=/usr/bin/`**，拼出 `/usr/bin/gcc`、`/usr/bin/objcopy`、`/usr/bin/gcc-ar`，三者本机均已存在。

注意一个容易踩的点：如果想沿用老式的 `GCC5_AARCH64_PREFIX`，本机**也确实装了交叉编译器** `/usr/bin/aarch64-linux-gnu-gcc`，所以 `GCC5_AARCH64_PREFIX=/usr/bin/aarch64-linux-gnu-` 同样可用（老路径照样能活）。两种写法择一即可，不要混用（`TOOL_CHAIN_TAG` 与 `*_PREFIX` 变量名必须配对：`GCC`↔`GCC_AARCH64_PREFIX`，`GCC5`↔`GCC5_AARCH64_PREFIX`）。

### A.4 官方本身就在 aarch64 宿主上跑 CI

`mu_tiano_platforms/.azurepipelines/Ubuntu-GCC5.yml` 与 `Platform-Build-GCC5.yml` 的 build matrix 含：

```yaml
TARGET_ARMVIRT_ARM:
  Pkgs: 'QemuArmVirtPkg'
  ArchList: AARCH64
  SelfHostAgent: true        # ← 自托管 ARM 代理
TARGET_Q35_ARM:
  Pkgs: 'QemuQ35Pkg'
  ArchList: IA32,X64
  SelfHostAgent: true        # ← 在 ARM 主机上交叉编译 x86 目标
```

`Platform-Build-GCC5.yml` 里 `BuildExtraTag` 写作 `ON_AARCH64` / `X64_ON_ARM`。
**即"在 aarch64 上构建"是 MU 官方 CI 的正式覆盖项**，不是野路子。

- <https://raw.githubusercontent.com/microsoft/mu_tiano_platforms/main/.azurepipelines/Ubuntu-GCC5.yml>
- <https://raw.githubusercontent.com/microsoft/mu_tiano_platforms/main/.azurepipelines/Platform-Build-GCC5.yml>

不过要注意：这些 job 都跑在容器里（`container_build: true`，镜像 `ghcr.io/microsoft/mu_devops/ubuntu-24-dev:latest`）。**这也是原报告"容器路线"的镜像依据**（`mu_tiano_platforms/.devcontainer/devcontainer.json` 用的是同一个镜像）。

---

## 2. 证据 B：stuart 的确切 NuGet 依赖（已下载解包实测）

MU 的 ext dep 全部走 `BaseTools/Bin/*_ext_dep.yaml` 声明，均由 `stuart_update` 解析。本轮的三个包**全部实际下载、解包、鉴定 ELF 架构**：

| ext dep id | 包名 | 来源 feed | 版本 | 包内 aarch64 目录 | 实测结果 |
|---|---|---|---|---|---|
| `edk-tools-bin` | `Mu-Basetools` | GitHub release tar | `v2026080000.0.12` | `basetools/Linux-ARM-64/` | ✅ `GenFw` = ELF64 **AARCH64** (e_machine 183) |
| `iasl-ci-1` | `edk2-acpica-iasl` | `pkgs.dev.azure.com/projectmu/acpica/_packaging/mu_iasl` | `20230628.0.1` | 无 `Linux-ARM-64`，但有 `Linux-ARM/` | ✅ 该文件是 ELF64 **AARCH64**，**本机实际执行成功**：`IASL version 20230628.0.1` |
| `nasm-1` | `mu_nasm` | `pkgs.dev.azure.com/projectmu/mu/_packaging/Basetools-Binary` | `20016.1.1` | `mu_nasm/Linux-ARM-64/` | ✅ `nasm`/`ndisasm` = ELF64 **AARCH64** (e_machine 183) |

声明文件原文：

```json
{ "id": "edk-tools-bin", "type": "web", "name": "Mu-Basetools",
  "source": "https://github.com/microsoft/mu_basecore/releases/download/v2026080000.0.12/basetools-v2026080000.0.12.tar.gz",
  "internal_path": "/basetools/", "flags": ["set_shell_var","set_path","host_specific"] }

{ "id": "iasl-ci-1", "type": "nuget", "name": "edk2-acpica-iasl",
  "source": "https://pkgs.dev.azure.com/projectmu/acpica/_packaging/mu_iasl/nuget/v3/index.json",
  "version": "20230628.0.1", "flags": ["set_path","host_specific"] }

{ "id": "nasm-1", "type": "nuget", "name": "mu_nasm", "version": "20016.1.1",
  "source": "https://pkgs.dev.azure.com/projectmu/mu/_packaging/Basetools-Binary/nuget/v3/index.json",
  "flags": ["set_path","host_specific"] }
```

### 2.1 宿主目录匹配逻辑（为什么 `Linux-ARM` 能被 aarch64 命中）

`edk2-pytool-extensions` 的 `ExternalDependency.compute_published_path()`（wheel 源码 `edk2toolext/environment/external_dependency.py:80-115`）：

```python
acceptable_names.append("-".join((host.os, host.arch, host.bit)))  # Linux-ARM-64
acceptable_names.append("-".join((host.os, host.arch)))            # Linux-ARM  ← iasl 命中这里
acceptable_names.append("-".join((host.os, host.bit)))             # Linux-64
acceptable_names.append("-".join((host.arch, host.bit)))           # ARM-64
acceptable_names.append(host.os)                                   # Linux
acceptable_names.append(host.arch)                                 # ARM
acceptable_names.append(host.bit)                                  # 64
```

而 `GetHostInfo()`（`edk2toollib/utility_functions.py`）在 `platform.uname().machine == "aarch64"` 时判定 `arch="ARM", bit="64"` → `Host(os="Linux", arch="ARM", bit="64")`。

**所以 iasl 包虽然没有 `Linux-ARM-64` 目录，仍会回退匹配到 `Linux-ARM`，而该目录里放的确实是 aarch64 ELF —— 本机已实测可执行。** 这是一个容易误判为"不支持 ARM"的假坑，实际是通的。

---

## 3. 证据 C：唯一硬阻塞 = mono（而非架构）

`edk2_pytool_extensions-0.31.1` 的 `edk2toolext/environment/extdeptypes/nuget_dependency.py:66-79`：

```python
if GetHostInfo().os != "Windows":
    if shutil.which("mono") is None:
        logging.error("Mono is required to run NuGet on non-Windows platforms but was not found on the PATH. ...")
        raise RuntimeError("Mono is required to run NuGet but was not found. ...")
    cmd += ["mono"]
nuget_path = os.getenv("NUGET_PATH") ... DownloadNuget(...)
cmd += [nuget_path]      # → mono /path/NuGet.exe
```

关键点：**它跑的是 `NuGet.exe`（.NET Framework 版），在 POSIX 上必须由 mono 托管**。也就是说：

- 即使三个 ext dep 的**载荷**全是 aarch64 原生二进制（已证明）；
- `stuart_update` 仍会在**客户端**这一步直接 `RuntimeError` 退出。

这与 `mu_tiano_platforms/docs/src/building/building.md` 的说明一致：

> "On most Linux distros this requires an extra step for mono and nuget support."
> <https://github.com/tianocore/edk2-pytool-extensions/blob/master/docs/usability/using_extdep.md#a-note-on-nuget-on-linux>

### 3.1 修复代价（本机 apt 实测候选版本）

```bash
mono-runtime              6.8.0.105+dfsg-3.6ubuntu2   # 必需
mono-devel                6.8.0.105+dfsg-3.6ubuntu2   # 可选（编译型工具用）
ca-certificates-mono      6.8.0.105+dfsg-3.6ubuntu2   # 官方文档点名要求
acpica-tools              20230628-1                  # iasl（版本与 nuget 包一致）
binutils                  2.42-4ubuntu2.11
```

**结论：本机"不能构建"是可以解除的，且只差 `mono-runtime` + `ca-certificates-mono` + `acpica-tools` 三个包。**

### 3.2 一个易漏的 scope 细节

`iasl_ext_dep.yaml` 的 `"scope": "cibuild"`，注释原文：

> "This is only downloaded for scope cibuild thus should have no impact on the asl compiler used by any given platform to build."

**含义：日常 `stuart_build` 并不会注入这个 iasl，ACPI 编译走宿主的 `iasl`。** 所以宿主机必须自己装 `acpica-tools`（或平台显式指定 `ASL_PATH`）。只装 mono 而不装 iasl，会在 ACPI 模块处报 "iasl not found"，且报错点离根因很远——这是实际操作中最常见的连带坑。

---

## 4. 可复制粘贴的方案

### 方案 A：本机原地方案（aarch64 原生，无需容器）

本机无 docker/podman，此方案是当前**唯一可执行**路径。

```bash
# 1) 补齐宿主依赖（root 权限）
apt-get update
apt-get install -y --no-install-recommends \
    mono-runtime ca-certificates-mono \
    acpica-tools device-tree-compiler \
    build-essential uuid-dev bison flex python3-venv git curl

# 2) 验证 mono / iasl 就位
mono --version | head -2
iasl -v | head -3

# 3) Python 环境（本机为 Python 3.12.3；pytool 要求 >=3.10，满足）
python3 -m venv ~/mu-venv
source ~/mu-venv/bin/activate
pip install --upgrade pip
pip install --upgrade -r pip-requirements.txt   # 在 mu_tiano_platforms 根目录执行

# 4) 关键环境变量：原生 aarch64 用空前缀（绝对路径 /usr/bin/）
export GCC_AARCH64_PREFIX=/usr/bin/
#   若沿用老 toolchain tag：export GCC5_AARCH64_PREFIX=/usr/bin/aarch64-linux-gnu-

# 5) 构建 QemuArmVirtPkg（纯 aarch64 目标，最贴合本机）
export WORKSPACE=$(pwd)
stuart_setup  -c Platforms/QemuArmVirtPkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC
stuart_update -c Platforms/QemuArmVirtPkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC
stuart_build  -c Platforms/QemuArmVirtPkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC
```

产物：`Build/QemuArmVirtPkg/DEBUG_GCC/FV/QEMU_EFI.fd`（CI 也以此为 artifact）。

**验收判据**（出现任一即说明还没通）：
- `stuart_update` 报 `Mono is required to run NuGet` → 步骤 1 的 mono 没装上 / 不在 PATH；
- 构建期报 `iasl not found` / `ASL compiler` → 步骤 1 的 `acpica-tools` 缺失（见 §3.2）；
- 报 `Bad HOST_ARCH` → `HOST_ARCH` 被外部污染，`unset HOST_ARCH` 后重试。

### 方案 B：容器方案（本机暂不可用，留档）

```bash
# 必须先把 docker 或 podman 装上，否则本条无法执行（本机两者皆无）
docker run --rm -it \
  -v "$PWD":/work -w /work \
  -v ~/.cache/pip:/root/.cache/pip \
  ghcr.io/microsoft/mu_devops/ubuntu-24-dev:latest \
  bash -lc 'pip install --upgrade -r pip-requirements.txt && \
            export GCC_AARCH64_PREFIX=/usr/bin/ && \
            stuart_setup  -c Platforms/QemuArmVirtPkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC && \
            stuart_build  -c Platforms/QemuArmVirtPkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC'
```

镜像依据：`.devcontainer/devcontainer.json` → `"image": "ghcr.io/microsoft/mu_devops/ubuntu-24-dev:latest"`；
CI 侧 `Platform-Build-GCC5.yml` → `image: ghcr.io/microsoft/mu_devops/ubuntu-24-dev:latest`（测试镜像为 `ubuntu-24-test`）。
该镜像是 x86_64 的；在 aarch64 上需要 `--platform` + qemu binfmt 或自建，**成本高于方案 A**，不推荐。

---

## 5. edk2-rk3588 的额外坑

**诚实标注**：本轮按"不克隆大仓库"的约束，只查证了 MU 上游（mu_basecore / mu_tiano_platforms）。下面把结论分成两类，未验证项给出自查命令，不臆断。

### 5.1 已由本机实测确证

| 坑 | 证据 | 处理 |
|---|---|---|
| `dtc` 缺失 | `command -v dtc` → MISSING | `apt-get install device-tree-compiler`。TFA/Hafnium 与 DTB 打包链路需要 |
| 前缀变量必须与 `TOOL_CHAIN_TAG` 配对 | tools_def 中 `GCC`→`GCC_AARCH64_PREFIX`、`GCC5`→`GCC5_AARCH64_PREFIX` | 用 `GCC` 却导出 `GCC5_AARCH64_PREFIX`，会拼出裸 `gcc` 命令并可能误用宿主 gcc，症状是目标架构错误而非报错 |
| iasl 版本需对齐 20230628 | Mu 的 nuget 包与 `acpica-tools` 候选版本均为 20230628 | 若发行版 iasl 更老/更新，ASL 语法差异会导致 ACPI 表编译失败 |
| 本机已有 `aarch64-linux-gnu-gcc` | `/usr/bin/aarch64-linux-gnu-gcc` 存在 | 老式 `GCC5_AARCH64_PREFIX=/usr/bin/aarch64-linux-gnu-` 亦可，无需强改原生前缀 |

### 5.2 未验证、需在 rk3588 仓库内自查（给出可执行命令）

```bash
cd /root/gift/edk2-rk3588

# (a) 是否硬编码 x86_64 宿主 / -m64
grep -rnE -- "-m64|HOST_ARCH *(=|:)= *(X64|x86_64)|x86_64-linux" --include=*.py --include=*.sh --include=*.makefile --include=GNUmakefile .

# (b) 是否自带预编译 Bin/ 二进制（vendor 常见做法，通常是 x86_64 ELF）
find BaseTools/Bin -type f -exec file {} + 2>/dev/null | grep -i elf

# (c) 是否钉死 GCC5 且依赖交叉前缀
grep -rnE "GCC5?_AARCH64_PREFIX|TOOL_CHAIN_TAG *=" --include=*.py --include=*.sh --include=*.txt .

# (d) 是否绕过 stuart、直接调 build（则 §3 的 mono 结论仍适用，因为 build 也走 BaseTools）
ls -la Build/ 2>/dev/null; grep -rn "stuart_" --include=*.sh --include=*.md .
```

判读规则：
- (b) 若 `BaseTools/Bin` 下有 **x86_64 ELF** 预编译工具（`e_machine=62`），则这些工具在 aarch64 上**必然**无法执行，这是一类**独立于 mono** 的硬坑，只能替换为源码编译或 aarch64 版本；
- (a) 若命中 `-m64`，说明脚本假设 64 位 x86 宿主，需要改成 `-mabi=lp64` 或直接删除（对 aarch64 目标无意义）。

---

## 6. 参考链接汇总

- BaseTools C 工具清单 / 宿主架构：<https://raw.githubusercontent.com/microsoft/mu_basecore/release/202608/BaseTools/Source/C/GNUmakefile>
- 宿主架构分支：<https://raw.githubusercontent.com/microsoft/mu_basecore/release/202608/BaseTools/Source/C/Makefiles/header.makefile>
- 宿主架构探测：<https://raw.githubusercontent.com/microsoft/mu_basecore/release/202608/BaseTools/Source/C/Makefiles/GnuMakeUtils.py>
- 目标工具链定义：<https://raw.githubusercontent.com/microsoft/mu_basecore/release/202608/BaseTools/Conf/tools_def.template>
- ext dep 声明：<https://github.com/microsoft/mu_basecore/tree/release/202608/BaseTools/Bin>
- 构建文档：<https://github.com/microsoft/mu_tiano_platforms/blob/main/docs/src/building/building.md>
- CI（aarch64 自托管）：<https://github.com/microsoft/mu_tiano_platforms/blob/main/.azurepipelines/Platform-Build-GCC5.yml>
- 官方镜像：<https://github.com/microsoft/mu_tiano_platforms/blob/main/.devcontainer/devcontainer.json>
- NuGet/mono 说明：<https://github.com/tianocore/edk2-pytool-extensions/blob/master/docs/usability/using_extdep.md#a-note-on-nuget-on-linux>
