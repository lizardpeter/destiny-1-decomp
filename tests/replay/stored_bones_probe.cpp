#include "omaha/animation/stored_bones.h"
#include "bone_job_probe.h"

namespace {
using Provider = decltype(stored_bones)*;

Provider entry(uint32_t va, bool enhanced) {
    Provider fn = nullptr;
    for (auto* e = reconstructed_functions(); e; e = e->next) {
        if (e->va != va || e->enhanced != enhanced) continue;
        if (fn) return nullptr;
        fn = reinterpret_cast<Provider>(const_cast<void*>(e->fn));
    }
    return fn;
}

Transform sample(bool edge) {
    Transform t = pose();
    if (edge) {
        const uint32_t bits[] = {0, 0x80000000, 1, 0x007fffff, 0x7f7fffff, 0x7f800000,
                                 0xff800000, 0x7fc01234, 0x7fc05678, 0xff801234};
        for (int i = 0; i < 3; ++i)
            std::memcpy(reinterpret_cast<uint8_t*>(&t) + below(8)*4, bits + below(10), 4);
    }
    return t;
}

struct StoredFixture : SkeletonFixture {
    StoredPose components[3]{};
    StoredRange ranges[128]{};
    struct Object { uint8_t pad[0xd0]; Transform root; uint8_t tail[0x10]; } objects[3]{};
    Transform eye;
    const Transform*& global = image_global<const Transform*>(0x02689940);
    const Transform* saved_eye = global;
    const uint8_t*& base = image_global<const uint8_t*>(0x02692228);
    const uint8_t* saved_base = base;
    uint32_t& stride = image_global<uint32_t>(0x02692230);
    uint32_t saved_stride = stride;
    uint64_t guard = 0;
    uint64_t*& cookie = image_global<uint64_t*>(0x01a1f100);
    uint64_t* saved_cookie = cookie;
    std::array<Transform, 800> data{};

    StoredFixture() {
        cookie = &guard;
        global = &eye;
        base = reinterpret_cast<const uint8_t*>(objects);
        stride = sizeof(Object);
        for (auto& p : components) {
            p.object = 0x12340002;
            p.count = 128;
            p.ranges_at = intptr_t(ranges) - intptr_t(&p.ranges_at) - 16;
        }
        for (int i = 0; i < 128; ++i) {
            auto& r = ranges[i];
            r.count = 511;
            r.transforms_at = intptr_t(data.data() + 8 + i % 5) - intptr_t(&r.transforms_at) - 16;
        }
    }

    ~StoredFixture() {
        cookie = saved_cookie;
        global = saved_eye;
        base = saved_base;
        stride = saved_stride;
    }

    StoredPose* input() { return components; }
    void init(const BoneRange&, unsigned mode, bool edge) {
        eye = sample(edge);
        objects[2].root = sample(edge);
        for (auto& p : components) {
            p.root = sample(edge);
            p.first_person = sample(edge);
            p.linked.tag = -1;
            p.list_offset = -1;
            p.flags = uint8_t(below(2));
        }
        // Modes 1 and 2 forward one or two ranges. Mode 3 instead gets
        // a root from 0031ce30. Its own first lookup requests bone zero.
        for (unsigned j = 0; j < (mode == 2 ? 2u : mode ? 1u : 0u); ++j) {
            auto& p = components[j];
            p.linked.tag = ref.tag;
            p.linked.offset = intptr_t(components + j + 1) - intptr_t(tag_data(ref.tag));
            p.list_offset = int32_t(below(127)) * 2;
            p.offset_a = below(256);
            p.offset_b = (mode == 3 ? below(5) : below(256)) - p.offset_a;
            if (mode == 3) p.flags |= 2;
        }
        for (int i = 0; i < 544; ++i) data[i] = sample(edge && !below(3));
    }
};
}  // namespace

