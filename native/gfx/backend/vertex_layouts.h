// The native backend's vertex layouts: made when the engine makes a layout (vertex_layout_create,
// 007e5860, enhanced/: P0064) and freed when it destroys one (007e58f0). The engine's object is this:
// its own header first (count, strides, elements, as the engine and the faithful setters read it), then
// each element converted once to its vertex stream format, so a draw takes the streams' formats from
// the layout and never decodes the engine's format words. Lock-free reads; one per engine layout.
#pragma once
#include <cstddef>
#include <cstdint>

namespace d1::nb {

struct VertexLayout {
    // the engine's header (engine/gfx/device_context.h VertexLayout)
    uint32_t count;
    uint32_t stride[4];
    uint8_t elements[32][8];
    // the native layout
    uint32_t mark;  // kLayoutMark: made by vertex_layout_create
    struct Attribute {
        uint8_t offset, stream;  // bytes into the vertex, which stream
        uint8_t dfmt, nfmt;      // the stream's data and number formats (0: none)
    } attribute[32];
};
static_assert(offsetof(VertexLayout, mark) == 0x114);
constexpr uint32_t kLayoutMark = 0xD1A7E000u;

VertexLayout* make_vertex_layout(const void* elements, int32_t count, const uint32_t* strides);
void free_vertex_layout(VertexLayout* layout);
// The native layout an engine layout pointer is (null: none, or not one vertex_layout_create made).
const VertexLayout* vertex_layout(uint64_t layout);

}  // namespace d1::nb
