#include "omaha/animation/track_sample.h"
#include <array>
#include <bit>
#include <ctime>
#include <cstdio>
#include <cstring>

namespace {
using namespace d1;
using namespace d1::omaha;

uint32_t state;
uint32_t next() {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

float value(unsigned mode) {
    constexpr uint32_t special[] = {0, 0x80000000, 1, 0x807fffff, 0x00800000, 0x7f7fffff,
                                    0x7f800000, 0xff800000, 0x7fc00123, 0xffc00567, 0x7f800abc, 0xff800def};
    if (mode == 1) return std::bit_cast<float>(next());
    if (mode == 2) return std::bit_cast<float>(special[next() % std::size(special)]);
    return float(int(next() % 4097) - 2048) / 2048.0f;
}

__m128 key(unsigned mode) {
    if (mode == 3) return _mm_setzero_ps();
    const float x = value(mode), y = value(mode), z = value(mode), w = value(mode);
    return _mm_setr_ps(x, y, z, w);
}

struct List {
    TrackList header;
    TrackPair pairs[300];
};
static_assert(offsetof(List, pairs) == 2);
using Output = std::array<Transform, 258>;

struct Fixture {
    static constexpr unsigned frames = 8;
    float scales[frames * 256];
    __m128 rotations[frames * 256];
    __m128 positions[frames * 256];
    TrackClip clip{};
    PackedClip packed{};
    UniformClip uniform{};
    static constexpr unsigned components = 256 * 8 + 32;
    uint16_t words[components * frames];
    float spans[components], minima[components];
    SampleFrames frames_at{};
    TrackRange ranges[3];
    uint8_t bones[3][256];
    List lists[3];

    Fixture() {
        uniform.format = 3;
        uniform.keys_at = intptr_t(words) - intptr_t(&uniform.keys_at) - 16;
        packed.format = 2;
        packed.keys_at = intptr_t(words) - intptr_t(&packed.keys_at) - 16;
        packed.spans_at = intptr_t(spans) - intptr_t(&packed.spans_at) - 16;
        packed.minima_at = intptr_t(minima) - intptr_t(&packed.minima_at) - 16;
        clip.scales_at = intptr_t(scales) - intptr_t(&clip.scales_at) - 16;
        clip.rotations_at = intptr_t(rotations) - intptr_t(&clip.rotations_at) - 16;
        clip.positions_at = intptr_t(positions) - intptr_t(&clip.positions_at) - 16;
    }

    void fill(unsigned mode) {
        for (auto& word : words) word = mode == 3 ? (next() & 1 ? 0 : 65535) : next();
        for (auto& x : spans) x = value(mode);
        for (auto& x : minima) x = value(mode);
        for (unsigned i = 0; i < std::size(scales); ++i) {
            scales[i] = value(mode);
            rotations[i] = key(mode);
            positions[i] = key(mode);
        }
    }

    void prepare(unsigned iteration, unsigned count = 0, bool only_rotation = false) {
        clip.stride = count ? frames : (next() % (frames + 1));
        packed.stride = clip.stride;
        packed.scales = count ? count : 256 + next() % 4;
        packed.rotations = count ? count : 256 + next() % 4;
        uniform.scales = packed.scales;
        uniform.rotations = packed.rotations;
        uniform.stride = packed.stride;
        uniform.scale_span = spans[iteration % 256];
        uniform.scale_minimum = minima[iteration % 256];
        for (unsigned i = 0; i < 3; ++i) {
            uniform.position_span[i] = spans[256 + iteration % 256 + i];
            uniform.position_minimum[i] = minima[256 + iteration % 256 + i];
        }
        frames_at.first = count ? 3 : next() % frames;
        frames_at.second = count ? 4 : next() % frames;
        frames_at.weight = count ? _mm_set1_ps(0.375f) : key(iteration % 3);
        frames_at.complement = count ? _mm_set1_ps(0.625f) : key(iteration % 3);
        for (unsigned ch = 0; ch < 3; ++ch) {
            unsigned n = count ? count : (iteration + ch) % 17;
            if (!count && n == 16) n = 256;
            if ((only_rotation && ch != 1) || (!count && !(iteration % 113))) n = 0;
            int first = count ? 0 : int(next() % (257 - n));
            ranges[ch] = {first, first + int(n) - 1, {}, bones[ch]};
            if (!n) ranges[ch].bones = nullptr;
            for (unsigned i = 0; i < n; ++i) bones[ch][first + i] = count ? i : next() % (iteration % 2 ? 256 : 4);
            if (!count && n == 256) n = 300;
            lists[ch].header.count = uint16_t(n);
            for (unsigned i = 0; i < n; ++i) {
                lists[ch].pairs[i].destination = count ? i : next() % (iteration % 2 ? 256 : 4);
                lists[ch].pairs[i].source = count ? (i * 13) % count : next();
            }
        }
    }

    // The format switch passes its last argument on to the leaf, dropping one argument.
    void dispatch(unsigned variant, Transform* out) const {
        const bool indexed = variant & 1;
        const void* inputs[] = {&clip, &packed, &uniform};
        const auto* input = inputs[variant/2];
        if (indexed) {
            using Fn = D1_GAME_ABI void(const void*, const SampleFrames*, const TrackList*, const TrackList*,
                                        const TrackList*, const void*, Transform*);
            game_function<Fn>(0x004bea40)(input, &frames_at, &lists[0].header, &lists[1].header, &lists[2].header, nullptr, out);
        } else {
            using Fn = D1_GAME_ABI void(const void*, const SampleFrames*, const TrackRange*, const void*, Transform*);
            game_function<Fn>(0x004bea00)(input, &frames_at, ranges, nullptr, out);
        }
    }
};
}  // namespace

constexpr uint32_t targets[] = {0x001ccb50, 0x001ccdc0, 0x001cc370, 0x001cc550, 0x001cb6d0, 0x001cb870,
                                0x001cbeb0, 0x001cc100, 0x001cb270, 0x001cb450};

extern "C" const void* track_entry(unsigned variant, bool enhanced) {
    const void* result = nullptr;
    for (auto* e = reconstructed_functions(); e; e = e->next) {
        if (e->va != targets[variant] || e->enhanced != enhanced) continue;
        if (result) return nullptr;
        result = e->fn;
    }
    return result;
}

extern "C" const char* check_tracks(unsigned cases) {
    Fixture f;
    state = 128413;
    static char error[160];
    for (unsigned variant = 0; variant < std::size(targets); ++variant) {
        const void* entries[] = {track_entry(variant, false), track_entry(variant, true)};
        if (!entries[0] || !entries[1]) return "missing or duplicate registration";
        for (unsigned i = 0; i < cases; ++i) {
            if (!(i % 64)) f.fill((i / 64) % 4);
            f.prepare(i);
            Output initial;
            std::memset(initial.data(), int(next() & 255), sizeof initial);
            Output expected = initial;
            const uint32_t track = i % 256;
            using Leaf = decltype(sample_packed_rotation);
            using UniformLeaf = decltype(sample_uniform_rotation);
            if (variant < 6)
                f.dispatch(variant, expected.data() + 1);
            else if (variant < 8)
                game_function<Leaf>(targets[variant])(&f.packed, track, &f.frames_at, expected.data() + 1);
            else
                game_function<UniformLeaf>(targets[variant])(&f.uniform, track, &f.frames_at, expected.data() + 1);
            for (unsigned k = 0; k < 2; ++k) {
                Output actual = initial;
                auto* fn = const_cast<void*>(entries[k]);
                const auto* a = &f.lists[0].header;
                const auto* b = &f.lists[1].header;
                const auto* c = &f.lists[2].header;
                auto* out = actual.data() + 1;
                switch (variant) {
                case 0: reinterpret_cast<decltype(sample_pose_ranges)*>(fn)(&f.clip, &f.frames_at, f.ranges, out); break;
                case 1: reinterpret_cast<decltype(sample_pose_lists)*>(fn)(&f.clip, &f.frames_at, a, b, c, out); break;
                case 2: reinterpret_cast<decltype(sample_packed_ranges)*>(fn)(&f.packed, &f.frames_at, f.ranges, out); break;
                case 3: reinterpret_cast<decltype(sample_packed_lists)*>(fn)(&f.packed, &f.frames_at, a, b, c, out); break;
                case 4: reinterpret_cast<decltype(sample_uniform_ranges)*>(fn)(&f.uniform, &f.frames_at, f.ranges, out); break;
                case 5: reinterpret_cast<decltype(sample_uniform_lists)*>(fn)(&f.uniform, &f.frames_at, a, b, c, out); break;
                case 6: case 7: reinterpret_cast<Leaf*>(fn)(&f.packed, track, &f.frames_at, out); break;
                default: reinterpret_cast<UniformLeaf*>(fn)(&f.uniform, track, &f.frames_at, out); break;
                }
                if (std::memcmp(&expected, &actual, sizeof actual)) {
                    auto* a = reinterpret_cast<const uint8_t*>(&actual);
                    auto* b = reinterpret_cast<const uint8_t*>(&expected);
                    unsigned j = 0;
                    while (a[j] == b[j]) ++j;
                    std::snprintf(error, sizeof error, "%08x %s case %u byte %u expected %02x got %02x",
                                  targets[variant], k ? "enhanced" : "faithful", i, j, b[j], a[j]);
                    return error;
                }
            }
        }
    }
    return nullptr;
}

// Supply exactly one three-word position and three coefficients at page ends.
extern "C" bool check_last_position(uint16_t* words, float* spans, float* minima) {
    PackedClip clip{};
    clip.format = 2;
    clip.stride = 1;
    clip.keys_at = intptr_t(words) - intptr_t(&clip.keys_at) - 16;
    clip.spans_at = intptr_t(spans) - intptr_t(&clip.spans_at) - 16;
    clip.minima_at = intptr_t(minima) - intptr_t(&clip.minima_at) - 16;
    for (unsigned i = 0; i < 3; ++i) {
        words[i] = uint16_t(i * 32767);
        spans[i] = float(i + 1);
        minima[i] = -float(i);
    }
    SampleFrames f{};
    f.weight = _mm_set1_ps(0.5f);
    using Fn = decltype(sample_packed_position);
    Transform ref{};
    game_function<Fn>(targets[7])(&clip, 0, &f, &ref);
    for (bool enhanced : {false, true}) {
        Transform actual{};
        auto* fn = reinterpret_cast<Fn*>(const_cast<void*>(track_entry(7, enhanced)));
        fn(&clip, 0, &f, &actual);
        if (std::memcmp(&ref, &actual, sizeof ref)) return false;
    }
    UniformClip uniform{};
    uniform.format = 3;
    uniform.stride = 1;
    uniform.keys_at = intptr_t(words) - intptr_t(&uniform.keys_at) - 16;
    std::memcpy(uniform.position_span, spans, 12);
    std::memcpy(uniform.position_minimum, minima, 12);
    using UniformFn = decltype(sample_uniform_position);
    game_function<UniformFn>(targets[9])(&uniform, 0, &f, &ref);
    for (bool enhanced : {false, true}) {
        Transform actual{};
        auto* fn = reinterpret_cast<UniformFn*>(const_cast<void*>(track_entry(9, enhanced)));
        fn(&uniform, 0, &f, &actual);
        if (std::memcmp(&ref, &actual, sizeof ref)) return false;
    }
    return true;
}

static uint64_t thread_time_ns() {
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return uint64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
}

extern "C" uint64_t time_tracks(unsigned variant, unsigned count, bool only_rotation, unsigned repeats, Transform* out) {
    state = 523689;
    Fixture f;
    f.fill(0);
    f.prepare(0, count, only_rotation);
    std::memset(out, 0xa5, sizeof(Output));
    f.dispatch(variant, out + 1);
    const auto start = thread_time_ns();
    for (unsigned i = 0; i < repeats; ++i) f.dispatch(variant, out + 1);

    return thread_time_ns() - start;
}
