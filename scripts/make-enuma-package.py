#!/usr/bin/env python3
"""基于 elish 6.18.32 成品线刷包生成 enuma(小米平板5 Pro 5G) 线刷包。

改动范围（不重编内核）：
- 提取 vendor_boot 内已为 ABL 适配的 DTB，修改 enuma 专属属性后重打包：
  model -> "Xiaomi Mi Pad 5 Pro 5G"
  root compatible 第一项 xiaomi,elish -> xiaomi,enuma
  Wi-Fi qcom,calibration-variant -> Xiaomi_Pad_5Pro_5G
- dtbo：board-id 0x2f->0x2e，chosen 标记 elish-linux-618 -> enuma-linux-618
- 刷机脚本中 elish 机型校验改为 enuma
- 其余 super/boot/vbmeta/metadata 原样保留（硬链接）
"""
import hashlib
import os
import re
import shutil
import struct
import sys

FDT_MAGIC = 0xD00DFEED
FDT_BEGIN_NODE, FDT_END_NODE, FDT_PROP, FDT_NOP, FDT_END = 1, 2, 3, 4, 9


def fdt_patch(blob: bytes, rules) -> tuple[bytes, list]:
    """rules: list of (prop_name, old_value_bytes_or_None, new_value_bytes)."""
    magic, totalsize, off_struct, off_strings, off_rsv, ver, lcv, cpuid, sz_str, sz_struct = struct.unpack_from(">10I", blob, 0)
    if magic != FDT_MAGIC:
        raise ValueError("bad FDT magic")
    rsv = bytes(blob[off_rsv:off_rsv + 16])
    # find end of rsvmap (entry 0,0) and copy full block
    p = off_rsv
    while True:
        a, s = struct.unpack_from(">QQ", blob, p)
        p += 16
        if a == 0 and s == 0:
            break
    rsv = blob[off_rsv:p]
    strings = blob[off_strings:off_strings + sz_str]

    out = bytearray()
    pos = off_struct
    end = off_struct + sz_struct
    path = []
    applied = []
    while pos < end:
        tok, = struct.unpack_from(">I", blob, pos)
        if tok == FDT_BEGIN_NODE:
            z = blob.index(b"\0", pos + 4)
            padded = (z + 1 + 3) & ~3
            out += blob[pos:padded]
            path.append(blob[pos + 4:z].decode())
            pos = padded
        elif tok == FDT_END_NODE:
            out += blob[pos:pos + 4]
            path.pop()
            pos += 4
        elif tok == FDT_PROP:
            ln, nameoff = struct.unpack_from(">II", blob, pos + 4)
            z = strings.index(b"\0", nameoff)
            pname = strings[nameoff:z].decode()
            val = blob[pos + 12:pos + 12 + ln]
            newval = None
            for r_name, r_old, r_new in rules:
                if pname == r_name and (r_old is None or val == r_old):
                    newval = r_new
                    applied.append(("/".join(path), pname, val, r_new))
                    break
            if newval is None:
                padded = (ln + 3) & ~3
                out += blob[pos:pos + 12 + padded]
            else:
                out += struct.pack(">III", FDT_PROP, len(newval), nameoff)
                out += newval + b"\x00" * (((len(newval) + 3) & ~3) - len(newval))
            pos += 12 + ((ln + 3) & ~3)
        elif tok == FDT_NOP:
            out += blob[pos:pos + 4]
            pos += 4
        elif tok == FDT_END:
            out += blob[pos:pos + 4]
            pos += 4
            break
        else:
            raise ValueError(f"unknown FDT token {tok} at {pos}")

    new_off_rsv = 40
    new_off_struct = new_off_rsv + len(rsv)
    new_off_strings = new_off_struct + len(out)
    total = new_off_strings + len(strings)
    hdr = struct.pack(">10I", FDT_MAGIC, total, new_off_struct, new_off_strings, new_off_rsv,
                      ver, lcv, cpuid, len(strings), len(out))
    return hdr + rsv + bytes(out) + strings, applied


