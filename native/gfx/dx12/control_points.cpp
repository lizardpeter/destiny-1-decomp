// Offline conversion of the local shader that supplies a triangle patch.
#include "shader.h"
#include "library.h"
#include "../gcn.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>

using namespace d1;
namespace fs = std::filesystem;
static void read_bytes(void* dst, size_t n) {
    if (!std::cin.read(static_cast<char*>(dst), n))
        throw std::runtime_error("truncated local shader stream");
}
static gcn::Result convert(const std::vector<uint8_t>& header, const std::vector<uint8_t>& bytes) {
    auto word = [&](size_t offset) {
        uint32_t value;
        std::memcpy(&value, header.data() + offset, 4);
        return value;
    };
    if (header.size() < 48)
        throw std::runtime_error("short local shader header");
    const uint32_t code = word(16) & 0x7fffff, slots = word(16) >> 24;
    const uint32_t fetch = word(4), capacity = word(0) & 0x7fffff;
    if (!code || fetch < code || fetch >= bytes.size() || !capacity || 48 + slots * 4 > header.size())
        throw std::runtime_error("invalid local shader bounds");
    gcn::ShaderDesc desc;
    desc.stage = gcn::Stage::Vertex;
    desc.code = bytes.data();
    desc.code_size = code;
    desc.user_sgprs = (word(36) >> 1) & 31;
    for (unsigned i = 0; i < slots; ++i) {
        auto* s = header.data() + 48 + 4 * i;
        desc.slots.push_back({s[0], s[1], s[2], s[3]});
    }
    desc.fetch = bytes.data() + fetch;
    // Allocation units can understate the stored fetch sequence. Bound the
    // decoder by the payload and stop at the actual return instruction.
    desc.fetch_size = uint32_t(bytes.size() - fetch);
    const auto program = gcn::decode(desc.fetch, desc.fetch_size);
    if (!program.ended || !program.problems.empty() || program.insts.back().op != gcn::Op::S_SETPC_B64)
        throw std::runtime_error("invalid local fetch program");
    desc.fetch_size = program.insts.back().pc + program.insts.back().size;
    const auto stride = word(44);
    desc.zero_outputs = stride == 80 ? 31 : 63;
    return gcn::recompile_control_point(desc, stride);
}

int main(int argc, char** argv) try {
    if (argc != 2 || !fs::create_directory(argv[1]))
        throw std::runtime_error("expected a new output directory");
    std::set<uint32_t> tags;
    for (;;) {
        uint32_t key[4];
        read_bytes(key, sizeof key);
        if (!key[1]) {
            if (key[0] || key[3] || tags.empty() || key[2] != tags.size() || std::cin.peek() != EOF)
                throw std::runtime_error("bad local shader footer");
            break;
        }
        if (key[1] != 11 || !tags.insert(key[0]).second || key[2] > 65536 || key[3] > (16u << 20))
            throw std::runtime_error("invalid local shader record");
        std::vector<uint8_t> header(key[2]), bytes(key[3]);
        read_bytes(header.data(), header.size());
        read_bytes(bytes.data(), bytes.size());
        try {
            const auto result = convert(header, bytes);
            const auto source = dx12::hlsl(result);
            char name[32];
            std::snprintf(name, sizeof name, "%08x.vs.hlsl", key[0]);
            std::ofstream file(fs::path(argv[1]) / name);
            file.exceptions(std::ios::failbit | std::ios::badbit);
            file << source;
            file.close();
            std::ofstream metadata((fs::path(argv[1]) / name).replace_extension(".meta"), std::ios::binary);
            metadata.exceptions(std::ios::failbit | std::ios::badbit);
            if (result.attribs.size() > 32)
                throw std::runtime_error("too many patch attributes");
            const uint16_t masks[]{result.tex_mask, result.samp_mask, result.cb_mask};
            metadata.write(reinterpret_cast<const char*>(masks), sizeof masks);
            for (const auto& a : result.attribs) {
                const dx12::Input input{a.location, a.vb_slot, a.offset, a.dfmt, a.nfmt, a.components, a.index_vgpr};
                metadata.write(reinterpret_cast<const char*>(&input), sizeof input);
            }
            metadata.close();
        } catch (...) {
            std::cerr << std::hex << key[0] << " ";
            throw;
        }
    }
    std::cout << tags.size() << " control point programs converted\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
