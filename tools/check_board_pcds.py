#!/usr/bin/env python3
"""板级 PCD / 宏定义静态检查（不需要编译）。

设计动机：在 RK3588 移植过程中连续踩到 5 个"默认值静默关功能"的坑，
编译器一个都不报，只有上机才暴露。本脚本把这些经验固化成可执行检查。

检查项：
  A. 必须由板级显式覆盖的 PCD 是否真的设置了（REQUIRED_PCDS）
  B. dsc/fdf/inc 里 $(NAME) 引用的宏是否有定义（DEFINE、!ifndef 默认值，或 [Defines] 段的 NAME = value）
  C. dec 里"危险默认值"的 PCD 既未设置也不在允许清单里 → 警告

用法：
  python3 tools/check_board_pcds.py [--root .] [--strict]
退出码 0 = 通过；1 = 有 error（--strict 时 warning 也算失败）
"""
import argparse
import re
import sys
from pathlib import Path

# ---------------------------------------------------------------- A. 必须设置
# 每一条都对应一个真实踩过的坑（或审计确认必须板级覆盖）。
REQUIRED_PCDS = {
    "PcdDisplayConnectors": "默认 {0x0} → mask=0 → 所有显示驱动 EFI_UNSUPPORTED",
    "PcdConfigTableModeDefault": "默认 0 → 既无 ACPI 位也无 FDT 位 → AcpiPlatformDxe 直接返回",
    "PcdComboPhy0ModeDefault": "默认 0（非 PCIe）→ Switchable=FALSE 时强制用 0 → PCIe 起不来",
    "PcdComboPhy2ModeDefault": "同上（combphy2 → pcie2x1l1/SSD）",
    "PcdDwcSdhciDisableHs400": "默认 FALSE → 但本板只支持 HS200",
    "PcdRtc8563Bus": "默认 0 → HYM8563 在 I2C6，总线号不对驱动匹配不到",
    "PcdUsbDpPhy0Supported": "默认 FALSE → UsbDpPhyDxe 整段跳过 → Type-C 掉到 USB2",
}

# 这些宏必须由板级 DEFINE（或被测文件里 !ifndef 给默认值），否则构建报错
REQUIRED_DEFINES = {
    "RK_SD_ENABLE": "本板无 SD 槽且 RkSdmmcDxe 抢 GPIO0_A4（霍尔中断）",
    "RK_PCA95XX_ENABLE": "上游只在 !if 里引用、没有默认值 —— 缺定义必炸",
}

# ------------------------------------------------------- C. 危险默认值白名单
# 默认值就是"关"的 PCD，如果本平台确实不需要，可以列在这里免除警告。
DANGEROUS_OK = {
    "PcdPcie30Supported",          # RK3588S 没有 PCIe3 PHY
    "PcdPcie30x2Supported",
    "PcdPcie30PhyModeDefault",
    "PcdPcie30PhyModeSwitchable",
    "PcdComboPhy1Switchable",      # combphy1 未接线
    "PcdComboPhy1ModeDefault",
    "PcdGmac0Supported",           # 无以太网
    "PcdGmac1Supported",
    "PcdGmac0TxDelay", "PcdGmac0RxDelay",
    "PcdGmac1TxDelay", "PcdGmac1RxDelay",
    "PcdI2S0Supported", "PcdI2S1Supported",
    "PcdHasOnBoardFanOutput",      # 平板无风扇
    "PcdFdtCompatModeDefault",     # 纯 ACPI（D5）
    "PcdFdtForceGopDefault",
    "PcdFdtSupportOverridesDefault",
    "PcdFdtOverrideFixupDefault",
    "PcdFdtOverrideBasePathDefault",
    "PcdFdtOverrideOverlayPathDefault",
    "PcdDisplayForceOutputDefault",
    "PcdDisplayDuplicateOutputDefault",
    "PcdHdmiSignalingModeDefault",
    "PcdAcpiPcieEcamCompatModeDefault",  # AUTO 是合理默认
    "PcdDisplayRotationDefault",
    "PcdDP0LaneMux", "PcdDP1LaneMux",
    # 以下经审计确认：本平台不需要 / 或由运行时自行设置
    "PcdDp1LaneMux",                 # 只用 DP0 altmode
    "PcdDwcSdhciForceHighSpeed",     # eMMC 走 HS200 默认档即可
    "PcdFitImageFlashAddress",       # 打包时由 --pcd 传入，不进板级 DSC
    "PcdI2cDemoAddresses", "PcdI2cDemoBuses",   # demo 驱动不用
    "PcdNvStoragePreferSpiFlash",    # 不碰 SPI NOR（D9 约束）
    "PcdPca95xxAddress", "PcdPca95xxBus",       # 无 PCA9555
    "PcdPcieEcamCompliantSegmentsMask",  # 运行时由 PciHostBridgeInit.c:529 写入
    "PcdRk860xRegulatorAddresses", "PcdRk860xRegulatorBuses",
    "PcdRk860xRegulatorTags",        # CPU 轨交给 SCMI voltage domain（见表 5）
    "PcdRkSdmmcCardDetectBroken",    # SD 已整体裁剪（D10）
    "PcdUsbDpPhy1Supported",         # 只用 usbdp_phy0
}

