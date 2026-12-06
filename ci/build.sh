#!/usr/bin/env bash
# 在 x86_64 容器内构建 Rk3588Pkg。
# 本机（aarch64）不运行此脚本 —— 仅作为交付物。
set -euo pipefail

REPO=$(cd "$(dirname "$0")/.." && pwd)
IMAGE=mu-rk3588-build

docker build -t "$IMAGE" "$REPO/ci"

docker run --rm -it \
    -v "$REPO:/work/repo" \
    -w /work/repo \
    "$IMAGE" \
    bash -lc '        export WORKSPACE=/work;         export PACKAGES_PATH=/work/repo:/work/MU_BASECORE:/work/mu_plus;         stuart_setup -c Platforms/Rk3588Pkg/PlatformBuild.py &&         stuart_update -c Platforms/Rk3588Pkg/PlatformBuild.py &&         stuart_build -c Platforms/Rk3588Pkg/PlatformBuild.py             TOOL_CHAIN_TAG=GCC5     '

echo "产物预期：Build/Rk3588Pkg/DEBUG_GCC5/FV/BL33_AP_UEFI.Fv"
