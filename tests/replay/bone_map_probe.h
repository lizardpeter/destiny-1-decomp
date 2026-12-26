// Shared differential test for the world and local bone maps.
#pragma once
#include "bone_fixture.h"

namespace {
Remap entry(bool enhanced) {
    Remap found = nullptr;
    for (auto* e = reconstructed_functions(); e; e = e->next) {
        if (e->va != callback || e->enhanced != enhanced) continue;
        if (found) return nullptr;
        found = reinterpret_cast<Remap>(const_cast<void*>(e->fn));
    }
    return found;
}

void special(Transform& t) {
    const uint32_t words[] = {0, 0x80000000, 1, 0x7fc12345, 0xff800000, 0x7f800000, 0x7f7fffff, 0xff812345};
    const int lane = below(8), index = below(8);
    std::memcpy(reinterpret_cast<uint8_t*>(&t) + 4 * lane, &words[index], 4);
}

struct Fixture : SkeletonFixture {
    int slots[kSlots];
    int sources[kSlots];
    Bones poses;
    WorldPose world{};
    MappedPose& m = world.map;
    struct Object { uint8_t pad[0xd0]; Transform root; uint8_t tail[0x10]; } objects[3] = {};
    const uint8_t*& base = image_global<const uint8_t*>(0x02692228);
    uint32_t& stride = image_global<uint32_t>(0x02692230);
    const uint8_t* saved_base = base;
    uint32_t saved_stride = stride;

    ~Fixture() { base = saved_base; stride = saved_stride; }

    auto input() {
        if constexpr (slot == 0x108) return &world;
        else return &m;
    }

    Fixture() {
        m.skeleton = ref;
        base = reinterpret_cast<const uint8_t*>(objects);
        stride = sizeof(Object);
        m.object = 0x12340002;
        m.slots_at = intptr_t(slots) - intptr_t(&m.slots_at) - 16;
        m.sources_at = intptr_t(sources + 2) - intptr_t(&m.sources_at) - 16;
        m.poses_at = intptr_t(poses.data() + 2) - intptr_t(&m.poses_at) - 16;
    }

    void init(const BoneRange& r, unsigned mode, bool edge) {
        if constexpr (slot == 0x108) {
            world.root = pose();
            objects[2].root = pose();
            if (edge) {
                special(world.root);
                special(objects[2].root);
            }
        }
        const int end = r.first + r.count;
        for (int i = 0; i < end + 2; ++i) {
            bind[i] = pose();
            poses[i] = pose();
            if (edge && below(3) == 0) special(bind[i]);
            if (edge && below(3) == 0) special(poses[i]);
            sources[i] = int(below(end + 1)) - 1;
        }
        for (int i = r.first; i < end; ++i) {
            slots[i] = i;
            sources[i + 2] = i;
            switch (mode) {
            case 0: slots[i] = -1; break;
            case 1: break;
            case 2: if (i % 5 == 0) sources[i + 2] = i - 1; break;
            case 3: sources[i + 2] = i - 1; break;
            case 4: slots[i] = int(below(end + 2)) - 2; break;
            default:
                switch (below(4)) {
                case 0: slots[i] = -1; break;
                case 1: break;
                default: sources[i + 2] = int(below(end + 1)) - 1; break;
                }
            }
        }
    }
};
}

extern "C" const char* check_remap(Remap original, unsigned cases) {
    const Remap faithful = entry(false), enhanced = entry(true);
    if (!faithful || !enhanced) return "missing or duplicate registration";
    Fixture f{};
    Bones expected{}, observed{};
    // Exercise the actual component entry as well as direct calls.
    // The synthetic dispatch record holds a nonvirtual member function.
    const auto dispatch = game_function<decltype(component_bones)>(dispatcher);
    struct Ranges { int32_t count; BoneRange item; };
    const auto batch = game_function<D1_GAME_ABI void(const ComponentRef*, Ranges*, Transform*)>(0x00324f10);
    alignas(16) uint8_t type[0x130] = {};
    const ComponentRef component{type, reinterpret_cast<uint8_t*>(f.input())};
    seed = 168;
    for (unsigned c = 0; c < cases; ++c) {
        BoneRange r{uint8_t(below(8)), uint8_t(below(40)), uint8_t(below(66)), uint8_t(below(8))};
        if (c % 31 == 0) r.first = 255, r.count = 255;
        if (c % 17 == 0) r.count = uint8_t(c % 4);
        f.init(r, c % 6, c % 7 < 2);
        if (c % 6 == 3 && r.count) {
            const uint32_t a = 0x7fc01234, b = 0x7fc05678;
            std::memcpy(f.bind[1 + r.first].rotation, &a, 4);
            std::memcpy(f.bind[r.first].rotation + 3, &b, 4);
        }
        const bool in_batch = slot == 0x108 && c % 5 == 1;
        const uint32_t which = in_batch ? 0 : below(256);
        const int start = r.first + 1;
        std::memset(expected.data(), 0xcd, sizeof(Bones));
        if (!original(f.input(), &r, which, expected.data() + start)) return "executable returned false";
        for (auto fn : {faithful, enhanced}) {
            std::memset(observed.data(), 0xcd, sizeof(Bones));
            std::memcpy(type + slot, &fn, sizeof fn);
            if (in_batch) {
                Ranges ranges{1, r};
                ranges.item.flags = 1;
                batch(&component, &ranges, observed.data() + 1);
                if (ranges.item.flags != 3) return "range not marked complete";
            } else {
                const bool ok = c % 5 ? fn(f.input(), &r, which, observed.data() + start)
                                      : dispatch(&component, &r, which, observed.data() + start);
                if (!ok) return "reconstruction returned false";
            }
            if (std::memcmp(expected.data(), observed.data(), sizeof(Bones))) {
                auto* a = reinterpret_cast<const uint8_t*>(expected.data());
                auto* b = reinterpret_cast<const uint8_t*>(observed.data());
                int k = 0;
                while (a[k] == b[k]) ++k;
                std::snprintf(report, sizeof report, "%s case %u first %u count %u bone %d byte %d expected %02x got %02x",
                              fn == faithful ? "faithful" : "enhanced", c, r.first, r.count, k / 32 - 1, k % 32, a[k], b[k]);
                return report;
            }
        }
    }
    return nullptr;
}

extern "C" bool time_remap(Remap original, unsigned count, unsigned mode, unsigned samples, unsigned repeats, uint64_t* times) {
    const auto enhanced = entry(true);
    if (!enhanced) return false;
    Fixture f{};
    const BoneRange range{0, 1, uint8_t(count), 0};
    Bones result[2] = {};
    seed = 168;
    for (unsigned k = 0; k < samples; ++k) {
        f.init(range, mode, false);
        for (unsigned order = 0; order < 2; ++order) {
            const unsigned old = order ^ (k & 1);
            const auto fill = old ? original : enhanced;
            fill(f.input(), &range, 0, result[old].data());
            const auto begin = std::chrono::steady_clock::now();
            for (unsigned i = 0; i < repeats; ++i) fill(f.input(), &range, 0, result[old].data());
            times[old * samples + k] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - begin).count();
        }
        if (std::memcmp(result[0].data(), result[1].data(), sizeof(Bones))) return false;
    }
    return true;
}
