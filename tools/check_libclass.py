#!/usr/bin/env python3
"""LibraryClass 映射检查（静态，不需要编译）。

edk2 的规则：模块在 .inf 的 [LibraryClasses] 里**声明需要哪些库类**，
平台 DSC 的 [LibraryClasses*] 里**给每个类指定实现**。漏映射 = 构建失败：
    "Library class <X> not found"

本脚本：
  1. 收集被编译的本地模块（DSC [Components]）声明的库类需求
  2. 收集整个仓库 DSC/inc 里的 类→实现 映射
  3. 报告"有需求但无实现"的类

上游包（MdePkg/MdeModulePkg/...）的映射我们看不到，
所以 KNOWN_EXTERNAL 里的类视为由 MU/edk2 提供，不报错。

用法：
  python3 tools/check_libclass.py [--root .]
"""
import argparse
import re
import sys
from pathlib import Path

MACROS = {
    "$(PLATFORM_DIRECTORY)": "Platforms/Rk3588Pkg",
    "$(RK_COMMON_ACPI_DIR)": "Silicon/Rockchip/RK3588/AcpiTables",
}
LOCAL_PREFIXES = ("Platforms/", "Silicon/Rockchip/")
INF_RE = re.compile(r"([A-Za-z0-9_$()/.\-]+\.inf)")
CLASS_RE = re.compile(r"^\s*([A-Za-z0-9_]+)\s*\|\s*([A-Za-z0-9_$()/.\-]+\.inf)")
DECL_RE = re.compile(r"^\s*([A-Za-z0-9_]+)\s*$")
SECTION_RE = re.compile(r"^\[([^\]]+)\]", re.M)

# 由 MU_BASECORE / edk2 平台包提供的库类（我们看不到它们的映射）
KNOWN_EXTERNAL = {
    # 基础
    "BaseLib", "BaseMemoryLib", "DebugLib", "DebugPrintErrorLevelLib", "PrintLib",
    "PcdLib", "IoLib", "PciLib", "PciExpressLib", "PciSegmentLib", "TimerLib",
    "UefiLib", "UefiBootServicesTableLib", "UefiRuntimeServicesTableLib",
    "UefiDriverEntryPoint", "UefiApplicationEntryPoint", "DevicePathLib",
    "MemoryAllocationLib", "HobLib", "DxeServicesLib", "DxeServicesTableLib",
    "DxeCoreEntryPoint", "DxeCoreHobLib", "DxeCoreMemoryAllocationLib",
    "DxeCorePerformanceLib", "PerformanceLib", "ReportStatusCodeLib",
    "SerialPortLib", "RealTimeClockLib", "TimeBaseLib", "CapsuleLib",
    "PlatformBootManagerLib", "PlatformBootManagerLibNull", "UefiBootManagerLib",
    "VariablePolicyLib", "TpmMeasurementLib", "AuthVariableLib",
    "SecureBootVariableLib", "SecureBootVariableProvisionLib",
    "PlatformPKProtectionLib", "HashLib", "RngLib", "CpuLib", "SynchronizationLib",
    "RegisterFilterLib", "CacheMaintenanceLib", "NonDiscoverableDeviceRegistrationLib",
    "CustomizedDisplayLib", "FrameBufferBltLib", "BmpSupportLib", "SortLib",
    "DxeRngLib", "RtcLib", "PlatformSecureLib", "SecureBootVariableLib",
    "FdtLib", "ArmLib", "ArmGicLib", "ArmSmcLib", "ArmMonitorLib", "ArmMmuLib",
    "ArmGenericTimerCounterLib", "ArmPlatformLib", "ArmVirtLib", "AcpiLib",
    "FileHandleLib", "ShellLib", "HandleParsingLib", "UefiShellLib",
    "PeCoffGetEntryPointLib", "PeCoffExtraActionLib", "PeCoffLib",
    "ImagePropertiesRecordLib", "MmSupervisorLib", "AdvancedLoggerLib",
    "MmUnblockMemoryLib", "VariableFlashInfoLib", "MpInitLib", "CpuExceptionHandlerLib",
    "PlatformHookLib", "PlatformPeiLib", "MemoryTypeInformationChangeLib",
    "FvReadFileLib", "VariableReadLib", "MmCommunicationLib",
}




# ---------------------------------------------------------------- 条件求值
DEFINE_RE = re.compile(r"^\s*DEFINE\s+([A-Za-z0-9_]+)\s*=\s*([^\s#]+)", re.M)
IMPLICIT_RE = re.compile(r"^\s*([A-Z][A-Z0-9_]{2,})\s*=\s*([^\s#]+)", re.M)


def collect_defines(root: Path):
    vals = {}
    for p in root.rglob("*"):
        if ".git" in p.parts or "MU_BASECORE" in p.parts or "MU_PLUS" in p.parts:
            continue
        if not (p.suffix == ".dsc" or p.name.endswith(".inc") or p.suffix == ".fdf"):
            continue
        t = strip_comments(p.read_text(errors="ignore"))
        for m in DEFINE_RE.finditer(t):
            vals[m.group(1)] = m.group(2).strip()
        for m in IMPLICIT_RE.finditer(t):
            vals.setdefault(m.group(1), m.group(2).strip())
    return vals


