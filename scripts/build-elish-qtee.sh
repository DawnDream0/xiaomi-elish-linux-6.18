#!/usr/bin/env bash
# 只构建可卸载的 QTEE 模块。复用目标内核导出符号和签名证书，不修改内核配置或启动镜像。
set -euo pipefail
cd "$(dirname "$0")/.."
: "${ELISH_MODULE_SIGNING_KEY:?请指定当前内核使用的仓库外模块签名密钥}"
mkdir -p dist
docker run --rm \
    -v "${VOLUME_NAME:-elish-6.18.32}:/work:ro" \
    -v "$PWD/src/qtee:/adapter:ro" -v "$PWD/dist:/result" \
    -v "$ELISH_MODULE_SIGNING_KEY:/run/module.pem:ro" \
    "${IMAGE_NAME:-elish-kernel-builder:arm64}" bash -ec '
    ln -sf /bin/false /usr/bin/python3
    bash /adapter/build.sh /work/linux-6.18.32 /work/out-6.18.32 /run/module.pem /result
'
