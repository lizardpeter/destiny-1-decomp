#!/usr/bin/env bash
# Usage: bash compile-library.sh path/to/dx12-export library output-directory
set -euo pipefail
"$1" "$2" "$3"
for path in "$3"/*.hlsl; do
    stem=${path%.hlsl}
    dxc -E main -T "${stem##*.}_6_0" -Fo "$stem.dxil" "$path"
done
"$1" "$2" "$3" --pack
