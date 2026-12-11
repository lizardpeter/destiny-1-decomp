// The probe for verify_backend_slots.py: the original ability slot computation (00284290 and what it calls: the
// slot iterators 00283000 / 00282660 / 00282790 with their filters, 00284240, 00285e60, 00285fd0) runs on a real
// subclass grid tag. Only the definitions manager is stood in for (0025a550; its vtable +0x4e0 answers a grid row
// with the tag under test). A run that faults (a null entry the client reads) is caught and reported.
#include <csetjmp>
#include <csignal>
#include <cstdint>
#include <cstring>

#include "d1/image.h"

namespace {
const uint8_t* g_grid;
alignas(16) uint8_t g_manager[16];
const void* g_vtable[0x100];
sigjmp_buf g_jump;
void on_fault(int) { siglongjmp(g_jump, 1); }

D1_GAME_ABI void* defs_manager() { return g_manager; }
D1_GAME_ABI const uint8_t* defs_grid(void*, uint32_t row) { return (row & 0xffff) == 0xffff ? nullptr : g_grid; }
}  // namespace

extern "C" {
uint64_t probe_manager() { return uint64_t(&defs_manager); }
// Runs fn(instance) on a grid tag; the instance (0x50 bytes of talent grid instance data) is changed in place.
// Returns 1 if the original faulted.
int probe_slots(uint64_t fn, const uint8_t* grid, uint8_t* instance) {
    g_grid = grid;
    *reinterpret_cast<const void**>(g_manager) = g_vtable;
    g_vtable[0x4e0 / 8] = reinterpret_cast<const void*>(&defs_grid);
    struct sigaction sa {}, old_segv {}, old_bus {};
    sa.sa_handler = on_fault;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &old_segv);
    sigaction(SIGBUS, &sa, &old_bus);
    int faulted = 0;
    if (sigsetjmp(g_jump, 1) == 0)
        reinterpret_cast<D1_GAME_ABI void (*)(uint8_t*)>(fn)(instance);
    else
        faulted = 1;
    sigaction(SIGSEGV, &old_segv, nullptr);
    sigaction(SIGBUS, &old_bus, nullptr);
    return faulted;
}
}
