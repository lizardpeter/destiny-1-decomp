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

// reward_bundle_execute's callees.
constexpr size_t kBundles = 0x1e000;   // bundle rows of 0x400 (bundle at +8), 7 of them
constexpr size_t kTypes = 0x1fc00;     // the global's table (+8 the type), the type, a base type
constexpr size_t kStack = 0x1fe00;
uint32_t g_grant_size;
void log_bytes(const void* p, size_t n) {
    for (size_t i = 0; i < n; i += 8) {
        uint64_t v = 0;
        std::memcpy(&v, static_cast<const uint8_t*>(p) + i, n - i < 8 ? n - i : 8);
        log({v});
    }
}
R const uint8_t* ctx_settings(void* self) { log({20, rel(self)}); return g_mem + kObjects + 0x200; }
R void modifier(void* ctx, uint64_t index, const RewardContext* reward, float* progression, float* loot, uint8_t* suppress) {
    uint32_t a, b;
    std::memcpy(&a, progression, 4);
    std::memcpy(&b, loot, 4);
    log({21, rel(ctx), index, rel(reward), a, b, *suppress});
    const uint64_t r = mix(30, index, a);
    if (r % 3 == 0) *progression *= 1.0f + float(r >> 8 & 0xff) / 64.0f;
    if (r % 4 == 0) *loot *= float(r >> 16 & 0xff) / 32.0f;
    if (r % 9 == 0) *suppress = uint8_t(r >> 24) | 1;
}
R void apply_progression(void* ctx, void* cause, uint64_t count, const void* grants, const void* snapshot, float scale) {
    uint32_t bits;
    std::memcpy(&bits, &scale, 4);
    log({22, rel(ctx), uint64_t(cause), count, rel(grants), rel(snapshot), bits});
}
R int32_t owned_count(void* ctx, uint64_t definition, uint64_t all) {
    log({23, rel(ctx), definition, all});
    return int32_t(mix(31, definition) % 50);
}
R void consumption(uint64_t definition, uint64_t quantity, uint8_t* out) {
    log({24, definition, quantity});
    for (int i = 0; i < 0x27; ++i) out[i] = uint8_t(mix(32, definition, i));
    out[0x10] = uint8_t(quantity);
}
R void consume(void* ctx, const uint8_t* what, uint64_t all) {
    log({25, rel(ctx), all});
    log_bytes(what, 0x27);
}
R void* memset_stand_in(void* dst, int v, size_t n) { return std::memset(dst, v, n); }  // libc: not logged
R uint64_t type_size(const uint8_t* type, uint64_t zero, uint64_t all) { log({27, rel(type), zero, all}); return g_grant_size; }
R const uint8_t* type_base(const uint8_t* type, const void* object) {
    log({28, rel(type), object != nullptr});
    return mix(33) % 3 == 0 ? nullptr : g_mem + kTypes + 0x100;
}
R void type_construct(const uint8_t* type, uint8_t* object, uint64_t a, uint64_t b, uint64_t c) {
    log({29, rel(type), a, b, c});
    for (int i = 0x24; i < 0x34; ++i) object[i] = uint8_t(mix(34, i));  // what the constructor sets, kept
    object[0x0a] = 0x5a;
}
R int32_t grant_id(void* character) { log({30, rel(character)}); return int32_t(mix(35)); }
R void queue_grant(void* ctx, void* cause, uint64_t queue, const uint8_t* grant) {
    log({31, rel(ctx), uint64_t(cause), queue});
    log_bytes(grant, g_grant_size);
}
R const void* loot_tables(void* self) { log({32, rel(self)}); return mix(36) % 4 == 0 ? nullptr : g_mem; }
R const uint8_t* bundle_row(void* self, uint64_t index) {
    log({33, rel(self), index});
    return g_mem + kBundles + (index % 7) * 0x400;
}
R void loot(void* ctx, void* cause, uint64_t table, uint64_t, const RewardContext* scaled, uint64_t byte, uint64_t a,
            uint64_t b, uint64_t c) {
    log({34, rel(ctx), uint64_t(cause), table & 0xffff, byte, a & 0xffff, b, c});
    log_bytes(scaled, sizeof *scaled);
}
R void unlock_effects(void* ctx, const void* flags, const void* values) { log({35, rel(ctx), rel(flags), rel(values)}); }
R void preset(void* ctx, void* cause, uint64_t index, uint64_t kind) { log({36, rel(ctx), uint64_t(cause), index, kind}); }
R void bookkeeping(void* ctx, const void* id) { log({37, rel(ctx), rel(id)}); }
R void* defs_manager() { log({38}); return g_mem + kObjects + 0x300; }
#undef R

