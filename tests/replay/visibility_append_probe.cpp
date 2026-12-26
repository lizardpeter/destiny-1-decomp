#include "engine/gfx/visibility_append.h"

#include <bit>
#include <chrono>
#include <cstdio>
#include <random>

namespace {
using namespace d1::engine::gfx::visibility;
template<class F> F* faithful_at(uint64_t va) {
    for (auto* e = d1::reconstructed_functions(); e; e = e->next)
        if (e->va == va && !e->enhanced)
            return reinterpret_cast<F*>(const_cast<void*>(e->fn));
    return nullptr;
}

Append* find(bool enhanced) {
    Append* f = nullptr;
    for (auto* e = d1::reconstructed_functions(); e; e = e->next) {
        if (e->va != 0x00837380 || e->enhanced != enhanced) continue;
        if (f) return nullptr;
        f = reinterpret_cast<Append*>(const_cast<void*>(e->fn));
    }
    return f;
}
template<class T> void set(uint8_t* p, T v) { std::memcpy(p, &v, sizeof v); }
constexpr int batch = 128;
struct alignas(16) Output {
    List lists[2];
    uint8_t body[0x140];
    uint8_t items[batch * 48];
    uint8_t guard[16];
    uint8_t* start() { return reinterpret_cast<uint8_t*>(this); }
};
struct Inputs {
    alignas(16) uint8_t view[0x460]{}, camera[0x500]{}, other[0x500]{};
    alignas(16) uint8_t spheres[batch][16]{};
    uint8_t objects[batch][32]{};

    Inputs() {
        set(view + 0x458, camera);
        d1::image_global<const uint8_t*>(0x026e6028) = reinterpret_cast<const uint8_t*>(&objects);
        d1::image_global<uint32_t>(0x026e6030) = sizeof objects[0];
    }
};
}  // namespace

// Exercise the writer directly with overlapping object, sphere and ID
// inputs. Compare the entire allocation, including both item guards.
extern "C" unsigned verify_store(unsigned cases) {
    Store* faithful = nullptr;
    for (auto* e = d1::reconstructed_functions(); e; e = e->next)
        if (e->va == 0x0083eb90 && !e->enhanced)
            faithful = reinterpret_cast<Store*>(const_cast<void*>(e->fn));
    if (!faithful) return UINT32_MAX;
    uint32_t seed = 183;
    auto rng = [&]() {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed;
    };
    for (unsigned i = 0; i < cases; ++i) {
        alignas(16) uint32_t a[40], b[40];
        for (auto& x : a) x = rng();
        std::memcpy(b, a, sizeof a);
        const unsigned id = rng() % 40, obj = rng() % 137, sphere = 16*(rng() % 10);
        const auto flags = rng();
        const auto distance = std::bit_cast<float>(uint32_t(rng()));
        auto* x = reinterpret_cast<uint8_t*>(a);
        auto* y = reinterpret_cast<uint8_t*>(b);
        d1::game_function<Store>(0x0083eb90)(x + 48, a + id, x + obj, x + sphere, flags, distance);
        faithful(y + 48, b + id, y + obj, y + sphere, flags, distance);
        if (std::memcmp(a, b, sizeof a)) return i + 1;
    }
    return 0;
}

