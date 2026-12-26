// Exercise the shared System V entry points without a GPU or a mapped game image.
#include "engine/gfx/device_draw.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define VERIFY(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); std::abort(); } } while (0)

namespace d1 {
namespace g = engine::gfx;
static g::GfxDevice devobj{};
static uint32_t indexed, direct, layouts, viewports;
static uint32_t words[4];
static g::VertexLayout declaration;
void native_draw_indexed(uint64_t dev, uint32_t prim, int32_t first, uint32_t count, uint32_t instances, uint64_t) {
    VERIFY(dev == uint64_t(&devobj) && prim == 3 && first == 5 && count == 21);
    VERIFY(instances == (indexed == 2 ? 9u : 1u));
    ++indexed;
}
void native_draw(uint64_t dev, uint32_t prim, uint32_t count, uint32_t instances, uint64_t) {
    VERIFY(dev == uint64_t(&devobj) && prim == 3 && count == 12 && instances == (direct ? 7u : 1u));
    ++direct;
}
void native_ctx_viewport(uint64_t dev, const uint32_t* rect, float low, float high) {
    VERIFY(dev == uint64_t(&devobj) && rect[0] == 1 + viewports && rect[1] == 2 && rect[2] == 120 && rect[3] == 80);
    VERIFY(low == 0.25f && high == 0.75f);
    ++viewports;
}
void native_ctx_layout(uint64_t dev, const void* layout) {
    VERIFY(dev == uint64_t(&devobj) && layout == &declaration);
    ++layouts;
}
uint64_t native_alloc_constants(uint64_t dev, uint32_t stage, uint32_t slot, uint32_t bytes) {
    VERIFY(dev == uint64_t(&devobj) && stage == 1 && slot == 15 && bytes == sizeof words);
    return uint64_t(words);
}
}
int main() {
    using namespace d1;
    g::draw_indexed_enhanced(&devobj, 3, 0, 5, 21);
    g::draw_indexed_instanced_enhanced(&devobj, 3, 21, 0, 0, 0, 5);
    VERIFY(!indexed);
    devobj.flag_26 = 1;
    g::draw_indexed_enhanced(&devobj, 3, 0, 5, 21);
    g::draw_indexed_instanced_enhanced(&devobj, 3, 21, 0, 0, 0, 5);
    g::draw_indexed_instanced_enhanced(&devobj, 3, 21, 0, 9, 0, 5);
    g::draw_enhanced(&devobj, 3, 12);
    g::draw_instanced_enhanced(&devobj, 3, 12, 0, 7);
    VERIFY(indexed == 3 && direct == 2);
    g::set_vertex_layout_enhanced(&devobj, &declaration);
    g::set_vertex_layout_enhanced(&devobj, &declaration);
    VERIFY(layouts == 1 && devobj.layout == &declaration);
    for (int i = 0; i != 32; ++i) VERIFY(devobj.stream_handle[i] == ~0u && devobj.stream_offset[i] == ~0u);
    g::set_viewport_scissor_enhanced(&devobj, 1, 2, 120, 80, 0.25f, 0.75f);
    g::set_viewport_enhanced(&devobj, 2, 2, 120, 80, 0.25f, 0.75f);
    VERIFY(viewports == 2 && devobj.scissor[0] == 1 && devobj.viewport_xywh[0] == 2);
    VERIFY(g::alloc_constant_buffer_enhanced(&devobj, 1, 15, 16) == words);
    std::puts("enhanced draw entry points: ok");
}
