// The probe for verify_vorbis.py: the originals, src/ and enhanced/ on the same blocks. Every output is compared bit for bit, with
// the memory around it.
#include "external_libraries/wwise/vorbis.h"

#include <sys/mman.h>
#include <xmmintrin.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

using namespace d1::wwise::vorbis;
namespace d1::wwise::vorbis {
D1_GAME_ABI int32_t floor_apply_enhanced(const Decoder*, const Floor*, const int32_t*, float*);
D1_GAME_ABI void mdct_backward_enhanced(int32_t, float*);
D1_GAME_ABI void mdct_keep_right_enhanced(int32_t, const float*, float*);
D1_GAME_ABI void mdct_unroll_lap_enhanced(int32_t, int32_t, int32_t, int32_t, const float*, const float*, const float*, const float*,
                                          int16_t*, int32_t, int32_t, int32_t);
D1_GAME_ABI uint32_t book_entry_enhanced(const Codebook*, Bits*);
D1_GAME_ABI void book_add_enhanced(const Codebook*, int32_t*, Bits*, int32_t, int32_t);
D1_GAME_ABI void book_add_stereo_enhanced(const Codebook*, int32_t* const*, int64_t, Bits*, int32_t, int32_t);
}  // namespace d1::wwise::vorbis

namespace {
uint64_t g_seed;
uint32_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, uint32_t(g_seed >> 33); }
int below(int n) { return int(next() % uint32_t(n)); }

std::string g_report;
uint64_t fail(uint64_t c, const char* f, ...) {
    char b[400];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    return g_report = b, c + 1;
}

constexpr int kMost = 4096 + 64;
alignas(64) float g_in[kMost], g_right[kMost], g_window[2][kMost];
alignas(64) uint32_t g_out[3][kMost * 5];

// Every second case has the console's floating-point mode, which takes denormals for zero; the others don't.
struct Mode {
    unsigned before = _mm_getcsr();
    explicit Mode(uint64_t c) { _mm_setcsr(c & 1 ? 0x9fc0 : 0x1f80); }
    ~Mode() { _mm_setcsr(before); }
};

// A line of a block: silence, what a floor makes of small integers, a loud one, a tiny one, or any finite float.
float line(int kind) {
    switch (kind) {
    case 0: return below(8) ? 0.f : float(below(41) - 20) * 100.f;
    case 1: return float(below(2001) - 1000) * (float(below(1 << 20)) / float(1 << 12));
    case 2: return float(below(1 << 30) - (1 << 29)) * float(below(1 << 20));
    case 3: return float(below(2001) - 1000) * 0x1p-140f;
    default: {
        const uint32_t bits = next() ^ next() << 16;
        const uint32_t exponent = bits >> 23 & 0xff;
        const uint32_t b = exponent > 200 ? bits & ~(0x40u << 23) : bits;
        float f;
        return std::memcpy(&f, &b, 4), f;
    }
    }
}
void lines(float* x, int n) {
    const int kind = below(5);
    for (int i = 0; i < n; ++i) x[i] = line(kind);
}

// A codebook with a random tree of `leaves` entries, in any of the five forms a tree has.
struct Book {
    Codebook book;
    uint32_t tree[4096];
    uint16_t values[4096];
    int words, deepest;

