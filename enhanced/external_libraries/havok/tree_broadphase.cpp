// P0195, P0196. hkpTreeBroadPhase packed overlap tests.
#include "external_libraries/havok/tree_broadphase.h"

namespace d1::havok::broadphase {
namespace {
__attribute__((target("avx2"))) inline __m256 pair(__m128 a, __m128 b) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(a), b, 1);
}

// Inline the concrete +88 method only when it cannot call a delegate.
inline Bounds local_bounds(const BroadPhase* bp, uint32_t id) {
    const uint32_t location = bp->leaves[id >> 31].data[id & 0x7fffffffu].location;
    const Node& node = bp->trees[(location >> 21) & 15].nodes[uint16_t(location)];
    return {node.lo, node.upper()};
}
}  // namespace

__attribute__((target("avx2"))) D1_GAME_ABI
void query_tree_pairs_paired(const BroadPhase* bp, const Bounds* query, const Handle* self, Pairs* out) {
    for (int t = 1; t <= 4; ++t) {
        const Hits hits{bp->leaves[t == 4].data, self, out};
        const Bounds box = *query;
        const Tree& tree = bp->trees[t];
        uint16_t stack[64], id = tree.root;
        if (!id || !overlaps(box, tree.nodes[id])) continue;
        const auto lo = pair(box.lo, box.lo), hi = pair(box.hi, box.hi);
        unsigned count = 0;
        for (;;) {
            const Node* nodes = tree.nodes;
            for (;;) {
                const auto left = nodes[id].hi.left, right = nodes[id].hi.right_or_leaf;
                if (!left) {
                    hits.emit(right);
                    break;
                }
                if (count == 63) {
                    hits.deep(tree, box, id);
                    break;
                }
                const auto low = pair(nodes[left].lo, nodes[right].lo);
                const auto upper = pair(nodes[left].hi.packed(), nodes[right].hi.packed());
                const auto high = _mm256_blend_ps(upper, _mm256_setzero_ps(), 0x88);
                // An unordered axis rejects just its child. Ignore both metadata lanes.
                const int reject = _mm256_movemask_ps(_mm256_or_ps(
                    _mm256_cmp_ps(low, hi, _CMP_NLE_US), _mm256_cmp_ps(lo, high, _CMP_NLE_US)));
                if (reject & 7) {
                    if (reject & 0x70) break;
                    id = right;
                } else if (reject & 0x70) {
                    id = left;
                } else if (!nodes[left].hi.left) {
                    // A left leaf is next in output order. Avoid a push immediately followed by a pop.
                    hits.emit(nodes[left].hi.right_or_leaf);
                    nodes = tree.nodes;
                    id = right;
                } else {
                    stack[count++] = right;
                    id = left;
                }
            }
            if (!count) break;
            id = stack[--count];
        }
    }
}
D1_ENHANCED(00c4b1d0, query_tree_pairs_paired);

__attribute__((target("avx2"))) D1_GAME_ABI
uint8_t test_handle_overlap_packed(const BroadPhase* bp, const Handle* a, const Handle* b) {
    if (bp->delegate && a->id >= 0 && b->id >= 0)
        return bp->delegate->methods->overlap(bp->delegate, a, b);
    Bounds x, y;
    if (!bp->delegate && bp->methods->bounds == game_function<GetBounds>(0x00c4b920)) {
        x = local_bounds(bp, a->id);
        y = local_bounds(bp, b->id);
    } else {
        bp->methods->bounds(bp, a, &x);
        bp->methods->bounds(bp, b, &y);
    }
    const auto lanes = _mm256_cmp_ps(pair(y.lo, x.lo), pair(x.hi, y.hi), _CMP_LE_OS);
    return (_mm256_movemask_ps(lanes) & 0x77) == 0x77;
}
D1_ENHANCED(00c4b9a0, test_handle_overlap_packed);
}  // namespace d1::havok::broadphase
