// Investment stats over a character's equipment. Names made up (records/names.tsv).
#pragma once

#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::spasaha {

// The equipped-item iterator 002661e0 uses (0x28 bytes; 00269470 starts it with vtable 0190fa40 after walking
// with 0190fa00): 00269440 says whether the slot has an item, 00269510 gives the slot's entry, 00269540 the
// definition index at +0x22 (the slot's default when it has no item), 00269300 steps.
struct EquipmentStatIterator {
    const void* vtable;
    const uint64_t* items;   // +0x08 equipment entries, 8 bytes per slot
    int8_t slot;             // +0x10
    uint8_t valid;           // +0x11
    uint8_t unknown_12[6];
    const uint32_t* mask;    // +0x18 slot bit mask
    uint8_t kind;            // +0x20 the begin call's last argument
    uint8_t unknown_21;
    uint16_t definition;     // +0x22
    uint8_t unknown_24[4];
};
static_assert(sizeof(EquipmentStatIterator) == 0x28);
static_assert(offsetof(EquipmentStatIterator, definition) == 0x22);

// Up to seven stat values that replace the total (character +0x6fd0): used when `active` is set.
struct StatOverrides {
    uint8_t unknown_00[0x0c];
    uint8_t active;          // +0x0c
    uint8_t unknown_0d[3];
    struct {
        uint8_t stat;        // +0x10 + 8n
        uint8_t unknown_1[3];
        int32_t value;       // +0x14 + 8n
    } entries[7];
};
static_assert(offsetof(StatOverrides, entries) == 0x10 && sizeof(StatOverrides) == 0x48);

// Equipment slots whose items are left out of the total.
struct ExcludedSlots {
    int32_t count;           // +0x00
    int8_t slots[1];         // +0x04 (count of them)
};

constexpr uint64_t kEquipmentStatIteratorBegin = 0x00269470;
constexpr uint64_t kEquipmentStatIteratorHasItem = 0x00269440;
constexpr uint64_t kEquipmentStatIteratorEntry = 0x00269510;
constexpr uint64_t kEquipmentStatIteratorDefinition = 0x00269540;
constexpr uint64_t kItemResolve = 0x002601c0;            // (resolver, entry): resolver vtable slot 0
constexpr int kDefinitionsItem = 0x410;                  // definitions manager slot: item definition by u16 index
constexpr int kItemDefinitionIndex = 0x24;               // u16 in an item instance
constexpr uint64_t kItemStatValue = 0x0026fa00;          // (definition, item or null, stat, flag, null)
constexpr uint64_t kDefinitionStatFactor = 0x00281930;   // (definition, stat, stat context)
constexpr uint64_t kStatTotalAdjust = 0x00281d80;        // (stat context, stat, total, &total, null)

// 002661e0: the total of one stat over the equipped items. An active override for the stat answers instead.
// Otherwise each equipped slot not excluded adds item value (0026fa00) times definition factor (00281930),
// a slot without an item using its default definition; 00281d80 then adjusts the total in place.
D1_GAME_ABI int32_t equipment_stat_total(void* stat_context, const uint8_t* header, const uint64_t* equipment,
                                         const uint32_t* mask, void* items, uint8_t flag, uint8_t stat,
                                         const StatOverrides* overrides, const ExcludedSlots* excluded);

}  // namespace d1::spasaha
