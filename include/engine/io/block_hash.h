// The SHA-1 of a package block as the file async device's hash job takes it, PS4 01.33 (docs/block-hash.md).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::io {

// What the hash job (00080e20) fills in and compares with the package's block table. It lies at +0x18 of the
// file async slot's decompress state.
struct BlockHash {
    const uint8_t* data;  // +0x00: null leaves the digest alone
    uint8_t digest[20];   // +0x08: the five words, most significant byte first
};
static_assert(offsetof(BlockHash, digest) == 0x08);
static_assert(sizeof(BlockHash) == 0x20);

constexpr uint32_t kHashBlockSize = 64;
constexpr uint32_t kHashInitial[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};

// 00085180: one 64-byte block into the state.
using HashBlock = D1_GAME_ABI void(const uint8_t* block, uint32_t* state);
// 00084fb0: the digest of size bytes at hash->data.
using HashData = D1_GAME_ABI void(BlockHash* hash, uint32_t size);

HashBlock hash_block;
HashData hash_data;
HashData hash_data_enhanced;

// The override's two ways through whole blocks. It takes the second where the CPU has the SHA instructions;
// the replay runs each by name.
void hash_blocks_avx2(const uint8_t* data, size_t blocks, uint32_t* state);
void hash_blocks_sha(const uint8_t* data, size_t blocks, uint32_t* state);
bool cpu_has_sha();

}  // namespace d1::engine::io
