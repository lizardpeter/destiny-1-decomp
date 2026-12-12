// The probe for verify_backend_grid_init.py: the original grid instance init (00283b20) runs with everything it
// calls (auto-activation 00283da0, the set check 00284ca0, the progression rank 00274e30, the unlock list and
// expression evaluators 0028ea60 / 0028e590, the ability slots 00284290 and their helpers) on a grid tag. Only
// the definitions manager (0025a550: +0x1b8 the progression table, the extracted tag; +0x478 its original row
// function; +0x4e0 the grid under test) and the context's unlock state (002601f0, +4 of what it returns) are
// stood in for. A run that faults is caught and reported.
#include <csetjmp>
#include <csignal>
#include <cstdint>
#include <cstring>

#include "d1/image.h"

namespace {
const uint8_t* g_grid;
const uint8_t* g_progressions;
uint8_t* g_state;
alignas(16) uint8_t g_manager[16];
const void* g_vtable[0x100];
sigjmp_buf g_jump;
void on_fault(int) { siglongjmp(g_jump, 1); }

D1_GAME_ABI void* defs_manager() { return g_manager; }
D1_GAME_ABI const uint8_t* defs_progressions(void*) { return g_progressions + 8; }
D1_GAME_ABI const uint8_t* defs_grid(void*, uint32_t row) { return (row & 0xffff) == 0xffff ? nullptr : g_grid; }
D1_GAME_ABI uint8_t* ctx_profile(void*) { return g_state - 4; }
}  // namespace

extern "C" {
uint64_t probe_hook(int i) { return i == 0 ? uint64_t(&defs_manager) : uint64_t(&ctx_profile); }
void probe_setup(const uint8_t* progressions, uint64_t progression_row) {
    g_progressions = progressions;
    *reinterpret_cast<const void**>(g_manager) = g_vtable;
    g_vtable[0x1b8 / 8] = reinterpret_cast<const void*>(&defs_progressions);
    g_vtable[0x478 / 8] = reinterpret_cast<const void*>(progression_row);
    g_vtable[0x4e0 / 8] = reinterpret_cast<const void*>(&defs_grid);
}
// Runs fn(&row, context, instance, &rng) on a grid tag with an unlock state (flags, then counters); the context
// is 0 when state is null. Returns 1 if the original faulted.
int probe_init(uint64_t fn, const uint8_t* grid, uint8_t* state, int16_t row, uint8_t* instance, uint32_t* rng) {
    g_grid = grid;
    g_state = state;
    struct sigaction sa {}, old_segv {}, old_bus {}, old_fpe {};
    sa.sa_handler = on_fault;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &old_segv);
    sigaction(SIGBUS, &sa, &old_bus);
    sigaction(SIGFPE, &sa, &old_fpe);
    int faulted = 0;
    if (sigsetjmp(g_jump, 1) == 0)
        reinterpret_cast<D1_GAME_ABI void (*)(const int16_t*, void*, uint8_t*, uint32_t*)>(fn)(
            &row, state ? reinterpret_cast<void*>(0xc0de) : nullptr, instance, rng);
    else
        faulted = 1;
    sigaction(SIGSEGV, &old_segv, nullptr);
    sigaction(SIGBUS, &old_bus, nullptr);
    sigaction(SIGFPE, &old_fpe, nullptr);
    return faulted;
}
}