extern "C" unsigned verify_append(unsigned cases, unsigned* accepted) {
    std::mt19937 rng(177);
    Inputs in;
    Output out{};
    auto* faithful = find(false);
    auto* enhanced = find(true);
    const auto choose = faithful_at<Choose>(0x00837530);
    const auto secondary = faithful_at<Secondary>(0x00837360);
    const auto distance = faithful_at<Distance>(0x00813000);
    if (!faithful || !enhanced || !choose || !secondary || !distance) return ~0u;
    for (unsigned i = 0; i < cases; ++i) {
        const auto sample = [&]() {
            if (i % 5 == 4) return std::bit_cast<float>(uint32_t(rng()));
            return float(int(rng() % 257) - 128) / 16;
        };
        const uint32_t index = rng() % batch;
        uint32_t id = i % 61 == 60 ? UINT32_MAX : (rng() & ~0x1fffU) | index;
        auto* object = in.objects[index];
        auto* sphere = in.spheres[index];
        for (auto& b : in.objects[index]) b = rng();
        object[4] = i % 4 == 0 ? 8 : i % 4 == 1 ? 15 : rng();
        for (int k = 0; k < 4; ++k) {
            set(sphere + 4*k, sample());
            set(in.camera + 0xd0 + 4*k, sample());
            set(in.other + 0xd0 + 4*k, sample());
        }
        set(in.camera + 0x4e8, i % 2 ? in.other : nullptr);
        for (int k = 0x434; k <= 0x444; k += 4) set(in.view + k, uint32_t(rng()));
        for (int k = 0x448; k <= 0x454; k += 4) set(in.view + k, sample());
        set(in.camera + 0x4dc, sample());
        if (i < 4) {
            // Exact distance 0 with the minimum radius equal to or one ULP above the input.
            std::memset(sphere, 0, 16);
            std::memset(in.camera + 0xd0, 0, 16);
            std::memset(in.other + 0xd0, 0, 16);
            set(sphere + 12, 1.f);
            set(in.view + 0x444, 1u << 8);
            set(in.view + 0x448, 1.f);
            set(in.view + 0x450, 0.f);
            set(in.camera + 0x4dc, std::bit_cast<float>(0x3f800000u + i));
            object[4] = 8;
        }
        std::memset(out.start(), 0xff, sizeof out);
        const int which = i % 3 == 0 ? 1 : int(i % 2);
        const bool overlap = i % 7 == 6;
        auto* items = overlap ? out.start() + 0xb0 + (rng() % 5)*16 : out.start() + offsetof(Output, items);
        const int count = overlap ? 0 : rng() % 4;
        out.lists[which] = {i % 29 == 28 ? count : 4, 0, items, count};
        // The original copies each object's 19 bytes into the item before
        // adding them. If the copy overwrites the source, the item wins.
        const uint8_t* pool = reinterpret_cast<const uint8_t*>(&in.objects);
        if (i % 11 == 10 && id != UINT32_MAX) {
            id &= ~0x1fffU;
            uint8_t* alias = items + count*48 + int((i / 11) % 7)*8 - 16;
            std::memcpy(alias, object, 24);
            pool = alias;
        }
        d1::image_global<const uint8_t*>(0x026e6028) = pool;
        const uint32_t flags = rng();
        const auto first = (flags & ~255u) | (which ? 0 : 1 + i % 255);
        const auto reference = d1::game_function<Distance>(0x00813000)(in.camera, sphere);
        if (std::bit_cast<uint32_t>(reference) != std::bit_cast<uint32_t>(distance(in.camera, sphere))) {
            std::fprintf(stderr, "eye distance differs at %u\n", i);
            return i + 1;
        }
        const Output before = out;
        if (i % 3 == 0)
            d1::game_function<Secondary>(0x00837360)(out.start(), id, sphere, in.view, flags);
        else
            d1::game_function<Choose>(0x00837530)(out.start(), id, in.view, sphere, flags, 0, 0, first);
        *accepted += out.lists[which].count != count;
        const Output expected = out;
        out = before;
        if (i % 3 == 0) secondary(out.start(), id, sphere, in.view, flags);
        else choose(out.start(), id, in.view, sphere, flags, 0, 0, first);
        if (std::memcmp(&out, &expected, sizeof out)) return i + 1;
        for (auto* fn : {faithful, enhanced}) {
            out = before;
            fn(out.start(), sphere, in.view, flags, id, out.lists + which);
            if (std::memcmp(&out, &expected, sizeof out)) {
                std::fprintf(stderr, "append case %u differs (%s), type %u, list %d, overlap %d\n",
                             i, fn == enhanced ? "enhanced" : "faithful", object[4], which, overlap);
                return i + 1;
            }
        }
    }
    return 0;
}

extern "C" unsigned time_append(unsigned mode, unsigned cases, unsigned repeats, uint64_t* samples) {
    Inputs in;
    Output out{};
    std::mt19937 rng(177);
    set(in.view + 0x444, 1u << 8);
    set(in.view + 0x448, 64.f);
    set(in.view + 0x454, 64.f);
    for (int i = 0; i < batch; ++i) {
        for (auto& b : in.objects[i]) b = rng();
        in.objects[i][4] = mode == 0 ? 2 : mode == 1 ? 8 : mode == 2 ? 15 : i % 3 == 0 ? 2 : 8;
        set(in.spheres[i], float(mode == 1 ? i / 2 : mode == 2 ? i + 65 : rng() % 128));
        set(in.spheres[i] + 12, 1.f);
    }
    Append* functions[] = {d1::game_function<Append>(0x00837380), find(false), find(true)};
    out.lists[0] = {batch, 0, out.items, 0};
    for (unsigned i = 0; i < cases; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            const unsigned side = (i + j) % 3;
            auto* f = functions[side];
            auto sweep = [&]() {
                out.lists[0].count = 0;
                for (int k = 0; k < batch; ++k)
                    f(out.start(), in.spheres[k], in.view, 1, k, out.lists);
            };
            sweep();
            const auto start = std::chrono::steady_clock::now();
            for (unsigned k = 0; k < repeats; ++k) sweep();
            samples[side*cases + i] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - start).count();
        }
    }
    return out.lists[0].count;
}
