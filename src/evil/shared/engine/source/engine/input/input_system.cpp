// The engine's input system: the per-frame update that times the frame and polls the pads, and the reset.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include <cstring>

#include "engine/input/input_globals.h"

namespace d1::engine {

namespace {
// Callees not reconstructed yet, at their original addresses.
using U64Fn = D1_GAME_ABI uint64_t();
using U32Fn = D1_GAME_ABI uint32_t();
using PadPollFn = D1_GAME_ABI void(int32_t elapsed_ms, int32_t count, InputPadBuffer* buffer, void* pads, uint64_t zero);
using PadUpdateFn = D1_GAME_ABI void(int32_t suppressed, int32_t count, InputPadBuffer* buffer, void* state);
using PadFinishFn = D1_GAME_ABI void(int32_t count, void* state);

uint64_t read_tsc() { return game_function<U64Fn>(0x00069780)(); }        // sceKernelReadTsc
uint64_t tsc_frequency() { return game_function<U64Fn>(0x00069790)(); }   // sceKernelGetTscFrequency
uint32_t clock_ms() { return game_function<U32Fn>(0x000697a0)(); }
// The calling thread's id (the original sign-extends it to 64 bits; only the low 32 are used here).
uint32_t current_thread_id() { return uint32_t(game_function<U64Fn>(0x000f7c30)()); }

// The owner words are taken and released with one compare-and-exchange each, without waiting and without
// checking the result (B0003).
void take(uint32_t& owner, uint32_t id) {
    uint32_t expected = 0;
    __atomic_compare_exchange_n(&owner, &expected, id, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
void release(uint32_t& owner, uint32_t id) {
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    uint32_t expected = id;
    __atomic_compare_exchange_n(&owner, &expected, 0u, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
}  // namespace

// 000acf80: once a frame. Clears the input block, times the frame from the TSC (whole milliseconds, the
// remainder carried in the buffer, at most 100) and polls the four pads into the current buffer. The
// keyboard and mouse state is not touched: on the PS4 nothing fills it.
D1_GAME_ABI void input_update() {
    InputGlobals& g = input_globals();
    if (!g.initialized) return;
    const uint32_t now_ms = clock_ms();
    g.blocked = 0;
    g.time_ms = now_ms;
    take(g.update_owner, current_thread_id());

    InputPadBuffer& b = g.buffers[g.buffer_index];
    const uint64_t now = read_tsc();
    const uint64_t freq = tsc_frequency();
    uint64_t delta = 0;
    if (b.last_tsc) delta = now - b.last_tsc;
    b.tsc_delta = delta;
    b.last_tsc = now;
    const uint64_t whole = delta / freq;
    const uint64_t part = (delta - whole * freq) * 1000 + b.ms_remainder;
    const uint64_t part_ms = part / freq;
    b.ms_remainder = part - part_ms * freq;
    int64_t elapsed = int64_t(whole * 1000 + part_ms);
    if (elapsed < 0) elapsed = 0;
    game_function<PadPollFn>(0x000ae1e0)(elapsed <= 100 ? int32_t(elapsed) : 100, 4, &b, b.pads, 0);

    InputPadBuffer& b2 = g.buffers[g.buffer_index];
    game_function<PadUpdateFn>(0x000ae260)(g.unknown_002 | g.blocked, 4, &b2, b2.unknown_310);
    InputPadBuffer& b3 = g.buffers[g.buffer_index];
    game_function<PadFinishFn>(0x000ae390)(4, b3.unknown_350);

    release(g.update_owner, current_thread_id());
}
D1_FAITHFUL(000acf80, input_update);

// 000ad160: clears both pad buffers, the mouse, the mouse buttons and the keys.
D1_GAME_ABI void input_reset() {
    InputGlobals& g = input_globals();
    take(g.reset_owner, current_thread_id());
    const int64_t index = g.buffer_index;
    std::memset(&g.buffers[index], 0, sizeof(InputPadBuffer));
    std::memset(&g.buffers[index ^ 1], 0, sizeof(InputPadBuffer));
    std::memset(&g.mouse, 0, sizeof(InputGlobals) - offsetof(InputGlobals, mouse) -
                                 sizeof(g.unknown_948));  // 01ad4860 up to 01ad4a18
    release(g.reset_owner, current_thread_id());
}
D1_FAITHFUL(000ad160, input_reset);

}  // namespace d1::engine
