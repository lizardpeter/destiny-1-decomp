#!/usr/bin/env bash
# Input is the temporary full scan directory, verified shader keys and raster library.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
"$2/dx12-points" "$1/vertices" <"$1/points"
"$2/dx12-patches" "$1/stages" <"$1/patch_stages"
find "$1/vertices" "$1/stages" -name '*.hlsl' -print0 |
    xargs -0 -r -P "${DX12_JOBS:-4}" -n1 bash -ec '
        stem=${0%.hlsl}
        dxc -Gis -E main -T "${stem##*.}_6_0" -Fo "$stem.dxil" "$0"
        if command -v dxv >/dev/null && [[ -x "$(command -v dxv)" ]]; then
            dxv "$stem.dxil" >/dev/null
        fi
    '
python3 -B "$root/tools/packages/dx12_patches.py" "$1" "$1/vertices" "$1/stages" "$1/keys" "$4"
"$2/dx12-check-patches" "$3" "$4"