extern "C" const char* check_stored(unsigned cases) {
    StoredFixture f;
    seed = 185;
    for (uint32_t va : {0x0031d290u, 0x0031cb10u, 0x0031dad0u}) {
        const auto original = game_function<decltype(stored_bones)>(va);
        const auto faithful = entry(va, false), enhanced = entry(va, true);
        if (!faithful || !enhanced) return "missing provider";
        for (unsigned i = 0; i < cases; ++i) {
            BoneRange r{uint8_t(2*below(128)), uint8_t(below(256)), uint8_t(below(256)), uint8_t(below(256))};
            if (i % 17 == 0) r.list |= 1;
            if (i % 13 == 0) r.count = uint8_t(below(4));
            const unsigned mode = i % 4;
            f.init(r, mode, i % 5 < 2);
            if (va == 0x0031dad0 && mode) {
                // Its attached path enumerates the component's ranges.
                // A single even list suffices for both parent levels.
                r.list &= 1;
                for (auto& p : f.components) {
                    p.count = 1;
                    if (p.list_offset != -1) p.list_offset = 0;
                }
                const int parent = i % 3 ? 0 : -1;
                std::memcpy(f.objects[2].pad + 0x28, &parent, sizeof parent);
            }
            auto& item = f.ranges[r.list >> 1];
            const StoredRange saved = item;
            if (!mode) {
                item.first = int32_t(r.first) + int32_t(below(9)) - 4;
                if (i % 11 == 0) {
                    item.first = r.first;
                    item.transforms_at = 0;
                }
            }
            const uint32_t which = below(256);
            const auto initial = f.data;
            const int source = 8 + (r.list >> 1) % 5 + int(r.first) - item.first;
            // The local direct path uses memcpy, which requires disjoint buffers.
            const int start = va == 0x0031dad0 ? 544 : i % 7 < 3 ? source + int(i % 7) - 1 : 272;
            const bool expected = original(f.input(), &r, which, f.data.data() + start);
            const auto result = f.data;
            for (auto fn : {faithful, enhanced}) {
                f.data = initial;
                const bool ok = fn(f.input(), &r, which, f.data.data() + start);
                if (ok != expected || std::memcmp(result.data(), f.data.data(), sizeof result)) {
                    std::snprintf(report, sizeof report, "%08x %s case %u mode %u selector %u range %u,%u,%u dst %d",
                                  va, fn == faithful ? "faithful" : "enhanced", i, mode, which,
                                  r.list, r.first, r.count, start);
                    return report;
                }
            }
            item = saved;
        }
    }
    return nullptr;
}

extern "C" bool stored_jobs(int count, unsigned samples, unsigned repeats, uint64_t* times) {
    constexpr uint32_t va = 0x0031cb10;
    return pose_jobs<StoredFixture, 2>(game_function<decltype(linked_bones)>(va), entry(va, false), entry(va, true),
                                       count, times ? 0 : -1, samples, repeats, times);
}

// Test all four source/destination alignments modulo 32 at every byte-sized count.
extern "C" bool check_copies() {
    constexpr uint32_t va = 0x0031dad0;
    const Provider fns[] = {game_function<decltype(linked_local_bones)>(va), entry(va, false), entry(va, true)};
    if (!fns[1] || !fns[2]) return false;
    StoredFixture f;
    seed = 190;
    f.init({}, 0, true);
    for (unsigned i = 0; i < 1024; ++i) {
        const BoneRange range{0, 0, uint8_t(i / 4), 0};
        auto& offset = f.ranges[0].transforms_at;
        offset = intptr_t(f.data.data()) - intptr_t(&offset) - 16 + 16*(i & 1);
        alignas(64) uint8_t result[3][256 * sizeof(Transform) + 64];
        std::memset(result, 0xcd, sizeof result);
        for (unsigned j = 0; j < 3; ++j) {
            auto* dst = reinterpret_cast<Transform*>(result[j] + 32 + 16*((i >> 1) & 1));
            if (!fns[j](f.input(), &range, 0, dst)) return false;
            if (std::memcmp(result[0], result[j], sizeof result[0])) return false;
        }
    }
    return true;
}

extern "C" bool time_local(unsigned count, unsigned mode, unsigned samples, unsigned repeats, uint64_t* times) {
    constexpr uint32_t va = 0x0031dad0;
    Provider fns[] = {entry(va, true), game_function<decltype(linked_local_bones)>(va)};
    if (!fns[0] || count > 255) return false;
    StoredFixture f;
    seed = 190;
    const BoneRange range{0, 0, uint8_t(count), 0};
    for (unsigned i = 0; i < samples; ++i) {
        f.init(range, mode, false);
        for (auto& p : f.components) {
            p.count = 1;
            if (p.list_offset != -1) p.list_offset = 0;
        }
        // Vary alignment independently of which implementation runs first.
        auto& offset = f.ranges[0].transforms_at;
        offset = intptr_t(f.data.data()) - intptr_t(&offset) - 16 + 16*((i >> 1) & 1);
        alignas(64) uint8_t result[2][sizeof(Bones) + 64]{};
        for (unsigned j = 0; j < 2; ++j) {
            const unsigned side = j ^ (i & 1);
            auto* dst = reinterpret_cast<Transform*>(result[side] + 32 + 16*((i >> 2) & 1));
            if (!fns[side](f.input(), &range, 1, dst)) return false;
            const auto begin = std::chrono::steady_clock::now();
            for (unsigned k = 0; k < repeats; ++k)
                fns[side](f.input(), &range, 1, dst);
            times[side * samples + i] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - begin).count();
        }
        if (std::memcmp(result[0], result[1], sizeof result[0])) return false;
    }
    return true;
}

