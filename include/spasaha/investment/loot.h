// Investment loot: how many items a loot table entry gives and which (0027ab00 and the policies under it). Names
// made up (records/names.tsv).
#pragma once

#include <cstddef>
#include <cstdint>

#include "engine/math/curve.h"
#include "spasaha/investment/progression.h"

namespace d1::spasaha {

// The roll state at character +0x4c98: a u32 LCG state (state * 0x19660d + 0x3c6ef35f; a draw is the new state's
// upper 16 bits) followed by one float accumulator per accumulated count policy (indexed by its slot, 0027bd80).
struct LootRollState {
    uint32_t seed;
    float accumulated[1];  // as many as the count policy table has rows; the original indexes it without a bound
};
constexpr uint32_t kLootRandomMultiplier = 0x19660d;
constexpr uint32_t kLootRandomIncrement = 0x3c6ef35f;

// A weighted value: picked with probability weight / sum of the weights (signed 16-bit sums).
struct LootWeighted {
    int16_t value;
    int16_t weight;
};
static_assert(sizeof(LootWeighted) == 4);

// A row of the third count policy family: from this minimum value of the source item's rank up.
struct LootLevelRow {
    int32_t min_rank;                // +0x00
    uint8_t unknown_04[4];
    TagArray<LootWeighted> counts;   // +0x08
};
static_assert(sizeof(LootLevelRow) == 0x18);

// A count policy: a 0x28-byte row of the array at +0x18 of the tag the investment root names at +0x408. Its family is
// the type of the tag `kind` names: accumulated (DAT_0197e218), weighted (DAT_0197e220) or by rank (DAT_0197e228).
struct LootCountPolicy {
    uint8_t unknown_00[4];
    int32_t kind;                    // +0x04 tag handle; -1 none
    TagArray<LootWeighted> counts;   // +0x08 the by-rank family holds TagArray<LootLevelRow> here
    CurvePoints chance;              // +0x18 accumulated family: the chance for the accumulated scale (01017850)
};
static_assert(sizeof(LootCountPolicy) == 0x28);
static_assert(offsetof(LootCountPolicy, chance) == 0x18);

// The same tag's array at +8, which definitions slot +0x200 returns (tag data + 8; its count is read as an i32):
// rows of 0x10 holding at +8 a pointer relative to that field to a LootCountPolicy (0 none). In 01.33 the root's
// handle is -1: the packaged client has no count policies (docs/investment.md, "What the client packages lack").
struct LootCountPolicyRef {
    uint8_t unknown_00[8];
    int64_t policy;                  // +0x08
};
static_assert(sizeof(LootCountPolicyRef) == 0x10);

constexpr uint64_t kInvestmentGlobals = 0x026527e0;      // the investment globals interface; slot 0: ready
constexpr uint64_t kDefinitionsReady = 0x0025cc10;
constexpr int kDefinitionsRoot = 0x08;                   // () -> the investment root tag data
constexpr int kRootCountPolicies = 0x408;                // i32 tag handle: rows of LootCountPolicy at +0x18
constexpr int kDefinitionsCountPolicies = 0x200;         // () -> the LootCountPolicyRef table, or null
constexpr uint64_t kTypeIsA = 0x000e8020;                // (object, type) -> bool
constexpr uint64_t kCountPolicyAccumulated = 0x0197e218; // global; +8 the type
constexpr uint64_t kCountPolicyWeighted = 0x0197e220;
constexpr uint64_t kCountPolicyByRank = 0x0197e228;
constexpr uint64_t kCountPolicySlot = 0x0027bd80;
constexpr uint64_t kCountAccumulated = 0x0027be50;
constexpr uint64_t kCountByRank = 0x0027bf80;
constexpr uint64_t kItemRecordRank = 0x00284960;

// 0025cc10: whether the investment definitions are ready.
D1_GAME_ABI bool investment_definitions_ready();
// 00284960: a progression record's rank (00274e30), 0 without a progression.
D1_GAME_ABI int32_t item_record_rank(const ProgressionRecord* record);
// 0027bd80: the policy's row in the count policy table, as an i8; -1 when not found or not ready.
D1_GAME_ABI int8_t loot_count_policy_slot(const LootCountPolicy* policy);
// 0027be50: the accumulated family (RDI is not read).
D1_GAME_ABI int32_t loot_count_accumulated(void* unused, const LootCountPolicy* policy, float* accumulated,
                                           uint32_t* seed, float scale);
// 0027bf80: the by-rank family (RDI is not read).
D1_GAME_ABI int32_t loot_count_by_rank(void* unused, const LootCountPolicy* policy, const uint8_t* source_item,
                                       uint32_t* seed);
// 0027b410: how many items a loot entry with count policy `index` gives.
D1_GAME_ABI int32_t loot_count(void* context, LootRollState* state, int16_t index, const uint8_t* source_item,
                               float scale);
// 0027bc30: after a drop, the accumulated family's accumulator goes back to 0.
D1_GAME_ABI void loot_count_reset(void* context, LootRollState* state, int16_t index);

}  // namespace d1::spasaha
