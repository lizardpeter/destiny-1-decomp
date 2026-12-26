// A skeleton with separately addressed tag arrays and a pose with room for
// signed parent -1 and all ranges of two bytes (start and count).
#include "bone_fixture.h"
using Fill = decltype(fill_bone_chain)*;

extern "C" const char* check_chain(Fill original, unsigned cases) {
    SkeletonFixture f{};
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
    SkeletonFixture f{};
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
