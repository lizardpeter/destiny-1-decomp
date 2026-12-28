#!/usr/bin/env bash
# Usage: bash compile-library.sh path/to/dx12-export library output-directory
set -euo pipefail
"$1" "$2" "$3"
# DXC processes do not share state. Keep their output separate and wait
# for every variant before packing, including all generated geometry stages.
find "$3" -maxdepth 1 -name '*.hlsl' -print0 |
    xargs -0 -r -P "${DX12_JOBS:-4}" -n1 bash -ec '
        stem=${0%.hlsl}
        dxc -Gis -E main -T "${stem##*.}_6_0" -Fo "$stem.dxil" "$0"
        if command -v dxv >/dev/null && [[ -x "$(command -v dxv)" ]]; then
            dxv "$stem.dxil" >/dev/null
        fi
    '
"$1" "$2" "$3" --pack
