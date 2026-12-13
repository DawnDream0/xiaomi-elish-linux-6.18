#!/usr/bin/env python3
"""在 elish 的 ODM 文件上合入同版本原厂 MSLg 运行时。"""

import argparse
import io
import re
import subprocess
import tarfile
from pathlib import Path


MSLG_FILES = {
    "/bin/start-rootfs.sh": "bin-start-rootfs.sh",
    "/bin/clear-wpsdata.sh": "bin-clear-wpsdata.sh",
    "/bin/clear-cajdata.sh": "bin-clear-cajdata.sh",
    "/bin/clear-caddata.sh": "bin-clear-caddata.sh",
    "/bin/set_dns.sh": "bin-set_dns.sh",
    "/etc/assets/md5.txt": "etc-assets-md5.txt",
    "/etc/assets/mslgusrimg": "etc-assets-mslgusrimg",
}
SOURCE_ROOT = Path(__file__).resolve().parents[1] / "src" / "mslg"
FIXED_MTIME = 1230768000


def read_stock_entries(sources):
    entries = {}
    for line in (sources / "stock-odm-meta.txt").read_text().splitlines():
        columns = line.split()
        if len(columns) < 9 or not (columns[-1] == "/odm" or columns[-1].startswith("/odm/")):
            continue
        mode, _, uid, gid, label, size, *_ = columns
        name = columns[-1].removeprefix("/odm") or "/"
        permissions = sum(1 << (8 - i) for i, flag in enumerate(mode[1:10]) if flag != "-")
        source = sources / "stock-odm" / name.lstrip("/")
        if mode[0] == "d":
            source = None
        elif mode[0] != "-" or source.stat().st_size != int(size):
            raise ValueError(f"原厂 ODM 条目与元数据不符 {name}")
        entries[name] = (permissions, int(uid), int(gid), label, source)
    if "/etc/build.prop" not in entries:
        raise ValueError("缺少原厂 elish ODM 的 /etc/build.prop")
    return entries


def build(sources, output):
    entries = read_stock_entries(sources)
    vendor_version = (sources / "mslg-odm-etc-build.prop").read_bytes()
    version = re.search(rb"^ro\.vendor\.mslg\.rootfs\.version=(rootfs-[\d.]+\.tgz)$", vendor_version, re.M)
    if version is None:
        raise ValueError("原厂 MSLg 没有声明 rootfs 版本")
    rootfs_name = version[1].decode()

    # 保留 elish 的 ODM 属性，只加入与随包 rootfs 对应的版本字段。
    mode, uid, gid, label, build_prop = entries["/etc/build.prop"]
    clean_props = [line for line in build_prop.read_bytes().splitlines()
                   if not line.startswith(b"ro.vendor.mslg.rootfs.version=")]
    entries["/etc/build.prop"] = (mode, uid, gid, label, b"\n".join([*clean_props, version[0], b""]))
    for directory in ("/bin", "/bin/hw", "/etc/init", "/etc/assets"):
        label = "vendor_configs_file" if directory == "/etc/init" else "vendor_file"
        entries.setdefault(directory, (0o755, 0, 0, f"u:object_r:{label}:s0", None))

    files = {**MSLG_FILES, f"/etc/assets/{rootfs_name}": f"etc-assets-{rootfs_name}"}
    for name, filename in files.items():
        source = sources / f"mslg-odm-{filename}"
        if source.stat().st_size == 0:
            raise ValueError(f"原厂 MSLg 文件为空 {source}")
        executable = name.startswith("/bin/")
        label = "mslgd_exec" if executable else "vendor_file"
        entries[name] = (0o755 if executable else 0o644, 0, 2000 if executable else 0,
                         f"u:object_r:{label}:s0", source)
    for name in ("prepare-rootfs.sh", "losetup.sh"):
        entries[f"/bin/{name}"] = (0o755, 0, 2000, "u:object_r:mslgd_exec:s0", SOURCE_ROOT / name)

    # 与已打包镜像更新工具共用启动规则，避免重连时反复挂载共享存储。
    entries["/etc/init/mslgservice.rc"] = (0o644, 0, 0, "u:object_r:vendor_configs_file:s0",
                                         SOURCE_ROOT / "mslgservice.rc")

    options = ["mkfs.erofs", "--quiet", "-b4096", "-zlzma,4", "-C262144", "--workers=6",
               f"-T{FIXED_MTIME}", "--tar=f", str(output)]
    with subprocess.Popen(options, stdin=subprocess.PIPE) as mkfs:
        with tarfile.open(fileobj=mkfs.stdin, mode="w|", format=tarfile.PAX_FORMAT) as archive:
            for name, (mode, uid, gid, label, source) in sorted(entries.items()):
                item = tarfile.TarInfo(name.lstrip("/") or ".")
                item.mode, item.uid, item.gid = mode, uid, gid
                item.mtime = FIXED_MTIME
                item.pax_headers = {"SCHILY.xattr.security.selinux": label}
                if source is None:
                    item.type = tarfile.DIRTYPE
                    archive.addfile(item)
                elif isinstance(source, bytes):
                    item.size = len(source)
                    archive.addfile(item, io.BytesIO(source))
                else:
                    item.size = source.stat().st_size
                    with source.open("rb") as artifact:
                        archive.addfile(item, artifact)
        mkfs.stdin.close()
        if mkfs.wait():
            raise RuntimeError("ODM 镜像构建失败")
    subprocess.run(["fsck.erofs", "--extract", str(output)], check=True)
    print(f"{output} ({output.stat().st_size / 1024 ** 2:.2f} MiB)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sources", type=Path, required=True, help="包含原厂 elish 文件与 MSLg 资产的目录")
    parser.add_argument("--out", type=Path, required=True, help="目标 odm.img")
    args = parser.parse_args()
    build(args.sources, args.out)
