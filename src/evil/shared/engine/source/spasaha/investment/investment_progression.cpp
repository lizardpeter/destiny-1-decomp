// Investment progression: how a total of points maps onto a progression definition's steps.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "spasaha/investment/progression.h"

#include <cmath>
#include <cstring>
#include <immintrin.h>

namespace d1::spasaha {

// progression_walk_steps (00274af0). With no definition or no steps every count is -1. The step count is a
// 64-bit value but the loop runs to its low 32 bits, signed. B0200: a repeating table whose last step costs 0 or
// less never ends (the loop pins the index to the last step and only a cost above the points left stops it).
D1_GAME_ABI void progression_walk_steps(const ProgressionDefinition* definition, int32_t total, int32_t* completed,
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

namespace {

int32_t wrap_add(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
int32_t wrap_sub(int32_t a, int32_t b) { return int32_t(uint32_t(a) - uint32_t(b)); }
int32_t trunc_f(float f) { return _mm_cvttss_si32(_mm_set_ss(f)); }

const ProgressionDefinition* progression_steps(uint32_t index_register) {
    void* definitions = definitions_manager();
    return virtual_slot<D1_GAME_ABI const ProgressionDefinition*(void*, uint32_t)>(definitions,
                                                                                    kDefinitionsProgressionSteps)(
        definitions, index_register);
}

// The step count of a total, as 00275370 inlines the walk (progression_walk_steps' completed count).
int32_t completed_steps(const ProgressionDefinition* definition, int32_t total) {
    if (definition == nullptr || definition->steps.count <= 0) return -1;
    const int32_t n = int32_t(definition->steps.count);
    int32_t done = 0;
    if (n <= 0) return done;
    const ProgressionStep* steps = definition->steps.data();
    int32_t left = total;
    int32_t index = 0;
    while (true) {
        if (left < steps[index].cost) break;
        left = wrap_sub(left, steps[index].cost);
        ++index;
        if (definition->repeat_last && index > n - 1) index = n - 1;
        ++done;
        if (!(index < n)) break;
    }
    return done;
}

// A policy's combine operator, from the table at 0190fba0 (its pointers relocated with the image). The mode is
// sign-extended and then zero-extended as the original indexes it; modes other than 0 and 1 read past the table.
uint8_t combine(const ProgressionPolicy* policy, uint8_t acc, uint8_t clause) {
    const uint64_t entry = kPolicyCombineTable + uint64_t(uint32_t(int32_t(policy->combine))) * 16 + 8;
    return reinterpret_cast<D1_GAME_ABI uint8_t (*)(uint8_t, uint8_t)>(image_global<uint64_t>(entry))(acc, clause);
}

uint8_t* context_state(void* context) {
    return virtual_slot<D1_GAME_ABI uint8_t*(void*)>(context, kContextState)(context);
}

}  // namespace

D1_GAME_ABI uint8_t policy_combine_or(uint8_t a, uint8_t b) { return a | b; }
D1_FAITHFUL(00275200, policy_combine_or);
D1_GAME_ABI uint8_t policy_combine_and(uint8_t a, uint8_t b) { return a & b; }
D1_FAITHFUL(00275210, policy_combine_and);

// progression_policy_applies (00274fd0). The clause values are passed to the operator as bytes: the expression's
// result and the target's flag bytes as they are, so a flag byte other than 0 or 1 combines bitwise.
D1_GAME_ABI bool progression_policy_applies(const ProgressionPolicy* policy, void* context,
                                            const ProgressionTarget* target, int32_t rank, int32_t bound) {
    const int8_t mode = policy->combine;
    const bool present = game_function<D1_GAME_ABI bool(const void*)>(kUnlockExpressionPresent)(&policy->expression);
    uint8_t acc = mode == 1;
    bool any = false;
    if (present) {
        const uint8_t value = game_function<D1_GAME_ABI uint8_t(void*, const void*)>(kUnlockExpressionEvaluate)(
            context, &policy->expression);
        acc = combine(policy, mode == 1, value);
        any = true;
    }
    if (policy->min_rank > 0) {
        acc = combine(policy, acc, policy->min_rank <= rank);
        any = true;
    }
    if (policy->max_rank > 0) {
        acc = combine(policy, acc, policy->max_rank >= rank);
        any = true;
    }
    if (bound != 0) {
        if (policy->bound_margin_min > 0) {
            acc = combine(policy, acc, wrap_sub(bound, policy->bound_margin_min) >= rank);
            any = true;
        }
        if (policy->bound_margin_max > 0) {
            acc = combine(policy, acc, wrap_sub(bound, policy->bound_margin_max) < rank);
            any = true;
        }
    }
    if (policy->needs_flag_4) {
        acc = combine(policy, acc, target->flag_4);
        any = true;
    }
    if (policy->needs_not_flag_4) {
        acc = combine(policy, acc, target->flag_4 == 0);
        any = true;
    }
    if (policy->needs_flag_5) {
        acc = combine(policy, acc, target->flag_5);
        any = true;
    }
    if (policy->needs_not_flag_5) {
        acc = combine(policy, acc, target->flag_5 == 0);
        any = true;
    }
    if (policy->needs_no_budget) {
        acc = combine(policy, acc, target->rank_budget <= 0 && target->rank_budget != -1);
        any = true;
    }
    return any ? acc != 0 : true;
}
D1_FAITHFUL(00274fd0, progression_policy_applies);

// progression_rank_cap (00274c10): the smallest rank cap among the policies with one that hold at the record's
// rank (no bound). The definition comes from the bounds-checked slot and is not checked for null (B0202).
D1_GAME_ABI int32_t progression_rank_cap(void* context, const ProgressionTarget* target,
                                         const ProgressionRecord* record) {
    void* definitions = definitions_manager();
    const auto* definition =
        virtual_slot<D1_GAME_ABI const ProgressionDefinition*(void*, uint32_t)>(definitions, kDefinitionsProgression)(
            definitions, uint16_t(record->progression));
    int32_t cap = 0;
    for (int64_t i = 0; i < definition->policies.count; ++i) {
        const ProgressionPolicy* policy = &definition->policies.data()[i];
        if (policy->rank_cap == 0) continue;
        const int32_t rank = completed_steps(progression_steps(uint16_t(record->progression)), record->total);
        if (game_function<decltype(progression_policy_applies)>(kProgressionPolicyApplies)(policy, context, target,
                                                                                            rank, 0))
            cap = cap == 0 ? policy->rank_cap : (cap > policy->rank_cap ? policy->rank_cap : cap);
    }
    return cap;
}
D1_FAITHFUL(00274c10, progression_rank_cap);

// progression_policy_terms (00275220): over the policies that hold, the product of their multipliers (from 1)
// and the smallest nonzero cap A and cap B (0 none). Null outputs are skipped. Same definition lookup as
// progression_rank_cap (B0202).
D1_GAME_ABI void progression_policy_terms(void* context, const ProgressionTarget* target, uint32_t index_register,
                                          int32_t rank, int32_t bound, float* multiplier, int32_t* cap_a,
                                          int32_t* cap_b) {
    void* definitions = definitions_manager();
    const auto* definition =
        virtual_slot<D1_GAME_ABI const ProgressionDefinition*(void*, uint32_t)>(definitions, kDefinitionsProgression)(
            definitions, index_register);
    float product = 1.0f;
    int32_t a = 0;
    int32_t b = 0;
    for (int64_t i = 0; i < definition->policies.count; ++i) {
        const ProgressionPolicy* policy = &definition->policies.data()[i];
        if (!game_function<decltype(progression_policy_applies)>(kProgressionPolicyApplies)(policy, context, target,
                                                                                             rank, bound))
            continue;
        product = product * policy->multiplier;
        if (policy->cap_a != 0) a = a == 0 ? policy->cap_a : (a > policy->cap_a ? policy->cap_a : a);
        if (policy->cap_b != 0) b = b == 0 ? policy->cap_b : (b > policy->cap_b ? policy->cap_b : b);
    }
    if (multiplier != nullptr) *multiplier = product;
    if (cap_a != nullptr) *cap_a = a;
    if (cap_b != nullptr) *cap_b = b;
}
D1_FAITHFUL(00275220, progression_policy_terms);

// progression_apply_to_record (00275370). The amount is scaled by the policies' multiplier (product, truncated)
// and clipped: a positive grant to the end of the current step, a negative one to its start (one point short of
// it unless the record is on its first costed step), then to caps A and B and the rank cap. The record's three
// accumulators all move by the clipped amount. It returns the unscaled amount it used: all of it when nothing
// moved, when a positive grant reached the end of a table that does not repeat, or when a negative one was on
// the first costed step; otherwise the clipped amount divided back by the multiplier, rounded away from zero.
// Every rank the total passes is reported to 0026a4a0, and the target's rank budget is lowered by them.
// B0201: the table is dereferenced without a null check once the multiplier is not negligible.
// The progression index is handed to the definitions manager in a register whose upper half is whatever the
// progression-table call (slot +0x1b8, its result otherwise unused) left there; the callees read only the i16.
D1_GAME_ABI int32_t progression_apply_to_record(void* context, void* cause, ProgressionTarget* target,
                                                ProgressionRecord* record, int32_t amount) {
    void* definitions = definitions_manager();
    const uint64_t table =
        virtual_slot<D1_GAME_ABI uint64_t(void*)>(definitions, kDefinitionsProgressionTable)(definitions);
    const uint32_t index_register = (uint32_t(table) & 0xffff0000u) | uint16_t(record->progression);
    const int32_t rank_cap = game_function<decltype(progression_rank_cap)>(kProgressionRankCap)(context, target, record);
    const int32_t rank = completed_steps(progression_steps(uint16_t(record->progression)), record->total);
    float multiplier;
    int32_t cap_a;
    int32_t cap_b;
    game_function<decltype(progression_policy_terms)>(kProgressionPolicyTerms)(context, target, index_register, rank,
                                                                               rank_cap, &multiplier, &cap_a, &cap_b);
    uint32_t bits;
    std::memcpy(&bits, &multiplier, 4);
    if ((bits & 0x7f800000u) != 0x7f800000u && 0.001f > std::fabs(multiplier)) return amount;

    const ProgressionDefinition* definition = progression_steps(index_register);
    // The current step: its index, the points into it, and what it costs.
    int32_t into = record->total;
    int32_t index = -1;
    int32_t step_cost = 0;
    if (definition != nullptr && definition->steps.count > 0) {
        const int32_t n = int32_t(definition->steps.count);
        index = 0;
        if (n > 0) {
            const ProgressionStep* steps = definition->steps.data();
            while (true) {
                if (into < steps[index].cost) break;
                into = wrap_sub(into, steps[index].cost);
                ++index;
                if (definition->repeat_last && index > n - 1) index = n - 1;
                if (!(index < n)) break;
            }
        }
        if (index >= 0 && int64_t(index) < definition->steps.count) {
            const int32_t cost = definition->steps.data()[index].cost;
            step_cost = cost < 0 ? 0 : cost;
        }
    }
    const int32_t scaled = trunc_f(float(amount) * multiplier);
    int32_t delta;
    int32_t used;
    if (amount >= 0) {
        delta = wrap_sub(step_cost, into);
        if (delta > scaled) delta = scaled;
        used = (int64_t(index) == definition->steps.count && !definition->repeat_last) ? amount : 0;
    } else {
        int64_t first = 0;
        while (first < definition->steps.count && definition->steps.data()[first].cost == 0) ++first;
        if (index == int32_t(first)) {
            delta = wrap_sub(0, into);
            if (scaled >= delta) delta = scaled;
            used = amount;
        } else {
            delta = ~into;
            if (scaled >= delta) delta = scaled;
            used = 0;
        }
    }
    if (cap_a != 0 && wrap_add(record->accumulator_a, delta) > cap_a) {
        const int32_t room = wrap_sub(cap_a, record->accumulator_a);
        delta = room < 0 ? 0 : room;
    }
    if (cap_b != 0 && wrap_add(record->accumulator_b, delta) > cap_b) {
        const int32_t room = wrap_sub(cap_b, record->accumulator_b);
        delta = room < 0 ? 0 : room;
    }
    if (rank_cap != 0) {
        // The points of the first rank_cap steps.
        const ProgressionDefinition* capped = progression_steps(index_register);
        int32_t limit = 0;
        if (capped != nullptr && capped->steps.count > 0) {
            const int32_t n = int32_t(capped->steps.count);
            if (n > 0 && rank_cap > 0) {
                const ProgressionStep* steps = capped->steps.data();
                if (capped->repeat_last) {
                    int32_t i = 0;
                    for (int32_t k = 1;; ++k) {
                        limit = wrap_add(limit, steps[i].cost);
                        ++i;
                        if (i > n - 1) i = n - 1;
                        if (i >= n || !(k < rank_cap)) break;
                    }
                } else {
                    const int32_t m = uint32_t(-rank_cap) > uint32_t(-n) ? rank_cap : n;
                    for (int32_t i = 0; i < m; ++i) limit = wrap_add(limit, steps[i].cost);
                }
            }
        }
        if (wrap_add(record->total, delta) > limit) {
            const int32_t room = wrap_sub(limit, record->total);
            delta = room < 0 ? 0 : room;
        }
    }

    if (delta == 0) used = amount;
    const int32_t old_rank = completed_steps(progression_steps(uint16_t(record->progression)), record->total);
    record->total = wrap_add(record->total, delta);
    record->accumulator_a = wrap_add(record->accumulator_a, delta);
    record->accumulator_b = wrap_add(record->accumulator_b, delta);
    context_state(context)[2] = 1;
    const int32_t new_rank = completed_steps(progression_steps(uint16_t(record->progression)), record->total);
    if (old_rank != new_rank) context_state(context)[0] = 0;
    if (definition != nullptr && new_rank > old_rank) {
        for (int64_t k = old_rank; int32_t(k) != new_rank; ++k) {
            if (int32_t(k) >= 0 && k < definition->steps.count && definition->steps.data()[k].on_reach != -1)
                context_state(context)[0] = 0;
            game_function<D1_GAME_ABI void(void*, void*, uint32_t, int32_t)>(kProgressionRankReached)(
                context, cause, uint16_t(record->progression), int32_t(k));
        }
        if (target->rank_budget != -1) {
            const int32_t budget = wrap_add(target->rank_budget, wrap_sub(old_rank, new_rank));
            target->rank_budget = budget < 0 ? 0 : budget;
        }
    }
    if (used != 0) return used;
    const float back = float(delta) / multiplier;
    return trunc_f(amount >= 0 ? std::ceil(back) : std::floor(back));
}
D1_FAITHFUL(00275370, progression_apply_to_record);

namespace {

int32_t snapshot_budget(const GrantSnapshot* snapshot, const void* record) {
    int32_t budget = -1;
    for (int32_t k = 0; k < snapshot->budget_count; ++k)
        if (snapshot->budgets[k].record == record) budget = snapshot->budgets[k].budget;
    return budget;
}

// The caller's loop: apply until the amount is used, as long as what is left keeps its sign.
void apply_all(void* context, void* cause, ProgressionTarget* target, ProgressionRecord* record, int32_t amount) {
    if (amount == 0) return;
    const auto apply = game_function<decltype(progression_apply_to_record)>(kProgressionApplyToRecord);
    int32_t left = amount;
    if (amount > 0) {
        do {
            left = wrap_sub(left, apply(context, cause, target, record, left));
        } while (left > 0 || (left & amount) < 0);
    } else {
        do {
            left = wrap_sub(left, apply(context, cause, target, record, left));
        } while ((amount & left) < 0);
    }
}

template <class F>
F* image_vtable_slot(const void* vtable, int offset) {
    return reinterpret_cast<F*>(*reinterpret_cast<const uint64_t*>(static_cast<const uint8_t*>(vtable) + offset));
}

}  // namespace

// progression_grant_category (00274230). Each progression of the category is looked up (+0x478; none: skipped)
// and its scope picks the records: the account slot if its record has that progression; every character record
// with it; every inventory item whose own progression it is (with a category that is not for all items, only
// items the snapshot lists count as listed: target byte +4; equipped: +5). Each record gets the whole amount
// through progression_apply_to_record in a loop, with its rank budget from the snapshot (-1 if not there; the
// last match wins). With an amount of 0 nothing is applied but the records are still walked. Then each counter
// effect whose condition holds (or that has none) adds the amount to its unlock counter.
D1_GAME_ABI void progression_grant_category(void* context, void* cause, uint32_t category_register, int32_t amount,
                                            const GrantSnapshot* snapshot) {
    uint8_t* account = virtual_slot<D1_GAME_ABI uint8_t*(void*)>(context, kContextAccountObject)(context);
    uint8_t* character = virtual_slot<D1_GAME_ABI uint8_t*(void*)>(context, kContextCharacterObject)(context);
    void* items = virtual_slot<D1_GAME_ABI void*(void*)>(context, kContextItems)(context);
    uint8_t* profile = game_function<D1_GAME_ABI uint8_t*(void*)>(kContextProfile)(context);
    void* definitions = definitions_manager();
    const auto* category =
        virtual_slot<D1_GAME_ABI const GrantCategory*(void*, uint32_t)>(definitions, kDefinitionsGrantCategory)(
            definitions, category_register);
    for (int64_t i = 0; i < category->progressions.count; ++i) {
        const int16_t progression = category->progressions.data()[i];
        const ProgressionDefinition* definition = progression_steps(uint16_t(progression));
        if (definition == nullptr) continue;
        switch (int(definition->scope)) {
        case int(ProgressionScope::equipped_item): {
            InventoryIterator it;
            it.entries = character + 0x30;
            it.valid = 0;
            it.items_a = items;
            it.vtable = &image_global<uint8_t>(kInventoryIteratorVtable);
            it.items_b = items;
            it.unknown_18 = 0;
            it.index = 0;
            game_function<D1_GAME_ABI void(InventoryIterator*)>(kInventoryIteratorNext)(&it);
            while (it.valid) {
                uint8_t* item = game_function<D1_GAME_ABI uint8_t*(void*, const void*)>(kInventoryItem)(
                    it.items_b, it.entries + it.index * 0x20 + 0x10);
                if (*reinterpret_cast<int16_t*>(item + kItemProgressionIndex) == progression) {
                    uint8_t listed = 1;
                    if (category->all_items == 0) {
                        listed = 0;
                        const uint64_t id = *reinterpret_cast<const uint64_t*>(it.entries + it.index * 0x20 + 0x10);
                        for (int32_t k = 0; k < snapshot->item_count; ++k)
                            if (snapshot->items[k] == id) listed = 1;
                    }
                    auto* record = reinterpret_cast<ProgressionRecord*>(item + kItemProgression);
                    const uint8_t equipped = game_function<D1_GAME_ABI uint8_t(void*, void*, const void*)>(
                        kInventoryEquipped)(character + kCharacterEquipment, profile + kProfileEquipmentMask,
                                            it.entries + it.index * 0x20 + 0x10);
                    ProgressionTarget target{snapshot_budget(snapshot, record), listed, equipped, {0, 0}};
                    apply_all(context, cause, &target, record, amount);
                }
                ++it.index;
                image_vtable_slot<D1_GAME_ABI void(InventoryIterator*)>(it.vtable, 0x10)(&it);
            }
            break;
        }
        case int(ProgressionScope::character): {
            CharacterRecordIterator it;
            it.character = character;
            it.vtable = &image_global<uint8_t>(kCharacterRecordIteratorVtable);
            it.character_b = character;
            it.index = 0;
            it.valid = 0;
            auto* list = reinterpret_cast<CharacterProgressions*>(character + kCharacterProgressions);
            if (list->count <= 0) break;
            int32_t first = 0;
            while (list->records[first].progression == -1) {
                it.index = ++first;
                if (!(first < list->count)) break;
            }
            if (!(first < list->count)) break;
            it.valid = 1;
            while (true) {
                auto* records = reinterpret_cast<CharacterProgressions*>(it.character_b + kCharacterProgressions);
                ProgressionRecord* record = &records->records[it.index];
                if (record->progression == progression) {
                    ProgressionTarget target{snapshot_budget(snapshot, record), 0, 0, {0, 0}};
                    apply_all(context, cause, &target, record, amount);
                }
                image_vtable_slot<D1_GAME_ABI void(CharacterRecordIterator*)>(it.vtable, 0x10)(&it);
                if (!image_vtable_slot<D1_GAME_ABI bool(CharacterRecordIterator*)>(it.vtable, 0x08)(&it)) break;
            }
            break;
        }
        case int(ProgressionScope::account): {
            auto* record = reinterpret_cast<ProgressionRecord*>(account + kAccountProgressions) + definition->account_slot;
            if (record->progression != progression) break;
            ProgressionTarget target{snapshot_budget(snapshot, record), 0, 0, {0, 0}};
            apply_all(context, cause, &target, record, amount);
            break;
        }
        default:
            break;
        }
    }
    for (int64_t k = 0; k < category->counters.count; ++k) {
        const GrantCounterEffect* effect = &category->counters.data()[k];
        if (!game_function<D1_GAME_ABI bool(const void*)>(kUnlockExpressionPresent)(&effect->expression) ||
            game_function<D1_GAME_ABI bool(void*, const void*)>(kUnlockExpressionEvaluate)(context, &effect->expression))
            game_function<D1_GAME_ABI void(void*, uint32_t, int32_t)>(kUnlockCounterAdd)(context, effect->counter,
                                                                                          amount);
    }
}
D1_FAITHFUL(00274230, progression_grant_category);

D1_GAME_ABI void progression_grant_list(void* context, void* cause, int32_t count, const ProgressionGrant* grants,
                                        const GrantSnapshot* snapshot, float multiplier) {
    if (count <= 0) return;
    for (const ProgressionGrant* grant = grants; count != 0; ++grant, --count) {
        int32_t amount = grant->amount;
        if (grant->scaled != 0) amount = trunc_f(float(amount) * multiplier);
        game_function<D1_GAME_ABI void(void*, void*, uint32_t, int32_t, const GrantSnapshot*)>(
            kProgressionGrantCategory)(context, cause, uint16_t(grant->category), amount, snapshot);
    }
}
D1_FAITHFUL(002741c0, progression_grant_list);

// B0205: like the step walk (B0200), a repeating last step that costs 0 or less never ends the loop.
D1_GAME_ABI int32_t progression_record_rank(const ProgressionRecord* record) {
    const ProgressionDefinition* definition = progression_steps(uint16_t(record->progression));
    if (definition == nullptr || definition->steps.count <= 0) return -1;
    const int32_t n = int32_t(definition->steps.count);
    int32_t rank = 0;
    if (n <= 0) return rank;
    const ProgressionStep* steps = definition->steps.data();
    int32_t left = record->total;
    int32_t index = 0;
    do {
        const int32_t cost = steps[index].cost;
        if (left < cost) break;  // SUB; JL: the signed compare, as if the difference did not wrap
        left = int32_t(uint32_t(left) - uint32_t(cost));
        ++index;
        if (definition->repeat_last != 0 && index > n - 1) index = n - 1;
        ++rank;
    } while (index < n);
    return rank;
}
D1_FAITHFUL(00274e30, progression_record_rank);

}  // namespace d1::spasaha
