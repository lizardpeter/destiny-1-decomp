// backend/vertex_layouts: a native layout starts with the engine's layout exactly as vertex_layout_create
// (007e5860) fills it (count, the four strides, the elements), and each element's attribute is what the
// draw path decoded from the element's format word before (ng::vertex_stream), for every format word's
// low 16 bits and random high bits.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../gfx/backend/vertex_layouts.h"
#include "../gfx/native_buffer_binding.h"

static void check(bool ok) { if (!ok) std::abort(); }

int main() {
    uint64_t seed = 99, cases = 0;
    auto next = [&] { return seed = seed * 6364136223846793005ull + 1442695040888963407ull, uint32_t(seed >> 33); };
    for (uint32_t low = 0; low < 0x10000; low += 0x10000 / 2048) {
        uint8_t el[32][8];
        uint32_t strides[4] = {next(), next(), next(), next()};
        const int32_t count = int32_t(next() % 33);
        for (auto& e : el) for (auto& b : e) b = uint8_t(next());
        for (int i = 0; i < 32; ++i) { const uint32_t f = (next() << 16) | ((low + uint32_t(i)) & 0xFFFF); std::memcpy(el[i], &f, 4); }
        d1::nb::VertexLayout* l = d1::nb::make_vertex_layout(el, count, strides);
        check(l->count == uint32_t(count) && std::memcmp(l->stride, strides, 16) == 0 && std::memcmp(l->elements, el, size_t(count) * 8) == 0);
        check(d1::nb::vertex_layout(uint64_t(l)) == l);
        for (int i = 0; i < count; ++i) {
            uint32_t f;
            std::memcpy(&f, el[i], 4);
            const auto v = d1::ng::vertex_stream(0, f, 0, 0);
            const auto& a = l->attribute[i];
            check(a.dfmt == v.dfmt && a.nfmt == v.nfmt && a.offset == el[i][4] && a.stream == (el[i][5] & 31));
            ++cases;
        }
        d1::nb::free_vertex_layout(l);
    }
    uint8_t other[0x200] = {};
    check(d1::nb::vertex_layout(uint64_t(other)) == nullptr && d1::nb::vertex_layout(0) == nullptr);
    std::printf("vertex layouts: %llu elements checked\n", (unsigned long long)cases);
}
