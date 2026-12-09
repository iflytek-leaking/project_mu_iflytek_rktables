#!/usr/bin/env bash
# 把 MU 产出的 BL33 FV 打成 FIT，并给出刷写命令。
#
# 用法: ./make_fit.sh <BL33_AP_UEFI.Fv> <rk3588s-su30pro.dtb> [输出目录]
# 依赖: mkimage (apt install u-boot-tools，或 edk2-rk3588 自带的 misc/tools/*/mkimage)
set -euo pipefail

FV=${1:?usage: make_fit.sh <FV> <DTB> [outdir]}
DTB=${2:?usage: make_fit.sh <FV> <DTB> [outdir]}
OUT=${3:-.}

HERE=$(cd "$(dirname "$0")" && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

cp "$FV"  "$WORK/BL33_AP_UEFI.Fv"
cp "$DTB" "$WORK/rk3588s-su30pro.dtb"
cp "$HERE/edk2_bl33.its" "$WORK/"

MKIMAGE=$(command -v mkimage || true)
if [ -z "$MKIMAGE" ]; then
    MKIMAGE=$(find /root/gift -path '*/misc/tools/*/mkimage' -type f -perm -u+x 2>/dev/null | head -1 || true)
fi
[ -n "$MKIMAGE" ] || { echo "找不到 mkimage"; exit 1; }
# OUT 必须解析成绝对路径：mkimage 在 $WORK 子 shell 里运行，
# 相对路径会在 mktemp 目录下解析（CI 首跑真实失败原因，run 48335786091）
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)

# 注意：不带 -E（外置数据）。某些 mkimage 版本 -E 需要额外参数，
# 且 boot_fit 对内嵌数据完全兼容。
( cd "$WORK" && "$MKIMAGE" -f edk2_bl33.its "$OUT/edk2.fit" )

SIZE=$(stat -c %s "$OUT/edk2.fit")
echo "生成: $OUT/edk2.fit ($SIZE 字节)"
echo
echo "部署（Android GPT 不变，只替换 boot 分区内容）："
echo "  adb root"
echo "  adb push edk2.fit /data/local/tmp/"
echo "  adb shell 'dd if=/data/local/tmp/edk2.fit of=/dev/block/by-name/boot'"
echo "  adb reboot"
echo
echo "启动顺序: boot_android 失败 -> boot_fit 加载 FIT -> bootm -> EDK2"
echo
echo "回滚（务必先备份）："
echo "  adb shell 'dd if=/dev/block/by-name/boot of=/data/local/tmp/boot.orig.img'"
echo
echo "注意: boot_fit 会把 kernel 节点搬到 kernel_addr_r(0x400000)，"
echo "      覆盖 FIT 里的 load 值，所以 FV 必须按 0x400000 编译。"
