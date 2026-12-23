// The program from its start to its end, and its reports to the console when it crashes. On the PC (P0108) there are no
// system libraries to load, and a crash is written to the log by the port's own handler (install_crash_handler,
// native/src/runtime.cpp), which is in place before the game starts. Names and layouts are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>
#include <initializer_list>

#include "d1/image.h"

namespace d1::engine::platform {

constexpr uint64_t kArgumentCount = 0x01a215f8, kArguments = 0x01a21600;
constexpr uint64_t kCrashing = 0x01b042e0;  // set by the first thread that crashes, and once handlers are removed

struct ScratchMemory {  // the main thread's (01b27e00 names it)
    uint8_t bytes[0x100190];
};
struct StartOptions {  // 00592540 sets them
    uint8_t flags[0x10];
    const char* file;  // "init.txt"
};
static_assert(sizeof(StartOptions) == 0x18);

D1_GAME_ABI int32_t program_run(int32_t count, const char* const* arguments);  // 00002120
D1_GAME_ABI void crash_handlers_install();                                     // 000be7f0
D1_GAME_ABI void crash_handlers_remove();                                      // 000be970
D1_GAME_ABI void core_dump_configure();                                        // 000c0cd0

// program_run, with what it does before the engine starts (load_libraries).
template <class Load>
inline int32_t program_main(int32_t count, const char* const* arguments, Load load_libraries) {
    ScratchMemory scratch;
    game_function<D1_GAME_ABI void(ScratchMemory*)>(0x000c41a0)(&scratch);
    game_function<D1_GAME_ABI void()>(0x000813d0)();
    image_global<int32_t>(kArgumentCount) = count;
    image_global<const char* const*>(kArguments) = arguments;
    load_libraries();
    StartOptions options;
    game_function<D1_GAME_ABI void(uint32_t, StartOptions*)>(0x00592540)(0, &options);
    game_function<D1_GAME_ABI void(StartOptions*)>(0x000003a0)(&options);
    if (game_function<D1_GAME_ABI uint8_t()>(0x00000e60)()) {  // everything started
        const auto thread = game_function<D1_GAME_ABI void*()>(0x000f7bd0);
        game_function<D1_GAME_ABI void(void*, uint32_t)>(0x000f7e70)(thread(), 7);
        game_function<D1_GAME_ABI void(void*, uint32_t)>(0x000f7b90)(thread(), 6);
        game_function<D1_GAME_ABI void()>(0x005929b0)();
        game_function<D1_GAME_ABI void()>(0x000013f0)();  // the main loop
    }
    game_function<D1_GAME_ABI void()>(0x00000e40)();
    game_function<D1_GAME_ABI void(ScratchMemory*)>(0x000c41d0)(&scratch);
    return 0;
}

}  // namespace d1::engine::platform
