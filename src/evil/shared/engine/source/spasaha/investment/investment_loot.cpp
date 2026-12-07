// Investment loot: how many items a loot table entry gives and which. The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "spasaha/investment/loot.h"

#include "engine/tag/tag_handle.h"

namespace d1::spasaha {
namespace {
uint32_t advance(uint32_t seed) { return seed * kLootRandomMultiplier + kLootRandomIncrement; }

bool is_a(const uint8_t* object, uint64_t type_global) {
    const uint8_t* types = image_global<const uint8_t*>(type_global);
    const void* type = *reinterpret_cast<const void* const*>(types + 8);
    return game_function<D1_GAME_ABI bool(const uint8_t*, const void*)>(kTypeIsA)(object, type);
}

// The weighted pick the count policies inline: no draw with no values or a sum of weights that is not positive
// (signed 16-bit); otherwise one draw, a bucket of (draw * sum) >> 16, and the first value whose running weight
// (signed 16-bit) passes it, or the last.
int32_t weighted_pick(const TagArray<LootWeighted>& values, uint32_t* seed) {
    const int32_t n = int32_t(values.count);
    if (n <= 0) return 0;
    uint16_t sum = 0;
    for (int64_t i = 0; i < n; ++i) sum = uint16_t(sum + uint16_t(values.data()[i].weight));
    if (int16_t(sum) <= 0) return 0;
    const uint32_t s = advance(*seed);
    *seed = s;
    const int32_t m = int32_t(values.count);
    if (m <= 0) return 0;
    const int32_t product = int32_t(((s >> 16) * uint32_t(int32_t(int16_t(sum)))) & 0xffff0000u);
    if (product < 0) return 0;
    const int32_t bucket = product >> 16;
    const LootWeighted* chosen = values.data();
    int32_t running = 0;
    for (int64_t i = 1;; ++i) {
        if (i >= m) break;
        running = int16_t(uint16_t(running) + uint16_t(chosen->weight));
        if (running > bucket) break;
        ++chosen;
    }
    return chosen->value;
}

// The count policy with this index, or null (definitions slot +0x200; an index is checked unsigned).
const LootCountPolicy* count_policy(int16_t index) {
    void* defs = definitions_manager();
    const uint8_t* table = virtual_slot<D1_GAME_ABI const uint8_t*(void*)>(defs, kDefinitionsCountPolicies)(defs);
    if (table == nullptr) return nullptr;
    const uint64_t count = uint64_t(int64_t(*reinterpret_cast<const int32_t*>(table)));
    if (count <= uint64_t(int64_t(index))) return nullptr;
    const auto* refs = reinterpret_cast<const TagArray<LootCountPolicyRef>*>(table);
    const LootCountPolicyRef* ref = refs->data() + index;
    if (ref == nullptr || ref->policy == 0) return nullptr;
    return reinterpret_cast<const LootCountPolicy*>(reinterpret_cast<const uint8_t*>(&ref->policy) + ref->policy);
}
}  // namespace

D1_GAME_ABI bool investment_definitions_ready() {
    void* globals = image_global<void*>(kInvestmentGlobals);
    if (globals == nullptr) return false;
    return virtual_slot<D1_GAME_ABI bool(void*)>(globals, 0)(globals);
}
D1_FAITHFUL(0025cc10, investment_definitions_ready);

D1_GAME_ABI int32_t item_record_rank(const ProgressionRecord* record) {
    if (record->progression == -1) return 0;
    return game_function<D1_GAME_ABI int32_t(const ProgressionRecord*)>(kProgressionRank)(record);
}
D1_FAITHFUL(00284960, item_record_rank);

D1_GAME_ABI int8_t loot_count_policy_slot(const LootCountPolicy* policy) {
    int8_t slot = -1;
    if (!game_function<D1_GAME_ABI bool()>(kDefinitionsReady)()) return slot;
    void* defs = definitions_manager();
    const uint8_t* root = virtual_slot<D1_GAME_ABI const uint8_t*(void*)>(defs, kDefinitionsRoot)(defs);
    const uint8_t* table = tag_data(*reinterpret_cast<const int32_t*>(root + kRootCountPolicies));
    const auto& rows = *reinterpret_cast<const TagArray<LootCountPolicy>*>(table + 0x18);
    const int32_t n = int32_t(rows.count);
    if (n <= 0) return slot;
    // An i8 counter: with more than 127 rows it wraps and never reaches n (B0207).
    int8_t i = 0;
    do {
        if (rows.data() + i == policy) slot = i;
        i = int8_t(i + 1);
    } while (i < n);
    return slot;
}
D1_FAITHFUL(0027bd80, loot_count_policy_slot);

D1_GAME_ABI int32_t loot_count_accumulated(void*, const LootCountPolicy* policy, float* accumulated, uint32_t* seed,
                                           float scale) {
    *accumulated = scale + *accumulated;
    const float chance = game_function<D1_GAME_ABI float(const CurvePoints*, float)>(kCurveEvaluate)(
        &policy->chance, *accumulated);
    float clamped = chance >= 0.0f ? chance : 0.0f;
    const float over = clamped + -1.0f;
    const uint32_t s = advance(*seed);
    if (over >= 0.0f) clamped = 1.0f;
    *seed = s;
    // The draw is made even when the chance is not positive.
    if (!(chance > 0.0f)) return 0;
    const float roll = float(int32_t(s >> 16)) * 1.5259021893143654e-05f + 0.0f;
    if (!(clamped >= roll)) return 0;
    return weighted_pick(policy->counts, seed);
}
D1_FAITHFUL(0027be50, loot_count_accumulated);

D1_GAME_ABI int32_t loot_count_by_rank(void*, const LootCountPolicy* policy, const uint8_t* source_item,
                                       uint32_t* seed) {
    const int32_t rank = game_function<D1_GAME_ABI int32_t(const uint8_t*)>(kItemRecordRank)(source_item + 0x38);
    const auto& rows = *reinterpret_cast<const TagArray<LootLevelRow>*>(&policy->counts);
    for (int32_t i = int32_t(rows.count) - 1; i >= 0; --i) {
        const LootLevelRow& row = rows.data()[i];
        if (row.min_rank > rank) continue;
        return weighted_pick(row.counts, seed);
    }
    return 0;
}
D1_FAITHFUL(0027bf80, loot_count_by_rank);

D1_GAME_ABI int32_t loot_count(void*, LootRollState* state, int16_t index, const uint8_t* source_item, float scale) {
    const LootCountPolicy* policy = count_policy(index);
    if (policy == nullptr || policy->kind == -1) return 0;
    const uint8_t* kind = tag_data(policy->kind);
    if (kind == nullptr) return 0;
    if (is_a(kind, kCountPolicyAccumulated)) {
        const int8_t slot = game_function<D1_GAME_ABI int8_t(const LootCountPolicy*)>(kCountPolicySlot)(policy);
        if (slot == -1) return 0;
        return game_function<D1_GAME_ABI int32_t(void*, const LootCountPolicy*, float*, uint32_t*, float)>(
            kCountAccumulated)(nullptr, policy, &state->accumulated[slot], &state->seed, scale);
    }
    if (is_a(kind, kCountPolicyWeighted)) return weighted_pick(policy->counts, &state->seed);
    const bool by_rank = is_a(kind, kCountPolicyByRank);
    if (source_item == nullptr || !by_rank) return 0;
    return game_function<D1_GAME_ABI int32_t(void*, const LootCountPolicy*, const uint8_t*, uint32_t*)>(kCountByRank)(
        nullptr, policy, source_item, &state->seed);
}
D1_FAITHFUL(0027b410, loot_count);

D1_GAME_ABI void loot_count_reset(void*, LootRollState* state, int16_t index) {
    const LootCountPolicy* policy = count_policy(index);
    if (policy == nullptr || policy->kind == -1) return;
    const uint8_t* kind = tag_data(policy->kind);
    if (kind == nullptr) return;
    if (is_a(kind, kCountPolicyAccumulated)) {
        const int8_t slot = game_function<D1_GAME_ABI int8_t(const LootCountPolicy*)>(kCountPolicySlot)(policy);
        if (slot != -1) reinterpret_cast<uint32_t*>(state->accumulated)[slot] = 0;
        return;
    }
    // The other two families are tested, and nothing is done with the answer.
    if (!is_a(kind, kCountPolicyWeighted)) is_a(kind, kCountPolicyByRank);
}
D1_FAITHFUL(0027bc30, loot_count_reset);

}  // namespace d1::spasaha
