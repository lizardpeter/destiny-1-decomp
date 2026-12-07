// The probe for verify_investment_rewards.py: exports the reconstruction (spasaha/investment/investment_rewards.cpp)
// and stands in for everything reward_apply_progression (0027a080) calls: the context (character +0x90, items
// +0xa8, profile 002601f0), the item-record iterator (00283780, 002836e0, 01008190, 002837b0, 002837e0, 002836d0,
// 00283640), the record rank (00274e30), the grant list (002741c0, which changes item records), the talent grid
// (00283da0), the threshold test (00287d50) and the notification lookup (0026df50). Every stand-in logs its
// arguments (pointers relative to the probe's memory) and answers from the case's seed.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "spasaha/investment/rewards.h"

using namespace d1::spasaha;

namespace {
alignas(64) uint8_t g_mem[0x30000];
constexpr size_t kCharacter = 0x0;          // inventory rows +0x38, notifications +0x2ab8, talent state +0x4c98
constexpr size_t kProfile = 0x8000;
constexpr size_t kItems = 0x10000;          // 340 items of 0x80
constexpr size_t kObjects = 0x1b000;        // context, resolver
constexpr size_t kNotes = 0x1c000;          // notification entries (16 of 0x10)
constexpr size_t kGrants = 0x1d000;
uint64_t g_log[1 << 14];
uint32_t g_log_n;
uint64_t g_seed;
int g_rows[0x160];   // the rows the iterator stops at
int g_row_count;
int g_pos;

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < (1u << 14)) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) {
    const uint64_t a = uint64_t(p);
    if (a >= uint64_t(g_mem) && a < uint64_t(g_mem) + sizeof g_mem) return 0x1000000000ull + (a - uint64_t(g_mem));
    return p ? 0xdead0000ull : 0;  // the iterator is on the caller's stack
}
uint64_t mix(uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full) ^ (c * 0x165667B19E3779F9ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
uint8_t* item_at(int row) { return g_mem + kItems + (row % 0x154) * 0x80; }

#define R D1_GAME_ABI
R uint8_t* ctx_character(void* self) { log({1, rel(self)}); return g_mem + kCharacter; }
R void* ctx_items(void* self) { log({2, rel(self)}); return g_mem + kObjects + 0x100; }
R uint8_t* ctx_profile(void* self) { log({3, rel(self)}); return g_mem + kProfile; }
R void it_set_up(ItemRecordIterator* it, uint8_t* character, void* items) {
    log({4, rel(character), rel(items)});
    std::memset(it, 0xcc, sizeof *it);
    it->character = character;
    it->items = items;
}
R void it_first(ItemRecordIterator* it) {
    log({5});
    g_pos = 0;
    it->row = g_row_count ? g_rows[0] : kCharacterInventoryRows;
    it->valid = g_row_count > 0;
}
R bool it_valid(ItemRecordIterator* it) { log({6, it->valid}); return it->valid; }
R const ProgressionRecord* it_record(ItemRecordIterator* it) {
    log({7, uint32_t(it->row)});
    return reinterpret_cast<ProgressionRecord*>(item_at(it->row) + kItemProgression);
}
R uint8_t* it_item(ItemRecordIterator* it) { log({8, uint32_t(it->row)}); return item_at(it->row); }
R uint64_t it_row(ItemRecordIterator* it) { log({9, uint32_t(it->row)}); return uint32_t(it->row) | (mix(20, g_pos) << 32); }
R void it_next(ItemRecordIterator* it) {
    log({10, uint32_t(it->row)});
    ++g_pos;
    it->valid = g_pos < g_row_count;
    it->row = it->valid ? g_rows[g_pos] : kCharacterInventoryRows;
}
// The rank: a function of the record's total and progression, so the grants' changes show.
R int32_t rank(const ProgressionRecord* record) {
    log({11, rel(record), uint32_t(record->total)});
    if (record->progression == -2) return -1;
    return int32_t(uint32_t(record->total) / 1000u) - 3;
}
R void grant_list(void* context, void* cause, uint64_t count, const ProgressionGrant* grants, const void* snapshot,
                  float multiplier) {
    uint32_t bits;
    std::memcpy(&bits, &multiplier, 4);
    log({12, rel(context), uint64_t(cause), count, rel(grants), rel(snapshot), bits});
    // Grants change some items' totals (up, down, or to a value whose rank is the same).
    for (int i = 0; i < 0x154; ++i) {
        const uint64_t r = mix(21, i);
        if (r % 3) continue;
        auto* record = reinterpret_cast<ProgressionRecord*>(item_at(i) + kItemProgression);
        record->total = int32_t(uint32_t(record->total) + (r % 7 == 0 ? -int32_t(r >> 40 & 0xfff) : int32_t(r >> 40 & 0x1fff)));
    }
}
R void talent_recompute(ProgressionRecord* record, uint8_t* talents, uint64_t zero, void* context, uint8_t* unlocks,
                        void* cause, uint8_t* item) {
    log({13, rel(record), rel(talents), zero, rel(context), rel(unlocks), uint64_t(cause), rel(item)});
}
R bool threshold_crossed(ProgressionRecord* record, uint64_t before, uint64_t after) {
    log({14, rel(record), before, after});
    return mix(22, rel(record)) % 3 != 0;
}
R uint8_t* notification(uint8_t* list, uint8_t* row, uint64_t kind) {
    log({15, rel(list), rel(row), kind});
    return g_mem + kNotes + (mix(23, rel(row)) % 16) * 0x10;
}
#undef R

const void* g_ctx_vtable[0x40];
}  // namespace

