// Intrusive stack with a 16-byte head updated by CMPXCHG16B (000f2160..000f2280).
// The names and file path are proposed. The generation increments on every
// successful update, even when the new head is empty.
#include <cstddef>
#include <emmintrin.h>

#include "d1/image.h"

namespace d1::engine {
namespace {
struct StackNode {
    StackNode* next;
};
struct alignas(16) StackHead {
    StackNode* node;
    uint32_t generation;
    uint32_t count;
};
static_assert(offsetof(StackHead, node) == 0 && offsetof(StackHead, generation) == 8);
static_assert(offsetof(StackHead, count) == 12 && sizeof(StackHead) == 16 && alignof(StackHead) == 16);

StackHead snapshot(const StackHead* stack) {
    StackHead old;
    old.node = __atomic_load_n(&stack->node, __ATOMIC_RELAXED);
    old.count = __atomic_load_n(&stack->count, __ATOMIC_RELAXED);
    old.generation = __atomic_load_n(&stack->generation, __ATOMIC_RELAXED);
    return old;
}

// Atomic with respect to the original callers, which also use a single 16-byte CAS.
bool replace(StackHead* stack, StackHead old, StackNode* node, uint32_t count) {
    const uint64_t expected = (uint64_t(old.count) << 32) | old.generation;
    const uint64_t desired = (uint64_t(count) << 32) | (old.generation + 1u);
    uint64_t observed = expected;
    bool swapped;
    __asm__ volatile("lock cmpxchg16b %1"
                     : "=@ccz"(swapped), "+m"(*stack), "+a"(old.node), "+d"(observed)
                     : "b"(node), "c"(desired)
                     : "memory");
    return swapped;
}

void push(StackHead* stack, StackNode* node) {
    for (;;) {
        auto old = snapshot(stack);
        _mm_mfence();
        __atomic_store_n(&node->next, old.node, __ATOMIC_RELAXED);
        if (replace(stack, old, node, old.count + 1u)) return;
    }
}
}  // namespace

// This adjacent link swap is ordinary load/store, separate from the atomic head operations.
D1_GAME_ABI StackNode* stack_replace_link(StackNode* node, StackNode* next) {
    auto* original = node->next;
    node->next = next;
    return original;
}
D1_FAITHFUL(000f2150, stack_replace_link);

D1_GAME_ABI void stack_push(StackHead* stack, StackNode* node) { push(stack, node); }
D1_FAITHFUL(000f2160, stack_push);

D1_GAME_ABI void stack_push_many(StackHead* stack, int32_t count, StackNode* const* nodes) {
    for (int32_t i = 0; i < count; ++i) push(stack, nodes[i]);
}
D1_FAITHFUL(000f21b0, stack_push_many);

D1_GAME_ABI StackNode* stack_pop(StackHead* stack) {
    for (;;) {
        _mm_mfence();
        const auto old = snapshot(stack);
        if (!old.node) return nullptr;
        _mm_mfence();
        auto* next = __atomic_load_n(&old.node->next, __ATOMIC_RELAXED);
        if (replace(stack, old, next, old.count - 1u)) {
            _mm_mfence();
            return old.node;
        }
    }
}
D1_FAITHFUL(000f2220, stack_pop);

D1_GAME_ABI StackNode* stack_pop_all(StackHead* stack) {
    for (;;) {
        _mm_mfence();
        const auto old = snapshot(stack);
        if (!old.node) return nullptr;
        _mm_mfence();
        if (replace(stack, old, nullptr, 0)) {
            _mm_mfence();
            return old.node;
        }
    }
}
D1_FAITHFUL(000f2280, stack_pop_all);
}  // namespace d1::engine
