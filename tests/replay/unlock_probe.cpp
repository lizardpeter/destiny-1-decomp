// The probe for verify_unlock.py: exports the reconstruction (spasaha/investment/unlock.cpp), stands in for
// the context's profile (002601f0) and runs either side with SIGFPE caught, so a division that traps in the
// original (B0203) must trap in the reconstruction too.
#include <csetjmp>
#include <csignal>
#include <cstdint>
#include <cstring>

#include "spasaha/investment/unlock.h"

using namespace d1::spasaha;

namespace {
alignas(64) uint8_t g_mem[0x8000];  // profile (unlock state at +4) at 0, expression at 0x5000
constexpr size_t kExpression = 0x5000;
uint32_t g_profile_calls;
sigjmp_buf g_jump;
void on_fpe(int) { siglongjmp(g_jump, 1); }
D1_GAME_ABI void* profile_of(void*) {
    ++g_profile_calls;
    return g_mem;
}
}  // namespace

extern "C" {
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_profile_hook() { return uint64_t(&profile_of); }
uint64_t probe_function(int kind) {
    switch (kind) {
    case 0: return uint64_t(&unlock_expression_value);
    case 1: return uint64_t(&unlock_expression_holds_in);
    case 2: return uint64_t(&unlock_expression_holds);
    case 3: return uint64_t(&unlock_expression_value_of);
    case 4: return uint64_t(&unlock_expression_present);
    case 5: return uint64_t(&unlock_flag_set);
    case 6: return uint64_t(&unlock_counter_value);
    }
    return 0;
}
// Runs fn as kind (above) on the probe memory; index is the flag/counter index for kinds 5 and 6, and for kind 4
// selects a null expression when nonzero. Returns the result's low 32 bits, bit 32 set if it trapped, and the
// number of profile calls from bit 40.
uint64_t probe_run(uint64_t fn, int kind, uint32_t index) {
    struct sigaction sa {}, old {};
    sa.sa_handler = on_fpe;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGFPE, &sa, &old);
    g_profile_calls = 0;
    uint64_t trapped = 0;
    uint32_t result = 0;
    const auto* state = reinterpret_cast<const UnlockState*>(g_mem + kProfileUnlockState);
    const auto* expression = reinterpret_cast<const UnlockExpression*>(g_mem + kExpression);
    void* context = g_mem + 0x7000;
    if (sigsetjmp(g_jump, 1) == 0) {
        switch (kind) {
        case 0: result = uint32_t(reinterpret_cast<decltype(&unlock_expression_value)>(fn)(state, expression)); break;
        case 1: result = reinterpret_cast<decltype(&unlock_expression_holds_in)>(fn)(state, expression); break;
        case 2: result = reinterpret_cast<decltype(&unlock_expression_holds)>(fn)(context, expression); break;
        case 3: result = uint32_t(reinterpret_cast<decltype(&unlock_expression_value_of)>(fn)(context, expression)); break;
        case 4: result = reinterpret_cast<decltype(&unlock_expression_present)>(fn)(index ? nullptr : expression); break;
        case 5: result = reinterpret_cast<decltype(&unlock_flag_set)>(fn)(state->flags, index); break;
        case 6: result = uint32_t(reinterpret_cast<decltype(&unlock_counter_value)>(fn)(state->counters, index)); break;
        }
    } else {
        trapped = 1;
    }
    sigaction(SIGFPE, &old, nullptr);
    return result | trapped << 32 | uint64_t(g_profile_calls) << 40;
}
}
