#!/usr/bin/env bash
# 重建 R0 采集用的静态 ARM strace，产物 Vendor/Linux/tools/third_party/strace-arm（该目录不入库）。
# 版本与参数复现 2026-10-28 采集所用构建：strace 6.17，arm-none-linux-gnueabihf 静态链接，
# 目标为旧 X1（Cortex-A7，内核 3.18）。源码包按 SHA256 校验，不一致即退出。
set -euo pipefail

VERSION=6.17
SHA256=0a7c7bedc7efc076f3242a0310af2ae63c292a36dd4236f079e88a93e98cb9c0
URL="https://github.com/strace/strace/releases/download/v${VERSION}/strace-${VERSION}.tar.xz"
HOST=${HOST:-arm-none-linux-gnueabihf}

command -v "${HOST}-gcc" >/dev/null || { echo "缺少交叉编译器 ${HOST}-gcc，请先加入 PATH" >&2; exit 1; }

DIR="$(cd "$(dirname "$0")/.." && pwd)/third_party"
mkdir -p "$DIR"
cd "$DIR"

TARBALL="strace-${VERSION}.tar.xz"
if [ ! -f "$TARBALL" ]; then
    curl -fL --retry 3 -o "$TARBALL.part" "$URL"
    mv "$TARBALL.part" "$TARBALL"
fi
echo "${SHA256}  ${TARBALL}" | sha256sum -c - >/dev/null || { echo "${TARBALL} 校验失败" >&2; exit 1; }

rm -rf "strace-${VERSION}" strace-build
tar -xf "$TARBALL"
mkdir strace-build
(
    cd strace-build
    "../strace-${VERSION}/configure" --host="$HOST" --enable-mpers=no LDFLAGS=-static 'CFLAGS=-O2 -mcpu=cortex-a7'
    make -j"$(nproc)"
)
"${HOST}-strip" -o strace-arm strace-build/src/strace
file strace-arm
