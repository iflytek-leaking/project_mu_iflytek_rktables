# 构建主机评估（本机实测）

## 本机实测结果

| 项 | 值 |
|---|---|
| 架构 | aarch64 |
| python3 | 3.12.3 ✅ |
| pip3 | ✅ |
| gcc | ✅（native） |
| aarch64-linux-gnu-gcc | ✅ 可用 |
| mono | ❌ 缺失 |
| dotnet | ❌ 缺失 |
| clang | ❌ 缺失 |
| docker / podman | ❌ 都缺失 |

## 结论

**本机不能构建本仓库，也不能跑容器。** 原因有两层：

1. **没有容器运行时**（docker/podman 都没装）→ `ci/build.sh` 在本机跑不了；
2. **MU 的 stuart 依赖 NuGet**，而 NuGet 需要 mono 或 dotnet，两者都缺失。

因此本轮**不做任何构建尝试**（这也是用户明确要求：只建仓库、静态产出）。

## 构建应在哪里做

任选其一：

### 方案 A：x86_64 Linux 机器（推荐）

```bash
# 依赖
sudo apt install -y build-essential git python3 python3-venv \
     uuid-dev nasm acpica-tools bison flex \
     gcc-aarch64-linux-gnu device-tree-compiler mono-devel

python3 -m venv ~/mu-venv && source ~/mu-venv/bin/activate
pip install edk2-pytool-library edk2-pytool-extensions

# 依赖仓库（与 mu-rk3588 同级）
git clone --depth 1 -b release/202608 https://github.com/microsoft/mu_basecore.git
git clone --depth 1 -b release/202608 https://github.com/microsoft/mu_plus.git

export PACKAGES_PATH=$PWD/mu-rk3588:$PWD/mu_basecore:$PWD/mu_plus
stuart_setup  -c mu-rk3588/Platforms/Rk3588Pkg/PlatformBuild.py
stuart_update -c mu-rk3588/Platforms/Rk3588Pkg/PlatformBuild.py
stuart_build  -c mu-rk3588/Platforms/Rk3588Pkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC5
```

### 方案 B：本机补装 docker 后跑 `ci/build.sh`

需要先具备 x86_64 内核或 QEMU 模拟；本机是 aarch64，即使装了 docker，
`ubuntu:24.04` 也是 arm64 镜像，**不能**用于 x86 工具链。
若走这条路，必须用 `--platform linux/amd64` + binfmt（会很慢）。

## 已知的构建期坑（待验证）

1. `Silicon/Rockchip/Rockchip.dsc.inc` 引用了 edk2-platforms 的模块（DesignWare、AMD GOP、Realtek UNDI、Ext4Pkg、X86Emulator）→ 见 `docs/PORTING.md` 的"外部仓库依赖"一节，**必须先裁剪或补依赖**。
2. `RockchipPkg.dec` 的 `[Includes]` 引用了 `devicetree/mainline/upstream/include`（edk2-rk3588 的子模块）→ 必须补上或删引用。
3. MU 的 `PcBdsPkg` / `MsGraphicsPkg` 需要额外的 PCD 配置，DSC 里尚未接入。

