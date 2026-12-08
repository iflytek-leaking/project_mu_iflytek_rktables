#!/usr/bin/env python3
"""找出「U-Boot 用到、但移植版没用」的宏 —— 移植漏接的精确信号。

来由：单纯找"EDK2 里零引用的宏"噪音太大（寄存器地图里绝大多数本来就不用）。
但加上一个条件就非常精准：

    U-Boot 用了  AND  EDK2 没用  =>  移植时漏接了

这个判据命中过（都是后来的真 bug）：
    MIPI_DUAL_EN_SHIFT       双通道使能位从未写
    RK3588_SYS_VAR_FREQ_CTRL 整段功能缺失
    DITHER_DOWN_MODE_SHIFT   降位模式从未写

用法：
  python3 tools/check_port_gaps.py [--uboot PATH]

**定位：人工筛查用的放大镜，不是 CI 门禁。**
本板固件只画一张静态图，VOP2 的 Cluster / SMART 多区域 / HDR / AFBC / YUV
这些高级通路本来就用不上，它们的寄存器宏必然"U-Boot 用了、EDK2 没用"。
已用 SKIP_TOKENS 排掉一大类，剩余 ~148 条仍需人工判断。

确认有效的历史命中：MIPI_DUAL_EN_SHIFT、RK3588_SYS_VAR_FREQ_CTRL、
DITHER_DOWN_MODE_SHIFT —— 都是真正的漏接。
默认去 /root/gift/rk3588s-uboot 找源码；找不到就跳过并说明。
"""
import argparse
import re
import sys
from pathlib import Path

LOCAL_PREFIXES = ("Platforms/", "Silicon/Rockchip/")
# 只关心这些前缀的宏（领域常量）
PREFIXES = ("MIPI_", "IPI_", "DSI2_", "VOP_", "RK3588_", "RK3568_", "DSP_",
            "CLUSTER_", "ESMART_", "DITHER_", "RGB888_TO_", "BTA_", "EOTP_",
            "SYS_", "VP0_", "PRE_DITHER_", "OUT_MODE_", "COLOR_")
# U-Boot 里与显示相关的源文件
UBOOT_FILES = (
    "drivers/video/drm/rockchip_vop2.c",
    "drivers/video/drm/dw_mipi_dsi2.c",
    "drivers/video/drm/samsung_mipi_dcphy.c",
    "drivers/video/drm/rockchip_display.c",
    "drivers/video/drm/rockchip_drm.c",
    "drivers/video/drm/rockchip_phy.c",
)

DEFINE_RE = re.compile(r"^\s*#define\s+([A-Z][A-Z0-9_]{3,})", re.M)

# 这些是高级通路（叠加层 / AFBC 解压 / YUV / LUT），固件只画一张静态图，
# 本来就不需要接。不排除掉会淹没真正的缺口。
SKIP_TOKENS = (
    "CLUSTER", "ESMART", "AFBCD", "CBR", "YUV", "LUT", "MIX_",
    "GAMMA", "BCSH", "PORT", "ABC", "SEL_",
)


def strip_comments(t):
    t = re.sub(r"/\*.*?\*/", "", t, flags=re.S)
    t = re.sub(r"//[^\n]*", "", t)
    return t


def local_files(root, suffixes=(".c", ".h")):
    for p in root.rglob("*"):
        if ".git" in p.parts or "MU_BASECORE" in p.parts or "MU_PLUS" in p.parts or p.suffix not in suffixes:
            continue
        if p.relative_to(root).as_posix().startswith(LOCAL_PREFIXES):
            yield p


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    ap.add_argument("--uboot", default="/root/gift/rk3588s-uboot")
    args = ap.parse_args()
    root = Path(args.root).resolve()
    uboot = Path(args.uboot)

    if not uboot.exists():
        print("U-Boot 源码不存在：%s（跳过）" % uboot)
        return 0

    # 1) EDK2 里定义的宏
    defs = {}
    for p in local_files(root, (".h",)):
        rel = p.relative_to(root).as_posix()
        for i, line in enumerate(strip_comments(p.read_text(errors="ignore")).splitlines(), 1):
            m = DEFINE_RE.match(line)
            if m and m.group(1).startswith(PREFIXES):
                defs.setdefault(m.group(1), (rel, i))

    # 2) EDK2 里的引用次数
    edk2_count = {k: 0 for k in defs}
    for p in local_files(root, (".c", ".h")):
        text = strip_comments(p.read_text(errors="ignore"))
        for name in edk2_count:
            edk2_count[name] += len(re.findall(r"\b" + re.escape(name) + r"\b", text))

    # 3) U-Boot 是否用到
    uboot_text = []
    found_files = []
    for rel in UBOOT_FILES:
        f = uboot / rel
        if f.exists():
            uboot_text.append(strip_comments(f.read_text(errors="ignore")))
            found_files.append(rel)
    if not uboot_text:
        print("没找到 U-Boot 显示相关源文件（跳过）")
        return 0
    blob = "\n".join(uboot_text)

    # 4) U-Boot 用了、EDK2 没用（<=1 表示只有定义）
    gaps = []
    for name, (rel, line) in defs.items():
        if edk2_count[name] > 1:
            continue
        if any(tok in name for tok in SKIP_TOKENS):
            continue
        if re.search(r"\b" + re.escape(name) + r"\b", blob):
            gaps.append((name, rel, line))

    print("root: " + str(root))
    print("U-Boot 源文件: %d 个" % len(found_files))
    print("EDK2 定义宏: %d" % len(defs))
    print("候选缺口: %d" % len(gaps))

    if gaps:
        print("\n[WARN] 以下宏 U-Boot 在用、EDK2 却没用（移植可能漏接）：")
        for name, rel, line in sorted(gaps):
            print("  %-34s %s:%d" % (name, rel.split("/")[-1], line))
        print("\n说明：逐个确认是「本该接上」还是「U-Boot 的其它路径用得上、本板不需要」。")
    else:
        print("\nOK: 没发现 U-Boot 用了而 EDK2 没用的宏")

    return 0


if __name__ == "__main__":
    sys.exit(main())
