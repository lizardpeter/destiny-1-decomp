// Investment progression: how a total of points maps onto a progression definition's steps.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "spasaha/investment/progression.h"

namespace d1::spasaha {

// progression_walk_steps (00274af0). With no definition or no steps every count is -1. The step count is a
// 64-bit value but the loop runs to its low 32 bits, signed. B0200: a repeating table whose last step costs 0 or
// less never ends (the loop pins the index to the last step and only a cost above the points left stops it).
D1_GAME_ABI void progression_walk_steps(const ProgressionStepsDefinition* definition, int32_t total, int32_t* completed,
                                        int32_t* remaining, int32_t* next_cost, int32_t* step_index) {
    int32_t index = -1;
    int32_t done = -1;
    int32_t left = total;
    if (definition != nullptr && definition->steps.count > 0) {
        index = 0;
        done = 0;
        const int32_t n = int32_t(definition->steps.count);
        if (n > 0) {
            const ProgressionStep* steps = definition->steps.data();
            while (true) {
                const int32_t cost = steps[index].cost;
                if (left < cost) break;
                left = int32_t(uint32_t(left) - uint32_t(cost));
                ++index;
                if (definition->repeat_last && index > n - 1) index = n - 1;
                ++done;
                if (!(index < n)) break;
            }
        }
    }
    if (completed != nullptr) *completed = done;
    if (remaining != nullptr) *remaining = left;
    if (next_cost != nullptr) {
        *next_cost = 0;
        if (index >= 0 && int64_t(index) < definition->steps.count) {
            const int32_t cost = definition->steps.data()[index].cost;
            if (cost > 0) *next_cost = cost;
        }
    }
    if (step_index != nullptr) *step_index = index;
}
D1_FAITHFUL(00274af0, progression_walk_steps);

// progression_find_record (00275a00). The account slot is used without checking the record's own definition
// index (scope 0); any scope other than 0-2 gives null.
// The index is an i16 compared as such; the register it came in is passed on to the definitions manager whole.
D1_GAME_ABI ProgressionRecord* progression_find_record(void* context, uint32_t index_register) {
    const int16_t progression = int16_t(index_register);
    if (progression == -1) return nullptr;
    void* definitions = definitions_manager();
    const auto* definition =
        virtual_slot<D1_GAME_ABI const ProgressionDefinition*(void*, uint32_t)>(definitions, kDefinitionsProgression)(
            definitions, index_register);
    switch (int(definition->scope)) {
    case int(ProgressionScope::account): {
        uint8_t* account = virtual_slot<D1_GAME_ABI uint8_t*(void*)>(context, kContextAccount)(context);
        return reinterpret_cast<ProgressionRecord*>(account + kAccountProgressions) + definition->account_slot;
    }
    case int(ProgressionScope::character): {
        uint8_t* character = virtual_slot<D1_GAME_ABI uint8_t*(void*)>(context, kContextCharacter)(context);
        auto* list = reinterpret_cast<CharacterProgressions*>(character + kCharacterProgressions);
        for (int32_t i = 0; i < list->count; ++i)
            if (list->records[i].progression == progression) return &list->records[i];
        return nullptr;
    }
    case int(ProgressionScope::equipped_item): {
        uint8_t* character = virtual_slot<D1_GAME_ABI uint8_t*(void*)>(context, kContextCharacter)(context);
        uint8_t* profile = game_function<D1_GAME_ABI uint8_t*(void*)>(kContextProfile)(context);
        EquipmentIterator it;
        game_function<D1_GAME_ABI void(EquipmentIterator*, void*, void*)>(kEquipmentIteratorBegin)(
            &it, character + kCharacterEquipment, profile + kProfileEquipmentMask);
        while (it.valid) {
            auto* item_of = virtual_slot<D1_GAME_ABI uint8_t*(void*, uint64_t)>(context, kContextItem);
            const uint64_t id = virtual_slot<D1_GAME_ABI uint64_t(EquipmentIterator*)>(&it, 0)(&it);
            uint8_t* item = item_of(context, id);
            if (item != nullptr) {
                auto* record = reinterpret_cast<ProgressionRecord*>(item + kItemProgression);
                if (record->progression == progression) return record;
            }
            game_function<D1_GAME_ABI void(EquipmentIterator*)>(kEquipmentIteratorNext)(&it);
        }
        return nullptr;
    }
    default:
        return nullptr;
    }
}
D1_FAITHFUL(00275a00, progression_find_record);

}  // namespace d1::spasaha
