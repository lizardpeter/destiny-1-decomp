#!/usr/bin/env bash
# Optional integration test using private 01.33 files. Keep derived files temporary.
set -euo pipefail
if [[ $# != 3 ]]; then
    echo "usage: $0 PACKAGES EBOOT DX12_TOOLS" >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 -B "$root/tools/packages/dx12_shaders.py" "$1" "$2" --package 0x42 --package 0x49 --package 0x179 --builtins --materials "$work/materials.d1mt" >"$work/boot.stream"
"$3/dx12-import" "$work/boot.library" <"$work/boot.stream"
bash "$root/native/gfx/dx12/compile-library.sh" "$3/dx12-export" "$work/boot.library" "$work/output"
"$3/dx12-import" --verify "$work/output/shaders.d1dx" "$work/materials.d1mt" <"$work/boot.stream"
