// Feed the actual game shader compiler synthetic gfx7 programs. No retail data.
#include "../gfx/dx12/shader.h"
#include "../gfx/backend/shader_library.h"
#include <filesystem>
#include "dx12_fixture.h"
namespace d1 { void log(const char*, ...) {} }
#include <stdexcept>
using namespace d1;
int main() {
    dx12::Fixture fixture;
    const auto& mesh = nb::engine_shader_desc(fixture.mesh.data(), true);
    const auto& solid = nb::engine_shader_desc(fixture.color.data(), false);
    const auto& textured = nb::engine_shader_desc(fixture.sample.data(), false);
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
