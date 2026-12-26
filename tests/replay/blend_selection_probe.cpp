#include "omaha/animation/blend_selection.h"
#include <bit>
#include <cstdio>
#include <ctime>
#include <cstring>
#include <random>
#include <sys/mman.h>
#include <unistd.h>

namespace {
using namespace d1::omaha;
using namespace d1::omaha::blend;

template<class F> F* target(unsigned va, int mode) {
    if (!mode) return d1::game_function<F>(va);
    for (auto* f = d1::reconstructed_functions(); f; f = f->next)
        if (f->va == va && f->enhanced == (mode == 2))
            return reinterpret_cast<F*>(const_cast<void*>(f->fn));
    std::abort();
}
void bind(RelativeList& l, const void* p, int n) {
    l.count = n;
    l.displacement = reinterpret_cast<intptr_t>(p) - reinterpret_cast<intptr_t>(&l.displacement) - 16;
}
constexpr unsigned apply_va[] = {0x4b4b50, 0x4b4c40}, pick_va[] = {0x4b5650, 0x4b5750};
constexpr unsigned range_va = 0x4b5850, angle_va = 0x4b5b50;
struct Fixture {
    RelativeList keys, directions;
    Key k[128];
    Direction d[128];
    Range r[128];
    void set(int n) {
        bind(keys, k, n);
        bind(directions, d, n);
        bind(d[0].ranges, r, n);
    }
    void ordered(int n) {
        set(n);
        for (int i = 0; i < n; ++i) {
            k[i] = {float(i), i, float(i * 2)};
            d[i].angle = 6.28f * i / n - 3.14f;
            r[i] = {i, float(i + 1), float(i) + .75f, float(i) + .25f};
        }
    }
};
bool check(const RelativeList& keys, const RelativeList& directions, const Direction& dir, float x, State state) {
    int ref = target<Select>(angle_va, 0)(&directions, x);
    for (int mode : {1, 2}) {
        int got = target<Select>(angle_va, mode)(&directions, x);
        if (ref != got) {
            std::fprintf(stderr, "angle %d x=%a expected %d got %d\n", mode, x, ref, got);
            return false;
        }
        for (int i : {0, 1}) {
            Pair a, b;
            target<Pick>(pick_va[i], 0)(&keys, &a, x);
            target<Pick>(pick_va[i], mode)(&keys, &b, x);
            if (std::memcmp(&a, &b, sizeof a)) {
                std::fprintf(stderr, "pick %d mode %d x=%a expected %d got %d\n", i, mode, x, a.first.id, b.first.id);
                return false;
            }
            auto s = state, t = state;
            auto u = target<Apply>(apply_va[i], 0)(&s, &keys, x);
            auto v = target<Apply>(apply_va[i], mode)(&t, &keys, x);
            if (u != v || std::memcmp(&s, &t, sizeof s)) {
                std::fprintf(stderr, "apply %d mode %d x=%a expected %a got %a\n",
                             i, mode, x, s.active.value, t.active.value);
                return false;
            }
        }
        Pair a, b;
        target<Compute>(range_va, 0)(&dir, &a, x);
        target<Compute>(range_va, mode)(&dir, &b, x);
        if (std::memcmp(&a, &b, sizeof a)) {
            std::fprintf(stderr, "range mode %d x=%a expected %d got %d\n", mode, x, a.first.id, b.first.id);
            return false;
        }
    }
    return true;
}
}  // namespace

