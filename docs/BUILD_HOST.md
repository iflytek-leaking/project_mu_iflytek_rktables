# 构建主机评估（已修正）

## 本机实测

| 项 | 值 |
|---|---|
| 架构 | **aarch64 / arm64** |
| python3 | 3.12.3 ✅ |
| pip3 | ✅ |
| gcc / aarch64-linux-gnu-gcc | ✅ |
| mono | ❌ 缺失 |
| dotnet | ❌ 缺失 |
| clang | ❌ 缺失 |
| docker / podman | ❌ 都缺失 |
| dtc（device-tree-compiler） | ❌ 缺失 |

apt 源里可装（已验证候选版本）：

| 包 | 候选版本 |
|---|---|
| `mono-runtime` | 6.8.0.105+dfsg-3.6ubuntu2 |
| `ca-certificates-mono` | 6.8.0.105+dfsg-3.6ubuntu2 |
| `acpica-tools` | 20230628-1 |
| `device-tree-compiler` | 1.7.0-2build1 |

## 结论（修正前一版）

**aarch64 不是障碍。** 子智能体实测：

- `mu_basecore` 的 `BaseTools/Source/C` 共 296 个文件，`.asm/.S/.nasm` **0 个**；`header.makefile` 有 `HOST_ARCH=AARCH64` 分支
- MU 官方 CI 本身就有 `ON_AARCH64` 任务（跑在容器里，但证明架构受支持）
- NuGet 拉下来的工具链 payload 全是 aarch64 原生：
  `Mu-Basetools` → `basetools/Linux-ARM-64`（GenFw 是 ELF64 AARCH64）；
  `edk2-acpica-iasl` 虽无 `Linux-ARM-64` 目录，但 `Linux-ARM/iasl` 实为 AARCH64 且**本机执行成功**

**真正的卡点是 mono**：`nuget_dependency.py:66-79` 在非 Windows 上找不到 `mono` 就直接 `RuntimeError`
（因为它要跑 `NuGet.exe`）。这是**缺包**，不是**架构不支持**。

## 原生构建方案（不需要 docker）

```bash
sudo apt install -y mono-runtime ca-certificates-mono \
                    acpica-tools device-tree-compiler

# 依赖仓库（与 mu-rk3588 同级）
git clone --depth 1 -b release/202608 https://github.com/microsoft/mu_basecore.git
git clone --depth 1 -b release/202608 https://github.com/microsoft/mu_plus.git

python3 -m venv ~/mu-venv && source ~/mu-venv/bin/activate
pip install edk2-pytool-library edk2-pytool-extensions

cd mu-rk3588
export PACKAGES_PATH=$PWD:$PWD/../mu_basecore:$PWD/../mu_plus
export GCC_AARCH64_PREFIX=/usr/bin/            # 注意：前缀与 TOOL_CHAIN_TAG 必须配对
stuart_setup  -c Platforms/Rk3588Pkg/PlatformBuild.py
stuart_update -c Platforms/Rk3588Pkg/PlatformBuild.py
stuart_build  -c Platforms/Rk3588Pkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC5
```

## 仍需注意

1. **iasl 的 ext dep 是 `scope: cibuild`** → 日常构建不会自动拉，必须宿主自装 `acpica-tools`
2. **dtc 缺失** → `DeviceTree/*.inf` 的 `.dtb` 路径需要它；M1 阶段不引入 DT 可暂时绕过
3. **无容器运行时** → `ci/build.sh` 在本机跑不了；容器方案留给有 docker 的机器
4. 未验证项：预置的 x86_64 `Bin/`、某些 `-m64` 硬编码。子智能体给了 4 条自查命令，待实际构建时确认

## 与"不编译"约束的关系

本轮**仍未编译**（用户要求）。以上是可行性评估，不是构建结果。

