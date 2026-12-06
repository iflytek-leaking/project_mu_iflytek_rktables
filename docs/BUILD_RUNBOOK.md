# 构建 Runbook（第一次真正编译时照这个做）

> 前提：本仓库从未编译过。首次构建必然暴露一批静态分析看不到的问题，
> 本文件把步骤和**已知会炸的点**都列出来，减少来回。

## 0. 选一台构建机

| 方案 | 要求 |
|---|---|
| **推荐** | x86_64 Linux（Ubuntu 22.04/24.04） |
| 次选 | **aarch64** Linux 也行 —— MU 的 BaseTools 支持（已核实 `header.makefile` 有 `HOST_ARCH=AARCH64` 分支，NuGet payload 是 `Linux-ARM-64` 原生） |

**真正的硬性依赖是 mono**：`nuget_dependency.py` 在非 Windows 上找不到 `mono` 会直接抛异常。
（本机 aarch64 就卡在这里，而且没有 docker）

## 1. 装依赖

```bash
sudo apt install -y build-essential git python3 python3-venv \
                    uuid-dev nasm acpica-tools bison flex \
                    device-tree-compiler mono-runtime ca-certificates-mono \
                    gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu
```

## 2. 拉 MU 基座（与 mu-rk3588 同级）

```bash
cd ~/work
git clone --depth 1 -b release/202608 https://github.com/microsoft/mu_basecore.git
git clone --depth 1 -b release/202608 https://github.com/microsoft/mu_plus.git
```

## 3. Python 环境

```bash
python3 -m venv ~/mu-venv && source ~/mu-venv/bin/activate
pip install edk2-pytool-library edk2-pytool-extensions
```

## 4. 构建

```bash
cd ~/work/mu-rk3588
export PACKAGES_PATH=$PWD:$PWD/../mu_basecore:$PWD/../mu_plus
export GCC_AARCH64_PREFIX=aarch64-linux-gnu-

stuart_setup  -c Platforms/Rk3588Pkg/PlatformBuild.py
stuart_update -c Platforms/Rk3588Pkg/PlatformBuild.py
stuart_build  -c Platforms/Rk3588Pkg/PlatformBuild.py TOOL_CHAIN_TAG=GCC5
```

产物预期：`Build/Rk3588Pkg/DEBUG_GCC5/FV/BL33_AP_UEFI.Fv`

## 5. 已知会炸的点（按概率排序）

| # | 症状 | 原因 | 处理 |
|---|---|---|---|
| 1 | `Could not find package ...<BR>` | `PACKAGES_PATH` 少了 `mu_basecore` / `mu_plus` | 检查第 4 步的 export |
| 2 | `!include ... not found<BR>` | 我们用包名相对路径（`Rk3588Pkg/Rk3588Pkg.fdf`），依赖 `Platforms/` 在 `PACKAGES_PATH` 里 | 把仓库根和 `Platforms` 都加进去 |
| 3 | `RK_PCA95XX_ENABLE<BR>` 未定义 | 上游只在 `!if<BR>` 里引用 | **已修**（DSC 里显式 FALSE）；若仍报，检查 `Rk3588Pkg.dsc<BR><BR> |
| 4 | `Value of ... not found<BR>`（宏） | `$(COMBO_PHY_MODE_PCIE)<BR>` 等来自 `RK3588Base.dsc.inc<BR><BR>，而我们的设备 PCD include 在其后 | 顺序已保证；若报错看 include 顺序 |
| 5 | PCD 重复定义 | 同一个 PCD 在两处赋值 | 用 `tools/check_board_pcds.py<BR><BR> 先查 |
| 6 | `Module ... not found in DSC<BR><BR> | FDF 里列了但 Components 没有 | 用 `tools/check_dsc_fdf_consistency.py<BR><BR> 先查（当前 0 error） |
| 7 | `devicetree/mainline/upstream/include<BR><BR> 找不到 | `RockchipPkg.dec<BR><BR> 的 [Includes] 引用了未拉取的子模块 | D5 已定纯 ACPI，可以从 <BR><BR>[Includes]<BR><BR> 里删掉这两行 |
| 8 | `iasl<BR><BR> 找不到 | iasl 的 ext dep 是 <BR><BR>scope: cibuild<BR><BR>，日常构建不拉 | 宿主自装 <BR><BR>acpica-tools<BR><BR> |

## 6. 出 FV 之后

```bash
# 打成 FIT（load/entry 必须是 0x00400000）
tools/make_fit.sh Build/Rk3588Pkg/DEBUG_GCC5/FV/BL33_AP_UEFI.Fv \
                 /path/to/rk3588s-su30pro.dtb  out/

# 零写入测试（不碰任何分区）
fastboot boot out/edk2.fit
```

串口 `1500000 8N1<BR><BR>，判据见 <BR><BR>docs/BRINGUP_M1.md<BR><BR>：
第一行是 <BR><BR>UEFI firmware (version ... built at ... on ...)<BR><BR>。

## 7. 构建前自检（30 秒）

```bash
tools/run_checks.sh
```

三关全绿再开始 build，能省掉一半的低级错误。

## 8. 构建后立刻做的事

1. 记下 `FV<BR><BR> 的实际大小 —— 必须 <BR><BR><= 0x00500000<BR><BR>（FDF 里 FV 区间大小）。超了就说明裁得不够。
2. 用 <BR><BR>tools/make_fit.sh<BR><BR> 打 FIT，<BR><BR>mkimage<BR><BR> 会校验 size。
3. 别急着上真机：先用 <BR><BR>fastboot boot<BR><BR>，失败会自动 <BR><BR>do_reset()<BR><BR> 回 Android。

