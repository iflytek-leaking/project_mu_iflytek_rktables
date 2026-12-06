#!/usr/bin/env python3
"""检查 .inf 里 [Sources]/[Binaries] 列出的文件是否存在（静态，不需要编译）。

这是首次构建最常见的失败之一：INF 里写了一个不存在的源文件，
构建器直到编译该模块时才报错（"No such file or directory"），
而一个有 30+ 模块的平台要跑很久才会撞上。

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
# [Sources] 里的条目就是路径；[Binaries] 形如  TYPE|path
BIN_RE = re.compile(r"^\s*[A-Za-z]+\s*\|\s*(.+?)\s*$")


def expand(s: str) -> str:
    for k, v in MACROS.items():
        s = s.replace(k, v)
    return s


def strip_comments(text: str) -> str:
    out = []
    for line in text.splitlines():
        i = line.find("#")
        out.append(line[:i] if i >= 0 else line)
    return "\n".join(out)


def entries(inf_text: str):
    """产出 (section, 相对路径)。"""
    pos = [(m.start(), m.group(1)) for m in SECTION_RE.finditer(inf_text)]
    for i, (p, name) in enumerate(pos):
        end = pos[i + 1][0] if i + 1 < len(pos) else len(inf_text)
        body = inf_text[p:end]
        low = name.lower()
        if low.startswith("sources"):
            for line in body.splitlines():
                s = line.strip()
                if not s or s.startswith("!") or s.startswith("["):
                    continue
                if s.startswith("<"):
                    continue
                yield name, s
        elif low.startswith("binaries"):
            for line in body.splitlines():
                m = BIN_RE.match(line)
                if m:
                    yield name, m.group(1)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    args = ap.parse_args()
    root = Path(args.root).resolve()

    checked = 0
    missing = []
    for inf in sorted(root.rglob("*.inf")):
        if ".git" in inf.parts:
            continue
        rel = inf.relative_to(root).as_posix()
        if not rel.startswith(LOCAL_PREFIXES):
            continue  # 只看本地模块，上游 .inf 不动
        text = strip_comments(expand(inf.read_text(errors="ignore")))
        for section, ref in entries(text):
            if "$(" in ref:            # 未展开的宏，跳过
                continue
            checked += 1
            # edk2 的 [Sources] 通常相对 .inf 所在目录，但也允许仓库根相对路径
            # （上游 ROCK5B/AcpiTables.inf 就用 $(RK_COMMON_ACPI_DIR)/xxx.aslc 这种形式）
            candidates = [(inf.parent / ref).resolve(), (root / ref).resolve()]
            if not any(c.exists() for c in candidates):
                missing.append((rel, section, ref))

    print(f"root: {root}")
    print(f"本地 .inf: {len([p for p in root.rglob('*.inf') if '.git' not in p.parts and p.relative_to(root).as_posix().startswith(LOCAL_PREFIXES)])}")
    print(f"检查条目: {checked}")

    if missing:
        print(f"\n[ERROR] {len(missing)} 个条目指向不存在的文件：")
        for inf, sec, ref in missing:
            print(f"  - {inf}  [{sec}]  {ref}")
        print(f"\nFAIL: {len(missing)} 个缺失")
        return 1

    print("\nOK: [Sources]/[Binaries] 里的本地文件全部存在")
    return 0


if __name__ == "__main__":
    sys.exit(main())