extern "C" int verify_selection(int cases) {
    Fixture f{};
    std::mt19937 rng(0x4b5b50);
    for (int i = 0; i < cases; ++i) {
        const int n = i % 130 - 1;
        f.ordered(n);
        auto value = [&] {
            constexpr unsigned bits[] = {0, 0x80000000, 1, 0x807fffff, 0x7f800000, 0xff800000,
                                         0x7fffffff, 0xff800123, 0x7f7fffff, 0x40490fdb, 0xc0490fdb};
            if (i % 3 == 0) return std::bit_cast<float>(rng() % 2 ? bits[rng() % 11] : unsigned(rng()));
            return (int(rng() % 257) - 128) * .03125f;
        };
        if (i % 3 != 2) {
            for (int j = 0; j < n; ++j) {
                f.d[j].angle = value();
                f.k[j] = {value(), int(rng() % 8) - 1, value()};
                f.r[j] = {int(rng() % 8) - 1, value(), value(), value()};
            }
        }
        float x = value();
        if (n > 0 && !(i % 5)) x = f.k[rng() % n].threshold;
        State state{};
        state.active.kind = i % 3;
        state.active.value = value();
        state.previous_weight = value();
        if (!check(f.keys, f.directions, f.d[0], x, state)) return i + 1;
        if (n > 0) {
            const int j = rng() % n;
            auto* a = target<Lookup>(0x4b5b30, 0)(&f.directions, j);
            auto* b = target<Lookup>(0x4b5b30, 1)(&f.directions, j);
            if (a != b || a != f.d + j) return -1;
        }
    }
    const size_t page = sysconf(_SC_PAGESIZE);
    auto* base = static_cast<char*>(mmap(nullptr, page * 4, PROT_READ | PROT_WRITE,
                                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    if (base == MAP_FAILED || mprotect(base + 3 * page, page, PROT_NONE)) return -2;
    for (int n = 1; n < 32; ++n) {
        f.ordered(n);
        RelativeList keys{}, directions{};
        Direction dir{};
        auto guard = [&](RelativeList& list, auto* p, int index) {
            auto* end = base + index * page;
            auto bytes = sizeof(*p) * n;
            std::memcpy(end - bytes, p, bytes);
            bind(list, end - bytes, n);
        };
        for (int which = 0; which < 3; ++which) {
            guard(keys, f.k, 1 + which);
            guard(directions, f.d, 1 + (which + 1) % 3);
            guard(dir.ranges, f.r, 1 + (which + 2) % 3);
            if (!check(keys, directions, dir, float(n), {})) return -3;
        }
    }
    munmap(base, page * 4);
    return 0;
}

extern "C" double time_selection(int n, int kind, int mode, int repeats, unsigned* checksum) {
    Fixture f{};
    f.ordered(n);
    float values[256];
    std::mt19937 rng(0x4b5850);
    for (auto& x : values) {
        const float unit = float(rng() % 1024) / 1024;
        x = kind == 0 ? 6.28f * unit - 3.14f : unit * n;
    }
    auto* select = target<Select>(angle_va, mode);
    auto* apply = target<Apply>(apply_va[0], mode);
    auto* calc = target<Compute>(range_va, mode);
    State state{};
    Pair out{};
    unsigned sum = 0;
    timespec start, end;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &start);
    for (int rep = 0; rep < repeats; ++rep) {
        for (float x : values) {
            if (!kind) sum += select(&f.directions, x);
            else if (kind == 1) {
                apply(&state, &f.keys, x);
                sum += std::bit_cast<unsigned>(state.active.value);
            } else {
                calc(f.d, &out, x);
                sum += std::bit_cast<unsigned>(out.first.weight);
            }
        }
    }
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &end);
    *checksum = sum;
    return ((end.tv_sec - start.tv_sec) * 1e9 + (end.tv_nsec - start.tv_nsec)) / (256 * repeats);
}

extern "C" const void* range_override() {
    return reinterpret_cast<const void*>(target<Compute>(range_va, 2));
}

// Keep the original three-slot insertion and normalization calls. With
// delta zero, 004b66f0 does not dereference the playback state pointers.
extern "C" void run_range_caller(void* data) {
    struct Slot { float target, current; int id; float scale; };
    static_assert(sizeof(Slot) == 16);
    using Caller = D1_GAME_ABI void(Slot*, const void*, const Direction*, const void*, void*, float, float);
    auto* fn = d1::game_function<Caller>(0x004b66f0);
    Fixture f{};
    auto* bytes = static_cast<unsigned char*>(data);
    for (int i = 0; i < 512; ++i) {
        const int n = 1 + i % 47;
        f.ordered(n);
        Slot slots[3] = {{0, .25f, i % 5, 1}, {0, .75f, (i+1) % 5, 1}, {0, 0, -1, 0}};
        fn(slots, nullptr, f.d, nullptr, nullptr, (i * 53 % (n * 8)) * .125f, 0);
        std::memcpy(bytes + i * sizeof slots, slots, sizeof slots);
    }
}
