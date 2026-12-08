#!/usr/bin/env python3
"""检查「用到了但本仓库没有定义」的常量（静态，不需要编译）。

来由：移植 display 时发现 MIPI_DSI_FMT_RGB101010 被使用但 EDK2 侧枚举里没有，
这是编译错误级的疏漏；同源还有 IPI_DEPTH_10_BITS 定义了却没人用、
mipi_dsi_pixel_format_to_bpp() 缺 case 返回 -EINVAL。

本脚本做最基础的一件事：把本仓库 #define / enum 里定义的常量收集起来，
再扫本地 .c 里用到的形如 PREFIX_NAME 的大写常量，报出没有定义的那些。

只检查若干前缀（否则会淹没在 extern 常量里）。

用法：
  python3 tools/check_constants.py [--root .]
"""
import argparse
import re
import sys
from pathlib import Path

# 只关心这些前缀（都是 Rockchip/自研代码里的领域常量）
PREFIXES = (
    "MIPI_", "IPI_", "DSI2_", "GPIO_PIN_", "RK3588_", "RK3568_", "VOP_", "DRM_",
    "DISPLAY_MODE_", "COMBO_PHY_", "PCIE_", "PCIE30_", "PWM_", "CRU_",
    "EDKII_", "ROCKCHIP_", "IFLYTEK_", "SU30PRO_", "KTZ8868_",
)

LOCAL_PREFIXES = ("Platforms/", "Silicon/Rockchip/")

# 这些由 edk2 上游头文件提供，或由宏拼接生成（形如 CRU_x_##id##_OFFSET），
# 静态扫描无法证明它们"不存在"，因此放行。
ALLOW = {
    "EDKII_SD_MMC_OVERRIDE",
    "EDKII_SD_MMC_OVERRIDE_PROTOCOL_VERSION",
    "EDKII_SD_MMC_PHASE_TYPE",
    "EDKII_NON_DISCOVERABLE_DEVICE_PROTOCOL_GUID",
    "EDKII_SERIAL_PORT_LIB_VENDOR_GUID",
    "CRU_GLB_SRST_FST_VALUE_OFFSET",
    "CRU_GLB_SRST_SND_VALUE_OFFSET",
    "RK3588_PD_VO1",
    "RK3588_PD_VOP",
}

DEFINE_RE = re.compile(r"^\s*#define\s+([A-Z][A-Z0-9_]{2,})", re.M)
ENUM_BLOCK_RE = re.compile(r"enum\s+(?:[A-Za-z0-9_]+\s*)?\{(.*?)\}", re.S)
ENUM_ITEM_RE = re.compile(r"^\s*([A-Z][A-Z0-9_]{2,})", re.M)
# typedef 出来的类型名不是常量，要排除（PWM_DATA / ROCKCHIP_DSI_PANEL_PROTOCOL ...）
TYPEDEF_RE = re.compile(r"^\s*}\s*([A-Z][A-Z0-9_]{2,})\s*;", re.M)
# 单行 typedef： typedef struct _X X;   typedef enum _Y Y;
TYPEDEF_LINE_RE = re.compile(r"^\s*typedef\s+[^;{]*?\b([A-Z][A-Z0-9_]{2,})\s*;", re.M)

# 用法：出现在 case 标签、赋值右侧、比较中
USE_RE = re.compile(r"\b([A-Z][A-Z0-9_]{2,})\b")
CASE_RE = re.compile(r"\bcase\s+([A-Z][A-Z0-9_]{2,})\s*:")


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return text


def local_files(root, suffixes):
    for p in root.rglob("*"):
        if ".git" in p.parts or "MU_BASECORE" in p.parts or "MU_PLUS" in p.parts or p.suffix not in suffixes:
            continue
        if p.relative_to(root).as_posix().startswith(LOCAL_PREFIXES):
            yield p


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    args = ap.parse_args()
    root = Path(args.root).resolve()

    defined = set()

    for p in local_files(root, (".h", ".c")):
        t = strip_comments(p.read_text(errors="ignore"))
        defined.update(DEFINE_RE.findall(t))
        for block in ENUM_BLOCK_RE.findall(t):
            defined.update(ENUM_ITEM_RE.findall(block))
        defined.update(TYPEDEF_RE.findall(t))
        defined.update(TYPEDEF_LINE_RE.findall(t))

    missing = {}
    used_total = 0

    for p in local_files(root, (".c",)):
        t = strip_comments(p.read_text(errors="ignore"))
        used = set(USE_RE.findall(t)) | set(CASE_RE.findall(t))
        for name in used:
            if not name.startswith(PREFIXES):
                continue
            used_total += 1
            if name in defined or name in ALLOW:
                continue
            # 形如 FOO_OFFSET 之类由宏拼接产生的，常无法静态判定，一并报出
            missing.setdefault(name, set()).add(p.relative_to(root).as_posix())

    print("root: " + str(root))
    print("已定义常量: %d" % len(defined))
    print("检查的前缀用法: %d" % used_total)

    if missing:
        print("\n[WARN] %d 个常量被使用但本仓库没有定义：" % len(missing))
        for name in sorted(missing):
            where = sorted(missing[name])[:2]
            print("  - %-38s %s" % (name, ", ".join(w.split("/")[-1] for w in where)))
        print("\n说明：其中一部分可能由外部头文件或宏拼接提供，需人工确认。")
        return 0

    print("\nOK: 所有领域常量都有定义")
    return 0


if __name__ == "__main__":
    sys.exit(main())
