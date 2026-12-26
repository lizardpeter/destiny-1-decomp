#include "omaha/animation/pose_ranges.h"
#include "bone_map_fixture.h"

namespace {
using World = decltype(map_world_pose);
using Local = decltype(map_local_pose);
struct Output {
    Transform before;
    WorldBones world;
    uint8_t extra[64];
    Transform after;
};

template<class Fn> Fn* get_entry(uint32_t va, bool enhanced) {
    Fn* found = nullptr;
    for (auto* e = reconstructed_functions(); e; e = e->next) {
        if (e->va != va || e->enhanced != enhanced) continue;
        if (found) return nullptr;
        found = reinterpret_cast<Fn*>(const_cast<void*>(e->fn));
    }
    return found;
}

struct Job : MapFixture<0x108> {
    uint64_t cookie = 0;
    uint64_t*& guard = image_global<uint64_t*>(0x01a1f100);
    uint64_t* saved = guard;
    BoneRange ranges[5];

    Job() {
        guard = &cookie;
        world.ranges_at = intptr_t(ranges) - intptr_t(&world.ranges_at) - 16;
    }
    ~Job() { guard = saved; }

    void prepare(int n, unsigned mode, bool edge, bool scattered) {
        init({0, 0, uint8_t(n), 0}, mode, edge);
        skeleton.bone_count = n;
        world.range_count = scattered ? int(below(7)) - 1 : 3;
        // Odd boundaries for a 40-bone pose and even ones for 108.
        const int part = n / 4 + 1;
        for (int j = 0; j < world.range_count; ++j) {
            int first = j * part, count = j == 2 ? n - first : part;
            if (scattered) {
                first = int(below(n + 1));
                count = int(below(n - first + 1));
            }
            ranges[j] = {uint8_t(below(256)), uint8_t(first), uint8_t(count), uint8_t(below(256))};
        }
    }
};

template<class Fn>
void run(Fn* fn, const WorldPose& pose, uint32_t which, Output& out) {
    if constexpr (std::is_same_v<Fn, World>) fn(&pose, which, &out.world);
    else fn(&pose, which, out.world.bones, out.extra);
}

template<class Fn>
const char* compare(uint32_t va, unsigned samples, unsigned repeats, int count, unsigned mode, uint64_t* times) {
    Fn* fns[] = {get_entry<Fn>(va, true), game_function<Fn>(va), get_entry<Fn>(va, false)};
    if (!fns[0] || !fns[2]) return "missing or duplicate provider";
    Job job{};
    seed = 189;
    for (unsigned i = 0; i < samples; ++i) {
        job.prepare(times ? count : 8 + int(below(101)), times ? mode : i % 6, !times && i % 3 == 0,
                    !times && i % 5 != 0);
        const unsigned which = times ? 0 : below(256);
        Output output[3];
        std::memset(output, 0xcd, sizeof output);
        for (unsigned j = 0; j < (times ? 2u : 3u); ++j) {
            const unsigned side = j == 2 ? j : j ^ (i & 1);
            run(fns[side], job.world, which, output[side]);
            if (times) {
                const auto begin = std::chrono::steady_clock::now();
                for (unsigned k = 0; k < repeats; ++k) run(fns[side], job.world, which, output[side]);
                times[side * samples + i] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - begin).count();
            }
        }
        for (int side : {0, 2}) {
            if (times && side == 2) continue;
            if (std::memcmp(output + side, output + 1, sizeof(Output))) {
                const auto* left = reinterpret_cast<uint8_t*>(output + side);
                const auto* right = reinterpret_cast<uint8_t*>(output + 1);
                const auto diff = std::mismatch(left, left + sizeof(Output), right);
                std::snprintf(report, sizeof report, "%08x %s sample %u selector %u byte %td differs",
                              va, side ? "faithful" : "enhanced", i, which, diff.first - left);
                return report;
            }
        }
    }
    return nullptr;
}
}  // namespace

extern "C" const char* check_pose_ranges(bool world, unsigned samples, unsigned repeats,
                                          int count, unsigned mode, uint64_t* times) {
    if (world) return compare<World>(0x0031a410, samples, repeats, count, mode, times);
    return compare<Local>(0x0031aca0, samples, repeats, count, mode, times);
}