// 0031d520 and 0031d9a0 alternate stored and inferred ranges. Exercise
// both the faithful entry and its loop with resolved replacement callees.
namespace {
struct Alternating : StoredFixture {
    BoneRange other[2]{};

    void prepare(int n, int lists, unsigned mode, bool edge) {
        init({}, mode, edge);
        for (auto& p : components) {
            p.skeleton = ref;
            p.count = (lists + 1) / 2;
            p.other_count = lists / 2;
            p.other_ranges_at = intptr_t(other) - intptr_t(&p.other_ranges_at) - 16;
            if (p.list_offset != -1) p.list_offset = 0;
            p.offset_a = p.offset_b = 0;
        }
        skeleton.bone_count = n;
        for (int i = 0; i < n; ++i) {
            links[i].parent = i ? (i % 4 ? i - 1 : 0) : 0;
            bind[i + 1] = sample(edge);
            inverse[i + 1] = sample(edge);
        }
        for (int i = 0; i < lists; ++i) {
            const int first = i * n / lists, length = (i + 1) * n / lists - first;
            if (i & 1) {
                other[i / 2] = {0, uint8_t(first), uint8_t(length), 0};
            } else {
                auto& r = ranges[i / 2];
                r.first = first;
                r.count = length;
                r.transforms_at = intptr_t(data.data() + first) - intptr_t(&r.transforms_at) - 16;
            }
        }
    }
};

template<class Fn> Fn* registered(uint32_t va, bool enhanced) {
    for (auto* e = reconstructed_functions(); e; e = e->next)
        if (e->va == va && e->enhanced == enhanced)
            return reinterpret_cast<Fn*>(const_cast<void*>(e->fn));
    return nullptr;
}
}  // namespace

extern "C" const char* alternating_jobs(bool local, unsigned samples, unsigned repeats,
                                         int count, unsigned mode, uint64_t* times) {
    const uint32_t va = local ? 0x0031d9a0 : 0x0031d520;
    const uint32_t leaf = local ? 0x0031dad0 : 0x0031cb10;
    using Job = decltype(stored_world_job);
    const auto original = game_function<Job>(va);
    const auto reconstructed = registered<Job>(va, false);
    const auto provide = entry(leaf, true);
    const auto chain = registered<decltype(fill_bone_chain)>(0x0031d650, true);
    if (!reconstructed || !provide || !chain) return "missing alternating job registration";
    Alternating f;
    seed = 520;
    for (unsigned i = 0; i < samples; ++i) {
        const int n = times ? count : 8 + int(below(101));
        const unsigned link = times ? mode : i % 4;
        f.prepare(n, times ? 3 : int(below(6)), link, !times && i % 5 == 0);
        const unsigned which = times ? unsigned(link != 0) : below(256);
        Bones result[3];
        std::memset(result, 0xcd, sizeof result);
        for (unsigned j = 0; j < (times ? 2u : 3u); ++j) {
            const unsigned side = j == 2 ? j : j ^ (i & 1);
            auto run = [&]() {
                auto* dst = result[side].data() + 1;
                if (side == 0) fill_stored_pose(f.input(), which, dst, provide, chain);
                else (side == 1 ? original : reconstructed)(f.input(), which, dst);
            };
            run();
            if (times) {
                const auto begin = std::chrono::steady_clock::now();
                for (unsigned k = 0; k < repeats; ++k) run();
                times[side * samples + i] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - begin).count();
            }
        }
        for (int side : {0, 2}) {
            if (times && side == 2) continue;
            if (std::memcmp(result + side, result + 1, sizeof(Bones))) {
                std::snprintf(report, sizeof report, "%08x %s sample %u selector %u mode %u",
                              va, side ? "faithful" : "enhanced", i, which, link);
                return report;
            }
        }
    }
    return nullptr;
}
