// Feed the actual game shader compiler synthetic gfx7 programs. No retail data.
#include "../gfx/dx12/shader.h"
#include "../gfx/backend/shader_library.h"
#include <filesystem>
namespace d1 { void log(const char*, ...) {} }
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
    if (vertex.attribs.size() != 1 || vertex.attribs[0].vb_slot != 0) return 1;
    // Load cb0[0] into s16..19, move to v0..3 and export to MRT0.
    const uint32_t ps[] = {0xc2880500, 0xbf8c007f, 0x7e000210, 0x7e020211, 0x7e040212, 0x7e060213,
                           0xf800180f, 0x03020100, 0xbf810000};
    gcn::ShaderDesc p{};
    p.code = reinterpret_cast<const uint8_t*>(ps);
    p.code_size = sizeof ps;
    p.slots = {{gcn::kUsageImmConstBuffer, 0, 4, 0}};
    p.user_sgprs = 8;
    auto pixel = gcn::recompile(p);
    if (pixel.color_outputs != 1 || pixel.cb_mask != 1) return 2;
    // Sample t0 through s0 at (0,0) and export it.
    const uint32_t textured[] = {0x7e000280, 0x7e020280, 0xf0800f00, 0x00020600, 0xf800180f, 0x09080706, 0xbf810000};
    p.code = reinterpret_cast<const uint8_t*>(textured);
    p.code_size = sizeof textured;
    p.slots = {{gcn::kUsageImmSampler, 0, 0, 0}, {gcn::kUsageImmResource, 0, 8, 0}};
    p.user_sgprs = 16;
    auto sample = gcn::recompile(p);
    const char* path = "fixture.library";
    if (std::filesystem::exists(path)) throw std::runtime_error("fixture exists");
    nb::ShaderLibrary library;
    library.open(path);
    nb::ShaderLibrary::Writer writer(library);
    writer.add(1, 1, true, vertex);
    writer.add(2, 2, false, pixel);
    writer.flush();
    writer.add(3, 3, false, sample);
    writer.flush();
    if (library.size() != 3) return 4;
    pixel.problems.emplace_back("unsupported");
    try { dx12::hlsl(pixel); } catch (const std::runtime_error&) { return 0; }
    return 3;
}