const void* g_ctx_vtable[0x40];
const void* g_defs_vtable[0x100];
}  // namespace

extern "C" {
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_log() { return uint64_t(g_log); }
uint64_t probe_function() { return uint64_t(&reward_apply_progression); }
uint64_t probe_bundle_function() { return uint64_t(&reward_bundle_execute); }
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
    // reward_bundle_execute: 13 modifier (0027d430), 14 apply progression (0027a080), 15 owned count (0026d6e0),
    // 16 consumption (0026be50), 17 consume (0026d360), 18 memset (import slot 01a20200), 19 type size (000e8680),
    // 20 type base (000e8a90), 21 construct (000e6730), 22 grant id (002710a0), 23 queue (002710b0), 24 loot
    // (0027ab00), 25 unlock effects (0027a330), 26 preset (00278230), 27 bookkeeping (00280870), 28 definitions
    // manager (0025a550), 29 the type table (the global at 0197e230 points to it).
    case 13: return uint64_t(&modifier);
    case 14: return uint64_t(&apply_progression);
    case 15: return uint64_t(&owned_count);
    case 16: return uint64_t(&consumption);
    case 17: return uint64_t(&consume);
    case 18: return uint64_t(&memset_stand_in);
    case 19: return uint64_t(&type_size);
    case 20: return uint64_t(&type_base);
    case 21: return uint64_t(&type_construct);
    case 22: return uint64_t(&grant_id);
    case 23: return uint64_t(&queue_grant);
    case 24: return uint64_t(&loot);
    case 25: return uint64_t(&unlock_effects);
    case 26: return uint64_t(&preset);
    case 27: return uint64_t(&bookkeeping);
    case 28: return uint64_t(&defs_manager);
    case 29: return uint64_t(g_mem + kTypes);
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
}  // extern "C"

