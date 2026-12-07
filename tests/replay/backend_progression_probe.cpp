// The probe for verify_backend_progression.py: the original progression chain (00274230 and everything it calls
// down to the unlock expressions) runs on the real definitions extracted from the game's packages. Only the
// leaves are stood in for: the definitions manager's two table slots (+0x1b0 categories, +0x1b8 progressions,
// which answer with the extracted tags; its row functions 0025b470 / 0025b3f0 / 0025b430 are the original ones),
// the investment context (account, active character, inventory, profile with the unlock state), the inventory
// iterator and the two effects a grant has outside its records: rank reached (0026a4a0) and unlock counter add
// (0028d4f0), which are logged. The backend's Rust (backend/src/progression.rs) is then run on the same cases.
// probe_expression runs the original unlock expression evaluator on its own.
#include <csetjmp>
#include <csignal>
#include <cstdint>
#include <cstring>

#include "spasaha/investment/progression.h"

using namespace d1::spasaha;

namespace {
alignas(64) uint8_t g_mem[0x20000];
constexpr size_t kAccount = 0x0000;    // account object: progression slots at +0x304c
constexpr size_t kCharacter = 0x4000;  // character: inventory entries +0x30 (0x20 each, id at +0x10), records +0x3660
constexpr size_t kProfile = 0x8000;    // profile: unlock state +4, equipment mask +0x4804
constexpr size_t kItems = 0xd000;      // up to 32 items of 0x80 (record at +0x38)
constexpr size_t kObjects = 0xf000;    // definitions manager and context objects
constexpr size_t kSnapshot = 0x10000;  // GrantSnapshot
constexpr size_t kEquipped = 0x11000;  // a byte per inventory entry: what the equipped query answers

const uint8_t* g_progressions;  // the extracted tags (their table arrays at +8)
const uint8_t* g_categories;
int32_t g_inventory_count;
uint64_t g_log[8192];
uint32_t g_log_n;
uint32_t g_events;  // every event, also those past the log
sigjmp_buf g_jump;
void on_fpe(int) { siglongjmp(g_jump, 1); }
void log3(uint64_t a, uint64_t b, uint64_t c) {
    ++g_events;
    if (g_log_n + 3 <= 8192) {
        g_log[g_log_n++] = a;
        g_log[g_log_n++] = b;
        g_log[g_log_n++] = c;
    }
}

#define R D1_GAME_ABI
R const void* defs_manager() { return g_mem + kObjects; }
R const void* defs_categories(void*) { return g_categories + 8; }
R const void* defs_progressions(void*) { return g_progressions + 8; }
R void* ctx_account_object(void*) { return g_mem + kAccount; }
R void* ctx_character_object(void*) { return g_mem + kCharacter; }
R void* ctx_items(void*) { return g_mem + kObjects + 0x800; }
R uint8_t* ctx_state(void*) { return g_mem + kObjects + 0xc00; }
R void* ctx_profile(void*) { return g_mem + kProfile; }
R void inventory_next(InventoryIterator* it) { it->valid = it->index < g_inventory_count; }
R uint8_t* inventory_item(void*, const uint8_t* entry) {
    return g_mem + kItems + ((entry - (g_mem + kCharacter + 0x30 + 0x10)) / 0x20) * 0x80;
}
R uint8_t inventory_equipped(void*, void*, const uint8_t* entry) {
    return g_mem[kEquipped + (entry - (g_mem + kCharacter + 0x30 + 0x10)) / 0x20];
}
R void rank_reached(void*, void*, uint32_t progression, int32_t rank) { log3(1, progression & 0xffff, uint32_t(rank)); }
R void counter_add(void*, uint32_t counter, int32_t amount) { log3(2, counter & 0xffff, uint32_t(amount)); }
#undef R

const void* g_defs_vtable[0x100];
const void* g_ctx_vtable[0x40];
}  // namespace

