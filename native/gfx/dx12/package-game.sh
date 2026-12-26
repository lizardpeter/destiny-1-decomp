#!/usr/bin/env bash
# Build a private launch directory from a Windows host and local game packages.
# Never put retail content in CI artifacts. A full build must
# include the complete manifest and the patch stage inventory.
full=true
case ${1-} in
    --raster-test) shift ;; # compatibility with the original full-scan invocation
    --pairs-only) full=false; shift ;;
esac
set -euo pipefail
if [[ $# != 5 ]]; then
    echo "usage: $0 [--pairs-only] d1-dx12.exe PACKAGES EBOOT DX12_TOOLS NEW_DIRECTORY" >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/../../.." && pwd)
[[ ! -e "$5" && ! -L "$5" ]] || { echo "Output already exists" >&2; exit 2; }
work=$(mktemp -d "$(dirname "$5")/.d1-dx12.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
assets="$work/game/dx12"
mkdir -p "$assets"
cp "$1" "$work/game/d1-dx12.exe"
if $full; then
    python3 -B "$root/tools/packages/dx12_raster.py" "$2" "$3" "$work/scan"
    mv "$work/scan/assets" "$work/assets"
    mv "$work/scan/"{materials.d1mt,textures.d1tx,patch-stages.tsv} "$assets/"
else
    python3 -B "$root/tools/packages/dx12_shaders.py" "$2" "$3" --builtins --materials "$assets/materials.d1mt" >"$work/assets"
    python3 -B "$root/tools/packages/dx12_textures.py" "$2" "$3" "$assets/textures.d1tx"
fi
"$4/dx12-import" "$work/cache" <"$work/assets"
bash "$root/native/gfx/dx12/compile-library.sh" "$4/dx12-export" "$work/cache" "$work/output"
verify=("$4/dx12-import" --verify "$work/output/shaders.d1dx" "$assets/materials.d1mt")
if $full; then
    "${verify[@]}" "$work/scan/keys" <"$work/assets"
    bash "$root/native/gfx/dx12/compile-patches.sh" "$work/scan" "$4" "$work/output/shaders.d1dx" "$assets/patches.d1pt"
else
    "${verify[@]}" <"$work/assets"
fi
mv "$work/output/shaders.d1dx" "$assets/"
mv -T "$work/game" "$5"