    void put(int at, uint32_t v) {
        if (book.node_bytes == 1) reinterpret_cast<uint8_t*>(tree)[at] = uint8_t(v);
        else if (book.node_bytes == 2) reinterpret_cast<uint16_t*>(tree)[at] = uint16_t(v);
        else tree[at] = v;
    }
    int node(int leaves, int depth) {
        const int one = depth > 20 || below(3) ? leaves / 2 : 1 + below(leaves - 1), two = leaves - one;
        const bool twice = book.leaf_words == 2;
        const int bits = book.node_bytes * 8, at = words;
        words += twice ? 2 + (one == 1) + (two == 1) : 2;
        deepest = std::max(deepest, depth);
        int spare = at + 2;
        for (int child = 0; child < 2; ++child) {
            if (const int n = child ? two : one; n > 1) {
                const int to = node(n, depth + 1);
                put(at + child, uint32_t(twice ? to : to / 2));
            } else if (const uint32_t entry = next(); twice) {
                put(at + child, (entry >> bits & ((1u << (bits - 1)) - 1)) | 1u << (bits - 1));
                put(spare++, entry);
            } else {
                put(at + child, entry | 1u << (bits - 1));
            }
        }
        return at;
    }
    void make(int form, int most) {
        std::memset(this, 0, sizeof *this);
        book.node_bytes = form < 2 ? 1 : form < 4 ? 2 : 4;
        book.leaf_words = form < 4 ? 1 + form % 2 : 1;
        book.dim = below(20) ? 1 + below(8) : 0;
        words = deepest = 0;
        node(2 + below(std::min(most, form == 0 ? 126 : form == 1 ? 40 : 600)), 1);
        book.longest = below(10) ? deepest : below(deepest + 1);
        book.kind = 1 + below(2);
        book.q_bits = 1 + below(book.kind == 1 ? 8 : 16), book.q_pack = 1 + below(8);
        book.q_min = -int32_t(next() >> below(20)), book.q_delta = int32_t(next() >> below(30));
        book.q_min_point = below(40) - 20, book.q_delta_point = below(40) - 20;
        for (auto& v : values) v = uint16_t(next());
        book.tree = tree, book.values = values;
    }
} g_book;

template <class T>
D1_GAME_ABI void clear(T* p, int, uint64_t n) { std::memset(p, 0, n); }
}  // namespace

