#!/usr/bin/env bash
set -euo pipefail
for stage in vs hs ds ps; do
    dxc -Gis -WX -E "$stage" -T "${stage}_6_0" -Vn "patch_$stage" -Fh "$1/patch_$stage.h" \
        -Fo "$1/patch_$stage.dxil" "$(dirname "$0")/dx12_patch.hlsl"
    if command -v dxv >/dev/null; then dxv "$1/patch_$stage.dxil"; fi
done
