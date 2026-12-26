// hkpTreeBroadPhase. Proposed names and field evidence in docs/havok-broadphase.md.
#pragma once
#include <bit>
#include <cstddef>
#include <immintrin.h>
#include "d1/image.h"

namespace d1::havok::broadphase {

struct Handle { int32_t id; };
struct Bounds { __m128 lo, hi; };
// The lower w contains the parent index. The upper w holds two indices.
struct alignas(16) Upper {
    float xyz[3];
    uint16_t left;
    uint16_t right_or_leaf;
    __m128 packed() const { return std::bit_cast<__m128>(*this); }
};
struct Node {
    __m128 lo;
    Upper hi;
    uint16_t parent() const { return _mm_extract_epi16(_mm_castps_si128(lo), 6); }
    __m128 upper() const { return _mm_and_ps(hi.packed(), _mm_castsi128_ps(_mm_setr_epi32(-1, -1, -1, 0))); }
};
struct Tree {
    const Node* nodes;
    uint8_t unknown_08[0x14];
    uint16_t root;
    uint8_t unknown_1e[10];
};
struct Leaf {
    const Handle* handle;
    uint32_t location;
    uint8_t unknown_0c[4];
};
struct LeafTable {
    const Leaf* data;
    uint8_t unknown_08[8];
};
struct Pair { const Handle *a, *b; };
struct Pairs {
    Pair* data;
    int32_t size;
    uint32_t capacity_flags;
};
struct BroadPhase;
using GetBounds = D1_GAME_ABI void(const BroadPhase*, const Handle*, Bounds*);
using TestOverlap = D1_GAME_ABI uint8_t(const BroadPhase*, const Handle*, const Handle*);
using Query = D1_GAME_ABI void(const BroadPhase*, const Bounds*, const Handle*, Pairs*);
struct Methods {
    uint8_t unknown_00[0x88];
    GetBounds* bounds;
    uint8_t unknown_90[0x20];
    TestOverlap* overlap;
};
struct BroadPhase {
    const Methods* methods;
    uint8_t unknown_08[0x28];
    Tree trees[5];
    uint8_t unknown_f8[0x28];
    LeafTable leaves[2];
    uint8_t unknown_140[0x50];
    const BroadPhase* delegate;
};
static_assert(sizeof(Handle) == 4 && offsetof(Handle, id) == 0);
static_assert(sizeof(Bounds) == 32 && offsetof(Bounds, hi) == 16);
static_assert(sizeof(Upper) == 16 && offsetof(Upper, left) == 12 && offsetof(Upper, right_or_leaf) == 14);
static_assert(sizeof(Node) == 32 && offsetof(Node, lo) == 0 && offsetof(Node, hi) == 16);
static_assert(sizeof(Tree) == 40 && offsetof(Tree, nodes) == 0 && offsetof(Tree, root) == 0x1c);
static_assert(sizeof(Leaf) == 16 && offsetof(Leaf, handle) == 0 && offsetof(Leaf, location) == 8);
static_assert(sizeof(LeafTable) == 16 && offsetof(LeafTable, data) == 0);
static_assert(sizeof(Pair) == 16 && offsetof(Pair, a) == 0 && offsetof(Pair, b) == 8);
static_assert(sizeof(Pairs) == 16 && offsetof(Pairs, data) == 0 && offsetof(Pairs, size) == 8 &&
              offsetof(Pairs, capacity_flags) == 12);
static_assert(offsetof(Methods, bounds) == 0x88 && offsetof(Methods, overlap) == 0xb0);
static_assert(offsetof(BroadPhase, methods) == 0 && offsetof(BroadPhase, trees) == 0x30 &&
              offsetof(BroadPhase, leaves) == 0x120 && offsetof(BroadPhase, delegate) == 0x190);

Query query_tree_pairs, query_tree_pairs_paired;
TestOverlap test_handle_overlap, test_handle_overlap_packed;

inline bool overlaps(const Bounds& box, const Node& node) {
    auto xyz = _mm_and_ps(_mm_cmple_ps(node.lo, box.hi), _mm_cmple_ps(box.lo, node.upper()));
    return (_mm_movemask_ps(xyz) & 7) == 7;
}

struct Hits {
    const Leaf* leaves;
    const Handle* self;
    Pairs* out;

    void emit(uint16_t id) const {
        const Leaf& leaf = leaves[id];
        if (leaf.handle == self) return;
        if (uint32_t(out->size) == (out->capacity_flags & 0x3fffffffu)) {
            using Grow = D1_GAME_ABI void(void*, Pairs*, int32_t);
            game_function<Grow>(0x00c3a100)(&image_global<uint8_t>(0x0291f0a0), out, sizeof(Pair));
        }
        Pair& slot = out->data[out->size++];
        slot.a = self;
        slot.b = leaf.handle;
    }

    // 00c4b460: with 63 pending siblings, walk the subtree using parent links.
    // The root is already known to intersect and is an internal node.
    void deep(const Tree& tree, const Bounds& box, uint16_t root) const {
        uint16_t id = tree.nodes[root].hi.left;
        while (id) {
            const Node& node = tree.nodes[id];
            if (overlaps(box, node)) {
                if (node.hi.left) {
                    id = node.hi.left;
                    continue;
                }
                emit(node.hi.right_or_leaf);
            }
            uint16_t parent = tree.nodes[id].parent();
            while (tree.nodes[parent].hi.right_or_leaf == id) {
                if (parent == root) return;
                id = parent;
                parent = tree.nodes[id].parent();
            }
            id = tree.nodes[parent].hi.right_or_leaf;
        }
    }
};
}  // namespace d1::havok::broadphase
