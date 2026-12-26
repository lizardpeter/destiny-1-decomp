// Wwise's Vorbis decoder, the floating-point part (include/external_libraries/wwise/vorbis.h). Verified by
// tests/replay/verify_vorbis.py.
#include "external_libraries/wwise/vorbis.h"

namespace d1::wwise::vorbis {
namespace {
const float* table(uint64_t va) { return &image_global<const float>(va); }

// The first turn, by the twiddles from the start of the table up and back down.
void presymmetry(float* x, int n2, int step) {
    const float* t = table(kSinCos);
    float* a = x + n2 - 3;
    do {
        const float r0 = a[0], r2 = a[2];
        a[0] = r0 * t[0] + r2 * t[1];
        a[2] = r2 * t[0] - r0 * t[1];
        t += step, a -= 4;
    } while (a >= x + n2 / 2);
    do {
        const float r0 = a[0], r2 = a[2];
        a[0] = r0 * t[1] + r2 * t[0];
        a[2] = r2 * t[1] - r0 * t[0];
        t -= step, a -= 4;
    } while (a >= x);
    a = x + n2 - 4;
    t = table(kSinCos);
    float* b = x;
    do {
        const float r0 = a[0], r2 = a[2], s0 = b[0], s2 = b[2];
        a[0] = s2 * t[1] - s0 * t[0];
        a[2] = s0 * t[1] + s2 * t[0];
        t += step;
        b[0] = r2 * t[0] - r0 * t[1];
        b[2] = r0 * t[0] + r2 * t[1];
        a -= 4, b += 4;
    } while (a >= x + n2 / 2);
}

void butterfly_generic(float* x, int points, int step) {
    const float* const first = table(kSinCos);
    const float* t = first;
    float *a = x + points - 4, *b = x + points / 2 - 4;
    do {
        const float d0 = a[0] - a[1], d1 = a[3] - a[2], e0 = b[1] - b[0], e1 = b[3] - b[2];
        a[0] += a[1];
        a[2] += a[3];
        a[1] = b[1] + b[0];
        a[3] = b[3] + b[2];
        b[0] = d1 * t[0] + d0 * t[1];
        b[2] = d0 * t[0] - d1 * t[1];
        b[1] = e0 * t[0] + e1 * t[1];
        b[3] = e1 * t[0] - e0 * t[1];
        t += step, a -= 4, b -= 4;
    } while (t < first + kSinCosFloats);
    do {
        const float d0 = a[0] - a[1], d1 = a[2] - a[3], e0 = b[0] - b[1], e1 = b[3] - b[2];
        a[0] += a[1];
        a[2] += a[3];
        a[1] = b[1] + b[0];
        a[3] = b[3] + b[2];
        b[0] = d0 * t[0] - d1 * t[1];
        b[2] = d1 * t[0] + d0 * t[1];
        b[1] = e1 * t[0] - e0 * t[1];
        b[3] = e0 * t[0] + e1 * t[1];
        t -= step, a -= 4, b -= 4;
    } while (t > first);
}

constexpr float kCos1 = 0x1.d906bcp-1f, kCos2 = 0x1.6a09e6p-1f, kCos3 = 0x1.87de2ap-2f;  // of 1/16, 2/16 and 3/16 of a turn

// The last four stages of 16 values, given as the sums and differences of their pairs.
void butterfly_16(float* x, const float (&s)[8], const float (&d)[8]) {
    {
        const float a = d[1] - d[0], c = d[0] + d[1], e = d[4] - d[5], b = d[4] + d[5];
        const float w = d[6] - d[3], z = d[3] + d[6], m = d[7] - d[2], n = d[2] + d[7];
        const float t0 = (b - a) * kCos2, t1 = (e - c) * kCos2, t2 = (e + c) * kCos2, t3 = (b + a) * kCos2;
        x[0] = w + t0;
        x[1] = m - t1;
        x[2] = w - t0;
        x[3] = m + t1;
        x[4] = z - t2;
        x[5] = n - t3;
        x[6] = z + t2;
        x[7] = n + t3;
    }
    const float a = s[4] - s[0], b = s[5] - s[1], c = s[6] - s[2], e = s[7] - s[3];
    x[8] = c + b;
    x[9] = e - a;
    x[10] = c - b;
    x[11] = e + a;
    const float f = s[4] + s[0], g = s[5] + s[1], h = s[6] + s[2], k = s[7] + s[3];
    x[12] = h - f;
    x[13] = k - g;
    x[14] = h + f;
    x[15] = k + g;
}

void butterfly_32(float* x) {
    float s[8], d[8];
    float* y = x + 16;
    float a = y[0] - y[1], b = y[2] - y[3], e = x[1] - x[0], f = x[3] - x[2];
    y[0] += y[1];
    y[2] += y[3];
    y[1] = x[1] + x[0];
    y[3] = x[3] + x[2];
    x[0] = a * kCos3 - b * kCos1;
    x[1] = e * kCos1 + f * kCos3;
    x[2] = a * kCos1 + b * kCos3;
    x[3] = f * kCos1 - e * kCos3;

    a = y[4] - y[5], b = y[6] - y[7], e = x[5] - x[4], f = x[7] - x[6];
    y[4] += y[5];
    y[6] += y[7];
    y[5] = x[5] + x[4];
    y[7] = x[7] + x[6];
    x[4] = (a - b) * kCos2;
    x[5] = (e + f) * kCos2;
    // (the other two are multiplied only after their sum and difference)
    s[3] = ((a + b) + (f - e)) * kCos2;
    d[3] = ((f - e) - (a + b)) * kCos2;

    a = y[8] - y[9], b = y[10] - y[11], e = x[9] - x[8], f = x[11] - x[10];
    y[8] += y[9];
    y[10] += y[11];
    y[9] = x[9] + x[8];
    y[11] = x[11] + x[10];
    x[8] = a * kCos1 - b * kCos3;
    x[9] = e * kCos3 + f * kCos1;
    x[10] = a * kCos3 + b * kCos1;
    x[11] = f * kCos3 - e * kCos1;

    a = y[12] - y[13], b = y[14] - y[15], e = x[12] - x[13], f = x[15] - x[14];
    y[12] += y[13];
    y[14] += y[15];
    y[13] = x[12] + x[13];
    y[15] = x[15] + x[14];
    s[6] = a + f, d[6] = a - f;
    s[7] = b + e, d[7] = b - e;

    s[0] = x[1] + x[0], d[0] = x[1] - x[0];
    s[1] = x[3] + x[2], d[1] = x[3] - x[2];
    s[2] = x[4] + x[5], d[2] = x[4] - x[5];
    s[4] = x[8] + x[9], d[4] = x[8] - x[9];
    s[5] = x[10] + x[11], d[5] = x[10] - x[11];
    butterfly_16(x, s, d);

    s[0] = y[1] + y[0], d[0] = y[1] - y[0];
    s[1] = y[3] + y[2], d[1] = y[3] - y[2];
    s[2] = y[4] + y[5], d[2] = y[4] - y[5];
    s[3] = y[7] + y[6], d[3] = y[7] - y[6];
    s[4] = y[8] + y[9], d[4] = y[8] - y[9];
    s[5] = y[10] + y[11], d[5] = y[10] - y[11];
    s[6] = y[12] + y[13], d[6] = y[12] - y[13];
    s[7] = y[14] + y[15], d[7] = y[14] - y[15];
    butterfly_16(y, s, d);
}

int reversed_12(int i) {
    const uint8_t* nibble = &image_global<const uint8_t>(kReversedNibble);
    return nibble[i >> 8] | nibble[i >> 4 & 15] << 4 | nibble[i & 15] << 8;
}

void swap_pair(float* a, float* b) {
    const float t0 = a[0], t1 = a[1];
    a[0] = b[0], a[1] = b[1];
    b[0] = t0, b[1] = t1;
}

void bit_reverse(float* x, int n, int shift) {
    int i = 0;
    float* a = x + n / 2 - 2;
    do {
        const int r = reversed_12(i) >> shift;
        i += 2;
        swap_pair(x + r, a);
        if (a - 2 > x + (r | n / 4)) swap_pair(x + (r | n / 4), a - 2);
        a -= 4;
    } while (i < n / 8);
    do {
        float* b = x + (reversed_12(i) >> shift);
        i += 2;
        if (a > b) swap_pair(b, a);
        a -= 4;
    } while (a + 2 > x);
}

// The two halves of a real transform out of a complex one.
void untangle(float* x, int n2, int step) {
    const float* const first = step < 4 ? table(kSinCosBetween) : table(kSinCos) + step / 2;
    const float* t = first;
    float *a = x, *b = x + n2 - 2;
    do {
        const float d = b[1] - a[1], s = a[0] + b[0], e = a[0] - b[0], u = b[1] + a[1];
        const float p = s * t[1] + d * t[0], q = d * t[1] - s * t[0];
        a[0] = (u + p) * 0.5f;
        a[1] = (e + q) * 0.5f;
        b[0] = (u - p) * 0.5f;
        b[1] = (q - e) * 0.5f;
        t += step, a += 2, b -= 2;
    } while (t < first + kSinCosFloats);
    do {
        t -= step;
        const float d = b[1] - a[1], s = a[0] + b[0], e = a[0] - b[0], u = b[1] + a[1];
        const float q = d * t[0] - s * t[1], p = s * t[0] + d * t[1];
        a[0] = (u + p) * 0.5f;
        a[1] = (e + q) * 0.5f;
        b[0] = (u - p) * 0.5f;
        b[1] = (q - e) * 0.5f;
        a += 2, b -= 2;
    } while (a < b);
}

void turn(float* x, float t0, float t1) {
    const float x0 = x[0], x1 = x[1];
    x[0] = x0 * t0 - t1 * x1;
    x[1] = t0 * -x1 - x0 * t1;
}

// The last turn. A block of 4096 has more pairs than the tables: every second one's twiddle is halfway between two.
void last_turn(float* x, int n2, int step) {
    float* const end = x + n2;
    if (step / 4 >= 2) {
        const float* t = step / 4 < 4 ? table(kSinCosBetween) : table(kSinCos) + step / 8;
        do {
            turn(x, t[0], t[1]);
            t += step / 4, x += 2;
        } while (x < end);
        return;
    }
    // (B0284: a block of 8192 reads past both tables)
    const float *t = table(kSinCosBetween), *v = table(kSinCos);
    float v0 = 0, v1 = 0.5f;
    do {
        turn(x, v0 + t[0] * 0.5f, v1 + t[1] * 0.5f);
        turn(x + 2, (t[0] + v[2]) * 0.5f, (t[1] + v[3]) * 0.5f);
        v0 = v[2] * 0.5f, v1 = v[3] * 0.5f;
        t += 2, v += 2, x += 4;
    } while (x < end);
}

int16_t to_sample(float v) {
    int i;
    // (as the instruction has it: out of range is the lowest integer, which C++ leaves undefined)
    __asm__("cvttss2si %1, %0" : "=r"(i) : "x"(v));
    return int16_t(i > 0x7fff ? 0x7fff : i < -0x8000 ? -0x8000 : i);
}
constexpr float kToSample = 0x1p-9f;
int lesser(int a, int b) { return a < b ? a : b; }
}  // namespace

D1_GAME_ABI int32_t floor_apply(const Decoder* decoder, const Floor* floor, const int32_t* heights, float* lines) {
    if (!heights) {
        const int32_t n = decoder->setup->block_samples[decoder->long_block] / 2;
        game_function<D1_GAME_ABI void*(void*, int, uint64_t)>(0x012aa980)(lines, 0, uint32_t(n * 4));
        return 0;
    }
    const float* level = table(kFloorLevels);
    // (a line holds an integer before and a float after, in the same place)
    const auto apply = [&](int i, int y) { lines[i] = float(reinterpret_cast<const int32_t*>(lines)[i]) * level[y]; };
    int x0 = 0, y0 = floor->posts > 1 ? heights[0] * floor->mult : 0;
    for (int p = 1; p < floor->posts; ++p) {
        const int at = floor->ascending[p];
        int y1 = heights[at];
        if ((y1 & 0x7fff) != y1) continue;  // a point that isn't used
        y1 *= floor->mult;
        const int x1 = floor->post_at[at];
        // Bresenham's line, the end left out
        const int dx = x1 - x0, dy = y1 - y0;
        const int base = dy / dx, sign = dy >> 31 | 1;
        const int rest = (dy < 0 ? -dy : dy) - (base * dx < 0 ? -(base * dx) : base * dx);
        apply(x0, y0);
        int y = y0, error = 0;
        for (int x = x0 + 1; x < x1; ++x) {
            error += rest;
            y += base;
            if (error >= dx) error -= dx, y += sign;
            apply(x, y);
        }
        x0 = x1, y0 = y1;
    }
    return 1;
}
D1_FAITHFUL(00f30690, floor_apply);

D1_GAME_ABI void mdct_backward(int32_t n, float* x) {
    int stages = 1;
    while (!(n >> (stages + 3) & 1)) ++stages;
    const int shift = 10 - stages, step = 2 << shift, n2 = n / 2;
    presymmetry(x, n2, step);
    for (int i = 0; i < stages - 3; ++i)
        for (int j = 0; j < 1 << i; ++j) butterfly_generic(x + (n2 >> i) * j, n2 >> i, 4 << (i + shift));
    for (int j = 0; j < n2; j += 32) butterfly_32(x + j);
    bit_reverse(x, n, shift);
    untangle(x, n2, step);
    last_turn(x, n2, step);
}
D1_FAITHFUL(00f30870, mdct_backward);

D1_GAME_ABI void mdct_keep_right(int32_t n, const float* in, float* right) {
    for (int i = 0; i < n >> 2; ++i) right[i] = in[2 * i + 1];
}
D1_FAITHFUL(00f318c0, mdct_keep_right);

D1_GAME_ABI void mdct_unroll_lap(int32_t n0, int32_t n1, int32_t last_long, int32_t now_long, const float* in, const float* right,
                                 const float* window0, const float* window1, int16_t* out, int32_t step, int32_t start, int32_t end) {
    const bool both = last_long && now_long;
    const float* l = in + ((both ? n1 : n0) >> 1);
    const float* r = right + ((last_long ? n1 : n0) >> 2);
    const float* w_right = both ? window1 + (n1 >> 1) : window0 + (n0 >> 1);
    const float* w_left = both ? window1 : window0;
    const int longer = (n1 >> 2) - (n0 >> 2);
    const int half = (both ? n1 : n0) >> 2;
    const auto put = [&](float v) { *out = to_sample(v), out += step; };

    // what a long block leaves alone before a short one
    if (last_long && !now_long && longer) {
        const int to = lesser(end, longer), from = lesser(start, longer);
        const float* const last = r - to;
        r -= from, start -= from, end -= to;
        while (r > last) put(*--r * kToSample);
    }
    // the overlap's first half
    int to = lesser(end, half), from = lesser(start, half);
    const float* last = r - to;
    r -= from, l -= from * 2, w_right -= from, w_left += from, start -= from, end -= to;
    while (r > last) {
        l -= 2;
        const float a = *--r * *--w_right, b = *l * *w_left++;
        put((a + b) * kToSample);
    }
    // its second, back over the same values
    to = lesser(end, half), from = lesser(start, half);
    last = r + to;
    r += from, l += from * 2, w_right -= from, w_left += from, start -= from, end -= to;
    while (r < last) {
        const float a = *r++ * *--w_right, b = *l * *w_left++;
        put((a - b) * kToSample);
        l += 2;
    }
    // what a long block after a short one has to itself
    if (!last_long && now_long && longer) {
        const float* const stop = l + lesser(end, longer) * 2;
        l += lesser(start, longer) * 2;
        for (; l < stop; l += 2) put(*l * -kToSample);
    }
}
D1_FAITHFUL(00f318f0, mdct_unroll_lap);

namespace {
// A leaf as large as a node, marked by the highest bit; a node is where its two children are, in pairs.
template <class T>
uint32_t walk(const T* tree, int64_t ahead, int longest, int& used) {
    constexpr T kLeaf = T(T(1) << (sizeof(T) * 8 - 1));
    T at = 0;
    for (used = 0; used < longest; ++used, ahead >>= 1) {
        at = tree[at * 2u + (ahead & 1)];
        if (at & kLeaf) break;
    }
    return at & T(~kLeaf);
}
// A leaf of two words: the lower one after the pair, and after the first one's if both children are leaves.
template <class T>
uint32_t walk_long(const T* tree, int64_t ahead, int longest, int& used) {
    constexpr int kBits = sizeof(T) * 8;
    uint32_t at = 0;
    for (used = 0; used < longest; ++used, ahead >>= 1) {
        const uint32_t bit = ahead & 1, before = at, here = at + bit;
        at = tree[here];
        if (at >> (kBits - 1)) {
            at = at << kBits | tree[here + 1 + (!bit || tree[before] >> (kBits - 1))];
            break;
        }
    }
    return at & ((1u << (2 * kBits - 1)) - 1);
}
}  // namespace

D1_GAME_ABI uint32_t book_entry(const Codebook* book, Bits* bits) {
    const int longest = book->longest;
    const int64_t ahead = game_function<D1_GAME_ABI int64_t(Bits*, int32_t)>(0x00f2e470)(bits, longest);  // oggpack_look
    int used;
    uint32_t entry;
    if (book->node_bytes == 1) {
        const uint8_t* tree = static_cast<const uint8_t*>(book->tree);
        entry = book->leaf_words == 1 ? walk(tree, ahead, longest, used) : walk_long(tree, ahead, longest, used);
    } else if (book->node_bytes == 2) {
        const uint16_t* tree = static_cast<const uint16_t*>(book->tree);
        entry = book->leaf_words == 1 ? walk(tree, ahead, longest, used) : walk_long(tree, ahead, longest, used);
    } else {
        entry = walk(static_cast<const uint32_t*>(book->tree), ahead, longest, used);
    }
    game_function<D1_GAME_ABI void(Bits*, int32_t)>(0x00f2e500)(bits, used + 1);  // oggpack_adv
    return entry;
}
D1_FAITHFUL(00f329e0, book_entry);

D1_GAME_ABI void book_values(const Codebook* book, Bits* bits, int32_t* values, int32_t point) {
    uint32_t entry = game_function<D1_GAME_ABI uint32_t(const Codebook*, Bits*)>(0x00f329e0)(book, bits);
    const int count = book->dim > 1 ? book->dim : 1;
    const int width = (book->kind == 1 ? book->q_bits : book->q_pack) & 31;
    const uint32_t mask = (1u << width) - 1;
    for (int i = 0; i < count; ++i, entry >>= width) {
        const uint32_t v = entry & mask;
        if (book->kind == 1) values[i] = int32_t(v);
        else if (book->q_bits < 9) values[i] = static_cast<const uint8_t*>(book->values)[v];
        else values[i] = static_cast<const uint16_t*>(book->values)[v];
    }
    const int shift = point - book->q_delta_point, shift_min = point - book->q_min_point;
    const int32_t least = shift_min > 0 ? book->q_min >> (shift_min & 31) : int32_t(uint32_t(book->q_min) << (-shift_min & 31));
    for (int i = 0; i < count; ++i) {
        const uint32_t v = uint32_t(values[i]) * uint32_t(book->q_delta);
        values[i] = int32_t((shift > 0 ? uint32_t(int32_t(v) >> (shift & 31)) : v << (-shift & 31)) + uint32_t(least));
    }
}
D1_FAITHFUL(00f32bd0, book_values);

D1_GAME_ABI void book_add(const Codebook* book, int32_t* lines, Bits* bits, int32_t n, int32_t point) {
    for (int i = 0; i < n;) {
        int32_t values[8];
        game_function<D1_GAME_ABI void(const Codebook*, Bits*, int32_t*, int32_t)>(0x00f32bd0)(book, bits, values, point);
        const int count = book->dim > 1 ? book->dim : 1;
        for (int k = 0; k < count; ++k) lines[i + k] += values[k];
        i += count;
    }
}
D1_FAITHFUL(00f32d00, book_add);

D1_GAME_ABI void book_add_stereo(const Codebook* book, int32_t* const* lines, int64_t first, Bits* bits, int32_t n, int32_t point) {
    int channel = 0;
    for (int32_t i = int32_t(first); i < first + n;) {
        int32_t values[8];
        game_function<D1_GAME_ABI void(const Codebook*, Bits*, int32_t*, int32_t)>(0x00f32bd0)(book, bits, values, point);
        const int count = book->dim > 1 ? book->dim : 1;
        for (int k = 0; k < count; ++k) {
            lines[channel][i] += values[k];
            i += channel;
            channel ^= 1;
        }
    }
}
D1_FAITHFUL(00f32db0, book_add_stereo);

}  // namespace d1::wwise::vorbis
