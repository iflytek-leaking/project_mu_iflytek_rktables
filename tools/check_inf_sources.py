#!/usr/bin/env python3
"""检查 .inf 的完整性（静态，不需要编译）。

三项：
  A. [Sources]/[Binaries] 列出的文件是否存在
  B. [Defines] 是否有 BASE_NAME / FILE_GUID / MODULE_TYPE
  C. FILE_GUID 有没有重复

这三类都是首次构建会直接失败的，而且一个有 70 个 .inf 的树要跑很久才撞上。

用法：
  python3 tools/check_inf_sources.py [--root .]
"""
import argparse
import re
import sys
from pathlib import Path

MACROS = {
    "$(PLATFORM_DIRECTORY)": "Platforms/Rk3588Pkg",
    "$(RK_COMMON_ACPI_DIR)": "Silicon/Rockchip/RK3588/AcpiTables",
    "$(WORKSPACE)": "",
}
LOCAL_PREFIXES = ("Platforms/", "Silicon/Rockchip/")
SECTION_RE = re.compile(r"^\[([^\]]+)\]", re.M)
BIN_RE = re.compile(r"^\s*[A-Za-z]+\s*\|\s*(.+?)\s*$")


def expand(s):
    for k, v in MACROS.items():
        s = s.replace(k, v)
    return s


def strip_comments(text):
    out = []
    for line in text.splitlines():
        i = line.find("#")
        out.append(line[:i] if i >= 0 else line)
    return "\n".join(out)


def local_infs(root):
    for inf in sorted(root.rglob("*.inf")):
        if ".git" in inf.parts:
            continue
        rel = inf.relative_to(root).as_posix()
        if rel.startswith(LOCAL_PREFIXES):
            yield inf, rel


def entries(inf_text):
    pos = [(m.start(), m.group(1)) for m in SECTION_RE.finditer(inf_text)]
    for i, (p, name) in enumerate(pos):
        end = pos[i + 1][0] if i + 1 < len(pos) else len(inf_text)
        body = inf_text[p:end]
        low = name.lower()
        if low.startswith("sources"):
            for line in body.splitlines():
                s = line.strip()
                if not s or s.startswith("!") or s.startswith("[") or s.startswith("<"):
                    continue
                yield name, s
        elif low.startswith("binaries"):
            for line in body.splitlines():
                m = BIN_RE.match(line)
                if m:
                    yield name, m.group(1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    args = ap.parse_args()
    root = Path(args.root).resolve()

    checked = 0
    missing = []
    bad_defines = []
    guids = {}
    infs = list(local_infs(root))

    for inf, rel in infs:
        text = strip_comments(expand(inf.read_text(errors="ignore")))

        for section, ref in entries(text):
            if "$(" in ref:
                continue
            checked += 1
            # [Sources] 通常相对 .inf 目录，也允许仓库根相对（上游 ROCK5B 就是后者）
            if not ((inf.parent / ref).resolve().exists() or (root / ref).resolve().exists()):
                missing.append((rel, section, ref))

        m = re.search(r"\[Defines\](.*?)(?=\n\[|\Z)", text, re.S)
        body = m.group(1) if m else ""
        for field in ("BASE_NAME", "FILE_GUID", "MODULE_TYPE"):
            if not re.search(r"^\s*" + field + r"\s*=", body, re.M):
                bad_defines.append((rel, field))
        g = re.search(r"^\s*FILE_GUID\s*=\s*([0-9a-fA-F-]{36})", body, re.M)
        # 库（有 LIBRARY_CLASS）是链接进模块的，不会作为独立文件进 FV，
        # 因此库之间 GUID 重复不构成构建错误（上游 RK806.inf / SpiLib.inf 就是一例）。
        is_lib = re.search(r"^\s*LIBRARY_CLASS\s*=", body, re.M) is not None
        if g and not is_lib:
            guids.setdefault(g.group(1).lower(), []).append(rel)

    dup = {k: v for k, v in guids.items() if len(v) > 1}

    print("root: " + str(root))
    print("本地 .inf: %d" % len(infs))
    print("检查条目: %d" % checked)

    if missing:
        print("\n[ERROR] %d 个条目指向不存在的文件：" % len(missing))
        for rel, sec, ref in missing:
            print("  - %s  [%s]  %s" % (rel, sec, ref))
    if bad_defines:
        print("\n[ERROR] %d 处 [Defines] 缺字段：" % len(bad_defines))
        for rel, field in bad_defines:
            print("  - %s: 缺 %s" % (rel, field))
    if dup:
        print("\n[ERROR] %d 个重复 FILE_GUID：" % len(dup))
        for g, files in dup.items():
            print("  - %s: %s" % (g, ", ".join(files)))

    if missing or bad_defines or dup:
        print("\nFAIL: %d 缺失 / %d 缺字段 / %d 重复 GUID"
              % (len(missing), len(bad_defines), len(dup)))
        return 1

    print("\nOK: 源文件存在、[Defines] 完整、FILE_GUID 无重复")
    return 0


if __name__ == "__main__":
    sys.exit(main())
