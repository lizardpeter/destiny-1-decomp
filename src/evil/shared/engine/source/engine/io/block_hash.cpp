// SHA-1 over a package block (docs/block-hash.md).
#include "engine/io/block_hash.h"

#include <cstring>

namespace d1::engine::io {
namespace {

uint32_t rotate(uint32_t v, int n) { return v << n | v >> (32 - n); }

uint32_t load_be(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, sizeof v);
    return __builtin_bswap32(v);
}

void store_be(uint8_t* p, uint32_t v) {
    v = __builtin_bswap32(v);
    std::memcpy(p, &v, sizeof v);
}

}  // namespace

D1_GAME_ABI void hash_block(const uint8_t* block, uint32_t* state) {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) w[i] = load_be(block + 4 * i);
    for (int i = 16; i < 80; ++i) w[i] = rotate(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
    for (int i = 0; i < 80; ++i) {
        uint32_t f, k;
        if (i < 20) f = ((c ^ d) & b) ^ d, k = 0x5a827999;
        else if (i < 40) f = b ^ c ^ d, k = 0x6ed9eba1;
        else if (i < 60) f = (b & c) | ((b | c) & d), k = 0x8f1bbcdc;
        else f = b ^ c ^ d, k = 0xca62c1d6;
        const uint32_t next = rotate(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rotate(b, 30);
        b = a;
        a = next;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
}
D1_FAITHFUL(00085180, hash_block);

D1_GAME_ABI void hash_data(BlockHash* hash, uint32_t size) {
    const auto compress = game_function<HashBlock>(0x85180);
    const uint8_t* data = hash->data;
    if (!data) return;
    uint32_t state[5];
    std::memcpy(state, kHashInitial, sizeof state);
    uint32_t left = size;
    for (; left >= kHashBlockSize; left -= kHashBlockSize, data += kHashBlockSize) compress(data, state);

    uint8_t last[kHashBlockSize] = {};
    if (left) std::memcpy(last, data, left);
    last[left] = 0x80;
    if (left >= 56) {
        compress(last, state);
        std::memset(last, 0, sizeof last);
    }
    // the length in bits, 64 of them
    store_be(last + 56, size >> 29);
    store_be(last + 60, size << 3);
    compress(last, state);
    for (int i = 0; i < 5; ++i) store_be(hash->digest + 4 * i, state[i]);
}
D1_FAITHFUL(00084fb0, hash_data);

}  // namespace d1::engine::io
