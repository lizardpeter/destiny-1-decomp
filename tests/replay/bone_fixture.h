// Synthetic tag pool and poses for the two bone replay probes.
#pragma once
#include "omaha/animation/bone_chain.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>

using namespace d1;
using namespace d1::omaha;

namespace {
constexpr int kSlots = 512;
using Bones = std::array<Transform, kSlots>;
struct SkeletonFixture {
    alignas(16) uint8_t pools[4 * 0x40];
    const uint8_t* table = pools;
    const uint8_t** saved = image_global<const uint8_t**>(0x01a238a0);
    BoneLink links[kSlots];
    Bones bind;
    alignas(16) uint8_t tag[0x130];
    Skeleton skeleton;
    Bones inverse;
    SkeletonRef ref{(3 << 13) | 2, 0, 0x100};

    ~SkeletonFixture() { image_global<const uint8_t**>(0x01a238a0) = saved; }
    SkeletonFixture() {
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