PCD_RE = re.compile(r"(g[A-Za-z0-9]+TokenSpaceGuid)\.([A-Za-z0-9_]+)\|([^|\s]+)")
MACRO_RE = re.compile(r"\$\(([A-Za-z0-9_]+)\)")
DEFINE_RE = re.compile(r"^\s*DEFINE\s+([A-Za-z0-9_]+)\s*=", re.M)
IFNDEF_RE = re.compile(r"^\s*!ifndef\s+([A-Za-z0-9_]+)", re.M)
# DSC 的 [Defines] 段允许省略 DEFINE 关键字：  PLATFORM_DIRECTORY = ...
IMPLICIT_DEFINE_RE = re.compile(r"^\s*([A-Z][A-Z0-9_]{2,})\s*=", re.M)


def collect(root: Path):
    """返回 (已设置 PCD 名集合, 已定义宏集合, 被引用宏集合, 各文件文本)。"""
    pcd_set, defines, refs, files = set(), set(), {}, []
    for p in root.rglob("*"):
        if p.suffix not in (".dsc", ".fdf", ".inc", ".dec"):
            continue
        if ".git" in p.parts or "MU_BASECORE" in p.parts or "MU_PLUS" in p.parts:
            continue
        try:
            text = p.read_text(errors="ignore")
        except OSError:
            continue
        files.append((p, text))

        # 只有 dsc/fdf/inc 里的赋值才算"板级设置"；.dec 里的是默认值声明
        if p.suffix != ".dec":
            for m in PCD_RE.finditer(text):
                pcd_set.add(m.group(2))
        defines.update(DEFINE_RE.findall(text))
        defines.update(IFNDEF_RE.findall(text))
        defines.update(IMPLICIT_DEFINE_RE.findall(text))
        for m in MACRO_RE.finditer(text):
            refs.setdefault(m.group(1), set()).add(p)

    return pcd_set, defines, refs, files


def parse_dec_defaults(root: Path):
    """从 dec 里抽取 PCD 名 → 默认值字符串。"""
    defaults = {}
    pat = re.compile(r"^\s*g[A-Za-z0-9]+TokenSpaceGuid\.([A-Za-z0-9_]+)\|([^|]+)\|", re.M)
    for p in root.rglob("*.dec"):
        if ".git" in p.parts or "MU_BASECORE" in p.parts or "MU_PLUS" in p.parts:
            continue
        for m in pat.finditer(p.read_text(errors="ignore")):
            defaults.setdefault(m.group(1), m.group(2).strip())
    return defaults


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    ap.add_argument("--strict", action="store_true")
    args = ap.parse_args()

    root = Path(args.root).resolve()
    pcd_set, defines, refs, files = collect(root)
    defaults = parse_dec_defaults(root)

    errors, warnings = [], []

    # A. 必须设置的 PCD
    for name, why in REQUIRED_PCDS.items():
        if name not in pcd_set:
            errors.append(f"[PCD] 未设置 {name} —— {why}")

    # B. 宏引用必须有定义
    #     只检查板级/平台层的文件（Silicon 下的是上游代码，宏由上游自己保证）
    for name, where in sorted(refs.items()):
        if name in defines:
            continue
        local_files = [p for p in where if "Platforms" in p.parts]
        if not local_files:
            continue
        errors.append(
            f"[MACRO] $({name}) 在 {len(local_files)} 个平台文件里被引用，但全仓库没有定义"
        )

    # B2. 指定必须显式定义的宏
    for name, why in REQUIRED_DEFINES.items():
        if name not in defines:
            errors.append(f"[MACRO] 未定义 {name} —— {why}")

    # C. 危险默认值警告
    for name, default in sorted(defaults.items()):
        if name in DANGEROUS_OK or name in pcd_set:
            continue
        d = default.replace(" ", "").lower()
        if d in ("0", "false", "l\"\"", "{0x0}"):
            warnings.append(f"[WARN] {name} 默认 {default} 且未被板级覆盖（如确认不需要，加入 DANGEROUS_OK）")

    print(f"root: {root}")
    print(f"扫描文件: {len(files)}  已设置 PCD: {len(pcd_set)}  已定义宏: {len(defines)}")
    for w in warnings:
        print("  " + w)
    for e in errors:
        print("  " + e)

    if errors:
        print(f"\nFAIL: {len(errors)} 个 error, {len(warnings)} 个 warning")
        return 1
    if warnings and args.strict:
        print(f"\nFAIL(strict): {len(warnings)} 个 warning")
        return 1
    print(f"\nOK: 0 error, {len(warnings)} warning")
    return 0


if __name__ == "__main__":
    sys.exit(main())
