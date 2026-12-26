#pragma once
#include "bone_fixture.h"

namespace {
void special(Transform& t) {
    const uint32_t words[] = {0, 0x80000000, 1, 0x7fc12345, 0xff800000, 0x7f800000, 0x7f7fffff, 0xff812345};
    const int lane = below(8), index = below(8);
    std::memcpy(reinterpret_cast<uint8_t*>(&t) + 4 * lane, &words[index], 4);
}

template<unsigned Slot>
struct MapFixture : SkeletonFixture {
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

    ~MapFixture() { base = saved_base; stride = saved_stride; }

    auto input() {
        if constexpr (Slot == 0x108) return &world;
        else return &m;
    }

    MapFixture() {
        m.skeleton = ref;
        base = reinterpret_cast<const uint8_t*>(objects);
        stride = sizeof(Object);
        m.object = 0x12340002;
        m.slots_at = intptr_t(slots) - intptr_t(&m.slots_at) - 16;
        m.sources_at = intptr_t(sources + 2) - intptr_t(&m.sources_at) - 16;
        m.poses_at = intptr_t(poses.data() + 2) - intptr_t(&m.poses_at) - 16;
    }

    void init(const BoneRange& r, unsigned mode, bool edge) {
        if constexpr (Slot == 0x108) {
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
