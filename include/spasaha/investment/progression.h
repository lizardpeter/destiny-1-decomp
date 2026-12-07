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

// Calls through an object's vtable at a byte offset (the investment interfaces have no layout yet: which slot
// is what is said where each one is used).
template <class F>
inline F* virtual_slot(const void* object, int offset) {
    const uint8_t* vtable = *reinterpret_cast<const uint8_t* const*>(object);
    return *reinterpret_cast<F* const*>(vtable + offset);
}

// The definitions manager (0025a550 returns it).
constexpr uint64_t kDefinitionsManager = 0x0025a550;
constexpr int kDefinitionsProgression = 0x470;       // (i16 index) -> ProgressionDefinition*
constexpr int kDefinitionsProgressionSteps = 0x478;  // (i16 index) -> ProgressionStepsDefinition*

inline void* definitions_manager() { return game_function<D1_GAME_ABI void*()>(kDefinitionsManager)(); }

// A progression definition (definitions manager vtable +0x470): who owns its records.
enum class ProgressionScope : int8_t { account = 0, character = 1, equipped_item = 2 };
struct ProgressionDefinition {
    uint8_t unknown_00[4];
    ProgressionScope scope;     // +0x04
    uint8_t unknown_05[0x2b];
    int16_t account_slot;       // +0x30 scope 0: the record's slot in the account's table
};
static_assert(offsetof(ProgressionDefinition, scope) == 0x04);
static_assert(offsetof(ProgressionDefinition, account_slot) == 0x30);

// The investment context a progression is looked up in (its provider interface). Slots used here.
constexpr int kContextAccount = 0x08;    // () -> account object
constexpr int kContextCharacter = 0x10;  // () -> active character object
constexpr int kContextItem = 0x40;       // (u64 item id) -> item object or null
constexpr uint64_t kContextProfile = 0x002601f0;  // (context) -> profile object

// Account: its progression records (scope 0) at +0x304c, one per slot.
constexpr int kAccountProgressions = 0x304c;
// Character: the equipped-item ids at +0x2b80; its progression records (scope 1, member 8) at +0x3660.
constexpr int kCharacterEquipment = 0x2b80;
struct CharacterProgressions {
    int32_t count;                  // +0x3660
    ProgressionRecord records[127]; // +0x3664
};
constexpr int kCharacterProgressions = 0x3660;
// Profile: the equipment-slot mask the equipment iterator reads, at +0x4804.
constexpr int kProfileEquipmentMask = 0x4804;
// Item: its own progression record (scope 2) at +0x38, the definition index inside it at +0x44.
constexpr int kItemProgression = 0x38;

// The equipped-item iterator (vtable 0190fa10): 002693a0 starts it, 00269300 steps it, slot 0 of its vtable
// gives the current item id. +0x11 is set while it is on an item.
struct EquipmentIterator {
    const void* vtable;
    const uint64_t* items;   // +0x08
    int8_t slot;             // +0x10
    uint8_t valid;           // +0x11
    uint8_t unknown_12[6];
    const uint32_t* mask;    // +0x18
};
static_assert(sizeof(EquipmentIterator) == 0x20);
constexpr uint64_t kEquipmentIteratorBegin = 0x002693a0;
constexpr uint64_t kEquipmentIteratorNext = 0x00269300;

// 00274af0: walk a step table with a total of points. Each output is optional: the number of steps completed,
// the points left over, the cost of the step in progress (0 when there is none) and the step index.
D1_GAME_ABI void progression_walk_steps(const ProgressionStepsDefinition* definition, int32_t total, int32_t* completed,
                                        int32_t* remaining, int32_t* next_cost, int32_t* step_index);


// 00275a00: the record of a progression in a context: the account's slot (scope 0), the active character's
// record (scope 1) or the first equipped item's own record (scope 2) with that definition index; null if none.
// The index is an i16 in the low half of its register (callers zero-extend it).
D1_GAME_ABI ProgressionRecord* progression_find_record(void* context, uint32_t index_register);

}  // namespace d1::spasaha
