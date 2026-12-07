// The probe for verify_investment_progression.py: exports the reconstruction
// (spasaha/investment/investment_progression.cpp) and stands in for what its functions call: the definitions
// manager (0025a550) and its progression slots, an investment context (account, character, items, profile)
// and the equipped-item iterator (002693a0 / 00269300). Every stand-in logs its calls (pointers relative to the
// probe's memory) and answers from data that depends only on the case's seed.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "spasaha/investment/progression.h"

using namespace d1::spasaha;

namespace {
uint64_t g_log[4096];
uint32_t g_log_n;
uint64_t g_seed;
alignas(64) uint8_t g_mem[0x20000];
// Layout of g_mem.
constexpr size_t kAccount = 0x0000;      // account object: progressions at +0x304c (up to 64 slots)
constexpr size_t kCharacter = 0x4000;    // character object: equipment +0x2b80, progressions +0x3660
constexpr size_t kProfile = 0x8000;      // profile object (+0x4804 mask)
constexpr size_t kItems = 0xd000;        // 16 items of 0x100
constexpr size_t kDefs = 0xe000;         // 64 progression definitions of 0x40
constexpr size_t kObjects = 0xf000;      // vtables and objects
constexpr size_t kMemSize = sizeof g_mem;

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 4096) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) {
    const uint64_t a = uint64_t(p);
    if (a >= uint64_t(g_mem) && a < uint64_t(g_mem) + kMemSize) return 0x1000000000ull + (a - uint64_t(g_mem));
    return 0xdead0000ull | (a & 0xffff);
}
uint64_t mix(uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full) ^ (c * 0x165667B19E3779F9ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// The case's equipped items: ids, and which id each item answers to.
int g_equipped;            // number of equipped entries the iterator visits
uint64_t g_ids[16];

#define R D1_GAME_ABI
R void* defs_manager() { log({1}); return g_mem + kObjects; }
R const void* defs_progression(void* self, uint32_t index) {
    log({2, rel(self), index});
    return g_mem + kDefs + (index % 64) * 0x40;
}
R void* ctx_account(void* self) { log({3, rel(self)}); return g_mem + kAccount; }
R void* ctx_character(void* self) { log({4, rel(self)}); return g_mem + kCharacter; }
R void* ctx_item(void* self, uint64_t id) {
    log({5, rel(self), id});
    for (int i = 0; i < 16; ++i)
        if (g_ids[i] == id) return mix(9, i) % 6 ? g_mem + kItems + i * 0x100 : nullptr;
    return nullptr;
}
R void* ctx_profile(void* self) { log({6, rel(self)}); return g_mem + kProfile; }
// (the iterator is on the caller's stack: its address is not logged)
R uint64_t it_current(EquipmentIterator* it) { log({7, uint64_t(it->slot)}); return g_ids[it->slot & 15]; }
const void* g_it_vtable[1] = {reinterpret_cast<const void*>(&it_current)};
R void it_begin(EquipmentIterator* it, void* items, void* mask) {
    log({8, rel(items), rel(mask)});
    std::memset(it, 0xcc, sizeof *it);
    it->vtable = g_it_vtable;
    it->slot = 0;
    it->valid = g_equipped > 0;
}
R void it_next(EquipmentIterator* it) {
    log({9, uint64_t(it->slot)});
    ++it->slot;
    it->valid = it->slot < g_equipped;
}
#undef R

const void* g_defs_vtable[0x100];
const void* g_ctx_vtable[0x20];
}  // namespace

extern "C" {
uint64_t probe_walk_steps() { return uint64_t(&progression_walk_steps); }
uint64_t probe_find_record() { return uint64_t(&progression_find_record); }
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return kMemSize; }
uint64_t probe_context() { return uint64_t(g_mem + kObjects + 0x100); }
// Hooks, by number: 0 definitions manager, 1 context profile, 2 iterator begin, 3 iterator next.
uint64_t probe_hook(int i) {
    switch (i) {
    case 0: return uint64_t(&defs_manager);
    case 1: return uint64_t(&ctx_profile);
    case 2: return uint64_t(&it_begin);
    case 3: return uint64_t(&it_next);
    }
    return 0;
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
// A case: random account slots, character records, definitions (scope, slot), items and equipment.
void probe_case(uint64_t seed) {
    g_seed = seed;
    g_log_n = 0;
    for (size_t i = 0; i < kObjects; i += 8) {
        const uint64_t v = mix(100, i);
        std::memcpy(g_mem + i, &v, 8);
    }
    // Definitions: scope mostly 0-2, sometimes another value; account slot within the account's 64.
    for (int d = 0; d < 64; ++d) {
        uint8_t* def = g_mem + kDefs + d * 0x40;
        const uint64_t r = mix(11, d);
        def[4] = uint8_t(r % 8 < 6 ? r % 3 : (r >> 8) & 0xff);
        const int16_t slot = int16_t((r >> 16) % 64);
        std::memcpy(def + 0x30, &slot, 2);
    }
    // Character records: a count (sometimes 0 or negative) and indices drawn from a small range.
    uint8_t* ch = g_mem + kCharacter;
    const uint64_t rc = mix(12);
    const int32_t count = rc % 10 == 0 ? -int32_t(rc >> 40 & 3) : int32_t((rc >> 8) % 128);
    std::memcpy(ch + 0x3660, &count, 4);
    for (int i = 0; i < 127; ++i) {
        const int16_t idx = int16_t(mix(13, i) % 70) - 3;
        std::memcpy(ch + 0x3664 + i * 16 + 0xc, &idx, 2);
    }
    // Items: their own progression index at +0x44, ids.
    for (int i = 0; i < 16; ++i) {
        const int16_t idx = int16_t(mix(14, i) % 70) - 3;
        std::memcpy(g_mem + kItems + i * 0x100 + 0x44, &idx, 2);
        g_ids[i] = mix(15, i) % 4 ? mix(16, i) : mix(16, i - 1);
    }
    g_equipped = int(mix(17) % 18);
    // Vtables.
    for (auto& v : g_defs_vtable) v = nullptr;
    g_defs_vtable[0x470 / 8] = reinterpret_cast<const void*>(&defs_progression);
    void** defs_obj = reinterpret_cast<void**>(g_mem + kObjects);
    defs_obj[0] = g_defs_vtable;
    for (auto& v : g_ctx_vtable) v = nullptr;
    g_ctx_vtable[0x08 / 8] = reinterpret_cast<const void*>(&ctx_account);
    g_ctx_vtable[0x10 / 8] = reinterpret_cast<const void*>(&ctx_character);
    g_ctx_vtable[0x40 / 8] = reinterpret_cast<const void*>(&ctx_item);
    void** ctx_obj = reinterpret_cast<void**>(g_mem + kObjects + 0x100);
    ctx_obj[0] = g_ctx_vtable;
}
}
