// Investment progression: the step tables of progression definitions and the records that hold a character's,
// account's or item's progress in them. Names made up (records/names.tsv); fields not yet understood are
// padding. The file path is a proposal (docs/source-tree.md): the binary names the investment classes
// (c_investment_character_progression_iterator, ...) but gives no source path for them.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::spasaha {

// A tag array as definitions lay it out: a 64-bit count, then a 64-bit offset relative to the offset field
// itself, pointing at a 16-byte array header that the elements follow.
template <class T>
struct TagArray {
    int64_t count;
    int64_t offset;
    const T* data() const {
        return reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(&offset) + offset + 0x10);
    }
};
static_assert(sizeof(TagArray<int>) == 0x10);

// One step of a progression: the points it costs to complete.
struct ProgressionStep {
    int32_t cost;               // +0x00
    uint8_t unknown_04[4];      // +0x04 i16 read by 00275370 on an upward crossing
};
static_assert(sizeof(ProgressionStep) == 8);

// A progression definition's step table (definitions manager vtable +0x478).
struct ProgressionStepsDefinition {
    uint8_t unknown_00[5];
    uint8_t repeat_last;              // +0x05 the last step repeats for ever
    uint8_t unknown_06[2];
    TagArray<ProgressionStep> steps;  // +0x08
};
static_assert(offsetof(ProgressionStepsDefinition, repeat_last) == 0x05);
static_assert(offsetof(ProgressionStepsDefinition, steps) == 0x08);

// A progression record (engine type 0x8080176B, 16 bytes): the total points, two more accumulators that every
// grant adds to as well (00275370; their windows are not known yet), and the progression definition index.
struct ProgressionRecord {
    int32_t total;           // +0x00
    int32_t accumulator_a;   // +0x04
    int32_t accumulator_b;   // +0x08
    int16_t progression;     // +0x0c definition index, -1 none
    uint8_t unknown_0e[2];
};
static_assert(sizeof(ProgressionRecord) == 0x10);

// 00274af0: walk a step table with a total of points. Each output is optional: the number of steps completed,
// the points left over, the cost of the step in progress (0 when there is none) and the step index.
D1_GAME_ABI void progression_walk_steps(const ProgressionStepsDefinition* definition, int32_t total, int32_t* completed,
                                        int32_t* remaining, int32_t* next_cost, int32_t* step_index);

}  // namespace d1::spasaha
