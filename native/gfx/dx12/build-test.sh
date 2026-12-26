#!/usr/bin/env bash
# From the checkout root. Run in an empty output directory via DX12_OUT.
set -euo pipefail
root=$PWD
: "${SPIRV_CROSS:?path to SPIRV-Cross 7affe74d77f93a622bb5002789d5332d32e512ee}"
: "${LLVM_MINGW:?path to llvm-mingw}"
mkdir -p "${DX12_OUT:-build/dx12}"
cd "${DX12_OUT:-build/dx12}"
gfx="$root/native/gfx"
tests="$root/native/tests"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
out=$PWD
cd "$work"
assets=("$gfx/dx12/assets.cpp" "$gfx/backend/engine_shaders.cpp" "$gfx/gcn_decode.cpp")
includes=(-I"$root/include" -I"$root/native/src" -I"$gfx")
g++ -std=c++20 -O0 -c "${includes[@]}" -I"$SPIRV_CROSS" -DD1_RECOMPILER_HASH='"dx12-test"' \
    "$SPIRV_CROSS"/{spirv_cross,spirv_parser,spirv_cross_parsed_ir,spirv_cfg,spirv_glsl,spirv_hlsl}.cpp \
    "$gfx"/{spirv,recompile}.cpp "$gfx/dx12/shader.cpp" "$gfx/backend/shader_library.cpp" "${assets[@]}"
g++ -std=c++20 "${includes[@]}" "$tests/dx12_shaders.cpp" ./*.o -lzstd -o shaders
g++ -std=c++20 -I"$gfx" "$gfx/dx12/export.cpp" ./*.o -lzstd -o "$out/dx12-export"
./shaders
sha256sum fixture.library >before
bash "$gfx/dx12/compile-library.sh" "$out/dx12-export" fixture.library compiled
sha256sum -c before
head -c -1 fixture.library >bad.library
if "$out/dx12-export" bad.library invalid; then exit 1; fi
g++ -std=c++20 -Wall -Wextra -Werror -O2 "${includes[@]}" "$tests/dx12_library.cpp" assets.o engine_shaders.o gcn_decode.o -o library-test
./library-test compiled/shaders.d1dx
cp compiled/shaders.d1dx "$out/"
cd "$out"
"$LLVM_MINGW/bin/x86_64-w64-mingw32-clang++" -std=c++20 -DD1_DX12 -Wall -static \
    "${includes[@]}" "${assets[@]}" -I"$root/enhanced/evil/shared/engine/source" \
    "$gfx/dx12/device.cpp" "$gfx/dx12/context.cpp" "$gfx/dx12/display.cpp" "$gfx/dx12/targets.cpp" "$gfx/dx12/queries.cpp" "$tests/dx12_device.cpp" -ld3d12 -ldxgi -o dx12.exe
"$LLVM_MINGW/bin/llvm-objdump" -p dx12.exe >imports.txt
if grep -qi 'DLL Name:.*vulkan' imports.txt; then exit 1; fi

# Compile the enhanced device layer separately. Track the actual external
# renderer calls still missing in this executable, including ABI mismatches.
export LC_ALL=C
"$LLVM_MINGW/bin/x86_64-w64-mingw32-clang++" -std=c++20 -DD1_DX12 \
    "${includes[@]}" -I"$root/src" -c "$root/enhanced/evil/shared/engine/source/engine/gfx/device_context.cpp" -o "$work/engine.o"
nm="$LLVM_MINGW/bin/llvm-nm"
"$nm" --undefined-only --format=just-symbols "$work/engine.o" | grep -E '^_ZN2d1[0-9]+(native_|device_list_)' | sort -u >"$work/required"
"$nm" --defined-only --format=just-symbols dx12.exe | sort -u >"$work/defined"
comm -23 "$work/required" "$work/defined" | "$LLVM_MINGW/bin/llvm-cxxfilt" >missing-device-calls.txt
if grep -E 'native_(device_capture_record|queue_submit|dx12_)' missing-device-calls.txt; then exit 1; fi
printf 'Enhanced device calls still unlinked: %s of %s\n' "$(wc -l <missing-device-calls.txt)" "$(wc -l <"$work/required")"