def eval_cond(expr: str, vals: dict) -> bool:
    """只处理常见的 !if 形式；无法判定时保守返回 True。"""
    e = expr.strip()
    # 展开宏
    def sub(m):
        v = vals.get(m.group(1))
        return v if v is not None else "UNKNOWN"
    e = re.sub(r"\$\(([A-Za-z0-9_]+)\)", sub, e)
    if "UNKNOWN" in e:
        return True
    e = e.replace("TRUE", "True").replace("FALSE", "False")
    e = e.replace("&&", " and ").replace("||", " or ").replace("!", " not ")
    # 形如 $(X) == True  →  True == True
    try:
        return bool(eval(e, {"__builtins__": {}}, {}))  # noqa: S307
    except Exception:
        return True


def expand(line: str) -> str:
    for k, v in MACROS.items():
        line = line.replace(k, v)
    return line


def strip_comments(text: str) -> str:
    out = []
    for line in text.splitlines():
        i = line.find("#")
        out.append(line[:i] if i >= 0 else line)
    return "\n".join(out)


def sections(text):
    pos = [(m.start(), m.group(1)) for m in SECTION_RE.finditer(text)]
    for i, (p, name) in enumerate(pos):
        end = pos[i + 1][0] if i + 1 < len(pos) else len(text)
        yield name, text[p:end]


def parse_inf_decl(inf_path: Path):
    """返回该模块 [LibraryClasses] 段里声明的类名集合。"""
    try:
        text = strip_comments(inf_path.read_text(errors="ignore"))
    except OSError:
        return set()
    out = set()
    for name, body in sections(text):
        if "libraryclasses" not in name.lower():
            continue
        for line in body.splitlines():
            s = line.strip()
            if not s:
                continue
            m = DECL_RE.match(s)
            if m:
                out.add(m.group(1))
    return out


def collect_components(root: Path):
    """DSC [Components] 里的本地模块路径集合。"""
    mods = set()
    for p in root.rglob("*"):
        if ".git" in p.parts or "MU_BASECORE" in p.parts or "MU_PLUS" in p.parts:
            continue
        if not (p.suffix == ".dsc" or p.name.endswith(".inc")):
            continue
        text = strip_comments(expand(p.read_text(errors="ignore")))
        for name, body in sections(text):
            if not name.lower().startswith("components"):
                continue
            active = True
            stack = []
            for line in body.splitlines():
                t = line.strip()
                low = t.lower()
                if low.startswith("!if "):
                    cond = eval_cond(t[4:], DEFINES)
                    stack.append(active)
                    active = active and cond
                    continue
                if low.startswith("!else"):
                    if stack:
                        active = stack[-1] and not active
                    continue
                if low.startswith("!endif"):
                    if stack:
                        active = stack.pop()
                    continue
                if not active or not t or t.startswith("!"):
                    continue
                for m in INF_RE.finditer(t):
                    mod = m.group(1)
                    if mod.startswith(LOCAL_PREFIXES):
                        mods.add(mod)
    return mods


def collect_mappings(root: Path):
    """类 → 实现（来自 DSC [LibraryClasses*]）。"""
    maps = {}
    for p in root.rglob("*"):
        if ".git" in p.parts or "MU_BASECORE" in p.parts or "MU_PLUS" in p.parts:
            continue
        if not (p.suffix == ".dsc" or p.name.endswith(".inc")):
            continue
        text = strip_comments(expand(p.read_text(errors="ignore")))
        # 不只扫 [LibraryClasses] 段：edk2 允许在组件块里用 <LibraryClasses>
        # 做模块级覆盖（形如   ShellCommandLib|ShellPkg/.../UefiShellCommandLib.inf）
        for line in text.splitlines():
            m = CLASS_RE.match(line)
            if m:
                maps.setdefault(m.group(1), set()).add(m.group(2).strip())
    return maps


DEFINES = {}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    args = ap.parse_args()
    root = Path(args.root).resolve()

    global DEFINES
    DEFINES = collect_defines(root)
    comps = collect_components(root)
    maps = collect_mappings(root)

    needed = {}
    for mod in sorted(comps):
        f = root / mod
        if not f.exists():
            continue
        for cls in parse_inf_decl(f):
            needed.setdefault(cls, set()).add(mod)

    missing = {c: m for c, m in needed.items() if c not in maps and c not in KNOWN_EXTERNAL}

    print(f"root: {root}")
    print(f"本地模块: {len(comps)}  已映射库类: {len(maps)}  模块声明的库类: {len(needed)}")

    if missing:
        print(f"\n[ERROR] {len(missing)} 个库类被模块需要，但仓库里没有任何映射：")
        for cls, mods in sorted(missing.items()):
            sample = sorted(mods)[:2]
            print(f"  - {cls:42s} ← {', '.join(sample)}{' ...' if len(mods) > 2 else ''}")
        print(f"\nFAIL: {len(missing)} 个未映射库类")
        return 1

    print("\nOK: 所有被需要的本地库类都有映射（或由 MU/edk2 提供）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
