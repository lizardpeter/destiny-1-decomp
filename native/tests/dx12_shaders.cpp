// Feed the actual game shader compiler synthetic gfx7 programs. No retail data.
#include "../gfx/dx12/shader.h"
#include "../gfx/backend/shader_library.h"
#include <filesystem>
#include <fstream>
#include "dx12_fixture.h"
namespace d1 { void log(const char*, ...) {} }
#include <stdexcept>
using namespace d1;
int main() {
    dx12::Fixture fixture;
    const auto& mesh = nb::engine_shader_desc(fixture.mesh.data(), true);
    const auto& solid = nb::engine_shader_desc(fixture.color.data(), false);
    const auto& textured = nb::engine_shader_desc(fixture.sample.data(), false);
    // An ordinary resource table may never be mistaken for private
    // scratch, even when every offset and instruction is identical.
    gcn::ShaderDesc external;
    external.code = solid.code;
    external.code_size = solid.code_size;
    external.slots = {{gcn::kUsageImmConstBuffer, 0, 4, 0}, {gcn::kUsagePtrResourceTable, 0, 0, 0}};
    if (gcn::recompile(external).problems.empty()) return 6;
    // Simulate an on-disk package. The vertex fetch allocation is
    // deliberately longer than the stored instructions.
    {
        std::ofstream stream("fixture.stream", std::ios::binary);
        stream.exceptions(std::ios::failbit | std::ios::badbit);
        auto write = [&](const void* p, size_t n) { stream.write(static_cast<const char*>(p), n); };
        auto asset = [&](uint32_t key, auto header, const nb::GnmShader& g, bool vs) {
            const uint32_t record[]{key, vs ? 9u : 8u, uint32_t(header.size()), g.code_size + g.fetch_size};
            write(record, sizeof record);
            const auto offset = vs ? 20 : 0;
            std::memcpy(header.data() + offset, &g.code_size, 3);
            std::memset(header.data() + offset + 8, 0, 8);
            if (vs) {
                const uint32_t capacity = 256;
                std::memcpy(header.data(), &capacity, 4);
                std::memcpy(header.data() + 4, &g.code_size, 4);
            }
            write(header.data(), header.size());
            write(g.code, g.code_size);
            if (g.fetch_size) write(g.fetch, g.fetch_size);
        };
        asset(1, fixture.mesh, mesh, true);
        asset(2, fixture.color, solid, false);
        asset(3, fixture.sample, textured, false);
        const uint32_t footer[]{0, 0, 3, 0};
        write(footer, sizeof footer);
    }
    const char* path = "fixture.library";
    if (std::filesystem::exists(path)) throw std::runtime_error("fixture exists");
    nb::ShaderLibrary library;
    library.open(path);
    nb::ShaderLibrary::Writer writer(library);
    if (nb::convert_shader(library, writer, mesh, true) != 1 ||
        nb::convert_shader(library, writer, solid, false) != 1) return 1;
    writer.flush();
    if (nb::convert_shader(library, writer, textured, false) != 1) return 2;
    writer.flush();
    if (library.size() != 3) return 4;
    gcn::Result pixel;
    if (!library.find(dx12::package_key(fixture.color.data(), false), pixel)) return 5;
    pixel.problems.emplace_back("unsupported");
    try { dx12::hlsl(pixel); } catch (const std::runtime_error&) { return 0; }
    return 3;
}
