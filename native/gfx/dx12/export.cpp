// Offline conversion keeps the engine's variant keys. Input is read-only.
#include "../backend/shader_library.h"
#include "shader.h"
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace d1 { void log(const char*, ...) {} }

int main(int argc, char** argv) try {
    if (argc != 3) throw std::runtime_error("usage: dx12-export library output-directory");
    namespace fs = std::filesystem;
    const fs::path dir(argv[2]);
    if (!fs::create_directory(dir)) throw std::runtime_error("shader output directory already exists");
    size_t converted = 0, failed = 0;
    bool valid = d1::nb::ShaderLibrary::visit_file(argv[1], [&](uint64_t key, bool vs, const d1::gcn::Result& program) {
        char name[48];
        std::snprintf(name, sizeof name, "%016llx.%s.hlsl", (unsigned long long)key, vs ? "vs" : "ps");
        try {
            const auto source = d1::dx12::hlsl(program);
            std::ofstream output(dir / name);
            output.exceptions(std::ios::failbit | std::ios::badbit);
            output << source;
            output.close();
            ++converted;
        } catch (const std::exception& e) {
            std::fprintf(stderr, "%s: %s\n", name, e.what());
            ++failed;
        }
    });
    if (!valid) throw std::runtime_error("empty, invalid or truncated shader library");
    std::printf("%zu shaders converted, %zu failed\n", converted, failed);
    return failed ? 1 : 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 2;
}
