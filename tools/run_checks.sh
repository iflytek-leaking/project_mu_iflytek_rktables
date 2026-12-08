#!/usr/bin/env bash
# 一键跑全部静态检查（不需要编译）
set -u
cd "$(dirname "$0")/.." || exit 1

fail=0
for t in check_static.py check_board_pcds.py check_dsc_fdf_consistency.py check_libclass.py check_inf_sources.py check_constants.py check_stuart_compat.py; do
    echo "=== $t ==="
    if ! python3 "tools/$t"; then
        fail=1
    fi
    echo
done

if [ $fail -ne 0 ]; then
    echo "有检查未通过"
    exit 1
fi
echo "全部通过"