extern "C" {
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_log() { return uint64_t(g_log); }
uint64_t probe_function() { return uint64_t(&reward_apply_progression); }
// Hooks: 0 profile (002601f0), 1 set up, 2 first, 3 valid, 4 record, 5 item, 6 row, 7 next, 8 rank (00274e30),
// 9 grant list (002741c0), 10 talent grid (00283da0), 11 threshold (00287d50), 12 notification (0026df50).
uint64_t probe_hook(int i) {
    switch (i) {
    case 0: return uint64_t(&ctx_profile);
    case 1: return uint64_t(&it_set_up);
    case 2: return uint64_t(&it_first);
    case 3: return uint64_t(&it_valid);
    case 4: return uint64_t(&it_record);
    case 5: return uint64_t(&it_item);
    case 6: return uint64_t(&it_row);
    case 7: return uint64_t(&it_next);
    case 8: return uint64_t(&rank);
    case 9: return uint64_t(&grant_list);
    case 10: return uint64_t(&talent_recompute);
    case 11: return uint64_t(&threshold_crossed);
    case 12: return uint64_t(&notification);
    }
    return 0;
}
// Builds the case for `seed` and runs fn; returns the log length.
uint32_t probe_run(uint64_t fn, uint64_t seed) {
    g_seed = seed;
    g_log_n = 0;
    for (size_t i = 0; i < sizeof g_mem; i += 8) {
        const uint64_t r = mix(1, i);
        std::memcpy(g_mem + i, &r, 8);
    }
    for (int i = 0; i < 0x154; ++i) {  // item records: progression -1 (skipped), -2 (no rank) or an index
        auto* record = reinterpret_cast<ProgressionRecord*>(item_at(i) + kItemProgression);
        const uint64_t r = mix(2, i);
        record->progression = r % 5 == 0 ? -1 : r % 11 == 0 ? -2 : int16_t(r >> 8 & 0xff);
        record->total = int32_t(r >> 32) % 40000;
        // the inventory row's i16: -1 for some
        const int16_t v = mix(3, i) % 4 == 0 ? -1 : int16_t(mix(3, i) >> 16);
        std::memcpy(g_mem + kCharacter + kCharacterInventory + i * 0x20, &v, 2);
    }
    const uint64_t r = mix(4);
    g_row_count = r % 6 == 0 ? 0 : r % 6 == 1 ? 0x154 : int((r >> 8) % 60);
    for (int i = 0; i < g_row_count; ++i) g_rows[i] = r % 6 == 1 ? i : int(mix(5, i) % 0x154);
    auto** ctx = reinterpret_cast<const void**>(g_mem + kObjects);
    ctx[0] = g_ctx_vtable;
    g_ctx_vtable[kContextCharacterObject / 8] = reinterpret_cast<const void*>(&ctx_character);
    g_ctx_vtable[kContextItems / 8] = reinterpret_cast<const void*>(&ctx_items);
    const uint64_t m = mix(6);
    float multiplier;
    const uint32_t bits = m % 3 == 0 ? 0x3f800000u : uint32_t(m >> 8);
    std::memcpy(&multiplier, &bits, 4);
    const int32_t count = int32_t(mix(7) % 2 ? mix(7) >> 32 : (mix(7) >> 32) % 12);
    reinterpret_cast<decltype(&reward_apply_progression)>(fn)(
        g_mem + kObjects, reinterpret_cast<void*>(mix(8)), count, reinterpret_cast<const ProgressionGrant*>(g_mem + kGrants),
        reinterpret_cast<const GrantSnapshot*>(g_mem + kGrants + 0x400), multiplier);
    return g_log_n;
}
}
