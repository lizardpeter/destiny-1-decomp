#!/usr/bin/env bash
# Build a private launch directory from a Windows host and local game packages.
# Never publish an incomplete package or put retail content in CI artifacts.
set -euo pipefail
if [[ $# != 5 ]]; then
    echo "usage: $0 d1-dx12.exe PACKAGES EBOOT DX12_TOOLS NEW_DIRECTORY" >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/../../.." && pwd)
[[ ! -e "$5" && ! -L "$5" ]] || { echo "Output already exists" >&2; exit 2; }
work=$(mktemp -d "$(dirname "$5")/.d1-dx12.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
assets="$work/game/dx12"
mkdir -p "$assets"
cp "$1" "$work/game/d1-dx12.exe"
python3 -B "$root/tools/packages/dx12_shaders.py" "$2" "$3" --builtins --materials "$assets/materials.d1mt" >"$work/assets"
"$4/dx12-import" "$work/cache" <"$work/assets"
bash "$root/native/gfx/dx12/compile-library.sh" "$4/dx12-export" "$work/cache" "$work/output"
"$4/dx12-import" --verify "$work/output/shaders.d1dx" "$assets/materials.d1mt" <"$work/assets"
mv "$work/output/shaders.d1dx" "$assets/"
python3 -B "$root/tools/packages/dx12_textures.py" "$2" "$3" "$assets/textures.d1tx"
mv -T "$work/game" "$5"
