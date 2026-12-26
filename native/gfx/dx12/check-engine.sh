#!/usr/bin/env bash
# Run from the checkout root after build-test.sh. Inspect Windows COFF
# symbols, including parameter types, for each enhanced graphics unit.
set -euo pipefail
export LC_ALL=C
: "${LLVM_MINGW:?path to llvm-mingw}"
out=${DX12_OUT:-build/dx12}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
tools=$LLVM_MINGW/bin
engine=enhanced/evil/shared/engine/source/engine/gfx
for path in "$engine"/*.cpp; do
    "$tools/x86_64-w64-mingw32-clang++" -std=c++20 -DD1_DX12 -Iinclude -Isrc -Inative/src -Inative/gfx \
        -c "$path" -o "$work/$(basename "$path" .cpp).o"
done
"$tools/llvm-nm" --undefined-only --format=just-symbols "$work"/*.o |
    grep -E '^_ZN2d1[0-9]+(native_|device_list_)' | sort -u >"$work/required"
"$tools/llvm-nm" --defined-only --format=just-symbols "$out/dx12.exe" "$work"/*.o | sort -u >"$work/defined"
comm -23 "$work/required" "$work/defined" | "$tools/llvm-cxxfilt" >"$out/missing-graphics-calls.txt"
printf 'Enhanced graphics calls still unlinked: %s of %s\n' "$(wc -l <"$out/missing-graphics-calls.txt")" "$(wc -l <"$work/required")"
cat "$out/missing-graphics-calls.txt"
test ! -s "$out/missing-device-calls.txt"
