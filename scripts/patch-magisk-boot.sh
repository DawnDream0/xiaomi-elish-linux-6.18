#!/usr/bin/env bash
# 用线刷包随附的官方 APK 修补启动镜像，确保管理器和 ramdisk 中的 Magisk 来自同一版本。
set -euo pipefail

if [ "$#" -ne 3 ]; then
  echo "用法: $0 <Magisk.apk> <boot-input.img> <boot-output.img>" >&2
  exit 2
fi

stage=$(mktemp -d "${TMPDIR:-/tmp}/elish-magisk.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT

python3 - "$1" "$stage" <<'PY'
from pathlib import Path
from sys import argv
from zipfile import ZipFile

stage = Path(argv[2])
with ZipFile(argv[1]) as apk:
    for name in ("boot_patch.sh", "util_functions.sh"):
        (stage / name).write_bytes(apk.read(f"assets/{name}"))
    for name in ("busybox", "magisk", "magiskboot", "magiskinit", "init-ld"):
        binary = stage / name
        binary.write_bytes(apk.read(f"lib/arm64-v8a/lib{name}.so"))
        binary.chmod(0o755)
PY

cp "$2" "$stage/input.img"
# 用 APK 自带的静态 ARM64 工具恢复旧 ramdisk 补丁并重新修补。沿用 v2 的两个 fstab 标志。
docker run --rm --platform linux/arm64 --user "$(id -u):$(id -g)" \
  --volume "$stage:/patch" --workdir /patch \
  --env BOOTMODE=false --env OUTFD=1 --env KEEPVERITY=true --env KEEPFORCEENCRYPT=false \
  --env ASH_STANDALONE=1 --entrypoint /patch/busybox \
  "${IMAGE_NAME:-elish-kernel-builder:arm64}" ash boot_patch.sh input.img

test -s "$stage/new-boot.img"
cp "$stage/new-boot.img" "$3"