namespace {
// A tag array at `at` (count, offset) whose elements start at `data`.
void array_at(size_t at, int64_t count, size_t data) {
    const int64_t offset = int64_t(data) - int64_t(at + 8) - 0x10;
    std::memcpy(g_mem + at, &count, 8);
    std::memcpy(g_mem + at + 8, &offset, 8);
}
// Bundle row k (bundle at +8): rows 1-4 may nest rows 5 and 6, row 0 (the one run) may nest 1-4; 5 and 6 nest none.
void build_bundle(int k) {
    const size_t row = kBundles + size_t(k) * 0x400, b = row + 8, data = row + 0x100;
    const uint64_t r = mix(40, k);
    const int16_t loot_table = r % 3 == 0 ? -1 : int16_t(r >> 8);
    std::memcpy(g_mem + b, &loot_table, 2);
    auto count = [&](int field, int most) { return int64_t(mix(41, k, field) % 6 == 0 ? 0 : mix(41, k, field) % (most + 1)); };
    array_at(b + 0x08, count(1, 4), data);            // items: 8-byte rows
    const bool no_grants = mix(42, k) % 5 == 0;       // offset 0: the grants pointer is null
    array_at(b + 0x18, count(2, 5), data + 0x40);
    if (no_grants) std::memset(g_mem + b + 0x20, 0, 8);
    array_at(b + 0x48, count(3, 4), data + 0x80);     // consumed: 8-byte rows
    array_at(b + 0x58, count(4, 4), data + 0xc0);     // presets: u16
    array_at(b + 0x68, count(5, 4), data + 0xe0);     // modifiers: u16
    const int64_t nested = k == 0 ? count(6, 3) : k <= 4 ? count(7, 2) : 0;
    array_at(b + 0x78, nested, data + 0x100);
    for (int i = 0; i < 4; ++i) {
        const int16_t def = int16_t(mix(43, k, i));
        const int32_t q = mix(44, k, i) % 4 == 0 ? 0 : int32_t(mix(44, k, i) >> 8) % 1000;
        std::memcpy(g_mem + data + 8 * i, &def, 2);
        std::memcpy(g_mem + data + 8 * i + 4, &q, 4);
        std::memcpy(g_mem + data + 0x80 + 8 * i, &def, 2);
        std::memcpy(g_mem + data + 0x80 + 8 * i + 4, &q, 4);
    }
    for (int i = 0; i < 3; ++i) {
        const uint16_t target = uint16_t(uint16_t(mix(45, k, i) % 9000) * 7 + (k == 0 ? 1 + i : 5 + i % 2));
        std::memcpy(g_mem + data + 0x100 + 2 * i, &target, 2);
    }
    g_mem[b + 0x88] = mix(46, k) % 3 == 0 ? 0xff : uint8_t(mix(46, k) >> 8);
}
}  // namespace
extern "C" {
// A reward_bundle_execute case: bundle 0 with nested bundles two levels deep, a reward context, an index stack
// already holding a few entries, the item-grant type's flags and bits, the settings bit that enables modifiers.
// Returns the log length.
uint32_t probe_bundle_run(uint64_t fn, uint64_t seed) {
    g_seed = seed;
    g_log_n = 0;
    for (size_t i = 0; i < sizeof g_mem; i += 8) {
        const uint64_t r = mix(1, i);
        std::memcpy(g_mem + i, &r, 8);
    }
    for (int k = 0; k < 7; ++k) build_bundle(k);
    auto** ctx = reinterpret_cast<const void**>(g_mem + kObjects);
    ctx[0] = g_ctx_vtable;
    g_ctx_vtable[kContextCharacterObject / 8] = reinterpret_cast<const void*>(&ctx_character);
    g_ctx_vtable[kContextSettings / 8] = reinterpret_cast<const void*>(&ctx_settings);
    g_mem[kObjects + 0x200 + 0x2dc] = mix(50) % 3 == 0 ? 0 : uint8_t(mix(50) >> 8) | 4;
    auto** defs = reinterpret_cast<const void**>(g_mem + kObjects + 0x300);
    defs[0] = g_defs_vtable;
    g_defs_vtable[kDefinitionsLootTables / 8] = reinterpret_cast<const void*>(&loot_tables);
    g_defs_vtable[kDefinitionsRewardBundle / 8] = reinterpret_cast<const void*>(&bundle_row);
    *reinterpret_cast<uint8_t**>(g_mem + kTypes + 8) = g_mem + kTypes + 0x80;  // the type
    const uint16_t flags = uint16_t(mix(51) % 3 == 0 ? mix(51) >> 8 : (mix(51) >> 8) & ~0x78u);
    std::memcpy(g_mem + kTypes + 0x80 + 0x1c, &flags, 2);
    const uint32_t bits = uint32_t(mix(52) % 2 ? mix(52) >> 8 : (mix(52) >> 8) & ~0xc08070u);
    std::memcpy(g_mem + kTypes + 0x80 + 0x20, &bits, 4);
    const uint32_t base_bits = uint32_t(mix(53) % 2 ? mix(53) >> 8 : (mix(53) >> 8) & ~0xc08070u);
    std::memcpy(g_mem + kTypes + 0x100 + 0x20, &base_bits, 4);
    const uint32_t sizes[] = {0x38, 0x36, 0x35};
    g_grant_size = sizes[mix(54) % 3];
    auto* stack = reinterpret_cast<RewardBundleStack*>(g_mem + kStack);
    stack->depth = int32_t(mix(55) % 5);
    auto* reward = reinterpret_cast<RewardContext*>(g_mem + kObjects + 0x400);
    const float scales[] = {1.0f, 0.5f, 2.25f, 0.0f};
    reward->scale = scales[mix(56) % 4];
    reinterpret_cast<decltype(&reward_bundle_execute)>(fn)(
        g_mem + kObjects, reinterpret_cast<void*>(mix(57)), reinterpret_cast<const GrantSnapshot*>(g_mem + kGrants),
        reward, reinterpret_cast<const RewardBundle*>(g_mem + kBundles + 8), uint32_t(mix(58)) & 0xffff, stack);
    log({99, uint32_t(stack->depth)});
    return g_log_n;
}
}
