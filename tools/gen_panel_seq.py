#!/usr/bin/env python3
"""从板级 DTS 提取 panel-init-sequence，生成 C 数组。

原厂 DTS 里 panel-init-sequence 是一串十六进制字节（本板 2470 字节 / 429 条命令），
格式为 <type> <delay_ms> <payload_len> <payload...>。
EDK2 的 ROCKCHIP_DSI_PANEL_PROTOCOL.InitSequence 期望的正是同样的原始字节流。

用法：
  python3 tools/gen_panel_seq.py [--dts PATH] [--out PATH]
"""
import argparse
import re
import sys
from pathlib import Path

DEFAULT_DTS = "/root/gift/kernel-rk3588s/arch/arm64/boot/dts/rockchip/rk3588s-tablet-su30pro-v11.dtsi"
DEFAULT_OUT = "/root/gift/mu-rk3588/Platforms/Rk3588Pkg/Device/iflytek-su30pro/Drivers/Su30ProPanel/PanelInitSeq.h"


def extract(dts: Path):
    text = dts.read_text(errors="ignore")
    m = re.search(r"panel-init-sequence\s*=\s*\[(.*?)\];", text, re.S)
    if not m:
        raise SystemExit(f"panel-init-sequence not found in {dts}")
    toks = []
    for line in m.group(1).splitlines():
        line = line.split("//")[0]
        toks += re.findall(r"\b[0-9A-Fa-f]{2}\b", line)
    data = bytes(int(t, 16) for t in toks)

    # 顺便统计命令条数，便于注释
    i, ncmds = 0, 0
    while i + 3 <= len(data):
        ncmds += 1
        i += 3 + data[i + 2]
    return data, ncmds


def emit(data: bytes, ncmds: int, dts: Path) -> str:
    lines = []
    lines.append("/** @file")
    lines.append(" *  SU30 Pro 面板初始化序列（自动生成，勿手改）")
    lines.append(" *")
    lines.append(f" *  来源: {dts}")
    lines.append(f" *  字节数: {len(data)}   命令数: {ncmds}")
    lines.append(" *")
    lines.append(" *  格式: <type> <delay_ms> <payload_len> <payload...>")
    lines.append(" *        （与 DTS panel-init-sequence 完全一致，EDK2 侧按同样格式解析）")
    lines.append(" *")
    lines.append(" *  生成命令: python3 tools/gen_panel_seq.py")
    lines.append(" *  SPDX-License-Identifier: BSD-2-Clause-Patent")
    lines.append(" */")
    lines.append("")
    lines.append("#ifndef SU30PRO_PANEL_INIT_SEQ_H_")
    lines.append("#define SU30PRO_PANEL_INIT_SEQ_H_")
    lines.append("")
    lines.append(f"#define SU30PRO_PANEL_INIT_SEQ_LEN  {len(data)}U")
    lines.append(f"#define SU30PRO_PANEL_INIT_CMD_NUM  {ncmds}U")
    lines.append("")
    lines.append("STATIC CONST UINT8  mSu30ProPanelInitSeq[] = {")
    for off in range(0, len(data), 12):
        chunk = data[off:off + 12]
        lines.append("  " + " ".join(f"0x{b:02X}," for b in chunk))
    lines.append("};")
    lines.append("")
    lines.append("#endif /* SU30PRO_PANEL_INIT_SEQ_H_ */")
    lines.append("")
    return "\n".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--dts", default=DEFAULT_DTS)
    ap.add_argument("--out", default=DEFAULT_OUT)
    ap.add_argument("--check", action="store_true", help="只检查是否已是最新")
    args = ap.parse_args()

    dts = Path(args.dts)
    data, ncmds = extract(dts)
    content = emit(data, ncmds, dts)

    out = Path(args.out)
    if args.check:
        if out.exists() and out.read_text() == content:
            print(f"OK: {out} 已是最新（{len(data)} 字节 / {ncmds} 条命令）")
            return 0
        print(f"STALE: {out} 需要重新生成")
        return 1

    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(content)
    print(f"生成 {out}")
    print(f"  {len(data)} 字节 / {ncmds} 条命令")
    return 0


if __name__ == "__main__":
    sys.exit(main())