extern "C" {
const char* probe_report() { return g_report.c_str(); }
uint64_t probe_memset() { return reinterpret_cast<uint64_t>(&clear<void>); }

uint64_t probe_mdct(uint64_t original, uint64_t seed, uint64_t cases) {
    using F = D1_GAME_ABI void(int32_t, float*);
    F* const all[3] = {reinterpret_cast<F*>(original), mdct_backward, mdct_backward_enhanced};
    g_seed = seed;
    for (uint64_t c = 0; c < cases; ++c) {
        const int n = 64 << c % 7, offset = 16 + below(16);  // (the buffer needn't be aligned)
        lines(g_in, n / 2);
        for (int v = 0; v < 3; ++v) {
            std::memset(g_out[v], 0xa5, (n / 2 + 64) * 4);
            std::memcpy(g_out[v] + offset, g_in, n / 2 * 4);
            const Mode mode(c / 7);
            all[v](n, reinterpret_cast<float*>(g_out[v]) + offset);
            for (int i = 0; v && i < n / 2 + 64; ++i)
                if (g_out[v][i] != g_out[0][i])
                    return fail(c, "%s, n %d, value %d: %08x, the original %08x", v == 1 ? "src" : "enhanced", n, i - offset, g_out[v][i], g_out[0][i]);
        }
    }
    return 0;
}

uint64_t probe_keep(uint64_t original, uint64_t seed, uint64_t cases) {
    using F = D1_GAME_ABI void(int32_t, const float*, float*);
    F* const all[3] = {reinterpret_cast<F*>(original), mdct_keep_right, mdct_keep_right_enhanced};
    g_seed = seed;
    for (uint64_t c = 0; c < cases; ++c) {
        const int n = c % 4 ? 64 << below(8) : below(512);
        for (int i = 0; i < n / 2; ++i) g_in[i] = line(4);
        for (int v = 0; v < 3; ++v) {
            std::memset(g_out[v], 0xa5, (n / 4 + 32) * 4);
            all[v](n, g_in, reinterpret_cast<float*>(g_out[v]) + 16);
            if (std::memcmp(g_out[v], g_out[0], (n / 4 + 32) * 4)) return fail(c, "%d, n %d", v, n);
        }
    }
    return 0;
}

uint64_t probe_lap(uint64_t original, uint64_t seed, uint64_t cases) {
    using F = D1_GAME_ABI void(int32_t, int32_t, int32_t, int32_t, const float*, const float*, const float*, const float*, int16_t*,
                               int32_t, int32_t, int32_t);
    F* const all[3] = {reinterpret_cast<F*>(original), mdct_unroll_lap, mdct_unroll_lap_enhanced};
    // the game's windows (00f2e0f0), of 256 to 4096 samples
    const uint64_t windows[5] = {0x018fda00, 0x018fdc00, 0x018fe000, 0x018fe800, 0x018ff800};
    g_seed = seed;
    for (uint64_t c = 0; c < cases; ++c) {
        const int a = below(5), b = a + below(5 - a), n[2] = {256 << a, 256 << b};
        const int last = below(2), now = below(2), step = c % 3 ? 1 + below(2) : 1 + below(8);
        const int total = n[last] / 4 + n[now] / 4;
        // all of it, a frame of it, or any part
        int from = 0, to = total;
        if (c % 4 == 1) from = below(total / 256 + 1) * 256, to = std::min(total, from + 256);
        if (c % 4 >= 2) from = below(total + 1), to = from + below(total - from + 1);
        lines(g_in, n[1] / 2);
        lines(g_right, n[1] / 4);
        const bool odd = c % 7 == 0;  // any window at all
        for (int w = 0; w < 2; ++w) {
            if (odd) lines(g_window[w], n[w] / 2);
            else std::memcpy(g_window[w], &d1::image_global<float>(windows[w ? b : a]), n[w] / 2 * 4);
        }
        const size_t words = size_t((to - from) * step + 64);
        for (int v = 0; v < 3; ++v) {
            std::memset(g_out[v], 0xa5, words * 2);
            const Mode mode(c / 4);
            all[v](n[0], n[1], last, now, g_in, g_right, g_window[0], g_window[1], reinterpret_cast<int16_t*>(g_out[v]) + 32, step, from, to);
            if (std::memcmp(g_out[v], g_out[0], words * 2))
                return fail(c, "%s: sizes %d %d, long %d %d, step %d, %d to %d", v == 1 ? "src" : "enhanced", n[0], n[1], last, now, step, from, to);
        }
    }
    return 0;
}

uint64_t probe_floor(uint64_t original, uint64_t seed, uint64_t cases) {
    using F = D1_GAME_ABI int32_t(const Decoder*, const Floor*, const int32_t*, float*);
    F* const all[3] = {reinterpret_cast<F*>(original), floor_apply, floor_apply_enhanced};
    static uint8_t used[4097];
    g_seed = seed;
    for (uint64_t c = 0; c < cases; ++c) {
        const int n2 = 32 << below(7);
        const Setup setup = {{n2 * 2, 128}};
        Decoder decoder{};
        decoder.setup = &setup;
        // points at both ends and at any place between, their heights within the table's 256 levels
        uint16_t at[65] = {0, uint16_t(n2)};
        int8_t ascending[65];
        int32_t heights[65];
        Floor floor{};
        floor.post_at = at, floor.ascending = ascending;
        floor.posts = c % 50 ? 2 + below(std::min(63, n2 / 2)) : 1;
        floor.mult = 1 + below(4);
        std::memset(used, 0, sizeof used), used[0] = used[n2] = 1;
        for (int i = 2; i < floor.posts; ++i) {
            do at[i] = uint16_t(1 + below(c % 3 ? n2 - 1 : std::min(n2 - 1, 100)));
            while (used[at[i]]);
            used[at[i]] = 1;
        }
        for (int i = 0; i < floor.posts; ++i) ascending[i] = int8_t(i);
        std::sort(ascending, ascending + floor.posts, [&](int8_t p, int8_t q) { return at[p] < at[q]; });
        const int steep = 1 + below(256 / floor.mult);
        for (int i = 0; i < floor.posts; ++i) heights[i] = below(steep) | (i > 1 && below(3) == 0 ? 0x8000 : 0);
        for (int i = 0; i < n2; ++i) reinterpret_cast<int32_t*>(g_in)[i] = c % 5 ? below(201) - 100 : int32_t(next() << 1);
        int32_t result[3];
        for (int v = 0; v < 3; ++v) {
            std::memset(g_out[v], 0xa5, (n2 + 32) * 4);
            std::memcpy(g_out[v] + 16, g_in, n2 * 4);
            const Mode mode(c);
            result[v] = all[v](&decoder, &floor, c % 17 ? heights : nullptr, reinterpret_cast<float*>(g_out[v]) + 16);
            if (result[v] != result[0] || std::memcmp(g_out[v], g_out[0], (n2 + 32) * 4))
                return fail(c, "%s: %d lines, %d points, %d times", v == 1 ? "src" : "enhanced", n2, floor.posts, floor.mult);
        }
    }
    return 0;
}

// The book's four functions; the packet ends at the end of a page every now and then, and the memory after it can't be read.
uint64_t probe_book(uint64_t image, uint64_t seed, uint64_t cases) {
    using Entry = D1_GAME_ABI uint32_t(const Codebook*, Bits*);
    using Values = D1_GAME_ABI void(const Codebook*, Bits*, int32_t*, int32_t);
    using Add = D1_GAME_ABI void(const Codebook*, int32_t*, Bits*, int32_t, int32_t);
    using Stereo = D1_GAME_ABI void(const Codebook*, int32_t* const*, int64_t, Bits*, int32_t, int32_t);
    Entry* const entry[3] = {reinterpret_cast<Entry*>(image + 0xf329e0), book_entry, book_entry_enhanced};
    Values* const values[2] = {reinterpret_cast<Values*>(image + 0xf32bd0), book_values};
    Add* const add[3] = {reinterpret_cast<Add*>(image + 0xf32d00), book_add, book_add_enhanced};
    Stereo* const stereo[3] = {reinterpret_cast<Stereo*>(image + 0xf32db0), book_add_stereo, book_add_stereo_enhanced};
    constexpr size_t kPacket = 8192;
    auto* const packet = static_cast<uint8_t*>(mmap(nullptr, kPacket * 2, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    mprotect(packet + kPacket, kPacket, PROT_NONE);
    g_seed = seed;
    uint64_t bad = 0;
    for (uint64_t c = 0; c < cases && !bad; ++c) {
        g_book.make(int(c % 5), c % 2 ? 40 : 600);
        for (size_t i = 0; i < kPacket; ++i) packet[i] = uint8_t(next());
        const int what = below(4), n = below(20) ? 1 + below(64) : 0, point = below(8) ? -8 : below(40) - 20, first = below(16);
        for (int i = 0; i < 512; ++i) g_in[i] = line(4);
        Bits start{};
        start.bit = below(8), start.at = packet + 1000 + below(2000), start.left = below(5000);
        Bits after[3];
        for (int v = 0; v < (what == 1 ? 2 : 3); ++v) {
            std::memcpy(g_out[v], g_in, 2048);
            auto* out = reinterpret_cast<int32_t*>(g_out[v]);
            int32_t* const both[2] = {out + 16, out + 256};
            const auto run = [&](Bits& b) {
                if (what == 0) out[0] = int32_t(entry[v](&g_book.book, &b));
                if (what == 1) values[v](&g_book.book, &b, out + 16, point);
                if (what == 2) add[v](&g_book.book, out + 16, &b, n, point);
                if (what == 3) stereo[v](&g_book.book, both, first, &b, n, point);
            };
            if (v == 0 && c % 3 == 0) {
                // so far that what it reads ends where the page does
                Bits b = start;
                run(b);
                const ptrdiff_t bytes = b.at - start.at + (b.bit + g_book.book.longest + 7) / 8;
                start.at = static_cast<uint8_t*>(std::memmove(packet + kPacket - bytes, start.at, size_t(bytes)));
                std::memcpy(g_out[v], g_in, 2048);
            }
            after[v] = start;
            run(after[v]);
            if (after[v].bit != after[0].bit || after[v].at != after[0].at || after[v].left != after[0].left ||
                std::memcmp(g_out[v], g_out[0], 2048)) {
                bad = fail(c, "%s, function %d: form %d, %d values, %d bits at most, n %d, first %d", v == 1 ? "src" : "enhanced", what,
                           int(c % 5), g_book.book.dim, g_book.book.longest, n, first);
                break;
            }
        }
    }
    munmap(packet, kPacket * 2);
    return bad;
}
}
