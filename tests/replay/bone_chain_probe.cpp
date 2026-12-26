// A skeleton with separately addressed tag arrays and a pose with room for
// signed parent -1 and all ranges of two bytes (start and count).
#include "omaha/animation/bone_chain.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>

using namespace d1;
using namespace d1::omaha;
using Fill = decltype(fill_bone_chain)*;

namespace {
constexpr int kSlots = 512;
using Bones = std::array<Transform, kSlots>;
struct Fixture {
    alignas(16) uint8_t pools[4 * 0x40];
    const uint8_t* table = pools;
    const uint8_t** saved = image_global<const uint8_t**>(0x01a238a0);
    BoneLink links[kSlots];
    Bones bind;
    alignas(16) uint8_t tag[0x130];
    Skeleton skeleton;
    Bones inverse;
    SkeletonRef ref{(3 << 13) | 2, 0, 0x100};

    ~Fixture() { image_global<const uint8_t**>(0x01a238a0) = saved; }
    Fixture() {
        // Pool 3, element 2 with stride 32. The header mask moves the
        // resolved address 16 bytes before the element.
        auto* rec = pools + 3 * 0x40;
        const uint8_t* base = tag;
        const uint32_t stride = 32, mask = 0xff;
        const uint64_t generation = 0x1010;
        std::memcpy(rec + 0x10, &base, 8);
        std::memcpy(rec + 0x30, &stride, 4);
        std::memcpy(rec + 0x34, &mask, 4);
        std::memcpy(tag + 72, &generation, 8);
        image_global<const uint8_t**>(0x01a238a0) = &table;
        skeleton.links_at = intptr_t(links) - intptr_t(&skeleton.links_at) - 16;
        skeleton.reference_at = intptr_t(bind.data() + 1) - intptr_t(&skeleton.reference_at) - 16;
        skeleton.inverse_at = intptr_t(inverse.data() + 1) - intptr_t(&skeleton.inverse_at) - 16;
    }
};

uint64_t seed = 160;
unsigned below(unsigned n) {
    seed = seed * 6364136223846793005ull + 1442695040888963407ull;
    return unsigned(seed >> 32) % n;
}
float unit() { return (float(below(1 << 20)) / (1 << 20)) - 0.5f; }
Transform pose() { return {{unit(), unit(), unit(), unit()}, {unit(), unit(), unit()}, 1.0f + unit()}; }
char report[240];
}

extern "C" const char* check_chain(Fill original, unsigned cases) {
    Fixture f{};
    Bones input{}, expected{}, observed{};
    unsigned registrations[2] = {};
    for (auto* e = reconstructed_functions(); e; e = e->next)
        if (e->va == 0x0031d650) ++registrations[e->enhanced];
    if (registrations[0] != 1 || registrations[1] != 1) return "missing or duplicate registration";
    seed = 160;
    for (unsigned c = 0; c < cases; ++c) {
        BoneRange range{uint8_t(below(8)), uint8_t(below(40)), uint8_t(below(66)), uint8_t(below(8))};
        if (c % 31 == 0) range.first = 255, range.count = 255;
        if (c % 17 == 0) range.count = uint8_t(c % 4);
        const int end = range.first + range.count;
        for (int i = 0; i <= end + 1; ++i) {
            f.bind[i] = pose();
            f.inverse[i] = pose();
            input[i] = pose();
            switch (c % 5) {
            case 0: f.links[i].parent = i - 1; break;
            case 1: f.links[i].parent = i / 2; break;
            case 2: f.links[i].parent = 0; break;
            case 3: f.links[i].parent = int(below(end + 2)) - 1; break;
            default: f.links[i].parent = int(below(i + 1)) - 1; break;
            }
        }
        if (range.count && c % 4 == 0) {
            const uint32_t special[] = {0, 0x80000000, 1, 0x7fc12345, 0xff800000, 0x7f800000, 0x7f7fffff};
            Transform& value = f.bind[1 + range.first + below(range.count)];
            std::memcpy(reinterpret_cast<uint8_t*>(&value) + 4 * below(8), &special[below(7)], 4);
        }
        if (range.count && c % 7 == 0) {
            // Distinct payloads on both sides of the quaternion product.
            const int j = range.first;
            const uint32_t left = 0x7fc01234, right = 0x7fc05678;
            std::memcpy(f.bind[j + 1].rotation, &left, 4);
            std::memcpy(f.inverse[1 + f.links[j].parent].rotation + 3, &right, 4);
        }
        expected = input;
        original(&f.ref, &range, expected.data() + 1);
        for (const auto* entry = reconstructed_functions(); entry; entry = entry->next) {
            if (entry->va != 0x0031d650) continue;
            observed = input;
            reinterpret_cast<Fill>(const_cast<void*>(entry->fn))(&f.ref, &range, observed.data() + 1);
            if (std::memcmp(expected.data(), observed.data(), sizeof(Bones))) {
                for (int i = 0; i < kSlots; ++i) {
                    if (!std::memcmp(&expected[i], &observed[i], sizeof(Transform))) continue;
                    std::snprintf(report, sizeof report, "%s case %u, first %u count %u, bone %d", entry->name,
                                  c, range.first, range.count, i - 1);
                    return report;
                }
            }
        }
    }
    return nullptr;
}

extern "C" bool time_chain(Fill original, unsigned count, unsigned depth, unsigned samples, unsigned repeats, uint64_t* times) {
    Fill enhanced = nullptr;
    for (auto* e = reconstructed_functions(); e; e = e->next)
        if (e->va == 0x0031d650 && e->enhanced) enhanced = reinterpret_cast<Fill>(const_cast<void*>(e->fn));
    if (!enhanced) return false;
    Fixture f{};
    const BoneRange range{0, 1, uint8_t(count), 0};
    Bones result[2] = {};
    seed = 160;
    for (unsigned k = 0; k < samples; ++k) {
        result[0][0] = result[1][0] = pose();
        for (unsigned i = 1; i <= count; ++i) {
            f.bind[i + 1] = pose();
            f.inverse[i] = pose();
            f.links[i].parent = int(depth ? ((i - 1) % depth ? i - 1 : 0) : i / 2);
        }
        for (unsigned order = 0; order < 2; ++order) {
            const unsigned old = order ^ (k & 1);
            const auto fill = old ? original : enhanced;
            fill(&f.ref, &range, result[old].data());
            const auto begin = std::chrono::steady_clock::now();
            for (unsigned i = 0; i < repeats; ++i) fill(&f.ref, &range, result[old].data());
            times[old * samples + k] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - begin).count();
        }
        if (std::memcmp(result[0].data(), result[1].data(), sizeof(Bones))) return false;
    }
    return true;
}
