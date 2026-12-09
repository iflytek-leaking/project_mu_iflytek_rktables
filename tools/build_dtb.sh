#!/usr/bin/env bash
# 从内核树重编板级 DTB（cpp 预处理 + dtc）。
# 用法: ./build_dtb.sh <内核树> [输出 dtb]
set -euo pipefail
KSRC=${1:?usage: build_dtb.sh <kernel-tree> [out.dtb]}
OUT=${2:-rk3588s-su30pro-ssd-v11.dtb}
DTS="$KSRC/arch/arm64/boot/dts/rockchip/rk3588s-tablet-su30pro-ssd-v11.dts"
TMP=$(mktemp -d)
cpp -nostdinc -I "$KSRC/include" -I "$KSRC/arch/arm64/boot/dts" -undef \
    -x assembler-with-cpp "$DTS" > "$TMP/pre.dts"
dtc -I dts -O dtb -o "$OUT" "$TMP/pre.dts" 2> /dev/null
echo "DTB: $OUT ($(stat -c %s "$OUT") bytes)"
