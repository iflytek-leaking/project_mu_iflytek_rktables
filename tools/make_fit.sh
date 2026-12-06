#!/usr/bin/env bash
# 把 MU 产出的 BL33 FV 打成 FIT，并给出刷写命令。
#
# 用法（在产物目录内）：
#   ./make_fit.sh <BL33_AP_UEFI.Fv> <rk3588s-su30pro.dtb> [输出目录]
#
# 依赖：mkimage（u-boot-tools 或 edk2-rk3588 自带的 misc/tools/*/mkimage）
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
    # edk2-rk3588 里自带
    MKIMAGE=$(find / -path '*/misc/tools/*/mkimage' -type f -perm -u+x 2>/dev/null | head -1 || true)
fi
[ -n "$MKIMAGE" ] || { echo "找不到 mkimage（apt install u-boot-tools）"; exit 1; }

( cd "$WORK" && "$MKIMAGE" -f edk2_bl33.its -E "$OUT/edk2.fit" )

SIZE=$(stat -c %s "$OUT/edk2.fit")
echo "生成: $OUT/edk2.fit ($SIZE 字节)"

cat <<'EOF'

部署（Android GPT 不变，只替换 boot 分区内容）：

  adb root && adb remount 2>/dev/null || true
  adb push edk2.fit /data/local/tmp/
  adb shell "dd if=/data/local/tmp/edk2.fit of=/dev/block/by-name/boot"
  adb reboot

  启动顺序：boot_android 失败 -> boot_fit 加载 FIT -> bootm -> EDK2

回滚（先备份原 boot.img）：

  adb shell "dd if=/dev/block/by-name/boot of=/data/local/tmp/boot.orig.img"
  # 恢复：adb push boot.orig.img ... && dd if=... of=/dev/block/by-name/boot

注意：boot_fit 会把 kernel 节点搬到 kernel_addr_r(0x400000)，
      覆盖 FIT 里的 load 值 —— 所以 FV 必须按 0x400000 编译。
