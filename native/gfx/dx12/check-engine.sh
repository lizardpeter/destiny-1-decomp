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
"$tools/llvm-nm" --defined-only --format=just-symbols "$out/libd1_dx12.a" "$work"/*.o | sort -u >"$work/defined"
comm -23 "$work/required" "$work/defined" | "$tools/llvm-cxxfilt" >"$out/missing-graphics-calls.txt"
printf 'Enhanced graphics calls still unlinked: %s of %s\n' "$(wc -l <"$out/missing-graphics-calls.txt")" "$(wc -l <"$work/required")"
cat "$out/missing-graphics-calls.txt"
test ! -s "$out/missing-device-calls.txt"
test ! -s "$out/missing-graphics-calls.txt"

# Validate both directions against real host objects. No fixture symbols
# may satisfy a runtime reference. This does not link or boot the game.
mkdir "$work/host"
for path in native/src/{hooks,engine_memory,native_input}.cpp "$engine"/../{frame/main_loop,tag/tag_resource_event}.cpp; do
    "$tools/x86_64-w64-mingw32-clang++" -std=c++20 -DD1_DX12 -Iinclude -Isrc -Inative/src -Inative/gfx \
        -c "$path" -o "$work/host/$(basename "$path" .cpp).o"
done
nm="$tools/llvm-nm"
"$nm" --undefined-only --format=just-symbols "$out/libd1_dx12.a" |
    grep -E '^_ZNK?2d1' | sort -u >"$work/outbound"
"$nm" --defined-only --format=just-symbols "$out/libd1_dx12.a" "$work"/host/*.o | sort -u >"$work/providers"
"$nm" --undefined-only --format=just-symbols "$work"/*.o "$work"/host/{tag_resource_event,main_loop}.o |
    grep -E '^_ZN2d1[0-9]+(frame_latency|native_texture_mips_pair)' | sort -u >"$work/frame"
{
    comm -23 "$work/outbound" "$work/providers"
    comm -23 "$work/frame" "$work/defined"
} | "$tools/llvm-cxxfilt" >"$out/missing-runtime-calls.txt"
printf 'Unresolved runtime and pacing calls: %s\n' "$(wc -l <"$out/missing-runtime-calls.txt")"
cat "$out/missing-runtime-calls.txt"
test ! -s "$out/missing-runtime-calls.txt"
