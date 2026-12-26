// Synthetic hkpTreeBroadPhase instances driven by the actual PS4 methods.
#include "external_libraries/havok/tree_broadphase.h"
#include <bit>
#include <chrono>
#include <cstring>
#include <memory>
#include <random>

using namespace d1::havok::broadphase;

namespace {
constexpr int kLeaves = 128;
constexpr int kCapacity = 4 * kLeaves + 8;
using Parent = D1_GAME_ABI void(const BroadPhase*, const Handle*, Pairs*);
struct Collector;
struct CollectorMethods {
    uint8_t unknown_00[16];
    void (*hit)(Collector*, const Handle*, int32_t);
};
static_assert(offsetof(CollectorMethods, hit) == 0x10);
struct Collector {
    const CollectorMethods* methods;
    const Pair* expected;
    int count, total;
    bool error;
};
void collect(Collector* c, const Handle* handle, int32_t extra) {
    if (c->count >= c->total || extra || c->expected[c->count].b != handle) c->error = true;
    ++c->count;
}
struct Calls {
    Query* query;
    TestOverlap* overlap;
    Parent* parent;
    GetBounds* bounds;
    void (*by_box)(const BroadPhase*, const Bounds*, Pairs*);
    void (*by_collector)(const BroadPhase*, const Bounds*, Collector*);
};

struct Output {
    Pair initial[kCapacity], grown[kCapacity];
    int reserves, grows, error;
    void reset(Pairs& pairs, int n, uint32_t flags) {
        std::memset(this, 0x5a, sizeof *this);
        reserves = grows = error = 0;
        pairs = {initial, n, flags};
    }
};
Output* active;

struct Trace {
    unsigned calls;
    const Handle* first;
    const Handle* second;
} trace;
void record(const Handle* h) {
    (trace.calls++ ? trace.second : trace.first) = h;
}
void custom_bounds(const BroadPhase*, const Handle* h, Bounds* out) {
    record(h);
    out->lo = _mm_set1_ps(float(h->id));
    out->hi = _mm_add_ps(out->lo, _mm_set1_ps(2));
}
uint8_t delegated(const BroadPhase*, const Handle* a, const Handle* b) {
    record(a);
    record(b);
    return 0xa5;
}

struct Scene {
    BroadPhase bp{}, delegate{};
    Methods methods{}, delegation{};
    Node nodes[5][2 * kLeaves]{};
    Handle handles[2][65536]{};
    Leaf leaves[2][65536]{};
    int count[2]{};
    uint16_t next{};
    Output expected{}, actual{};

    explicit Scene(GetBounds* bounds) {
        bp.methods = &methods;
        methods.bounds = bounds;
        delegate.methods = &delegation;
        delegation.bounds = custom_bounds;
        delegation.overlap = delegated;
        for (int i = 0; i <= 4; ++i) bp.trees[i].nodes = nodes[i];
        for (int i = 0; i < 2; ++i) bp.leaves[i].data = leaves[i];
    }

    // Internal nodes split adjacent closed intervals, with a comb for the 63-sibling limit.
    uint16_t build(int t, int start, int n, uint16_t parent, bool comb) {
        const uint16_t id = ++next;
        uint16_t left = 0, right;
        if (n == 1) {
            const int bank = t == 4;
            right = count[bank]++;
            auto& h = handles[bank][right];
            h.id = int32_t((uint32_t(bank) << 31) | right);
            leaves[bank][right] = {&h, uint32_t(t << 21) | 0xfe1f0000u | id, {}};
        } else {
            int cut = comb ? n - 1 : n / 2;
            left = build(t, start, cut, id, comb);
            right = build(t, start + cut, n - cut, id, comb);
        }
        nodes[t][id] = {_mm_setr_ps(float(start), -2, -3, std::bit_cast<float>((t == 4 ? 0x7f800000u : 0u) | parent)),
                        {{float(start + n), 2, 3}, left, right}};
        return id;
    }

    void init(int n, bool comb) {
        count[0] = count[1] = 0;
        for (int t = 1; t <= 4; ++t) {
            next = 0;
            bp.trees[t].root = build(t, 0, n, 0, comb);
        }
    }

    bool compare_query(Query* oracle, Query* test, Parent* parent, const Bounds& box,
                       const Handle* self, int prefix, uint32_t flags) {
        Pairs a, b;
        expected.reset(a, prefix, flags);
        actual.reset(b, prefix, flags);
        active = &expected;
        oracle(&bp, &box, self, &a);
        active = &actual;
        if (parent) parent(&bp, self, &b);
        else test(&bp, &box, self, &b);
        return !expected.error && a.size == b.size && a.capacity_flags == b.capacity_flags &&
               (a.data == expected.initial ? b.data == actual.initial : b.data == actual.grown) &&
               std::memcmp(&expected, &actual, sizeof actual) == 0;
    }

