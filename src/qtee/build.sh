#!/usr/bin/env bash
# 在构建容器中用本次内核的 ABI 和签名密钥编译。仅临时副本参与兼容适配。
set -euo pipefail
kernel=$1
out=$2
key=$3
result=$4
cmp "$out/certs/signing_key.x509" <(openssl x509 -in "$key" -outform der)
mkdir -p /tmp/drivers/tee
cp -a "$kernel/drivers/tee/qcomtee" /tmp/drivers/tee/
patch -d /tmp -p1 --batch --forward --fuzz=0 < "$(dirname "$0")/elish-client.patch"
cd /tmp/drivers/tee/qcomtee
make -C "$kernel" O="$out" ARCH=arm64 M="$PWD" CONFIG_QCOMTEE=m KCFLAGS=-Werror -j6 modules
"${CROSS_COMPILE:-}strip" --strip-debug qcomtee.ko
"$out/scripts/sign-file" sha256 "$key" "$out/certs/signing_key.x509" qcomtee.ko
cp qcomtee.ko "$result/"
