// The program's start and its crash reports on the console (include/engine/platform/program_start.h). Verified by
// tests/replay/verify_program_start.py. The names are made up (records/names.tsv).
#include "engine/platform/program_start.h"

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
}  // namespace

D1_GAME_ABI int32_t program_run(int32_t count, const char* const* arguments) {
    return program_main(count, arguments, [] {
        static constexpr uint32_t kLibraries[] = {0xa8, 0xa2, 0xb2, 0xad, 0x96, 0x83, 0x1a, 0xa4, 0xac, 0x85, 0x81, 0x9c, 0x97};
        for (const uint32_t id : kLibraries) call<D1_GAME_ABI int32_t(uint32_t)>(0x012aa830)(id);  // sceSysmoduleLoadModule
    });
}
D1_FAITHFUL(00002120, program_run);

D1_GAME_ABI void crash_handlers_install() {
    call<D1_GAME_ABI void()>(0x000c0a30)();  // what a core dump gets
    void* const handler = &image_global<uint8_t>(0x000be840);
    for (const int32_t signal : {4, 8, 10, 11})  // illegal instruction, arithmetic, bus, access
        call<D1_GAME_ABI int32_t(int32_t, void*)>(0x012ab220)(signal, handler);  // sceKernelInstallExceptionHandler
}
D1_FAITHFUL(000be7f0, crash_handlers_install);

D1_GAME_ABI void crash_handlers_remove() {
    __atomic_store_n(&image_global<int32_t>(kCrashing), 1, __ATOMIC_SEQ_CST);
    call<D1_GAME_ABI int32_t(int32_t)>(0x012ab240)(4);  // sceKernelRemoveExceptionHandler
}
D1_FAITHFUL(000be970, crash_handlers_remove);

D1_GAME_ABI void core_dump_configure() {
    if (call<D1_GAME_ABI int32_t()>(0x000ac690)() == 1) call<D1_GAME_ABI int32_t(int32_t)>(0x012ab270)(1);  // sceCoredumpConfigDumpMode
}
D1_FAITHFUL(000c0cd0, core_dump_configure);

}  // namespace d1::engine::platform