    bool compare_pair(TestOverlap* oracle, TestOverlap* test, const Handle* a, const Handle* b) {
        trace = {};
        const auto result = oracle(&bp, a, b);
        const auto before = trace;
        trace = {};
        return result == test(&bp, a, b) && before.calls == trace.calls &&
               before.first == trace.first && before.second == trace.second;
    }
};
}  // namespace

extern "C" void reserve_pairs(void* allocator, Pairs* p, int n, int width) {
    if (allocator != &d1::image_global<uint8_t>(0x0291f0a0) || width != 16 || n != 32 ||
        p->data || p->size || p->capacity_flags != 0x80000000u) active->error = 1;
    ++active->reserves;
    *p = {active->initial, 0, 0x80000020u};
}

extern "C" void grow_pairs(void* allocator, Pairs* p, int width) {
    if (allocator != &d1::image_global<uint8_t>(0x0291f0a0) || width != 16 ||
        p->data != active->initial || p->size != int(p->capacity_flags & 0x3fffffff)) active->error = 1;
    ++active->grows;
    std::memcpy(active->grown, p->data, p->size * sizeof(Pair));
    p->data = active->grown;
    p->capacity_flags = 0x80000000u | kCapacity;
}

extern "C" int check_broadphase(Calls* orig, int cases) {
    unsigned bindings = 0;
    for (auto* e = d1::reconstructed_functions(); e; e = e->next) {
        const auto* query = reinterpret_cast<const void*>(e->enhanced ? query_tree_pairs_paired : query_tree_pairs);
        const auto* test = reinterpret_cast<const void*>(e->enhanced ? test_handle_overlap_packed : test_handle_overlap);
        if (e->va == 0xc4b1d0 && e->fn == query) bindings |= 1u << e->enhanced;
        if (e->va == 0xc4b9a0 && e->fn == test) bindings |= 4u << e->enhanced;
    }
    if (bindings != 15) return -1;

    auto scene = std::make_unique<Scene>(orig->bounds);
    Scene& s = *scene;
    std::mt19937 rng(0xb19c);
    for (int i = 0; i < cases; ++i) {
        const bool comb = i % 31 == 0;
        const int n = comb ? 63 + i / 31 % 66 : 1 + rng() % 32;
        s.init(n, comb);
        const int u = rng() & 1, v = rng() & 1;
        const Handle* a = &s.handles[u][rng() % s.count[u]];
        const Handle* b = &s.handles[v][rng() % s.count[v]];
        const float x = float(rng() % (n + 2));
        Bounds box{_mm_setr_ps(x, -2, -3, 0), _mm_setr_ps(x + float(rng() % n), 2, 3, 0)};
        if (comb || i % 8 == 1) box = {_mm_set1_ps(-200), _mm_set1_ps(200)};
        if (i % 8 == 2) box.lo[1] = 3;
        if (i % 8 == 3) box.hi[2] = -4;
        if (i % 8 == 4) box.lo[rng() % 4] = std::bit_cast<float>(uint32_t(rng()));
        if (i % 8 == 5) box.hi[rng() % 4] = std::bit_cast<float>(0x7fc00000u);
        if (i % 8 == 6) {
            for (int t = 1; t <= 4; ++t)
                if (rng() & 1) s.bp.trees[t].root = 0;
        }
        if (i % 8 == 7) {
            // Move the last secondary leaf to the top unsigned 16-bit index.
            auto& node = s.nodes[4][2 * n - 1];
            node.hi.right_or_leaf = 65535;
            s.leaves[1][65535] = s.leaves[1][n - 1];
        }
        if (i % 5 == 0) {
            auto& leaf = s.leaves[v][uint32_t(b->id) & 0x7fffffffu];
            auto& node = s.nodes[(leaf.location >> 21) & 15][uint16_t(leaf.location)];
            node.lo[rng() % 3] = std::bit_cast<float>(uint32_t(rng()));
            node.hi.xyz[rng() % 3] = std::bit_cast<float>(i % 10 ? 0x7f800001u : 1u);
        }
        if (i % 13 == 0) s.leaves[0][0].handle = nullptr;
        const int prefix = i % 4;
        const uint32_t flags = (rng() & 0xc0000000u) | (prefix + rng() % (n + 1));
        for (int fast = 0; fast <= 1; ++fast) {
            auto* query = fast ? query_tree_pairs_paired : query_tree_pairs;
            auto* test = fast ? test_handle_overlap_packed : test_handle_overlap;
            s.methods.bounds = orig->bounds;
            s.bp.delegate = nullptr;
            if (!s.compare_query(orig->query, query, nullptr, box, i & 1 ? a : nullptr, prefix, flags))
                return 10 * i + 1 + fast;
            if (!s.compare_pair(orig->overlap, test, a, b)) return 10 * i + 3 + fast;
            if (i & 1) s.bp.delegate = &s.delegate;
            else s.methods.bounds = custom_bounds;
            if (!s.compare_pair(orig->overlap, test, a, b)) return 10 * i + 5 + fast;
        }
    }
    return 0;
}

