#include "omaha/animation/world_bones.h"

using Remap = decltype(d1::omaha::world_bones)*;
constexpr uint32_t callback = 0x003197a0, dispatcher = 0x00354d20, slot = 0x108;
#include "bone_map_probe.h"

// The executable at 00325650 builds a pose record and dispatches its
// ranges through 00324fa0. Supply the component's other two callbacks.
namespace {
struct Ranges {
    int count;
    BoneRange items[4];
};
struct Component {
    ComponentRef ref;
    uint8_t extra[0x19];
};
struct Record {
    Transform bones[108];
    int count;
    uint8_t pad[12];
    Ranges ranges;
    uint8_t tail[0x40];
};
static_assert(offsetof(Record, count) == 0xd80 && offsetof(Record, ranges) == 0xd90);
int total;
D1_GAME_ABI int bone_count(const WorldPose*) { return total; }
D1_GAME_ABI void get_ranges(const WorldPose*, Ranges* ranges) {
    // The first two ranges have odd counts for 40 bones and even counts for 108.
    const int first = total / 4 + 1;
    ranges->count = 3;
    ranges->items[0] = {0, 0, uint8_t(first), 1};
    ranges->items[1] = {1, uint8_t(first), uint8_t(first), 1};
    ranges->items[2] = {2, uint8_t(2 * first), uint8_t(total - 2 * first), 1};
}
}

extern "C" bool world_jobs(Remap original, int count, int mode, unsigned samples, unsigned repeats, uint64_t* times) {
    const Remap faithful = entry(false), enhanced = entry(true);
    if (!faithful || !enhanced || count < 8 || count > 108) return false;
    const auto job = game_function<D1_GAME_ABI void(Record*, const Component*)>(0x00325650);
    struct Guard {
        uint64_t value = 0;
        uint64_t*& target = image_global<uint64_t*>(0x01a1f100);
        uint64_t* saved = target;
        Guard() { target = &value; }
        ~Guard() { target = saved; }
    } guard;
    Fixture f{};
    alignas(16) uint8_t type[0x130] = {};
    const Component component{{type, reinterpret_cast<uint8_t*>(f.input())}, {}};
    const auto get_count = &bone_count;
    const auto get_list = &get_ranges;
    std::memcpy(type + 0x90, &get_count, 8);
    std::memcpy(type + 0xf0, &get_list, 8);
    const BoneRange all{0, 0, uint8_t(count), 0};
    total = count;
    seed = 176;
    for (unsigned k = 0; k < samples; ++k) {
        f.init(all, mode < 0 ? k % 6 : unsigned(mode), !times && k % 3 == 1);
        Record result[3];
        std::memset(result, 0xcd, sizeof result);
        for (unsigned order = 0; order < (times ? 2u : 3u); ++order) {
            const unsigned side = order == 2 ? order : order ^ (k & 1);
            const auto fill = side == 0 ? enhanced : side == 1 ? original : faithful;
            std::memcpy(type + slot, &fill, sizeof fill);
            job(result + side, &component);
            if (times) {
                const auto begin = std::chrono::steady_clock::now();
                for (unsigned i = 0; i < repeats; ++i) job(result + side, &component);
                times[side * samples + k] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - begin).count();
            }
            if (result[side].count != count || result[side].ranges.count != 3) return false;
            for (int i = 0; i < 3; ++i)
                if (result[side].ranges.items[i].flags != 3) return false;
        }
        if (std::memcmp(result, result + 1, sizeof(Record))) return false;
        if (!times && std::memcmp(result, result + 2, sizeof(Record))) return false;
    }
    return true;
}
