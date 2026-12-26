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
    CurveClip curve{};
    static constexpr unsigned tracks = 3 * 256;
    int16_t dense[tracks * 24], curves[tracks * 27], indices[tracks];
    uint8_t durations[tracks * 7], tangents[tracks * 28];
    static constexpr unsigned components = 256 * 8 + 32;
    uint16_t words[components * frames];
    float spans[components], minima[components];
    SampleFrames frames_at{};
    TrackRange ranges[3];
    uint8_t bones[3][256];
    List lists[3];
    bool shared_list = false;

    Fixture() {
        curve.format = 1;
        curve.scales = curve.rotations = 256;
        curve.dense_at = intptr_t(dense) - intptr_t(&curve.dense_at) - 16;
        curve.curves_at = intptr_t(curves) - intptr_t(&curve.curves_at) - 16;
        curve.durations_at = intptr_t(durations) - intptr_t(&curve.durations_at) - 16;
        curve.tangents_at = intptr_t(tangents) - intptr_t(&curve.tangents_at) - 16;
        curve.spans_at = intptr_t(spans) - intptr_t(&curve.spans_at) - 16;
        curve.offsets_at = intptr_t(minima) - intptr_t(&curve.offsets_at) - 16;
        curve.indices_at = intptr_t(indices) - intptr_t(&curve.indices_at) - 16;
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

    // Encoding 0 mixes both forms. 1 and 2 isolate dense or cubic tracks.
    void fill_curves(unsigned encoding = 0) {
        for (auto& v : dense) v = next();
        for (auto& v : curves) v = next();
        for (auto& v : tangents) v = next();
        for (auto& v : durations) v = 1 + next() % 4;
        for (unsigned i = 0; i < tracks; ++i) {
            const bool cubic = encoding ? encoding == 2 : (next() & 1);
            indices[i] = cubic ? int(27*i + 1) : -int(24*i + 1);
            const CurveHeader header{int16_t(i*7), int16_t(i*28), 7};
            std::memcpy(curves + 27*i, &header, sizeof header);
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
        frames_at.frame = count ? 3.375f : float(frames_at.second) - 0.25f;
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

    // 004bf7a9 passes the exact same one-item list three times.
    void single(unsigned mode) {
        const auto dst = uint8_t(next());
        shared_list = mode == 0;
        for (unsigned ch = 0; ch < 3; ++ch) {
            const int first = next() % 256;
            const bool empty = (mode == 1 && ch != 1) || (mode == 2 && ch == 2);
            ranges[ch] = {first, first - empty, {}, empty ? nullptr : bones[ch]};
            const auto bone = uint8_t(dst + (mode == 3 ? ch : 0));
            bones[ch][first] = bone;
            lists[ch].header.count = !empty;
            lists[ch].pairs[0] = {bone, uint8_t(first)};
        }
    }

    const TrackList* list(unsigned i) const { return &lists[shared_list ? 0 : i].header; }

    // The format switch passes its last argument on to the leaf, dropping one argument.
    void dispatch(unsigned variant, Transform* out) const {
        const bool indexed = variant & 1;
        const void* inputs[] = {&clip, &packed, &uniform};
        const void* input = variant >= 10 ? &curve : inputs[variant/2];
        if (indexed) {
            using Fn = D1_GAME_ABI void(const void*, const SampleFrames*, const TrackList*, const TrackList*,
                                        const TrackList*, const void*, Transform*);
            game_function<Fn>(0x004bea40)(input, &frames_at, list(0), list(1), list(2), nullptr, out);
        } else {
            using Fn = D1_GAME_ABI void(const void*, const SampleFrames*, const TrackRange*, const void*, Transform*);
            game_function<Fn>(0x004bea00)(input, &frames_at, ranges, nullptr, out);
        }
    }
};
}  // namespace

constexpr uint32_t targets[] = {0x001ccb50, 0x001ccdc0, 0x001cc370, 0x001cc550, 0x001cb6d0, 0x001cb870,
                                0x001cbeb0, 0x001cc100, 0x001cb270, 0x001cb450,
                                0x001ca0e0, 0x001ca210, 0x001c9e60, 0x001c9aa0, 0x001c9c90};

extern "C" const void* track_entry(unsigned variant, bool enhanced) {
    const void* result = nullptr;
    for (auto* e = reconstructed_functions(); e; e = e->next) {
        if (e->va != targets[variant] || e->enhanced != enhanced) continue;
        if (result) return nullptr;
        result = e->fn;
    }
    return result;
}

bool check_segments(unsigned cases) {
    auto* original = game_function<decltype(locate_curve_segment)>(0x001ca960);
    for (unsigned i = 0; i < cases; ++i) {
        uint8_t durations[16];
        for (auto& length : durations) length = next() % 8;
        const int count = int(next() % 18) - 1;
        SampleFrames f{};
        f.second = next() % 65 - 1;
        f.frame = value(i % 3);
        int a = 21, b = 21;
        float x = -3, y = -3;
        const bool found = original(&f, count, durations, &a, &x);
        if (found != locate_curve_segment(&f, count, durations, &b, &y) || a != b || std::memcmp(&x, &y, sizeof x))
            return false;
    }
    return true;
}

// B0362. The original evaluators report failure without writing the
// sample. Their callers still use that temporary, so only the evaluators
// have a defined result to replay when the frame has no segment.
bool check_curve_failure() {
    using Evaluate = D1_GAME_ABI bool(const SampleFrames*, int, const int16_t*, const uint8_t*,
                                      const uint8_t*, void*, float, float);
    constexpr uint32_t evaluators[] = {0x01010430, 0x01010810, 0x01010a50};
    Fixture f;
    f.fill(0);
    f.fill_curves(2);
    f.prepare(0, 2);
    f.frames_at.frame = 0.5f;
    for (unsigned i = 0; i < 3; ++i) {
        auto* evaluate = game_function<Evaluate>(evaluators[i]);
        const unsigned track = i * 256;
        const auto* durations = f.durations + track*7;
        const auto* slopes = f.tangents + track*28;
        auto* header = f.curves + track*27;
        const auto* words = header + 3;
        f.durations[track*7] = 1;
        for (int mode = 0; mode < 4; ++mode) {
            const int count = mode == 1 ? 0 : 1;
            f.frames_at.second = mode == 2 ? uint32_t(-1) : mode == 3 ? 2 : 1;
            alignas(16) uint8_t sample[16], sentinel[16];
            std::memset(sentinel, 0xa5, sizeof sentinel);
            std::memcpy(sample, sentinel, sizeof sample);
            const bool ok = evaluate(&f.frames_at, count, words, durations, slopes, sample, 1.0f, 0.0f);
            if (ok != (mode == 0) || ok == (std::memcmp(sample, sentinel, sizeof sample) == 0)) return false;
            if (ok) continue;
            header[2] = int16_t(count);
            using Fn = decltype(sample_curve_scale);
            for (bool enhanced : {false, true}) {
                auto* fn = reinterpret_cast<Fn*>(const_cast<void*>(track_entry(12 + i, enhanced)));
                if (!fn) return false;
                Transform actual, initial;
                std::memset(&initial, 0xa5, sizeof initial);
                actual = initial;
                fn(&f.curve, 0, &f.frames_at, &actual);
                if (std::memcmp(&actual, &initial, sizeof actual)) return false;
            }
        }
        // A failed first track must not suppress or corrupt its valid neighbor.
        header[2] = 0;
        f.frames_at.second = 1;
        std::array<Transform, 2> expected{};
        std::memset(expected.data(), 0xa5, sizeof expected);
        auto initial = expected;
        game_function<decltype(sample_curve_scale)>(targets[12 + i])(&f.curve, 1, &f.frames_at, &expected[1]);
        for (unsigned ch = 0; ch < 3; ++ch) f.ranges[ch].last = ch == i ? 1 : -1;
        for (bool enhanced : {false, true}) {
            auto* fn = reinterpret_cast<decltype(sample_curve_ranges)*>(const_cast<void*>(track_entry(10, enhanced)));
            if (!fn) return false;
            auto actual = initial;
            fn(&f.curve, &f.frames_at, f.ranges, actual.data());
            if (std::memcmp(&actual, &expected, sizeof actual)) return false;
        }
    }
    return true;
}

extern "C" const char* check_tracks(unsigned cases) {
    Fixture f;
    state = 128413;
    static char error[160];
    if (!check_curve_failure()) return "B0362 evaluator failure contract";
    state = 128413;
    if (!check_segments(cases)) return "segment mismatch";
    for (unsigned variant = 0; variant < std::size(targets); ++variant) {
        const void* entries[] = {track_entry(variant, false), track_entry(variant, true)};
        if (!entries[0] || !entries[1]) return "missing or duplicate registration";
        for (unsigned i = 0; i < cases; ++i) {
            if (!(i % 64)) f.fill((i / 64) % 4);
            if (variant >= 10 && !(i % 128)) f.fill_curves();
            f.prepare(i);
            f.shared_list = false;
            if (variant < 2 && i % 8 < 5) f.single(i % 8);
            Output initial;
            std::memset(initial.data(), int(next() & 255), sizeof initial);
            Output expected = initial;
            const uint32_t track = i % 256;
            using Leaf = decltype(sample_packed_rotation);
            using UniformLeaf = decltype(sample_uniform_rotation);
            using CurveLeaf = decltype(sample_curve_rotation);
            if (variant < 6 || variant == 10 || variant == 11)
                f.dispatch(variant, expected.data() + 1);
            else if (variant < 8)
                game_function<Leaf>(targets[variant])(&f.packed, track, &f.frames_at, expected.data() + 1);
            else if (variant < 10)
                game_function<UniformLeaf>(targets[variant])(&f.uniform, track, &f.frames_at, expected.data() + 1);
            else
                game_function<CurveLeaf>(targets[variant])(&f.curve, track, &f.frames_at, expected.data() + 1);
            for (unsigned k = 0; k < 2; ++k) {
                Output actual = initial;
                auto* fn = const_cast<void*>(entries[k]);
                const auto* a = f.list(0);
                const auto* b = f.list(1);
                const auto* c = f.list(2);
                auto* out = actual.data() + 1;
                switch (variant) {
                case 0: reinterpret_cast<decltype(sample_pose_ranges)*>(fn)(&f.clip, &f.frames_at, f.ranges, out); break;
                case 1: reinterpret_cast<decltype(sample_pose_lists)*>(fn)(&f.clip, &f.frames_at, a, b, c, out); break;
                case 2: reinterpret_cast<decltype(sample_packed_ranges)*>(fn)(&f.packed, &f.frames_at, f.ranges, out); break;
                case 3: reinterpret_cast<decltype(sample_packed_lists)*>(fn)(&f.packed, &f.frames_at, a, b, c, out); break;
                case 4: reinterpret_cast<decltype(sample_uniform_ranges)*>(fn)(&f.uniform, &f.frames_at, f.ranges, out); break;
                case 5: reinterpret_cast<decltype(sample_uniform_lists)*>(fn)(&f.uniform, &f.frames_at, a, b, c, out); break;
                case 6: case 7: reinterpret_cast<Leaf*>(fn)(&f.packed, track, &f.frames_at, out); break;
                case 8: case 9: reinterpret_cast<UniformLeaf*>(fn)(&f.uniform, track, &f.frames_at, out); break;
                case 10: reinterpret_cast<decltype(sample_curve_ranges)*>(fn)(&f.curve, &f.frames_at, f.ranges, out); break;
                case 11: reinterpret_cast<decltype(sample_curve_lists)*>(fn)(&f.curve, &f.frames_at, a, b, c, out); break;
                default: reinterpret_cast<CurveLeaf*>(fn)(&f.curve, track, &f.frames_at, out); break;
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

// End a signed key, a duration and the last tangent byte against separate
// protected pages. Test both channels that read triples and the scalar channel.
extern "C" bool check_curve_boundary(int16_t* words_end, uint8_t* durations_end, uint8_t* tangents_end) {
    CurveClip clip{};
    clip.format = 1;
    int16_t ref;
    float span = 1.25f, offset = -0.5f;
    clip.spans_at = intptr_t(&span) - intptr_t(&clip.spans_at) - 16;
    clip.offsets_at = intptr_t(&offset) - intptr_t(&clip.offsets_at) - 16;
    clip.indices_at = intptr_t(&ref) - intptr_t(&clip.indices_at) - 16;
    clip.durations_at = intptr_t(durations_end - 1) - intptr_t(&clip.durations_at) - 16;
    durations_end[-1] = 1;
    SampleFrames f{};
    f.frame = 0.375f;
    f.second = 1;
    f.weight = _mm_set1_ps(f.frame);
    f.complement = _mm_set1_ps(1.0f - f.frame);
    for (unsigned target : {12u, 13u, 14u}) {
        int width = target == 12 ? 1 : 3;
        int slopes = target == 13 ? 4 : width;
        int16_t* values = words_end - 2*width;
        for (int j = 0; j < 2*width; ++j) values[j] = int16_t(8111*j - 16017);
        for (int j = 0; j < slopes; ++j) tangents_end[j - slopes] = uint8_t(j*67);
        const CurveHeader header{0, 0, 1};
        std::memcpy(values - 3, &header, sizeof header);
        clip.curves_at = intptr_t(values - 3) - intptr_t(&clip.curves_at) - 16;
        clip.dense_at = intptr_t(values) - intptr_t(&clip.dense_at) - 16;
        clip.tangents_at = intptr_t(tangents_end - slopes) - intptr_t(&clip.tangents_at) - 16;
        using Fn = decltype(sample_curve_rotation);
        for (int encoding : {-1, 1}) {
            ref = int16_t(encoding);
            Transform expected{};
            game_function<Fn>(targets[target])(&clip, 0, &f, &expected);
            for (bool enhanced : {false, true}) {
                auto* fn = reinterpret_cast<Fn*>(const_cast<void*>(track_entry(target, enhanced)));
                Transform actual{};
                fn(&clip, 0, &f, &actual);
                if (std::memcmp(&actual, &expected, sizeof actual)) return false;
            }
        }
    }
    return true;
}

static uint64_t thread_time_ns() {
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return uint64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
}

extern "C" uint64_t time_tracks(unsigned variant, unsigned count, bool only_rotation, unsigned repeats, Transform* out, unsigned encoding) {
    state = 523689;
    Fixture f;
    f.fill(0);
    if (variant >= 10) f.fill_curves(encoding);
    f.prepare(0, count, only_rotation);
    f.shared_list = variant == 1 && count == 1 && !only_rotation;
    std::memset(out, 0xa5, sizeof(Output));
    f.dispatch(variant, out + 1);
    const auto start = thread_time_ns();
    for (unsigned i = 0; i < repeats; ++i) f.dispatch(variant, out + 1);

    return thread_time_ns() - start;
}