extern "C" int check_parent(Calls* orig) {
    auto scene = std::make_unique<Scene>(orig->bounds);
    Scene& s = *scene;
    for (int n = 1; n <= kLeaves; ++n) {
        s.init(n, false);
        for (int bank : {0, 1}) {
            const auto* a = &s.handles[bank][n / 2];
            Bounds box;
            orig->bounds(&s.bp, a, &box);
            if (!s.compare_query(query_tree_pairs, nullptr, orig->parent, box, a, 2, 0x80000004u))
                return n;
        }

        // +98 and +a8 both query with a null source. The latter gathers into a
        // temporary array first and then sends just the second handles to a collector.
        Bounds box{_mm_set1_ps(-200), _mm_set1_ps(200)};
        Pairs a, b;
        s.expected.reset(a, 0, 0x80000020u);
        s.actual.reset(b, 0, 0x80000020u);
        active = &s.expected;
        query_tree_pairs(&s.bp, &box, nullptr, &a);
        active = &s.actual;
        orig->by_box(&s.bp, &box, &b);
        if (a.size != b.size || a.capacity_flags != b.capacity_flags ||
            std::memcmp(&s.expected, &s.actual, sizeof(Output))) return 1000 + n;
        s.actual.reset(b, 0, 0);
        CollectorMethods methods{{}, collect};
        Collector c{&methods, a.data, 0, a.size, false};
        orig->by_collector(&s.bp, &box, &c);
        if (c.error || c.count != c.total || s.actual.error || s.actual.reserves != 1 ||
            s.actual.grows != s.expected.grows) return 2000 + n;
    }
    return 0;
}

extern "C" void* query_entry(int fast) {
    return reinterpret_cast<void*>(fast ? query_tree_pairs_paired : query_tree_pairs);
}

extern "C" double time_broadphase(Calls* orig, int n, int mode, int repeats, bool fast, uint64_t* sum) {
    auto scene = std::make_unique<Scene>(orig->bounds);
    Scene& s = *scene;
    s.init(n, false);
    auto* overlap = fast ? test_handle_overlap_packed : orig->overlap;
    const Handle full{s.count[0]};
    s.leaves[0][full.id] = {&full, 1, {}};
    s.nodes[0][1] = {_mm_set1_ps(-1000), {{1000, 1000, 1000}, 0, 0}};
    Bounds mixed[256];
    std::mt19937 rng(195);
    for (auto& box : mixed) {
        const float x = 0.125f + (rng() % n) + ((rng() % 4 == 0) ? n : 0);
        float width = 0.5f * (rng() % 24);
        box = {_mm_setr_ps(x, -1, -1, 0), _mm_setr_ps(x + width, 1, 1, 0)};
    }
    Pairs out;
    s.actual.reset(out, 0, kCapacity);
    uint64_t result = 0;
    const auto begin = std::chrono::steady_clock::now();
    for (int i = 0; i < repeats; ++i) {
        int index = (i * 19) & (n - 1);
        auto* a = &s.handles[0][index];
        if (mode == 0) {
            result += overlap(&s.bp, a, &s.handles[1][(index + (i & 3)) & (n - 1)]);
        } else {
            out.size = 0;
            if (mode == 3) orig->by_box(&s.bp, &mixed[i & 255], &out);
            else orig->parent(&s.bp, mode == 1 ? a : &full, &out);
            result += out.size;
            if (out.size) result += uint32_t(out.data[out.size - 1].b->id);
        }
    }
    const auto elapsed = std::chrono::steady_clock::now() - begin;
    *sum = result;
    return std::chrono::duration<double, std::nano>(elapsed).count() / repeats;
}
