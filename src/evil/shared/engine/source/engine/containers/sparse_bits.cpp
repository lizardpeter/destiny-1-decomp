// The engine's sparse bitsets have two relative list pools. The first contains chains,
// the second the 8192-bit pages they link. Names and source path are inferred.
#include <bit>
#include "d1/image.h"
#include "engine/containers/index_list.h"

namespace d1::engine {
namespace {
template<class Op>
bool combine_words(uint32_t* out, const uint32_t* in, uint32_t count, Op op) {
    // Both ranges advance from low to high, including when one overlaps the other.
    uint32_t any = 0;
    for (uint32_t i = 0; i < count; ++i) {
        out[i] = op(out[i], in[i]);
        any |= out[i];
    }
    return any != 0;
}

struct SparseBits {
    uint8_t ready;
    uint8_t unknown_01[7];
    IndexListPool* sets;
    IndexChain active;
    IndexListPool* pages;
};
struct BitPage {
    uint32_t words[256];
    uint16_t key;
};
static_assert(offsetof(SparseBits, ready) == 0 && offsetof(SparseBits, sets) == 8);
static_assert(offsetof(SparseBits, active) == 0x10 && offsetof(SparseBits, pages) == 0x18);
static_assert(offsetof(BitPage, key) == 0x400);

uint16_t page_key(uint32_t bit) {
    // A set sign bit extends the selector from ten to fourteen bits.
    const uint32_t mask = (bit >> 31) ? 0x3fff : 0x3ff;
    return uint16_t(((bit >> 13) & mask) - 0x400);
}

uint16_t find_page(const SparseBits* bits, const IndexChain& chain, uint16_t key) {
    for (auto id = chain.head; id != kNoNode; id = bits->pages->links()[id].next)
        if (bits->pages->item<BitPage>(id)->key == key) return id;
    return kNoNode;
}

uint16_t append(IndexListPool* pool, IndexChain* chain) {
    using Fn = D1_GAME_ABI uint32_t(IndexListPool*, bool, IndexChain*);
    return uint16_t(game_function<Fn>(0x00077100)(pool, true, chain));
}

uint32_t release(IndexListPool* pool, IndexChain* chain, uint64_t id) {
    using Fn = D1_GAME_ABI uint32_t(IndexListPool*, IndexChain*, uint64_t);
    return game_function<Fn>(0x00077290)(pool, chain, id);
}

void clear_pages(SparseBits* bits, uint16_t id) {
    auto* chain = bits->sets->item<IndexChain>(id);
    auto page = chain->head;
    while (page != kNoNode) page = uint16_t(release(bits->pages, chain, page));
}
}  // namespace

D1_GAME_ABI bool bit_words_intersect(uint32_t* out, const uint32_t* in, uint32_t count) {
    return combine_words(out, in, count, [](auto a, auto b) { return a & b; });
}
D1_FAITHFUL(000e16c0, bit_words_intersect);

D1_GAME_ABI bool bit_words_subtract(uint32_t* out, const uint32_t* in, uint32_t count) {
    return combine_words(out, in, count, [](auto a, auto b) { return a & ~b; });
}
D1_FAITHFUL(000e16f0, bit_words_subtract);

D1_GAME_ABI bool bit_words_reverse_subtract(uint32_t* out, const uint32_t* in, uint32_t count) {
    return combine_words(out, in, count, [](auto a, auto b) { return ~a & b; });
}
D1_FAITHFUL(000e1720, bit_words_reverse_subtract);

D1_GAME_ABI bool bit_words_union(uint32_t* out, const uint32_t* in, uint32_t count) {
    return combine_words(out, in, count, [](auto a, auto b) { return a | b; });
}
D1_FAITHFUL(000e1750, bit_words_union);

D1_GAME_ABI bool bit_words_xor(uint32_t* out, const uint32_t* in, uint32_t count) {
    return combine_words(out, in, count, [](auto a, auto b) { return a ^ b; });
}
D1_FAITHFUL(000e1780, bit_words_xor);

D1_GAME_ABI void sparse_bits_detach(SparseBits* bits) {
    bits->ready = 0;
    bits->pages = nullptr;
    bits->sets = nullptr;
}
D1_FAITHFUL(000e17b0, sparse_bits_detach);

D1_GAME_ABI uint16_t sparse_bits_create(SparseBits* bits) {
    const auto id = append(bits->sets, &bits->active);
    if (id != kNoNode) *bits->sets->item<IndexChain>(id) = {kNoNode, kNoNode, 0};
    return id;
}
D1_FAITHFUL(000e17f0, sparse_bits_create);

D1_GAME_ABI uint32_t sparse_bits_trim(SparseBits* bits, uint32_t id) {
    auto* chain = bits->sets->item<IndexChain>(id);
    auto page = chain->head;
    while (page != kNoNode) {
        uint32_t any = 0;
        for (auto word : bits->pages->item<BitPage>(page)->words) any |= word;
        page = any ? bits->pages->links()[page].next : uint16_t(release(bits->pages, chain, page));
    }
    return chain->count ? 3 : 1;
}
D1_FAITHFUL(000e1f40, sparse_bits_trim);

D1_GAME_ABI void sparse_bits_clear(SparseBits* bits, const uint16_t* id) {
    if (*id != kNoNode) clear_pages(bits, *id);
}
D1_FAITHFUL(000e2030, sparse_bits_clear);

D1_GAME_ABI void sparse_bits_destroy(SparseBits* bits, uint16_t* id) {
    if (*id == kNoNode) return;
    clear_pages(bits, *id);
    release(bits->sets, &bits->active, *id);
    *id = kNoNode;
}
D1_FAITHFUL(000e2080, sparse_bits_destroy);

D1_GAME_ABI void sparse_bits_write(SparseBits* bits, uint32_t id, uint32_t bit, uint8_t value) {
    using Fn = D1_GAME_ABI void(SparseBits*, IndexChain*, uint32_t, uint8_t);
    game_function<Fn>(0x000e2140)(bits, bits->sets->item<IndexChain>(id), bit, value);
}
D1_FAITHFUL(000e2120, sparse_bits_write);

D1_GAME_ABI void sparse_chain_write(SparseBits* bits, IndexChain* chain, uint32_t bit, uint8_t value) {
    const auto key = page_key(bit);
    auto page = find_page(bits, *chain, key);
    if (page == kNoNode && value == 1) {
        page = append(bits->pages, chain);
        // B0299: the caller must have space. The initialization precedes the sentinel test.
        bits->pages->item<BitPage>(page)->key = key;
        using Fill = D1_GAME_ABI void*(void*, int, uint64_t);
        game_function<Fill>(0x012aa980)(bits->pages->item<BitPage>(page), 0, sizeof(BitPage::words));
    }
    if (page == kNoNode) return;
    auto& word = bits->pages->item<BitPage>(page)->words[(bit >> 5) & 255];
    const uint32_t mask = 1u << (bit & 31);
    if (value) word |= mask;
    else word &= ~mask;
}
D1_FAITHFUL(000e2140, sparse_chain_write);

D1_GAME_ABI bool sparse_bits_test(const SparseBits* bits, uint64_t id, uint32_t bit) {
    const auto page = find_page(bits, *bits->sets->item<IndexChain>(id), page_key(bit));
    if (page == kNoNode) return false;
    return (bits->pages->item<BitPage>(page)->words[(bit >> 5) & 255] >> (bit & 31)) & 1;
}
D1_FAITHFUL(000e2280, sparse_bits_test);

D1_GAME_ABI bool sparse_bits_no_pages(const SparseBits* bits, uint64_t id) {
    return bits->sets->item<IndexChain>(id)->count == 0;
}
D1_FAITHFUL(000e2320, sparse_bits_no_pages);

D1_GAME_ABI uint32_t sparse_bits_population(const SparseBits* bits, uint64_t id) {
    uint32_t count = 0;
    auto page = bits->sets->item<IndexChain>(id)->head;
    while (page != kNoNode) {
        for (auto word : bits->pages->item<BitPage>(page)->words) count += std::popcount(word);
        page = bits->pages->links()[page].next;
    }
    return count;
}
D1_FAITHFUL(000e2340, sparse_bits_population);

D1_GAME_ABI uint32_t sparse_bits_available(const SparseBits* bits) { return bits->sets->free_nodes.count; }
D1_FAITHFUL(000e2400, sparse_bits_available);

D1_GAME_ABI uint32_t sparse_bits_release_page(SparseBits* bits, IndexChain* chain, uint64_t page) {
    return release(bits->pages, chain, page);
}
D1_FAITHFUL(000e2430, sparse_bits_release_page);

D1_GAME_ABI void sparse_bits_attach(SparseBits* bits, IndexListPool* sets, IndexListPool* pages) {
    bits->sets = sets;
    bits->pages = pages;
    bits->active = {kNoNode, kNoNode, 0};
    bits->ready = 1;
}
D1_FAITHFUL(000e2db0, sparse_bits_attach);
}  // namespace d1::engine
