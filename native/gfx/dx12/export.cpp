// Offline conversion keeps the engine's variant keys. Input is read-only.
#include "../backend/shader_library.h"
#include "shader.h"
#include "library.h"
#include <unordered_set>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace d1 { void log(const char*, ...) {} }

int main(int argc, char** argv) try {
    const bool pack = argc == 4 && std::string(argv[3]) == "--pack";
    if (!pack && argc != 3) throw std::runtime_error("usage: dx12-export library output-directory");
    namespace fs = std::filesystem;
    const fs::path dir(argv[2]);
    if (!pack && !fs::create_directory(dir)) throw std::runtime_error("shader output directory already exists");
    using namespace d1::dx12;
    std::ofstream out;
    std::unordered_set<uint64_t> seen;
    uint32_t count = 0;
    if (pack) {
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.open(dir / "shaders.tmp", std::ios::binary);
        out.write(package_id.data(), package_id.size());
        out.write(reinterpret_cast<const char*>(&count), sizeof count);
    }
    size_t converted = 0, failed = 0;
    bool valid = d1::nb::ShaderLibrary::visit_file(argv[1], [&](uint64_t key, bool vs, const d1::gcn::Result& program) {
        // Multiple workers can append the same content-addressed variant.
        if (!seen.insert(key).second) return;
        char name[48];
        std::snprintf(name, sizeof name, "%016llx.%s.hlsl", (unsigned long long)key, vs ? "vs" : "ps");
        if (pack) {
            auto path = (dir / name).replace_extension(".dxil");
            const auto size = fs::file_size(path);
            if (size > 64u * 1024 * 1024 || program.attribs.size() > 32) throw std::runtime_error("oversized program");
            Program p;
            p.header = {key, uint32_t(size), program.tex_mask, program.samp_mask, program.cb_mask,
                        uint8_t(vs), uint8_t(program.attribs.size()), program.color_outputs};
            for (const auto& a : program.attribs)
                p.inputs.push_back({a.location, a.vb_slot, a.offset, a.dfmt, a.nfmt, a.components, a.index_vgpr});
            p.code.resize(size);
            std::ifstream input(path, std::ios::binary);
            if (!input.read(reinterpret_cast<char*>(p.code.data()), size)) throw std::runtime_error("DXIL read failed");
            p.write(out);
            ++count;
            return;
        }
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
    if (pack) {
        out.seekp(package_id.size());
        out.write(reinterpret_cast<const char*>(&count), sizeof count);
        out.close();
        fs::rename(dir / "shaders.tmp", dir / "shaders.d1dx");
        std::printf("%u DXIL variants packed\n", count);
        return 0;
    }
    std::printf("%zu shaders converted, %zu failed\n", converted, failed);
    return failed ? 1 : 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 2;
}
