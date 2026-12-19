// The native backend's vertex layouts (vertex_layouts.h).
#include "vertex_layouts.h"

#include <algorithm>
#include <cstring>

#include "../native_buffer_binding.h"

namespace d1::nb {

VertexLayout* make_vertex_layout(const void* elements, int32_t count, const uint32_t* strides) {
    auto* l = new VertexLayout{};
    const int32_t n = std::clamp(count, 0, 32);
    l->count = uint32_t(count);
    std::memcpy(l->stride, strides, sizeof l->stride);
    std::memcpy(l->elements, elements, size_t(n) * 8);
    for (int32_t i = 0; i < n; ++i) {
        uint32_t format;
        std::memcpy(&format, l->elements[i], 4);
        const ng::VertexStream v = ng::vertex_stream(0, format, 0, 0);  // (the format word, converted here once)
        l->attribute[i] = {l->elements[i][4], uint8_t(l->elements[i][5] & 31), v.dfmt, v.nfmt};
    }
    l->mark = kLayoutMark;
    return l;
}
void free_vertex_layout(VertexLayout* l) {
    if (!l) return;
    l->mark = 0;
    delete l;
}
const VertexLayout* vertex_layout(uint64_t layout) {
    const auto* l = reinterpret_cast<const VertexLayout*>(layout);
    return l && l->mark == kLayoutMark ? l : nullptr;
}

}  // namespace d1::nb
