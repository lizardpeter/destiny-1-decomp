// Offline input from tools/packages/dx12_shaders.py. Never follow pointer
// fields in a package header. Bind only the bytes in the verified payload.
#include "assets.h"
#include "engine/gfx/fetch_shader.h"
#include "library.h"
#include "material_index.h"
#include <algorithm>
#include <optional>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace d1 { void log(const char*, ...) {} }
namespace {
using namespace d1;
void read(void* data, size_t size) {
    if (!std::cin.read(static_cast<char*>(data), size)) throw std::runtime_error("truncated shader input");
}
nb::GnmShader describe(std::vector<uint8_t>& header, const std::vector<uint8_t>& payload, bool vs) {
    // The semantic counts sit at offset 56 in both packaged header types.
    if (header.size() < 60) throw std::runtime_error("short shader header");
    const uint32_t common = nb::rd32(header.data() + (vs ? 20 : 0));
    const size_t required = 60 + 4 * (common >> 24) +
        (vs ? 4 * header[56] + 2 * header[57] : 2 * header[56]);
    if (required > header.size() || !(common & 0x7fffff) || (common & 0x7fffff) > payload.size())
        throw std::runtime_error("invalid shader extents");
    if (vs) std::memset(header.data() + 8, 0, 8);
    auto shader = nb::parse_shader(header.data(), vs);
    shader.code = payload.data();
    if (vs && nb::rd32(header.data() + 16) != 2 && shader.fetch_size) {
        const auto offset = nb::rd32(header.data() + 4);
        if (offset >= payload.size()) throw std::runtime_error("bad vertex fetch offset");
        // The header gives allocation capacity, often larger than the
        // stored instruction sequence. Bound the decoder by the actual file.
        shader.fetch = payload.data() + offset;
        const auto bytes = std::min(shader.fetch_size, uint32_t(payload.size() - offset));
        const auto program = gcn::decode(shader.fetch, bytes);
        if (!program.ended || program.insts.empty()) throw std::runtime_error("truncated vertex fetch");
        shader.fetch_size = program.insts.back().pc + program.insts.back().size;
    } else shader.fetch_size = 0;
    return shader;
}
}

int main(int argc, char** argv) try {
    namespace fs = std::filesystem;
    const bool verify = (argc >= 3 && argc <= 5) && std::string(argv[1]) == "--verify";
    if (!verify && (argc != 2 || fs::exists(argv[1]))) throw std::runtime_error("expected a new library path");
    std::optional<d1::dx12::Programs> programs;
    const auto tmp = std::string(argv[1]) + ".partial";
    if (verify) {
        std::ifstream file(argv[2], std::ios::binary);
        programs.emplace(file);
    } else if (fs::exists(tmp)) throw std::runtime_error("partial library already exists");
    std::unordered_map<uint32_t, uint64_t> variants;
    unsigned assets = 0, failed = 0;
    {
        d1::nb::ShaderLibrary lib;
        if (!verify) lib.open(tmp);
        d1::nb::ShaderLibrary::Writer writer(lib);
        for (;;) {
            uint32_t key[4];
            read(key, sizeof key);
            if (!key[1]) {
                if (key[0] || key[3] || !assets || key[2] != assets || std::cin.peek() != EOF)
                    throw std::runtime_error("bad shader stream footer");
                break;
            }
            if ((key[1] != 8 && key[1] != 9 && key[1] != 0x109) || key[2] > 65536 || key[3] > (16u << 20))
                throw std::runtime_error("invalid shader record");
            std::vector<uint8_t> header(key[2]), payload(key[3]);
            read(header.data(), header.size());
            read(payload.data(), payload.size());
            ++assets;
            try {
                const bool vs = key[1] != 8;
                auto shader = describe(header, payload, vs);
                std::vector<uint32_t> fetch;
                if (key[1] == 0x109) {
                    // Keep the exact byte count used by builtin_vertex_shader_enhanced,
                    // including its zero padding. This participates in the content key.
                    const auto* h = reinterpret_cast<const uint32_t*>(header.data() + 20);
                    if (header[56] > 32) throw std::runtime_error("oversized built-in input table");
                    const auto bytes = d1::engine::gfx::fetch_shader_size(h);
                    if (!bytes || bytes > 1024) throw std::runtime_error("bad built-in fetch length");
                    fetch.resize((bytes + 3) / 4 + 1);
                    d1::engine::gfx::fetch_shader_generate(fetch.data(), reinterpret_cast<uint32_t*>(header.data()), h, nullptr);
                    shader.fetch = reinterpret_cast<const uint8_t*>(fetch.data());
                    shader.fetch_size = uint32_t(bytes);
                }
                if (verify) {
                    // Check the exact key the runtime obtains after registering
                    // the stored shader, independently of the compiler's index.
                    d1::nb::engine_shader_register(header.data(), key[0], vs, shader.code, shader.code_size,
                                                   shader.fetch, shader.fetch_size);
                    const auto& program = programs->get(d1::dx12::package_key(header.data(), vs), vs);
                    if (vs) programs->rectangle(program.header.outputs);
                    if (!variants.emplace(key[0], program.header.key).second)
                        throw std::runtime_error("duplicate shader tag");
                    continue;
                }
                if (d1::nb::convert_shader(lib, writer, shader, vs) < 0)
                    throw std::runtime_error("unsupported program");
                if (writer.bytes() >= (4u << 20)) writer.flush();
            } catch (const std::exception& error) {
                std::fprintf(stderr, "%08x: %s\n", key[0], error.what());
                ++failed;
            }
        }
        writer.flush();
        std::printf("%u shader assets, %zu unique variants, %u rejected\n", assets, verify ? programs->size() : lib.size(), failed);
    }
    if (failed) return 1;
    if (verify && argc >= 4) {
        std::ifstream file(argv[3], std::ios::binary);
        d1::dx12::MaterialIndex materials(file);
        materials.verify([&](uint32_t tag, bool vs) { programs->get(variants.at(tag), vs); });
        std::printf("%zu material records verified\n", materials.size());
    }
    if (verify && argc == 5) {
        if (fs::exists(argv[4])) throw std::runtime_error("expected new shader key index");
        std::ofstream keys(argv[4]);
        keys.exceptions(std::ios::failbit | std::ios::badbit);
        for (const auto& [tag, key] : variants) keys << tag << " " << key << "\n";
        keys.close();
    }
    if (!verify) fs::rename(tmp, argv[1]);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 2;
}
