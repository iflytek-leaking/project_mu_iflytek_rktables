#!/usr/bin/env python3
"""静态一致性校验（不需要编译）。

检查：
  1. dsc/fdf/inf 中引用的本地路径是否真实存在
  2. PlatformBuild.py 能否通过 Python 语法检查
  3. 仓库结构是否完整
退出码非 0 表示有问题。
"""
import re
import sys
import py_compile
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# 来自 MU_BASECORE / MU_PLUS / edk2 上游的包前缀，本地没有是正常的
EXTERNAL = (
    "MdePkg/", "MdeModulePkg/", "ArmPkg/", "ArmPlatformPkg/", "EmbeddedPkg/",
    "SecurityPkg/", "UefiCpuPkg/", "NetworkPkg/", "ShellPkg/", "CryptoPkg/",
    "FatPkg/", "PcAtChipsetPkg/", "MsCorePkg/", "MsGraphicsPkg/", "PcBdsPkg",
    "MsWheaPkg/", "MfciPkg/", "AdvLoggerPkg/", "HidPkg/", "XmlSupportPkg/",
    "UefiTestingPkg/", "TpmTestingPkg/", "MdeModulePkg", "BaseTools/",
    "devicetree/",
    # edk2-platforms / 其它外部仓库（edk2-rk3588 通过子模块引入）
    "Silicon/Synopsys/", "Drivers/", "Features/", "Emulator/",
    "OvmfPkg/", "SignedCapsulePkg/", "Silicon/AMD/",
)

# 已知路径宏（与 DSC/FDF 里的 DEFINE 对应）
MACROS = {
    "$(PLATFORM_DIRECTORY)": "Platforms/Rk3588Pkg",
    "$(RK_COMMON_ACPI_DIR)": "Silicon/Rockchip/RK3588/AcpiTables",
}

TOKEN = re.compile(r"\b([A-Za-z0-9_][A-Za-z0-9_./-]*\.(?:inf|dec|dsc|fdf|inc))\b")


def scan_files():
    return [p for p in ROOT.rglob("*")
            if "MU_BASECORE" not in p.parts and "MU_PLUS" not in p.parts and "SimpleInit" not in p.parts
            if p.suffix in (".dsc", ".fdf", ".inf", ".dec", ".inc")]


def is_external(path: str) -> bool:
    return path.startswith(EXTERNAL)




ASL_INC = re.compile(r'include\s*\(\s*"([^"]+\.asl)"\s*\)')


def strip_line_comments(text: str) -> str:
    out = []
    for line in text.splitlines():
        i = line.find("//")
        out.append(line[:i] if i >= 0 else line)
    return "\n".join(out)


def check_asl_includes(problems):
    acpi_dir = ROOT / "Silicon/Rockchip/RK3588/AcpiTables"
    for f in ROOT.rglob("*.asl"):
        if ".git" in f.parts or "MU_BASECORE" in f.parts or "MU_PLUS" in f.parts:
            continue
        text = strip_line_comments(f.read_text(errors="ignore"))
        for name in ASL_INC.findall(text):
            if (f.parent / name).exists() or (acpi_dir / name).exists():
                continue
            problems.append((str(f.relative_to(ROOT)), f"asl include: {name}"))


def main() -> int:
    problems = []
    external_refs = set()
    checked = 0

    for f in scan_files():
        text = f.read_text(errors="ignore")
        for line in text.splitlines():
            s = line.strip()
            if s.startswith("#"):
                continue
            # 先在整行上展开已知宏，再分词；未知宏替换为哨兵后跳过
            expanded = line
            for k, v in MACROS.items():
                expanded = expanded.replace(k, v)
            expanded = re.sub(r"\$\([A-Za-z0-9_]+\)", "__MACRO__", expanded)

            for m in TOKEN.finditer(expanded):
                ref = m.group(1)
                if "__MACRO__" in ref or "/" not in ref:
                    continue
                if is_external(ref):
                    external_refs.add(ref)
                    continue
                checked += 1
                # 模拟 PACKAGES_PATH：仓库根之外，Platforms/、Silicon/* 与 SimpleInit/ 也是搜索根
                roots = [
                    ROOT,
                    ROOT / "Platforms",
                    ROOT / "Silicon" / "Rockchip",
                    ROOT / "Silicon" / "Rockchip" / "RK3588",
                    ROOT / "SimpleInit",
                ]
                if not any((r / ref).exists() for r in roots):
                    problems.append((str(f.relative_to(ROOT)), ref))

    # Python 语法
    for py in ROOT.rglob("*.py"):
        if "MU_BASECORE" in py.parts or "MU_PLUS" in py.parts or "SimpleInit" in py.parts:
            continue
        try:
            py_compile.compile(str(py), cfile=tempfile.mktemp(), doraise=True)
        except Exception as e:  # noqa: BLE001
            problems.append((str(py.relative_to(ROOT)), f"python: {e}"))

    print(f"repo      : {ROOT}")
    print(f"files     : {len(scan_files())} 个 .dsc/.fdf/.inf/.dec/.inc")
    print(f"local refs: {checked} 个，外部引用 {len(external_refs)} 个（MU_BASECORE/上游，跳过）")

    # 结构必备项
    required = [
        "Platforms/Rk3588Pkg/Rk3588Pkg.dsc",
        "Platforms/Rk3588Pkg/Rk3588Pkg.fdf",
        "Platforms/Rk3588Pkg/Rk3588Pkg.dec",
        "Platforms/Rk3588Pkg/PlatformBuild.py",
        "Silicon/Rockchip/RockchipPkg.dec",
        "Silicon/Rockchip/RK3588/RK3588.dec",
        "Silicon/Rockchip/RK3588/RK3588Platform.dsc.inc",
    ]
    for r in required:
        if not (ROOT / r).exists():
            problems.append(("<structure>", r))

    check_asl_includes(problems)

    if problems:
        print(f"\nFAIL: {len(problems)} 个问题")
        for where, what in problems:
            print(f"  - {where}: {what}")
        return 1

    print("\nOK: 本地引用全部存在，Python 语法通过，结构完整")
    return 0


if __name__ == "__main__":
    sys.exit(main())
