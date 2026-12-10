# CI Workflow 变更说明（给原对话）

> 本文档解释 ctg3-t20pro 分支上 `.github/workflows/build.yml` 的变更原因与内容。
> 合并本分支到 main 后，CI 行为的变化都在这里说明。

## 为什么改

新增第二台设备 **T20Pro**（BestService CTG3.0，RK3588 非 S）：
`Platforms/Rk3588Pkg/T20Pro.dsc` + `Device/t20pro/`。
原 workflow 只构建 `Rk3588Pkg.dsc`（SU30 Pro）一台设备，无法覆盖新设备。

## 变更内容

### 1. matrix 从单维变两维（device × target）

| | 之前 | 现在 |
|---|---|---|
| matrix | target = [DEBUG, RELEASE] | include 列表：device × target 四组合 |
| job 数 | 2 | **4**（Rk3588Pkg-DEBUG/RELEASE、T20Pro-DEBUG/RELEASE） |
| RK_DEVICE | 未传（只有 su30pro） | `RK_DEVICE=${{ matrix.device }}` |

### 2. 每设备 DTB

FIT 打包需要板级 DTB，已入库 `Resources/`：

| 设备 | DTB |
|---|---|
| Rk3588Pkg（SU30 Pro） | `rk3588s-su30pro-ssd-v11.dtb` |
| T20Pro（CTG3.0） | `rk3588s-ctg3-v1.dtb` |

（DTB 由 `tools/build_dtb.sh` 从内核树生成，内核 DTS 更新时重跑即可。）

### 3. artifact 命名

| artifact | 内容 |
|---|---|
| `uefi-<device>-<target>` | edk2.fit + bootshim/ + FV + FD |
| `build-logs-<device>-<target>` | 构建日志（失败时诊断用） |

## 对 t30pro 主线的影响

**零影响**。Rk3588Pkg（SU30 Pro）的两个 job 与之前完全一致：
同样的构建命令、同样的 FV 路径、同样的 FIT 打包方式。
T20Pro 的两个 job 是新增的并行 job，不影响主线 job 的任何环节。

## 构建变量传递

`RK_DEVICE` 由 PlatformBuild.py 的 SetPlatformEnv 读取（默认 Rk3588Pkg），
决定 `ACTIVE_PLATFORM = Rk3588Pkg/<device>.dsc`。
本地构建同样可用：`stuart_build ... RK_DEVICE=T20Pro`。

## 首次合并后的预期

- 4 个 job 全绿（T20Pro 两个 job 已在本分支验证过等价构建）
- 若 T20Pro job 失败：对照 `docs/CTG3_STATUS.md` 的"已知差异/注意事项"
- artifact 下载后按 `docs/CTG3_STATUS.md` 的部署说明走