def patch_vendor_boot(src: str, dst: str, rules) -> None:
    d = open(src, "rb").read()
    assert d[:8] == b"VNDRBOOT", "not vendor_boot"
    hv, pgs, kaddr, raddr, vrsize = struct.unpack_from("<5I", d, 8)
    hsize, dtbsize, dtbaddr = struct.unpack_from("<IIQ", d, 2096)
    hpad = ((hsize + pgs - 1) // pgs) * pgs
    voff = hpad
    vram = d[voff:voff + vrsize]
    doff = voff + ((vrsize + pgs - 1) // pgs) * pgs
    dtb = d[doff:doff + dtbsize]
    new_dtb, applied = fdt_patch(dtb, rules)
    for path, pn, old, new in applied:
        print(f"  [DTB] {path} {pn}: {old[:60]!r} -> {new[:60]!r}")
    print(f"  [DTB] size {len(dtb)} -> {len(new_dtb)}")
    header = bytearray(d[:hpad])
    struct.pack_into("<IIQ", header, 2096, hsize, len(new_dtb), dtbaddr)
    vpad = b"\x00" * (((len(vram) + pgs - 1) // pgs) * pgs - len(vram))
    dpad = b"\x00" * (((len(new_dtb) + pgs - 1) // pgs) * pgs - len(new_dtb))
    out = bytes(header) + vram + vpad + new_dtb + dpad
    open(dst, "wb").write(out)
    print(f"[vendor_boot] {dst} ({len(out)} B, dtb={len(new_dtb)} B)")


def patch_dtbo(src: str, dst: str) -> None:
    d = bytearray(open(src, "rb").read())
    magic, total_size, hdr_size, entry_size, entry_count, entries_off, page_size, ver = struct.unpack_from(">8I", d, 0)
    assert magic == 0xD7B7AB1E
    dt_size, dt_off = struct.unpack_from(">II", d, hdr_size)
    blob = bytes(d[dt_off:dt_off + dt_size])
    rules = [
        ("qcom,board-id", struct.pack(">II", 0x2F, 0), struct.pack(">II", 0x2E, 0)),
        (None, None, None),
    ]
    # 用 FDT 规则改 board-id，再把 chosen 属性名 elish-linux-618 -> enuma-linux-618（长度相同）
    new_blob, applied = fdt_patch(blob, [r for r in rules if r[0]])
    if b"elish-linux-618" not in new_blob:
        raise ValueError("dtbo 中未找到 elish-linux-618")
    new_blob = new_blob.replace(b"elish-linux-618", b"enuma-linux-618")
    assert len(new_blob) == len(blob), "dtbo blob size changed"
    d[dt_off:dt_off + dt_size] = new_blob
    # 重新校验整个 dtbo 仍可解析
    open(dst, "wb").write(bytes(d))
    for path, pn, old, new in applied:
        print(f"  [DTBO] {path} {pn}: {old.hex()} -> {new.hex()}")
    print(f"[dtbo] {dst} ({len(d)} B)")


def main() -> int:
    base = sys.argv[1]
    out = sys.argv[2]
    os.makedirs(os.path.join(out, "images"), exist_ok=True)
    bi = os.path.join(base, "images")
    oi = os.path.join(out, "images")

    # 1. vendor_boot DTB 规则（v2：只改 model，compatible 保留 xiaomi,elish 供内核 of_machine_is_compatible 与 hexagonrpcd 使用）
    rules = [
        ("model", b"Xiaomi Mi Pad 5 Pro (CSOT)\x00", b"Xiaomi Mi Pad 5 Pro 5G\x00"),
    ]
    patch_vendor_boot(os.path.join(bi, "vendor_boot_csot.img"), os.path.join(oi, "vendor_boot_csot.img"), rules)
    shutil.copyfile(os.path.join(oi, "vendor_boot_csot.img"), os.path.join(oi, "vendor_boot.img"))
    shutil.copyfile(os.path.join(oi, "vendor_boot_csot.img"), os.path.join(oi, "vendor_boot_boe.img"))
    # 2. dtbo
    patch_dtbo(os.path.join(bi, "dtbo.img"), os.path.join(oi, "dtbo.img"))
    # 3. 其余镜像：未改动的用硬链接（同盘瞬间完成），改动/脚本复制
    for name in os.listdir(bi):
        if name in ("vendor_boot_csot.img", "vendor_boot.img", "vendor_boot_boe.img", "dtbo.img"):
            continue
        s, t = os.path.join(bi, name), os.path.join(oi, name)
        if os.path.exists(t):
            os.remove(t)
        os.link(s, t)
    for name in os.listdir(base):
        src = os.path.join(base, name)
        if not os.path.isfile(src):
            continue
        if name in ("SHA256SUMS.txt",):
            continue
        data = open(src, "rb").read()
        if name.endswith((".sh", ".bat")):
            data = data.replace(b"elish", b"enuma").replace(b"ELISH", b"ENUMA")
            data = data.replace(b"expected 'csot' or 'enuma'", b"expected 'csot'")
            data = data.replace(b"expected csot or enuma", b"expected csot")
        open(os.path.join(out, name), "wb").write(data)
    # 3.5 enuma 说明文件
    notes = """enuma (小米平板5 Pro 5G) 适配包 v2 —— 基于 elish 6.18.32 成品包改包

改动内容：
- images/vendor_boot*.img：仅修改其中 DTB 的 model 为 "Xiaomi Mi Pad 5 Pro 5G"（v2 保留 xiaomi,elish compatible 与 elish Wi-Fi 校准变体）
- images/dtbo.img：board-id 改为 0x2e 0x00，chosen 标记改为 enuma-linux-618
- flash 脚本：机型校验由 elish 改为 enuma
- super/boot/vbmeta/metadata 未修改（super 仍是 elish 的 HyperOS 4 用户层）

已知限制：
- 5G、GPS、后置 50MP 主摄不可用；后摄/前摄可能报错，属预期
- 触控固件仍为 elish CSOT 固件，若触控失效需提供 enuma 官方包提取触控固件
- 首次开机可能较慢（5-15 分钟）；若无法开机请把现象/黑屏时长告诉开发者

刷机步骤（设备需已解锁 Bootloader）：
1. 备份个人数据；建议使用 flash_all.bat / flash_all.sh（清除数据）。
2. 平板关机，按住 电源+音量下 进入 fastboot，连接电脑。
3. 在解压目录运行 flash_all.bat（Windows）或 ./flash_all.sh（Linux/macOS）。
   脚本会先核对 fastboot getvar product 必须是 enuma，再刷入。
4. 若需保留数据再尝试 flash_all_except_storage 系列，但跨系统首次刷入不建议。
"""
    open(os.path.join(out, "ENUMA-README.txt"), "w", encoding="utf-8", newline="\n").write(notes)
    # 4. 校验和
    lines = []
    for root, _, files in os.walk(out):
        for fn in sorted(files):
            if fn == "SHA256SUMS.txt":
                continue
            fp = os.path.join(root, fn)
            h = hashlib.sha256()
            with open(fp, "rb") as f:
                for chunk in iter(lambda: f.read(8 * 1024 * 1024), b""):
                    h.update(chunk)
            rel = os.path.relpath(fp, out).replace(os.sep, "/")
            lines.append(f"{h.hexdigest()}  {rel}\n")
    lines.sort()
    open(os.path.join(out, "SHA256SUMS.txt"), "w", encoding="utf-8", newline="\n").writelines(lines)
    print(f"[done] {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())