extern "C" {
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_log() { return uint64_t(g_log); }
// Hooks, by number: 0 definitions manager (0025a550), 1 context profile (002601f0), 2 inventory iterator next
// (01016840, also its vtable 0190f7d0 +0x10), 3 inventory item (00260190), 4 equipped (00269780), 5 rank reached
// (0026a4a0), 6 unlock counter add (0028d4f0).
uint64_t probe_hook(int i) {
    switch (i) {
    case 0: return uint64_t(&defs_manager);
    case 1: return uint64_t(&ctx_profile);
    case 2: return uint64_t(&inventory_next);
    case 3: return uint64_t(&inventory_item);
    case 4: return uint64_t(&inventory_equipped);
    case 5: return uint64_t(&rank_reached);
    case 6: return uint64_t(&counter_add);
    }
    return 0;
}
// The definitions manager's row slots are the original functions (their addresses in the mapped image).
void probe_setup(const uint8_t* progressions, const uint8_t* categories, uint64_t category_row,
                 uint64_t progression_row_checked, uint64_t progression_row) {
    g_progressions = progressions;
    g_categories = categories;
    auto** defs = reinterpret_cast<const void**>(g_mem + kObjects);
    defs[0] = g_defs_vtable;
    g_defs_vtable[0x1b0 / 8] = reinterpret_cast<const void*>(&defs_categories);
    g_defs_vtable[0x1b8 / 8] = reinterpret_cast<const void*>(&defs_progressions);
    g_defs_vtable[0x468 / 8] = reinterpret_cast<const void*>(category_row);
    g_defs_vtable[0x470 / 8] = reinterpret_cast<const void*>(progression_row_checked);
    g_defs_vtable[0x478 / 8] = reinterpret_cast<const void*>(progression_row);
    auto** ctx = reinterpret_cast<const void**>(g_mem + kObjects + 0x400);
    ctx[0] = g_ctx_vtable;
    g_ctx_vtable[0x88 / 8] = reinterpret_cast<const void*>(&ctx_account_object);
    g_ctx_vtable[0x90 / 8] = reinterpret_cast<const void*>(&ctx_character_object);
    g_ctx_vtable[0xa8 / 8] = reinterpret_cast<const void*>(&ctx_items);
    g_ctx_vtable[0xc8 / 8] = reinterpret_cast<const void*>(&ctx_state);
}
// Runs a grant: fn(context, cause, category, amount, snapshot) with SIGFPE caught (B0203). Returns the number
// of events (the log keeps the first 2730), and bit 32 set if it trapped.
uint64_t probe_grant(uint64_t fn, int32_t inventory_count, uint32_t category, int32_t amount) {
    g_inventory_count = inventory_count;
    g_log_n = 0;
    g_events = 0;
    struct sigaction sa {}, old {};
    sa.sa_handler = on_fpe;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGFPE, &sa, &old);
    uint64_t trapped = 0;
    if (sigsetjmp(g_jump, 1) == 0)
        reinterpret_cast<D1_GAME_ABI void (*)(void*, void*, uint32_t, int32_t, const void*)>(fn)(
            g_mem + kObjects + 0x400, reinterpret_cast<void*>(0x5ca5e), category, amount, g_mem + kSnapshot);
    else
        trapped = 1;
    sigaction(SIGFPE, &old, nullptr);
    return g_events | trapped << 32;
}
// Runs the original unlock_expression_value (0028e590) on a state (flags, then counters) and an expression,
// with SIGFPE caught. Returns the value, bit 32 set if it trapped.
uint64_t probe_expression(uint64_t fn, const uint8_t* state, const uint8_t* expression) {
    struct sigaction sa {}, old {};
    sa.sa_handler = on_fpe;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGFPE, &sa, &old);
    uint64_t result;
    if (sigsetjmp(g_jump, 1) == 0)
        result = uint32_t(reinterpret_cast<D1_GAME_ABI int32_t (*)(const uint8_t*, const uint8_t*)>(fn)(state, expression));
    else
        result = uint64_t(1) << 32;
    sigaction(SIGFPE, &old, nullptr);
    return result;
}
}
