#!/usr/bin/env python3
"""DSC 与 FDF 的模块一致性检查（静态，不需要编译）。

Project Mu / edk2 的硬规则：**一个模块必须写两遍**
  - 在平台的 [Components] 里（负责编译）
  - 在 FDF 的 [FV.*] 里（负责装进固件卷）

漏写任何一边的后果：
  - 只在 DSC：编译了但没人用，白占构建时间
  - 只在 FDF：构建直接失败（模块没有被编译）

本脚本只比较**本地模块**（Platforms/ 与 Silicon/Rockchip/），
上游包（MdePkg 等）由各自的包负责，不参与比较。

用法：
  python3 tools/check_dsc_fdf_consistency.py [--root .]
"""
import argparse
import re
import sys
from pathlib import Path

# 与 DSC/FDF 里的 DEFINE 对应
MACROS = {
    "$(PLATFORM_DIRECTORY)": "Platforms/Rk3588Pkg",
    "$(RK_COMMON_ACPI_DIR)": "Silicon/Rockchip/RK3588/AcpiTables",
}

LOCAL_PREFIXES = ("Platforms/", "Silicon/Rockchip/")
INF_RE = re.compile(r"([A-Za-z0-9_$()/.\-]+\.inf)")
SECTION_RE = re.compile(r"^\[([^\]]+)\]", re.M)


def expand(line: str) -> str:
    for k, v in MACROS.items():
        line = line.replace(k, v)
    return line


def norm(path: str) -> str:
    return path.replace("\\", "/").strip()


def is_local(p: str) -> bool:
    return p.startswith(LOCAL_PREFIXES)


def strip_comments(text: str) -> str:
    out = []
    for line in text.splitlines():
        # 去掉 # 注释（DSC/FDF 用 #）
        idx = line.find("#")
        if idx >= 0:
            line = line[:idx]
        out.append(line)
    return "\n".join(out)


def parse_dsc(paths):
    """收集 [Components*] 段里的本地 .inf。"""
    mods = {}
    for p in paths:
        text = strip_comments(expand(p.read_text(errors="ignore")))
        # 切分成 section
        positions = [(m.start(), m.group(1)) for m in SECTION_RE.finditer(text)]
        for i, (pos, name) in enumerate(positions):
            if not name.lower().startswith("components"):
                continue
            end = positions[i + 1][0] if i + 1 < len(positions) else len(text)
            body = text[pos:end]
            for line in body.splitlines():
                s = line.strip()
                if not s or s.startswith("!"):
                    continue
                for m in INF_RE.finditer(s):
                    mod = norm(m.group(1))
                    if is_local(mod):
                        mods.setdefault(mod, set()).add(p.name)
    return mods


def parse_fdf(paths):
    """收集 FDF 里的 INF 行（含 RuleOverride 形式）。"""
    mods = {}
    for p in paths:
        text = strip_comments(expand(p.read_text(errors="ignore")))
        for line in text.splitlines():
            s = line.strip()
            if not s.upper().startswith("INF "):
                continue
            for m in INF_RE.finditer(s):
                mod = norm(m.group(1))
                if is_local(mod):
                    mods.setdefault(mod, set()).add(p.name)
    return mods


def is_library(root: Path, mod: str) -> bool:
    """LIBRARY_CLASS 的模块靠链接，不需要出现在 FDF 里。"""
    f = root / mod
    if not f.exists():
        return False
    try:
        return "LIBRARY_CLASS" in f.read_text(errors="ignore")
    except OSError:
        return False


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    args = ap.parse_args()
    root = Path(args.root).resolve()

    # .dsc.inc 是被 !include 拉进 DSC 的，必须一起解析，否则 Components 全是空的
    dsc_files = [p for p in root.rglob("*")
                 if ".git" not in p.parts and (p.suffix == ".dsc" or p.name.endswith(".inc"))]
    # .fdf.inc 同样被 !include 进 FDF，必须一起解析
    fdf_files = [p for p in root.rglob("*")
                 if ".git" not in p.parts and (p.suffix == ".fdf" or p.name.endswith(".inc"))]

    dsc = parse_dsc(dsc_files)
    dsc = {m: w for m, w in dsc.items() if not is_library(root, m)}
    fdf = parse_fdf(fdf_files)

    only_dsc = sorted(set(dsc) - set(fdf))
    only_fdf = sorted(set(fdf) - set(dsc))
    both = sorted(set(dsc) & set(fdf))

    print(f"root: {root}")
    print(f"DSC: {len(dsc_files)} 个文件, {len(dsc)} 个本地模块")
    print(f"FDF: {len(fdf_files)} 个文件, {len(fdf)} 个本地模块")
    print(f"两边都有: {len(both)}")

    if only_fdf:
        print("\n[ERROR] 只在 FDF 出现（DSC 没列出 → 构建会失败）:")
        for m in only_fdf:
            print(f"  - {m}   (FDF: {', '.join(sorted(fdf[m]))})")

    if only_dsc:
        print("\n[WARN] 只在 DSC 出现（编译了但没进固件卷）:")
        for m in only_dsc:
            print(f"  - {m}   (DSC: {', '.join(sorted(dsc[m]))})")

    if only_fdf:
        print(f"\nFAIL: {len(only_fdf)} 个 error, {len(only_dsc)} 个 warning")
        return 1
    print(f"\nOK: 0 error, {len(only_dsc)} 个 warning")
    return 0


if __name__ == "__main__":
    sys.exit(main())
