#!/usr/bin/env python3
"""检查 DSC/FDF 里 stuart 解析器不支持的语法（静态）。

来由（M1 首次构建的真实失败与成功经验，run 47855728876/47965058778）：

  [ERROR] 条件里的位运算    !if $(A) & $(B)        —— 实测构建失败（求值器无 & | ~ ^）
  [ERROR] FDF 注释 include  # !include <path>      —— 实测构建失败（带路径时解析器当真）
  [WARN ] DEFINE 值位运算   DEFINE X = $(Y) & ~0x4 —— 未经证实（建议预计算）
  [WARN ] PCD 值字段位运算                         —— 实测可通过（落进 AutoGen.c 由 C 求值）

  注意：DynamicHii PCD 行的 | 是字段分隔符（值|变量名|GUID|偏移|默认），
        只对字段内容判位运算。&& || 合法。
"""
import argparse
import re
import sys
from pathlib import Path

LOCAL_PREFIXES = ("Platforms/", "Silicon/Rockchip/")
COND_RE = re.compile(r"^\s*!(?:if|elseif)\s+(.+?)\s*(?:#.*)?$")
DEFINE_VAL_RE = re.compile(r"^\s*DEFINE\s+[A-Za-z0-9_]+\s*=\s*(.+?)\s*(?:#.*)?$")
PCD_VAL_RE = re.compile(r"^\s*g\w+TokenSpaceGuid\.\w+\s*\|(.+)$")
BITWISE = re.compile(r"(?<!&)&(?!&)|(?<!\|)\|(?!\|)|~|\^")
FDF_COMMENT_INCLUDE = re.compile(r"^\s*#\s*!include\s+(\S+)")


def strip_comments(line):
    i = line.find("//")
    if i >= 0:
        line = line[:i]
    i = line.find("#")
    if i >= 0:
        line = line[:i]
    return line


def has_bitwise(expr):
    expr = expr.replace("&&", "").replace("||", "")
    return bool(BITWISE.search(expr))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    args = ap.parse_args()
    root = Path(args.root).resolve()

    errors, warns = [], []

    for p in root.rglob("*"):
        if ".git" in p.parts or "MU_BASECORE" in p.parts or "MU_PLUS" in p.parts:
            continue
        rel = p.relative_to(root).as_posix()
        if not rel.startswith(LOCAL_PREFIXES):
            continue

        is_fdf = p.suffix == ".fdf" or p.name.endswith(".fdf.inc")
        is_dsc = p.suffix == ".dsc" or (p.name.endswith(".inc") and not is_fdf)

        try:
            lines = p.read_text(errors="ignore").splitlines()
        except OSError:
            continue

        for no, raw in enumerate(lines, 1):
            line = raw.rstrip()

            if is_fdf:
                m = FDF_COMMENT_INCLUDE.match(line)
                if m and re.search(r"\.(inc|dsc|fdf)\b", m.group(1)):
                    errors.append((rel, no, "FDF 注释 include 会被当真: %s" % m.group(0).strip()[:70]))

            code = strip_comments(line)

            if is_dsc:
                m = COND_RE.match(code)
                if m and has_bitwise(m.group(1)):
                    errors.append((rel, no, "条件含位运算（实测构建失败）: %s" % m.group(1).strip()[:60]))
                    continue

                m = DEFINE_VAL_RE.match(code)
                if m and has_bitwise(m.group(1)):
                    warns.append((rel, no, "DEFINE 值含位运算（建议预计算）: %s" % m.group(1).strip()[:60]))
                    continue

                m = PCD_VAL_RE.match(code)
                if m:
                    # HII 行的 | 是字段分隔符，只对字段内容判位运算
                    fields = m.group(1).split("|")
                    for f in fields:
                        if has_bitwise(f.strip()):
                            warns.append((rel, no, "PCD 字段含位运算（建议预计算）: %s" % f.strip()[:60]))
                            break

    print("root: " + str(root))
    for rel, no, msg in errors:
        print("  [ERROR] %s:%d  %s" % (rel, no, msg))
    for rel, no, msg in warns:
        print("  [WARN ] %s:%d  %s" % (rel, no, msg))
    if errors:
        print("\nFAIL: %d error, %d warning" % (len(errors), len(warns)))
        return 1
    print("\nOK: 0 error, %d warning" % len(warns))
    return 0


if __name__ == "__main__":
    sys.exit(main())
