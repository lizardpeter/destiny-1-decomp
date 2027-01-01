cmake_minimum_required(VERSION 3.16)
project(d1_native C CXX)
if(WIN32)
  enable_language(RC)  # application manifest and icon
endif()

if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  message(FATAL_ERROR "d1-native runs the game's x86-64 code directly; it needs an x86-64 host")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(Threads REQUIRED)

# NID -> name table for imports we have not implemented (log readability only).
set(IMPORT_SURFACE ${CMAKE_CURRENT_SOURCE_DIR}/../records/import_names.tsv)
set(IMPORT_NAMES ${CMAKE_CURRENT_BINARY_DIR}/import_names.inc)
add_custom_command(
  OUTPUT ${IMPORT_NAMES}
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_import_names.py ${IMPORT_SURFACE} ${IMPORT_NAMES}
  DEPENDS ${IMPORT_SURFACE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_import_names.py)

# Native renderer library: our own GCN decoder, SPIR-V builder, shader translator and Vulkan
# layer. Vulkan headers: Khronos Vulkan-Headers (header-only, fetched at configure time); the
# loader is opened at run time.
include(FetchContent)
option(D1_DX12 "Build the standalone Windows D3D12 game host" OFF)
option(D1_ENHANCED "Link enhanced/ overrides over the faithful reconstruction" ON)
if(D1_DX12 AND (NOT WIN32 OR NOT D1_ENHANCED))
  message(FATAL_ERROR "D1_DX12 requires Windows and the enhanced engine")
endif()
if(NOT D1_DX12)
FetchContent_Declare(vulkan_headers
  GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
  GIT_TAG v1.4.365
  GIT_SHALLOW TRUE)
FetchContent_GetProperties(vulkan_headers)
if(NOT vulkan_headers_POPULATED)
  FetchContent_Populate(vulkan_headers)
endif()
# zstd (BSD): the shader cache on disk is compressed (translated SPIR-V shrinks several times).
set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ZSTD_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(ZSTD_BUILD_STATIC ON CACHE BOOL "" FORCE)
set(ZSTD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ZSTD_LEGACY_SUPPORT OFF CACHE BOOL "" FORCE)
set(ZSTD_MULTITHREAD_SUPPORT OFF CACHE BOOL "" FORCE)
FetchContent_Declare(zstd
  GIT_REPOSITORY https://github.com/facebook/zstd.git
  GIT_TAG v1.5.6
  GIT_SHALLOW TRUE
  SOURCE_SUBDIR build/cmake)
FetchContent_MakeAvailable(zstd)
endif()
# mimalloc (MIT): the PC heap behind the game's malloc family (src/host_heap.cpp). Not an override of the
# host C runtime's allocator: native code keeps that one.
set(MI_OVERRIDE OFF CACHE BOOL "" FORCE)
set(MI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(MI_BUILD_OBJECT OFF CACHE BOOL "" FORCE)
set(MI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(MI_INSTALL_TOPLEVEL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(mimalloc
  GIT_REPOSITORY https://github.com/microsoft/mimalloc.git
  GIT_TAG v2.1.7
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(mimalloc)
# Opus (BSD): voice chat's codec (src/voice_chat.h).
set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_FORTIFY_SOURCE OFF CACHE BOOL "" FORCE)
set(OPUS_STACK_PROTECTOR OFF CACHE BOOL "" FORCE)
FetchContent_Declare(opus
  GIT_REPOSITORY https://github.com/xiph/opus.git
  GIT_TAG v1.5.2
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(opus)
if(D1_DX12)
  find_program(D1_DXC dxc REQUIRED)
  foreach(stage vs ps)
    if(stage STREQUAL "vs")
      set(entry vertex)
    else()
      set(entry pixel)
    endif()
    add_custom_command(OUTPUT gamma_${stage}.h
      COMMAND ${D1_DXC} -T ${stage}_6_0 -E ${entry} -Vn gamma_${stage} -Fh gamma_${stage}.h
              ${CMAKE_CURRENT_SOURCE_DIR}/gfx/dx12/gamma.hlsl
      DEPENDS gfx/dx12/gamma.hlsl VERBATIM)
  endforeach()
  add_library(d1_gfx STATIC gamma_vs.h gamma_ps.h
    gfx/dx12/assets.cpp gfx/dx12/context.cpp gfx/dx12/device.cpp gfx/dx12/display.cpp gfx/dx12/latency.cpp
    gfx/dx12/gamma.cpp gfx/dx12/package.cpp gfx/dx12/queries.cpp gfx/dx12/targets.cpp
    gfx/backend/engine_shaders.cpp gfx/gcn_decode.cpp gfx/assets/tiling.cpp)
  target_compile_definitions(d1_gfx PUBLIC D1_DX12)
  target_include_directories(d1_gfx PUBLIC gfx PRIVATE src ../include ${CMAKE_CURRENT_BINARY_DIR})
  target_link_libraries(d1_gfx PUBLIC d3d12 dxgi)
else()
add_library(d1_gfx STATIC
  gfx/gcn_decode.cpp
  gfx/spirv.cpp
  gfx/recompile.cpp gfx/own_programs.cpp
  gfx/assets/tiling.cpp
  gfx/formats.cpp
  gfx/assets/texture_asset.cpp
  gfx/renderer/api.cpp
  gfx/renderer/attachment_reads.cpp
  gfx/renderer/buffers.cpp
  gfx/renderer/device.cpp
  gfx/renderer/draws.cpp
  gfx/renderer/lists.cpp
  gfx/renderer/passes.cpp
  gfx/renderer/pipelines.cpp
  gfx/renderer/present.cpp
  gfx/renderer/queries.cpp
  gfx/renderer/render_states.cpp
  gfx/renderer/shaders.cpp
  gfx/renderer/stats.cpp
  gfx/renderer/submission.cpp
  gfx/renderer/targets.cpp
  gfx/renderer/textures.cpp
  gfx/renderer/uploads.cpp
  gfx/backend/render_targets.cpp
  gfx/backend/engine_shaders.cpp
  gfx/backend/gpu_memory.cpp
  gfx/backend/video_memory.cpp
  gfx/backend/images.cpp
  gfx/backend/render_sync.cpp
  gfx/backend/descriptors.cpp
  gfx/backend/pipeline_cache.cpp
  gfx/backend/samplers.cpp
  gfx/backend/shader_library.cpp
  gfx/backend/displays.cpp
  gfx/backend/window_chain.cpp
  gfx/backend/low_latency.cpp
  gfx/backend/camera_latch.cpp
  gfx/backend/context.cpp
  gfx/backend/vertex_layouts.cpp
  gfx/check/gcn_interp.cpp
  gfx/check/shader_check.cpp
  gfx/check/vk_check.cpp
  gfx/vk/vk_context.cpp)
# The renderer's files are compiled as one: a draw passes through several of them in some 500 ns, and the compiler
# joins its small steps only within one compilation (apart, a draw took a fifth longer).
get_target_property(d1_renderer_sources d1_gfx SOURCES)
list(FILTER d1_renderer_sources INCLUDE REGEX "^gfx/renderer/")
set_source_files_properties(${d1_renderer_sources} PROPERTIES UNITY_GROUP renderer)
set_target_properties(d1_gfx PROPERTIES UNITY_BUILD ON UNITY_BUILD_MODE GROUP)
# The shader check (a GCN interpreter against the recompiled shader on the device) rounds every operation
# as the hardware does.
set_source_files_properties(gfx/check/gcn_interp.cpp gfx/check/shader_check.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# The shader translator's identity is the content of its sources (and the compiler that builds them),
# not the time it was built: the shader cache and the precompile marker stay valid across builds that
# don't change the translator. A change to one of these files re-runs this hash (configure dependency).
set(D1_RECOMPILER_SOURCES gfx/gcn.h gfx/gcn_decode.cpp gfx/spirv.h gfx/spirv.cpp gfx/recompile.h gfx/recompile.cpp
    gfx/own_programs.h gfx/own_programs.cpp gfx/own/ambient_occlusion.inc gfx/own/edge_smoothing.inc gfx/backend/shader_library.h gfx/backend/shader_library.cpp gfx/backend/engine_shaders.cpp)
set(d1_recompiler_text "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
foreach(f IN LISTS D1_RECOMPILER_SOURCES)
  file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${f}" h)
  string(APPEND d1_recompiler_text " ${f}=${h}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${f}")
endforeach()
string(SHA256 D1_RECOMPILER_HASH "${d1_recompiler_text}")
set_source_files_properties(gfx/recompile.cpp PROPERTIES COMPILE_DEFINITIONS "D1_RECOMPILER_HASH=\"${D1_RECOMPILER_HASH}\"")
target_include_directories(d1_gfx PUBLIC gfx ${vulkan_headers_SOURCE_DIR}/include)
target_include_directories(d1_gfx PRIVATE ${zstd_SOURCE_DIR}/lib)
target_link_libraries(d1_gfx PRIVATE libzstd_static)
if(NOT WIN32)
  target_link_libraries(d1_gfx PUBLIC ${CMAKE_DL_LIBS})
endif()

endif()

add_executable(d1-native
  src/main.cpp
  src/loader.cpp
  src/runtime.cpp
  src/last_crash.cpp
  src/display_color.cpp
  src/game_tls.cpp
  src/pc_libc_imports.cpp
  src/pc_libc_printf.cpp
  src/pc_libc_strtod.cpp
  src/host_sync.cpp
  src/host_condition.cpp
  src/job_queues.cpp
  src/host_heap.cpp
  src/pc_cxxabi.cpp
  src/pc_libc_process.cpp
  src/pc_libc_stdio.cpp
  src/pc_libc_text.cpp
  src/pc_libc_scanf.cpp
  src/pc_libc_wprintf.cpp
  src/pc_cxx_runtime.cpp
  src/file_device.cpp
  src/engine_memory.cpp
  src/lock_sites.cpp
  src/native_system.cpp
  src/native_trophies.cpp
  src/backend_ask.cpp
  src/native_friends.cpp
  src/native_identity.cpp
  src/native_invitations.cpp
  src/native_sessions.cpp
  src/pc_network.cpp
  src/pc_socket.cpp
  src/stats_overlay.cpp
  src/native_controller.cpp
  src/native_input.cpp
  src/button_pictures.cpp
  src/native_audio.cpp
  src/native_voice.cpp
  src/pc_http.cpp
  src/hooks.cpp
  src/settings.cpp
  src/discord.cpp
  ${IMPORT_NAMES})
if(D1_DX12)
  target_sources(d1-native PRIVATE gfx/dx12/host.cpp)
  set_target_properties(d1-native PROPERTIES OUTPUT_NAME d1-dx12)
else()
  target_sources(d1-native PRIVATE src/presenter.cpp src/frame_latency.cpp src/package_scan.cpp)
  # (compiled as one, as the renderer's files are: every draw goes through them)
  set(d1_device_sources src/device/command_memory.cpp src/device/draws.cpp src/device/install.cpp src/device/lists.cpp
      src/device/resources.cpp src/device/submission.cpp)
  target_sources(d1-native PRIVATE ${d1_device_sources})
  set_source_files_properties(${d1_device_sources} PROPERTIES UNITY_GROUP device)
  set_target_properties(d1-native PROPERTIES UNITY_BUILD ON UNITY_BUILD_MODE GROUP)
endif()
if(WIN32)
  target_sources(d1-native PRIVATE src/os_win.cpp src/os_win_text.cpp src/audio_wasapi.cpp src/voice_wasapi.cpp win/d1-native.rc)
  set_property(SOURCE win/d1-native.rc APPEND PROPERTY OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/branding/icons/D1.ico" "${CMAKE_CURRENT_SOURCE_DIR}/win/d1-native.manifest")
  # One self-contained .exe: C/C++ runtime and winpthreads linked in statically.
  target_link_libraries(d1-native PRIVATE ws2_32 winmm dwmapi ole32 avrt ksuser ksguid wevtapi -static)
  # The game needs 0x2'0000'0000 to 0x10'0000'0000 (os_win.cpp). With high-entropy addresses Windows starts heaps and
  # stacks anywhere in the first terabyte, now and then inside it, and the game then can't load (B0375).
  target_link_options(d1-native PRIVATE -Wl,--disable-high-entropy-va)
  target_compile_definitions(d1-native PRIVATE _FILE_OFFSET_BITS=64 _WIN32_WINNT=0x0A00 WINVER=0x0A00)
else()
  target_sources(d1-native PRIVATE src/os_posix.cpp src/audio_sdl.cpp src/voice_sdl.cpp)
endif()
target_include_directories(d1-native PRIVATE src ${CMAKE_CURRENT_BINARY_DIR})

# The decompilation: the faithful reconstruction (../src) and, in the enhanced build (the default), its
# overrides (../enhanced). Each function registers itself and is put in place of the original at its
# address (include/d1/image.h, install_reconstructed in hooks.cpp).
file(GLOB_RECURSE D1_FAITHFUL_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../src/*.cpp)
target_sources(d1-native PRIVATE ${D1_FAITHFUL_SOURCES})
if(D1_ENHANCED)
  file(GLOB_RECURSE D1_ENHANCED_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../enhanced/*.cpp)
  target_sources(d1-native PRIVATE ${D1_ENHANCED_SOURCES})
  target_compile_definitions(d1-native PRIVATE D1_ENHANCED_BUILD=1)
endif()
# (the reconstruction is built with the same flags as the native replay tests: tests/replay/replay.py)
set_source_files_properties(${D1_FAITHFUL_SOURCES} ${D1_ENHANCED_SOURCES} PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
target_include_directories(d1-native PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../include ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_link_libraries(d1-native PRIVATE Threads::Threads d1_gfx mimalloc-static opus)
target_compile_options(d1-native PRIVATE -Wall -Wno-unused-function -fno-omit-frame-pointer)
if(NOT WIN32)
  # Logs print 64-bit values with %llx (correct on both systems; uint64_t is unsigned long here).
  target_compile_options(d1-native PRIVATE -Wno-format)
endif()

# Window, input and, but on Windows, audio (SDL2; on Windows linked in statically, so no SDL2.dll next to the exe).
option(D1_NATIVE_WINDOW "Game window and input with SDL2" ON)
if(D1_NATIVE_WINDOW)
  find_package(SDL2 REQUIRED)
  target_sources(d1-native PRIVATE src/frontend_sdl.cpp)
  target_compile_definitions(d1-native PRIVATE D1_FRONTEND_SDL=1)
  if(WIN32)
    target_link_libraries(d1-native PRIVATE SDL2::SDL2-static)
  else()
    # X11 needs window pixels. Reuse the icon in the Windows resource without a runtime file.
    add_custom_command(OUTPUT window_icon.inc
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_window_icon.py
              ${CMAKE_CURRENT_SOURCE_DIR}/branding/icons/D1.ico ${CMAKE_CURRENT_BINARY_DIR}/window_icon.inc
      DEPENDS branding/icons/D1.ico tools/gen_window_icon.py VERBATIM)
    target_sources(d1-native PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/window_icon.inc)
    target_link_libraries(d1-native PRIVATE SDL2::SDL2)
  endif()
else()
  target_sources(d1-native PRIVATE src/frontend_headless.cpp)
endif()

if(D1_DX12)
  if(NOT D1_NATIVE_WINDOW)
    message(FATAL_ERROR "D1_DX12 requires the SDL window")
  endif()
  return()
endif()

# Development tool for the native shader recompiler (decode, disassemble, survey, recompile, check).
add_executable(d1-shadertool gfx/tools/d1_shadertool.cpp)
target_link_libraries(d1-shadertool PRIVATE d1_gfx)
if(WIN32)
  target_link_libraries(d1-shadertool PRIVATE -static)  # (one self-contained .exe, as d1-native: check on the owner's GPU)
else()
  add_executable(tiling-fast-test gfx/tests/tiling_fast_test.cpp)
  target_link_libraries(tiling-fast-test PRIVATE d1_gfx)
endif()

# Standalone native memory metadata regression (no Vulkan or game assets required).
add_executable(region-extent-cache-test tests/region_extent_cache_test.cpp)
target_include_directories(region-extent-cache-test PRIVATE src)
target_link_libraries(region-extent-cache-test PRIVATE Threads::Threads)
enable_testing()
add_test(NAME region-extent-cache COMMAND region-extent-cache-test)

add_executable(native-record-registry-test tests/native_record_registry_test.cpp)
target_include_directories(native-record-registry-test PRIVATE src)
target_link_libraries(native-record-registry-test PRIVATE Threads::Threads)
add_test(NAME native-record-registry COMMAND native-record-registry-test)

add_executable(frame-time-contract-test tests/frame_time_contract_test.cpp)
target_include_directories(frame-time-contract-test PRIVATE src)
add_executable(settings-menu-test tests/settings_menu_test.cpp src/settings.cpp)
target_include_directories(settings-menu-test PRIVATE src)
target_compile_features(settings-menu-test PRIVATE cxx_std_20)
if(WIN32)
  target_sources(settings-menu-test PRIVATE src/os_win.cpp src/os_win_text.cpp)
  target_link_libraries(settings-menu-test PRIVATE ws2_32 winmm gdi32 -static)
else()
  target_sources(settings-menu-test PRIVATE src/os_posix.cpp)
  # text over the picture (os::text_picture), where the libraries are there
  find_package(PkgConfig)
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(D1_TEXT IMPORTED_TARGET freetype2 fontconfig)
  endif()
  if(D1_TEXT_FOUND)
    foreach(t d1-native settings-menu-test)
      target_sources(${t} PRIVATE src/os_posix_text.cpp)
      target_link_libraries(${t} PRIVATE PkgConfig::D1_TEXT)
    endforeach()
  endif()
endif()
add_test(NAME settings-menu COMMAND settings-menu-test)
add_executable(last-crash-test tests/last_crash_test.cpp src/last_crash.cpp)
target_include_directories(last-crash-test PRIVATE src)
target_compile_features(last-crash-test PRIVATE cxx_std_20)
if(WIN32)
  target_link_libraries(last-crash-test PRIVATE wevtapi -static)
endif()
add_test(NAME last-crash COMMAND last-crash-test)
add_executable(settings-update-test tests/settings_update_test.cpp src/settings.cpp)
target_include_directories(settings-update-test PRIVATE src)
add_test(NAME settings-update COMMAND settings-update-test)
add_test(NAME frame-time-contract COMMAND frame-time-contract-test)

add_executable(shader-cache-test tests/shader_cache_test.cpp gfx/recompile.cpp gfx/own_programs.cpp gfx/spirv.cpp gfx/gcn_decode.cpp)
target_include_directories(shader-cache-test PRIVATE gfx)
add_test(NAME shader-cache COMMAND shader-cache-test)

add_executable(shader-library-test tests/shader_library_test.cpp gfx/backend/shader_library.cpp gfx/backend/engine_shaders.cpp
  gfx/recompile.cpp gfx/own_programs.cpp gfx/spirv.cpp gfx/gcn_decode.cpp)
target_include_directories(shader-library-test PRIVATE gfx)
target_link_libraries(shader-library-test PRIVATE libzstd_static)
add_test(NAME shader-library COMMAND shader-library-test)

add_executable(own-pixel-test tests/own_pixel_test.cpp gfx/recompile.cpp gfx/own_programs.cpp gfx/spirv.cpp gfx/gcn_decode.cpp)
target_include_directories(own-pixel-test PRIVATE gfx)
add_test(NAME own-pixel COMMAND own-pixel-test)

add_executable(one-matrix-test tests/one_matrix_test.cpp gfx/recompile.cpp gfx/own_programs.cpp gfx/spirv.cpp gfx/gcn_decode.cpp)
target_include_directories(one-matrix-test PRIVATE gfx)
add_test(NAME one-matrix COMMAND one-matrix-test)

add_executable(render-targets-test tests/render_targets_test.cpp gfx/backend/render_targets.cpp)
target_include_directories(render-targets-test PRIVATE gfx)
add_test(NAME render-targets COMMAND render-targets-test)

add_executable(fixed-state-test tests/fixed_state_test.cpp)
target_include_directories(fixed-state-test PRIVATE src gfx ${vulkan_headers_SOURCE_DIR}/include)
add_test(NAME fixed-state COMMAND fixed-state-test)

add_executable(native-ranges-test tests/native_ranges_test.cpp)
target_include_directories(native-ranges-test PRIVATE src)
add_test(NAME native-ranges COMMAND native-ranges-test)

# Tests actual emitted SPIR-V with a narrow CPU evaluator, without a GPU.
add_executable(query-reduce-test tests/query_reduce_test.cpp gfx/spirv.cpp)
target_include_directories(query-reduce-test PRIVATE gfx)
add_test(NAME query-reduce COMMAND query-reduce-test)

add_executable(pc-libc-leaf-test tests/pc_libc_leaf_test.cpp)
target_include_directories(pc-libc-leaf-test PRIVATE src)
add_test(NAME pc-libc-leaf COMMAND pc-libc-leaf-test)

add_executable(native-input-test tests/native_input_test.cpp src/native_input.cpp)
target_include_directories(native-input-test PRIVATE src)
target_link_libraries(native-input-test PRIVATE Threads::Threads)
if(WIN32)
  target_link_libraries(native-input-test PRIVATE user32 -static)
endif()
add_test(NAME native-input COMMAND native-input-test)
set_tests_properties(native-input PROPERTIES TIMEOUT 30)

add_executable(button-pictures-test tests/button_pictures_test.cpp src/button_pictures.cpp)
target_include_directories(button-pictures-test PRIVATE src gfx ${CMAKE_CURRENT_SOURCE_DIR}/../include)
if(WIN32)
  target_link_libraries(button-pictures-test PRIVATE -static)
endif()
add_test(NAME button-pictures COMMAND button-pictures-test)
if(WIN32)
  add_executable(trophy-test tests/trophy_test.cpp src/os_win.cpp src/os_win_text.cpp)
  target_link_libraries(trophy-test PRIVATE ws2_32 winmm gdi32 -static)
else()
  add_executable(trophy-test tests/trophy_test.cpp src/os_posix.cpp)
endif()
target_compile_features(trophy-test PRIVATE cxx_std_20)
add_test(NAME trophy COMMAND trophy-test)

if(WIN32)
  add_executable(stats-test tests/stats_test.cpp src/os_win.cpp src/os_win_text.cpp)
  target_link_libraries(stats-test PRIVATE ws2_32 winmm gdi32 -static)
else()
  add_executable(stats-test tests/stats_test.cpp src/os_posix.cpp)
endif()
target_compile_features(stats-test PRIVATE cxx_std_20)
add_test(NAME stats COMMAND stats-test)

add_executable(pc-language-test tests/pc_language_test.cpp)
target_compile_features(pc-language-test PRIVATE cxx_std_20)
add_test(NAME pc-language COMMAND pc-language-test)

add_executable(frame-pace-test tests/frame_pace_test.cpp)
target_include_directories(frame-pace-test PRIVATE src)
add_test(NAME frame-pace COMMAND frame-pace-test)

add_executable(pipeline-memo-test tests/pipeline_memo_test.cpp)
target_include_directories(pipeline-memo-test PRIVATE gfx)
add_test(NAME pipeline-memo COMMAND pipeline-memo-test)

add_executable(low-latency-test tests/low_latency_test.cpp gfx/backend/low_latency.cpp)
target_include_directories(low-latency-test PRIVATE gfx ${vulkan_headers_SOURCE_DIR}/include)
add_test(NAME low-latency COMMAND low-latency-test)
add_executable(dx12-latency-test tests/dx12_latency.cpp)
add_test(NAME dx12-latency COMMAND dx12-latency-test)
if(NOT WIN32)  # (std::jthread: the Windows toolchain's library has none; nothing here depends on the system)
  add_executable(dx12-batch-test tests/dx12_batch.cpp)
  target_include_directories(dx12-batch-test PRIVATE ../include)
  add_test(NAME dx12-batch COMMAND dx12-batch-test)
endif()
add_executable(camera-latch-test tests/camera_latch_test.cpp gfx/backend/camera_latch.cpp)
target_include_directories(camera-latch-test PRIVATE gfx)
add_test(NAME camera-latch COMMAND camera-latch-test)
add_executable(pc-audio-test tests/pc_audio_test.cpp)
target_include_directories(pc-audio-test PRIVATE src)
add_test(NAME pc-audio COMMAND pc-audio-test)
add_executable(pc-socket-test tests/pc_socket_test.cpp src/pc_socket.cpp src/pc_network.cpp)
target_include_directories(pc-socket-test PRIVATE src)
target_link_libraries(pc-socket-test PRIVATE Threads::Threads)
if(WIN32)
  target_link_libraries(pc-socket-test PRIVATE ws2_32 -static)
endif()
add_test(NAME pc-socket COMMAND pc-socket-test)
add_executable(pc-http-test tests/pc_http_test.cpp src/pc_http.cpp src/backend_ask.cpp src/pc_socket.cpp src/pc_network.cpp)
target_include_directories(pc-http-test PRIVATE src)
target_link_libraries(pc-http-test PRIVATE Threads::Threads)
if(WIN32)
  target_link_libraries(pc-http-test PRIVATE ws2_32 -static)
endif()
add_test(NAME pc-http COMMAND pc-http-test)
if(NOT WIN32)
  add_executable(wwise-threads-test tests/wwise_threads_test.cpp ../enhanced/external_libraries/wwise/threads.cpp src/host_sync.cpp src/host_condition.cpp)
  target_include_directories(wwise-threads-test PRIVATE src ../include)
  target_link_libraries(wwise-threads-test PRIVATE Threads::Threads)
  add_test(NAME wwise-threads COMMAND wwise-threads-test)
  add_executable(job-system-test tests/job_system_test.cpp ../enhanced/evil/shared/engine/source/engine/platform/jobs.cpp src/job_queues.cpp)
  target_include_directories(job-system-test PRIVATE src ../include)
  target_link_libraries(job-system-test PRIVATE Threads::Threads)
  add_test(NAME job-system COMMAND job-system-test)
endif()
add_executable(session-test tests/session_test.cpp)
target_include_directories(session-test PRIVATE src)
if(WIN32)
  target_link_libraries(session-test PRIVATE -static)
endif()
add_test(NAME session COMMAND session-test)
add_executable(voice-test tests/voice_test.cpp)
target_include_directories(voice-test PRIVATE src)
target_link_libraries(voice-test PRIVATE opus)
if(WIN32)
  target_link_libraries(voice-test PRIVATE -static)
endif()
add_test(NAME voice COMMAND voice-test)
add_executable(pc-file-test tests/pc_file_test.cpp)
target_include_directories(pc-file-test PRIVATE src)
target_link_libraries(pc-file-test PRIVATE Threads::Threads)
add_test(NAME pc-file COMMAND pc-file-test "${CMAKE_CURRENT_BINARY_DIR}/pc-file-test.bin")

add_executable(patient-file-test tests/patient_file_test.cpp)
target_include_directories(patient-file-test PRIVATE src)
target_link_libraries(patient-file-test PRIVATE Threads::Threads)
if(WIN32)
  target_link_libraries(patient-file-test PRIVATE -static)
endif()
add_test(NAME patient-file COMMAND patient-file-test "${CMAKE_CURRENT_BINARY_DIR}/patient-file-test-dir")
if(WIN32)
  add_executable(native-memory-test tests/native_memory_test.cpp src/engine_memory.cpp src/os_win.cpp)
  target_compile_definitions(native-memory-test PRIVATE _FILE_OFFSET_BITS=64)
  target_link_libraries(native-memory-test PRIVATE ws2_32 winmm Threads::Threads -static)
  add_executable(os-thread-test tests/os_thread_test.cpp src/os_win.cpp)
  target_include_directories(os-thread-test PRIVATE src)
  target_link_libraries(os-thread-test PRIVATE ws2_32 winmm -static)
  add_test(NAME os-thread COMMAND os-thread-test)
  add_executable(crash-filter-test tests/crash_filter_test.cpp)
  target_include_directories(crash-filter-test PRIVATE src)
  target_link_libraries(crash-filter-test PRIVATE -static)
  add_test(NAME crash-filter COMMAND crash-filter-test)
  add_executable(settings-file-test tests/settings_file_test.cpp src/settings.cpp)
  target_include_directories(settings-file-test PRIVATE src)
  target_link_libraries(settings-file-test PRIVATE -static)
  add_test(NAME settings-file COMMAND settings-file-test)
else()
  add_executable(native-memory-test tests/native_memory_test.cpp src/engine_memory.cpp src/os_posix.cpp)
  target_link_libraries(native-memory-test PRIVATE Threads::Threads)
endif()
target_include_directories(native-memory-test PRIVATE src)
add_test(NAME native-memory COMMAND native-memory-test)

add_executable(pc-paths-test tests/pc_paths_test.cpp)
target_include_directories(pc-paths-test PRIVATE src)
add_test(NAME pc-paths COMMAND pc-paths-test "${CMAKE_CURRENT_BINARY_DIR}/pc-paths-test-dir")

add_executable(pc-mount-test tests/pc_mount_test.cpp)
target_include_directories(pc-mount-test PRIVATE src)
add_test(NAME pc-mount COMMAND pc-mount-test)

add_executable(pc-service-test tests/pc_service_test.cpp)
target_include_directories(pc-service-test PRIVATE src)
target_link_libraries(pc-service-test PRIVATE Threads::Threads)
add_test(NAME pc-service COMMAND pc-service-test "${CMAKE_CURRENT_BINARY_DIR}/pc-service-test-dir")
add_executable(fios-contract-test tests/fios_contract_test.cpp)
target_include_directories(fios-contract-test PRIVATE src)
add_test(NAME fios-contract COMMAND fios-contract-test)

add_executable(pc-libc-math-test tests/pc_libc_math_test.cpp)
target_include_directories(pc-libc-math-test PRIVATE src)
target_compile_options(pc-libc-math-test PRIVATE -frounding-math)
add_test(NAME pc-libc-math COMMAND pc-libc-math-test)

add_executable(pc-staging-test tests/pc_staging_test.cpp)
target_include_directories(pc-staging-test PRIVATE src)
target_link_libraries(pc-staging-test PRIVATE Threads::Threads)
add_test(NAME pc-staging COMMAND pc-staging-test "${CMAKE_CURRENT_BINARY_DIR}/pc-staging-test.bin")

add_executable(pc-callback-test tests/pc_callback_test.cpp)
target_include_directories(pc-callback-test PRIVATE src)
target_link_libraries(pc-callback-test PRIVATE Threads::Threads)
add_test(NAME pc-callback COMMAND pc-callback-test "${CMAKE_CURRENT_BINARY_DIR}/pc-callback-test.bin")
set_tests_properties(pc-callback pc-staging PROPERTIES TIMEOUT 30)

add_executable(fios-binary-contract-test tests/fios_binary_contract_test.cpp)
target_include_directories(fios-binary-contract-test PRIVATE src)
target_link_libraries(fios-binary-contract-test PRIVATE Threads::Threads)
add_test(NAME fios-binary-contract COMMAND fios-binary-contract-test)
set_tests_properties(fios-binary-contract PROPERTIES TIMEOUT 30)

add_executable(fios-native-core-test tests/fios_native_core_test.cpp)
target_include_directories(fios-native-core-test PRIVATE src)
target_link_libraries(fios-native-core-test PRIVATE Threads::Threads)
add_test(NAME fios-native-core COMMAND fios-native-core-test "${CMAKE_CURRENT_BINARY_DIR}/fios-native-core-test-dir")
set_tests_properties(fios-native-core PROPERTIES TIMEOUT 30)

# The PC file device's descriptor and path calls on a real folder (P0079).
if(NOT WIN32)
  add_executable(file-device-test tests/file_device_test.cpp src/file_device.cpp)
  target_include_directories(file-device-test PRIVATE src)
  target_link_libraries(file-device-test PRIVATE Threads::Threads)
  add_test(NAME file-device COMMAND file-device-test "${CMAKE_CURRENT_BINARY_DIR}/file-device-test-dir")
  set_tests_properties(file-device PROPERTIES TIMEOUT 30)
endif()

# Independent bounded mspace model; not an imported retail allocator yet.
if(WIN32)
  add_executable(text-box-test tests/text_box_test.cpp src/os_win.cpp src/os_win_text.cpp)
  target_compile_features(text-box-test PRIVATE cxx_std_20)
  target_link_libraries(text-box-test PRIVATE ws2_32 winmm -static)
  add_test(NAME text-box COMMAND text-box-test)
  add_executable(os-memory-test tests/os_memory_test.cpp src/os_win.cpp)
  target_link_libraries(os-memory-test PRIVATE ws2_32 winmm -static)
  target_link_options(os-memory-test PRIVATE -Wl,--disable-high-entropy-va)  # (as the game: B0375)
else()
  add_executable(os-memory-test tests/os_memory_test.cpp src/os_posix.cpp)
endif()
target_include_directories(os-memory-test PRIVATE src)
add_test(NAME os-memory COMMAND os-memory-test)

add_executable(host-sync-test tests/host_sync_test.cpp src/host_sync.cpp)
target_include_directories(host-sync-test PRIVATE src)
target_link_libraries(host-sync-test PRIVATE Threads::Threads)
add_test(NAME host-sync COMMAND host-sync-test)

add_executable(lock-sites-test tests/lock_sites_test.cpp src/lock_sites.cpp src/host_sync.cpp src/host_condition.cpp)
target_include_directories(lock-sites-test PRIVATE src)
target_link_libraries(lock-sites-test PRIVATE Threads::Threads)
add_test(NAME lock-sites COMMAND lock-sites-test)

add_executable(pc-cxxabi-test tests/pc_cxxabi_test.cpp src/pc_cxxabi.cpp)
target_include_directories(pc-cxxabi-test PRIVATE src)
target_link_libraries(pc-cxxabi-test PRIVATE Threads::Threads)
add_test(NAME pc-cxxabi COMMAND pc-cxxabi-test)
set_tests_properties(pc-cxxabi PROPERTIES TIMEOUT 60)

add_executable(pc-libc-process-test tests/pc_libc_process_test.cpp src/pc_libc_process.cpp)
target_include_directories(pc-libc-process-test PRIVATE src)
target_link_libraries(pc-libc-process-test PRIVATE Threads::Threads)
add_test(NAME pc-libc-process COMMAND pc-libc-process-test)

add_executable(pc-libc-stdio-test tests/pc_libc_stdio_test.cpp src/pc_libc_stdio.cpp src/pc_libc_printf.cpp src/file_device.cpp)
target_include_directories(pc-libc-stdio-test PRIVATE src)
target_link_libraries(pc-libc-stdio-test PRIVATE Threads::Threads)
add_test(NAME pc-libc-stdio COMMAND pc-libc-stdio-test ${CMAKE_CURRENT_BINARY_DIR}/pc-libc-stdio-test-data)

add_executable(pc-libc-text-test tests/pc_libc_text_test.cpp src/pc_libc_text.cpp src/pc_libc_scanf.cpp src/pc_libc_wprintf.cpp
  src/pc_libc_printf.cpp src/pc_libc_strtod.cpp)
target_include_directories(pc-libc-text-test PRIVATE src)
target_link_libraries(pc-libc-text-test PRIVATE Threads::Threads)
add_test(NAME pc-libc-text COMMAND pc-libc-text-test)

add_executable(pc-cxx-runtime-test tests/pc_cxx_runtime_test.cpp src/pc_cxx_runtime.cpp)
target_include_directories(pc-cxx-runtime-test PRIVATE src)
target_link_libraries(pc-cxx-runtime-test PRIVATE Threads::Threads)
add_test(NAME pc-cxx-runtime COMMAND pc-cxx-runtime-test)

add_executable(pc-libc-wide-test tests/pc_libc_wide_test.cpp)
target_include_directories(pc-libc-wide-test PRIVATE src)
add_test(NAME pc-libc-wide COMMAND pc-libc-wide-test)

add_executable(game-tls-test tests/game_tls_test.cpp src/game_tls.cpp)
target_include_directories(game-tls-test PRIVATE src ../include)
target_link_libraries(game-tls-test PRIVATE Threads::Threads)
add_test(NAME game-tls COMMAND game-tls-test)
set_tests_properties(game-tls PROPERTIES TIMEOUT 60)

add_executable(pc-thread-keys-test tests/pc_thread_keys_test.cpp)
target_include_directories(pc-thread-keys-test PRIVATE src)
target_link_libraries(pc-thread-keys-test PRIVATE Threads::Threads)
add_test(NAME pc-thread-keys COMMAND pc-thread-keys-test)
set_tests_properties(pc-thread-keys PROPERTIES TIMEOUT 60)

add_executable(native-memory-policy-test tests/native_memory_policy_test.cpp)
target_include_directories(native-memory-policy-test PRIVATE gfx)
add_test(NAME native-memory-policy COMMAND native-memory-policy-test)


add_executable(native-buffer-binding-test tests/native_buffer_binding_test.cpp)
target_include_directories(native-buffer-binding-test PRIVATE gfx)
add_test(NAME native-buffer-binding COMMAND native-buffer-binding-test)

add_executable(native-close-contract-test tests/native_close_contract_test.cpp)
target_include_directories(native-close-contract-test PRIVATE gfx)
add_test(NAME native-close-contract COMMAND native-close-contract-test)

add_executable(native-staging-pages-test tests/native_staging_pages_test.cpp)
target_include_directories(native-staging-pages-test PRIVATE gfx)
add_test(NAME native-staging-pages COMMAND native-staging-pages-test)


add_executable(native-mapping-contract-test tests/native_mapping_contract_test.cpp)
target_include_directories(native-mapping-contract-test PRIVATE src)
add_test(NAME native-mapping-contract COMMAND native-mapping-contract-test)

add_executable(render-sync-test tests/render_sync_test.cpp gfx/backend/render_sync.cpp)
target_include_directories(render-sync-test PRIVATE gfx ${vulkan_headers_SOURCE_DIR}/include)
add_test(NAME render-sync COMMAND render-sync-test)
add_executable(window-frames-test tests/window_frames_test.cpp)
target_include_directories(window-frames-test PRIVATE gfx)
add_test(NAME window-frames COMMAND window-frames-test)
add_executable(video-memory-test tests/video_memory_test.cpp gfx/backend/video_memory.cpp)
target_include_directories(video-memory-test PRIVATE gfx ${vulkan_headers_SOURCE_DIR}/include)
add_test(NAME video-memory COMMAND video-memory-test)
add_executable(texture-asset-test tests/texture_asset_test.cpp gfx/assets/texture_asset.cpp gfx/formats.cpp gfx/assets/tiling.cpp)
target_include_directories(texture-asset-test PRIVATE gfx ${vulkan_headers_SOURCE_DIR}/include)
add_test(NAME texture-asset COMMAND texture-asset-test)
add_executable(native-resource-binding-test tests/native_resource_binding_test.cpp)
target_include_directories(native-resource-binding-test PRIVATE gfx)
add_test(NAME native-resource-binding COMMAND native-resource-binding-test)


add_executable(native-cbm-contract-test tests/native_cbm_contract_test.cpp)
target_include_directories(native-cbm-contract-test PRIVATE gfx)
add_test(NAME native-cbm-contract COMMAND native-cbm-contract-test)

add_executable(native-cbm-pool-test tests/native_cbm_pool_test.cpp)
target_include_directories(native-cbm-pool-test PRIVATE gfx)
target_link_libraries(native-cbm-pool-test PRIVATE Threads::Threads)
add_test(NAME native-cbm-pool COMMAND native-cbm-pool-test)
set_tests_properties(native-cbm-pool PROPERTIES TIMEOUT 60)

add_executable(vertex-layouts-test tests/vertex_layouts_test.cpp gfx/backend/vertex_layouts.cpp)
add_test(NAME vertex-layouts COMMAND vertex-layouts-test)


add_executable(native-descriptor-slots-test tests/native_descriptor_slots_test.cpp)
target_include_directories(native-descriptor-slots-test PRIVATE gfx)
add_test(NAME native-descriptor-slots COMMAND native-descriptor-slots-test)

add_executable(native-shader-slots-test tests/native_shader_slots_test.cpp)
target_include_directories(native-shader-slots-test PRIVATE gfx)
add_test(NAME native-shader-slots COMMAND native-shader-slots-test)

add_executable(tiling-layout-contract-test gfx/tests/tiling_layout_contract_test.cpp gfx/assets/tiling.cpp)
add_test(NAME tiling-layout-contract COMMAND tiling-layout-contract-test)

# Image-free checks for the enhanced geometry loops. Original-image comparisons
# run separately in tests/replay.
if(D1_ENHANCED)
  add_executable(frustum-loop-test ../tests/replay/frustum_loop_test.cpp)
  target_include_directories(frustum-loop-test PRIVATE ../include)
  target_compile_options(frustum-loop-test PRIVATE -ffp-contract=off)
  add_test(NAME frustum-loop COMMAND frustum-loop-test)
  add_executable(mesh-flags-test ../tests/replay/mesh_flags_test.cpp)
  target_include_directories(mesh-flags-test PRIVATE ../include src gfx)
  add_test(NAME mesh-flags COMMAND mesh-flags-test)
endif()
