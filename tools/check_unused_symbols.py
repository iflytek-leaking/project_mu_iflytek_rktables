#!/usr/bin/env python3
"""找出「定义了但全树零引用」的领域常量。

来由：这批移植代码里，最可靠的 bug 信号是**定义了却没人用的宏/字段**：
  - IPI_DEPTH_10_BITS      定义了不用 -> 10bit 面板整条路没接上
  - MIPI_DUAL_EN_SHIFT     定义了不用 -> 双通道使能位从未写
  - auto_calc_mode 字段    只读不写 -> 永远 manual 模式
  - RK3588_SYS_VAR_FREQ_CTRL 连定义都没有 -> 整段功能缺失

这些都不是"写错"，而是"接漏"。编译器不报，静态引用检查也不报。

用法：
  python3 tools/check_unused_symbols.py [--root .] [--all]
默认只报**非 SoC 大头部**里的定义（RK3588.h 里绝大多数是保留位，噪音太大）。
"""
import argparse
import re
import sys
from pathlib import Path

PREFIXES = (
    "MIPI_", "IPI_", "DSI2_", "GPIO_PIN_", "VOP_", "DRM_", "DSP_",
    "DISPLAY_MODE_", "COMBO_PHY_", "PCIE_", "PCIE30_", "PWM_",
    "EDKII_", "ROCKCHIP_", "IFLYTEK_", "SU30PRO_", "KTZ8868_",
    "RK3588_VP", "RK3588_SYS", "RK3588_MIPI", "RK3588_DSC",
    "RK3568_",
)
LOCAL_PREFIXES = ("Platforms/", "Silicon/Rockchip/")
# 这些文件里绝大多数宏是"寄存器保留位"，全报没意义
NOISY_FILES = ("RK3588/Include/RK3588.h", "RK3588/Include/Soc.h")

DEFINE_RE = re.compile(r"^\s*#define\s+([A-Z][A-Z0-9_]{3,})", re.M)
TYPEDEF_RE = re.compile(r"^\s*}\s*([A-Z][A-Z0-9_]{2,})\s*;", re.M)


def strip_comments(t):
    t = re.sub(r"/\*.*?\*/", "", t, flags=re.S)
    t = re.sub(r"//[^\n]*", "", t)
    return t


def local_files(root, suffixes):
    for p in root.rglob("*"):
        if ".git" in p.parts or "MU_BASECORE" in p.parts or "MU_PLUS" in p.parts or p.suffix not in suffixes:
            continue
        rel = p.relative_to(root).as_posix()
        if rel.startswith(LOCAL_PREFIXES):
            yield p, rel


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    ap.add_argument("--all", action="store_true", help="也检查 RK3588.h 这类大头部")
    args = ap.parse_args()
    root = Path(args.root).resolve()

    defs = {}   # name -> (header rel, line)
    for p, rel in local_files(root, (".h",)):
        if not args.all and any(n in rel for n in NOISY_FILES):
            continue
        for i, line in enumerate(strip_comments(p.read_text(errors="ignore")).splitlines(), 1):
            m = DEFINE_RE.match(line)
            if m and m.group(1).startswith(PREFIXES):
                defs.setdefault(m.group(1), (rel, i))

    # 统计全树（含 .c/.h）里的引用次数
    counts = {k: 0 for k in defs}
    for p, _rel in local_files(root, (".c", ".h", ".inf", ".dsc", ".fdf", ".asl")):
        text = strip_comments(p.read_text(errors="ignore"))
        for name in counts:
            counts[name] += len(re.findall(r"\b" + re.escape(name) + r"\b", text))

    unused = {k: v for k, v in defs.items() if counts[k] <= 1}

    print("root: " + str(root))
    print("候选宏: %d" % len(defs))
    print("零引用: %d" % len(unused))

    if unused:
        print("\n[INFO] 定义了但全树只出现一次（即只有定义本身）的宏：")
        by_header = {}
        for name, (rel, line) in unused.items():
            by_header.setdefault(rel, []).append((line, name))
        for rel in sorted(by_header):
            items = sorted(by_header[rel])
            print("\n  %s (%d 个)" % (rel, len(items)))
            for line, name in items[:25]:
                print("    %5d  %s" % (line, name))
            if len(items) > 25:
                print("    ... 其余 %d 个" % (len(items) - 25))
        print("\n说明：这是**提示**不是错误。寄存器保留位、预留接口都会命中。")
        print("      请人工判断哪些是「本该接上却漏了」的。")
    else:
        print("\nOK: 没有零引用宏")

    return 0


if __name__ == "__main__":
    sys.exit(main())
