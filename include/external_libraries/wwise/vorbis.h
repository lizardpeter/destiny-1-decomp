// The Vorbis decoder in Wwise: Tremor's low-memory branch (floor1.c, mdct.c, codebook.c) with floats in place of its fixed point.
// The functions' names are Tremor's, as recognised by what they do; the structures hold what these functions read.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::wwise::vorbis {

// Tremor's codec_setup_info: only the block sizes, the short one first.
struct Setup {
    int32_t block_samples[2];
};

// vorbis_dsp_state (made up: `setup`, `long_block`).
struct Decoder {
    uint8_t unknown_00[0x20];
    const Setup* setup;  // +0x20
    uint8_t unknown_28[0xb4 - 0x28];
    int32_t long_block;  // +0xb4 which of the two sizes this block has
};
static_assert(offsetof(Decoder, setup) == 0x20);
static_assert(offsetof(Decoder, long_block) == 0xb4);

// vorbis_info_floor1: a curve of straight lines between `posts` points.
struct Floor {
    uint8_t unknown_00[0x10];
    const uint16_t* post_at;     // +0x10 where each point is
    const int8_t* ascending;     // +0x18 the points in the order of where they are
    uint8_t unknown_20[0x14];
    int32_t posts;               // +0x34
    int32_t mult;                // +0x38 what a point's height is multiplied by
};
static_assert(offsetof(Floor, post_at) == 0x10);
static_assert(offsetof(Floor, posts) == 0x34);

// The bits of a packet (oggpack_buffer).
struct Bits {
    int32_t bit;  // of the byte at `at`
    uint32_t unknown_04;
    const uint8_t* at;
    int32_t left;  // bytes; below 0 once more was read than there is
};
static_assert(offsetof(Bits, left) == 0x10);

// A codebook: the tree that a codeword is followed through, and how its entry becomes `dim` values.
struct Codebook {
    int32_t dim;  // values an entry stands for, 8 at most
    int32_t entries, used_entries;
    int32_t longest;        // +0x0c bits
    const void* tree;       // +0x10
    int32_t node_bytes;     // +0x18 1, 2 or 4
    int32_t leaf_words;     // +0x1c 1: a leaf is as large as a node; 2: twice that
    int32_t kind;           // +0x20 1: an entry's bits are the values; otherwise they are places in `values`
    int32_t q_min, q_min_point, q_delta, q_delta_point;  // +0x24
    int32_t q_bits, q_pack;                              // +0x34
    const void* values;     // +0x40 bytes up to 8 q_bits, else words
};
static_assert(offsetof(Codebook, tree) == 0x10);
static_assert(offsetof(Codebook, kind) == 0x20);
static_assert(offsetof(Codebook, values) == 0x40);

// Tables in the executable.
// 512 (sin, cos) pairs from 0 to a quarter turn's half, 512 more that lie between them, and 256 levels of a floor.
constexpr uint64_t kSinCos = 0x01604290;         // sincos_lookup0; one more pair at the end
constexpr uint64_t kSinCosBetween = 0x016052a0;  // sincos_lookup1
constexpr uint64_t kFloorLevels = 0x01901800;    // FLOOR_fromdB_LOOKUP
constexpr uint64_t kReversedNibble = 0x016b2720; // bitrev
constexpr int kSinCosFloats = 1024;

// The blocks that have a window (00f2e0f0) are 256 to 4096 samples; the transform works from 64.
constexpr int kLongestBlock = 4096;

// 00f30690 floor1_inverse2: a block's `lines` (integers, half a block of them) times the floor's curve, as floats; cleared without
// a curve. Whether there was one.
D1_GAME_ABI int32_t floor_apply(const Decoder* decoder, const Floor* floor, const int32_t* heights, float* lines);
// 00f30870 mdct_backward: the inverse transform of a block of `n` samples, in place in its n/2 floats.
D1_GAME_ABI void mdct_backward(int32_t n, float* x);
// 00f318c0 mdct_shift_right: every second value of a block, kept for the next one to overlap.
D1_GAME_ABI void mdct_keep_right(int32_t n, const float* in, float* right);
// 00f318f0 mdct_unroll_lap: samples `start` to `end` of what a block and the one before make together, as 16 bits, `step` apart.
D1_GAME_ABI void mdct_unroll_lap(int32_t n0, int32_t n1, int32_t last_long, int32_t now_long, const float* in, const float* right,
                                 const float* window0, const float* window1, int16_t* out, int32_t step, int32_t start, int32_t end);


// 00f329e0 decode_packed_entry_number: the next codeword of a packet, followed bit by bit through the book's tree to its entry.
D1_GAME_ABI uint32_t book_entry(const Codebook* book, Bits* bits);
// 00f32bd0 decode_map: the values the next entry stands for, with `point` bits after the point.
D1_GAME_ABI void book_values(const Codebook* book, Bits* bits, int32_t* values, int32_t point);
// 00f32d00 vorbis_book_decodev_add: n values from the book added to `lines`.
D1_GAME_ABI void book_add(const Codebook* book, int32_t* lines, Bits* bits, int32_t n, int32_t point);
// 00f32db0 vorbis_book_decodevv_add: the same, to two channels in turn: n places from `first` on.
D1_GAME_ABI void book_add_stereo(const Codebook* book, int32_t* const* lines, int64_t first, Bits* bits, int32_t n, int32_t point);

}  // namespace d1::wwise::vorbis
