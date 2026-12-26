#include "omaha/objects/object_bounds.h"

#include <chrono>
#include <cstdio>
#include <cstring>

using namespace d1;
using namespace d1::omaha;
using Bound = decltype(bound_object)*;

namespace {
uint64_t seed;
unsigned below(unsigned n) {
    seed = seed * 6364136223846793005ull + 1442695040888963407ull;
    return (seed >> 32) % n;
}
float coordinate() { return float(int(below(20101)) - 10050) * .04f; }
__m128 sphere() { return _mm_setr_ps(coordinate(), coordinate(), coordinate(), float(below(100)) * .1f); }
Bound entry(bool enhanced) {
    Bound result = nullptr;
    for (auto* f = reconstructed_functions(); f; f = f->next) {
        if (f->va != 0x00334a40 || f->enhanced != enhanced) continue;
        if (result) return nullptr;
        result = reinterpret_cast<Bound>(const_cast<void*>(f->fn));
    }
    return result;
}
char report[240];
struct Trial {
    ObjectBounds list;
    __m128 out;
};
}

extern "C" const char* probe_bounds(Bound original, unsigned cases) {
    const Bound tests[2] = {entry(false), entry(true)};
    if (!tests[0] || !tests[1]) return "registration";
    seed = 162;
    for (unsigned c = 0; c < cases; ++c) {
        Trial input{};
        const int count = input.list.count = c % 3 ? int(below(129)) : int(c % 10);
        const int first = c % 4 ? int(below(count + 1)) : 0;
        for (int i = 0; i < count; ++i) {
            auto& s = input.list.spheres[i];
            s = sphere();
            if (c % 7 == 0) s[3] = 0;
            if (c % 13 == 0) s = input.list.spheres[0];
            if (c % 5 == 0 && !below(4)) {
                const uint32_t words[] = {0, 0x80000000, 1, 0x7fc00111, 0x7fc00222, 0x7f800000, 0xff800000, 0x7f7fffff};
                std::memcpy(reinterpret_cast<uint8_t*>(&s) + 4 * below(4), &words[below(8)], 4);
            }
        }
        const int alias = first < count && c % 8 == 0 ? first + int(below(count - first)) : -1;
        const auto run = [&](Bound f, Trial& x) {
            x = input;
            f(&x.list, first, alias >= 0 ? x.list.spheres + alias : &x.out);
        };
        Trial expected, observed;
        run(original, expected);
        for (unsigned index = 0; index < 2; ++index) {
            run(tests[index], observed);
            if (std::memcmp(&expected, &observed, sizeof expected)) {
                std::snprintf(report, sizeof report, "case %u enhanced=%u count=%d first=%d alias=%d", c, index, count, first, alias);
                return report;
            }
        }
    }
    return nullptr;
}

extern "C" bool time_bounds(Bound original, int n, int samples, int repeats, uint64_t* times) {
    const Bound enhanced = entry(true);
    if (!enhanced) return false;
    seed = 162;
    ObjectBounds list{};
    __m128 results[2];
    for (int sample = 0; sample < samples; ++sample) {
        const int first = int(below(129 - n));
        list.count = first + n;
        for (int i = first; i < list.count; ++i) list.spheres[i] = sphere();
        list.spheres[first][3] = 0.0f;
        for (int order = 0; order < 2; ++order) {
            const int old = order ^ (sample & 1);
            const auto bound = old ? original : enhanced;
            bound(&list, first, &results[old]);
            const auto begin = std::chrono::steady_clock::now();
            for (int i = 0; i < repeats; ++i) bound(&list, first, &results[old]);
            times[old * samples + sample] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - begin).count();
        }
        if (std::memcmp(&results[0], &results[1], sizeof(__m128))) return false;
    }
    return true;
}
