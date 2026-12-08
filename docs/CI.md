# CI：GitHub Actions 构建（M1 的正式通道）

> 2026-12-07 定：本机 aarch64 无法构建，改用 GitHub Actions（x86_64 runner，mono 齐全）。
> 本地 <BT>docs/BUILD_RUNBOOK.md<BT> 降级为手动备份方案。

## workflow 做了什么

<BT>.github/workflows/build.yml<BT>：
1. checkout 本仓库 + clone <BT>mu_basecore@release/202608<BT> 到 <BT>MU_BASECORE/<BT>
   （PackagesPath 只需要它；**mu_plus 零引用，不拉**）
2. apt 装 gcc-aarch64 / acpica-tools / dtc / mono
3. venv 装 edk2-pytool-*（24.04 的 pip 是 PEP668 管控的，不能用 --user）
4. <BT>stuart_setup<BT> → <BT>stuart_update<BT> → <BT>stuart_build TOOL_CHAIN_TAG=GCC<BT>
5. 产物：<BT>Build/**/FV/*.Fv<BT>（artifact <BT>BL33-FV<BT>）；失败时上传全部日志（<BT>build-logs<BT>）

## 启用步骤（需要用户提供）

1. 在 GitHub 建一个**私有**仓库（比如 <BT>mu-rk3588<BT>）
2. 把代码推上去，两种方式：
   - **方式 A**：给我一个 fine-grained PAT（Contents: RW + Actions: RW）和仓库地址，我直接推；
   - **方式 B**：自己从 bundle 推：<BT>git clone /root/gift/mu-rk3588.bundle mu-rk3588 && cd mu-rk3588 && git remote add origin <URL> && git push -u origin main<BT>
3. push 到 <BT>main<BT> 自动触发；或手动 <BT>Actions → Build → Run workflow<BT>

## 迭代循环（预期要跑好几轮）

首次构建必然报错（DSC 语法/库映射/API 差异）。流程：
1. 下载 <BT>build-logs<BT> artifact，把编译错误贴给我（或给我 PAT 让我自己拉）
2. 我修 → push → Actions 自动重跑
3. 重复直到 <BT>BL33-FV<BT> 产出
4. FV ≤ 5MB 检查 → <BT>tools/make_fit.sh<BT> → <BT>fastboot boot<BT>（回到 M2）

## 已知的首跑风险（按概率）

| # | 风险 | 应对 |
|---|---|---|
| 1 | <BT>MU_BASECORE<BT> 深度/分支名错 | release/202608 已核实存在 |
| 2 | CryptoPkg/SecurityPkg 需要 mbedtls 子模块 | clone 已带 <BT>--recurse-submodules<BT> |
| 3 | GCC 工具链（MU 3.06 移除了 GCC5，统一为 GCC） | <BT>GCC_AARCH64_PREFIX<BT> 已设 |
| 4 | iasl 语法（我们的 Dsdt.asl 15 个 include） | Actions 装 acpica-tools，与本地一致 |
| 5 | 缺 <BT>PcdFvBaseAddress<BT> 类布局 PCD | FDF 布局自动生成，已核实 |

## 产物回传

runner 上的 FV 拿回来只需 artifact 下载；本机再 <BT>tools/make_fit.sh<BT> 打包。