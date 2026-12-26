// Feed the actual game shader compiler synthetic gfx7 programs. No retail data.
#include "../gfx/dx12/shader.h"
#include <fstream>
#include <stdexcept>
using namespace d1;
int main() {
    // Fetch float4 position from stream 0 into v4..7, export POS0.
    const uint32_t fetch[] = {0xc0880300, 0xbf8c007f, 0xe00c2000, 0x80040400, 0xbf8c0000, 0xbe802000};
    const uint32_t vs[] = {0xbe802100, 0xf80008cf, 0x07060504, 0xbf810000};
    gcn::ShaderDesc v{};
    v.stage = gcn::Stage::Vertex;
    v.code = reinterpret_cast<const uint8_t*>(vs);
    v.code_size = sizeof vs;
    v.fetch = reinterpret_cast<const uint8_t*>(fetch);
    v.fetch_size = sizeof fetch;
    v.slots = {{gcn::kUsagePtrVertexBufferTable, 0, 2, 0}};
    auto vertex = gcn::recompile(v);
    auto write = [](const char* path, const gcn::Result& program) {
        std::ofstream out(path);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out << dx12::hlsl(program);
    };
    write("mesh.hlsl", vertex);
    if (vertex.attribs.size() != 1 || vertex.attribs[0].vb_slot != 0) return 1;
    // v0 = 1.0, v1 = 0, export opaque red to MRT0.
    const uint32_t ps[] = {0x7e0002f2, 0x7e020280, 0xf800180f, 0x00010100, 0xbf810000};
    gcn::ShaderDesc p{};
    p.code = reinterpret_cast<const uint8_t*>(ps);
    p.code_size = sizeof ps;
    auto pixel = gcn::recompile(p);
    write("color.hlsl", pixel);
    if (pixel.color_outputs != 1) return 2;
    // Sample t0 through s0 at (0,0) and export it.
    const uint32_t textured[] = {0x7e000280, 0x7e020280, 0xf0800f00, 0x00020600, 0xf800180f, 0x09080706, 0xbf810000};
    p.code = reinterpret_cast<const uint8_t*>(textured);
    p.code_size = sizeof textured;
    p.slots = {{gcn::kUsageImmSampler, 0, 0, 0}, {gcn::kUsageImmResource, 0, 8, 0}};
    p.user_sgprs = 16;
    write("sample.hlsl", gcn::recompile(p));
    pixel.problems.emplace_back("unsupported");
    try { dx12::hlsl(pixel); } catch (const std::runtime_error&) { return 0; }
    return 3;
}
