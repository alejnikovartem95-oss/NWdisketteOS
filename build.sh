#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

require_cmd() {
    if ! command -v "$1" >/dev/null 2>&1; then
        echo "ERROR: missing required tool: $1" >&2
        exit 1
    fi
}

for tool in nasm gcc ld objcopy make dd python3; do
    require_cmd "$tool"
done

if ! command -v genisoimage >/dev/null 2>&1 && \
   ! command -v mkisofs >/dev/null 2>&1 && \
   ! command -v xorrisofs >/dev/null 2>&1; then
    echo "ERROR: missing ISO tool (genisoimage/mkisofs/xorrisofs)" >&2
    exit 1
fi

make clean
make all

for image in build/nwdisketteos.img build/nwdisketteos.iso; do
    if [ ! -s "$image" ]; then
        echo "ERROR: expected image was not created: $image" >&2
        exit 1
    fi
done

echo "Build complete:"
ls -lh build/nwdisketteos.img build/nwdisketteos.iso
