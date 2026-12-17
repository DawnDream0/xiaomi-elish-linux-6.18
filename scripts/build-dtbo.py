#!/usr/bin/env python3
"""构建适配小米平板 5 Pro / 5 Pro 5G V816 ABL 的最小合法 DTBO 镜像。

elish 使用 board-id <0x2f 0x00> 与 chosen 属性 elish-linux-618；
enuma 使用 board-id <0x2e 0x00> 与 chosen 属性 enuma-linux-618。
"""

import argparse
import os
import struct
import subprocess

OVERLAY_TEMPLATE = """/dts-v1/;

/ {{
\tqcom,board-id = <{board_id}>;

\tfragment@0 {{
\t\ttarget = <0xffffffff>;

\t\t__overlay__ {{
\t\t\t{prop} = <0x01>;
\t\t}};
\t}};

\t__fixups__ {{
\t\tchosen = "/fragment@0:target:0";
\t}};
}};
"""

DT_TABLE_MAGIC = 0xD7B7AB1E


def parse_board_id(text: str) -> str:
    """Accept '0x2f' / '0x2f,0x00' / '0x2f 0x0' and return a DTS cell list."""
    parts = [p.strip() for p in text.replace(",", " ").split() if p.strip()]
    if len(parts) == 1:
        parts.append("0x00")
    if len(parts) != 2:
        raise ValueError("board-id 需为两个 32 位值，例如 0x2e 0x00")
    return ", ".join(parts)


def build_dtbo(out_path: str, board_id: str, prop: str) -> None:
    overlay_dts = OVERLAY_TEMPLATE.format(board_id=parse_board_id(board_id), prop=prop)
    dtbo_blob = subprocess.check_output(
        ["dtc", "-I", "dts", "-O", "dtb"],
        input=overlay_dts.encode("utf-8"),
        stderr=subprocess.DEVNULL,
    )
    hdr_size = 32
    entry_size = 32
    entry_count = 1
    entries_offset = hdr_size
    dt_offset = hdr_size + entry_size
    total_size = dt_offset + len(dtbo_blob)
    page_size = 4096

    hdr = struct.pack(
        ">8I",
        DT_TABLE_MAGIC,
        total_size,
        hdr_size,
        entry_size,
        entry_count,
        entries_offset,
        page_size,
        0,
    )
    entry = struct.pack(">8I", len(dtbo_blob), dt_offset, 0, 0, 0, 0, 0, 0)
    raw = hdr + entry + dtbo_blob
    padded = raw + b"\x00" * (((len(raw) + page_size - 1) // page_size) * page_size - len(raw))

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(padded)
    print(f"[build-dtbo] 已生成 {out_path} ({len(padded)} B, dtbo={len(dtbo_blob)} B, board-id={board_id}, prop={prop})")


def main() -> int:
    p = argparse.ArgumentParser(description="生成 V816 ABL 兼容的 dtbo.img")
    p.add_argument("--out", default="dist/dtbo-6.18.32-elish.img")
    p.add_argument("--board-id", default="0x2f 0x00", help="qcom,board-id 两个 cell，默认 elish 的 0x2f 0x00；enuma 用 0x2e 0x00")
    p.add_argument("--prop", default="elish-linux-618", help="chosen 标记属性名，enuma 用 enuma-linux-618")
    args = p.parse_args()
    build_dtbo(args.out, args.board_id, args.prop)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())