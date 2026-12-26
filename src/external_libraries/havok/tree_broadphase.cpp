// PS4 01.33 hkpTreeBroadPhase, shared query behind the +98, +a0 and +a8 virtuals.
#include "external_libraries/havok/tree_broadphase.h"

namespace d1::havok::broadphase {
D1_GAME_ABI void query_tree_pairs(const BroadPhase* bp, const Bounds* query, const Handle* self, Pairs* out) {
    for (int t = 1; t <= 4; ++t) {
        const Hits hits{bp->leaves[t == 4].data, self, out};
        const Bounds box = *query;
        const Tree& tree = bp->trees[t];
        uint16_t stack[64], id = tree.root;
        if (!id || !overlaps(box, tree.nodes[id])) continue;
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
                const bool a = overlaps(box, nodes[left]), b = overlaps(box, nodes[right]);
                if (!a && !b) break;
                if (a && b) stack[count++] = right;
                id = a ? left : right;
            }
            if (!count) break;
            id = stack[--count];
        }
    }
}
D1_FAITHFUL(00c4b1d0, query_tree_pairs);

D1_GAME_ABI uint8_t test_handle_overlap(const BroadPhase* bp, const Handle* a, const Handle* b) {
    if (bp->delegate && a->id >= 0 && b->id >= 0)
        return bp->delegate->methods->overlap(bp->delegate, a, b);
    Bounds x, y;
    bp->methods->bounds(bp, a, &x);
    bp->methods->bounds(bp, b, &y);
    const auto lanes = _mm_and_ps(_mm_cmple_ps(y.lo, x.hi), _mm_cmple_ps(x.lo, y.hi));
    return (_mm_movemask_ps(lanes) & 7) == 7;
}
D1_FAITHFUL(00c4b9a0, test_handle_overlap);
}  // namespace d1::havok::broadphase
