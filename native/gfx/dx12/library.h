#pragma once
// Offline DXIL package shared by the Linux converter and the Windows backend.
// Fixed-width little-endian fields. No host pointers or Vulkan objects.
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace d1::dx12 {
struct ProgramHeader {
    uint64_t key;
    uint32_t bytes;
    uint16_t textures, samplers, constants;
    uint8_t stage, input_count;  // DXIL kind: pixel 0, vertex 1, geometry 2, hull 3, domain 4
    uint32_t outputs;
};
// In a vertex program's outputs: it takes its matrix by the instance's number (gcn::Result::reads_matrices).
inline constexpr uint32_t kReadsMatrices = 1u << 31;
struct Input {
    uint32_t location, element, offset;
    uint8_t format, number, components, index;
};
static_assert(std::endian::native == std::endian::little && sizeof(ProgramHeader) == 24 && sizeof(Input) == 16);
inline constexpr std::array<char, 8> package_id{'D','1','D','X','I','L',3,0};

inline void validate_container(std::span<const uint8_t> bytes, unsigned stage) {
    auto word = [&](size_t off) {
        if (off > bytes.size() || bytes.size() - off < 4) throw std::runtime_error("short DXIL container");
        uint32_t value;
        std::memcpy(&value, bytes.data() + off, 4);
        return value;
    };
    if (word(0) != 0x43425844 || word(24) != bytes.size()) throw std::runtime_error("bad DXBC header");
    const size_t count = word(28);
    if (count > (bytes.size() - 32) / 4) throw std::runtime_error("short DXBC part table");
    bool found = false;
    for (size_t i = 0; i < count; ++i) {
        const size_t off = word(32 + 4 * i);
        const size_t length = word(off + 4);
        if (off < 32 + 4 * count || length > bytes.size() - off - 8) throw std::runtime_error("bad DXBC part");
        if (word(off) != 0x4c495844) continue;
        if (found || length < 24 || word(off + 8) >> 16 != stage || word(off + 16) != 0x4c495844)
            throw std::runtime_error("invalid DXIL program or shader stage");
        found = true;
    }
    if (!found) throw std::runtime_error("missing DXIL program");
}

struct Program {
    ProgramHeader header{};
    std::vector<Input> inputs;
    std::vector<uint8_t> code;
    void validate(bool patch = false) const {
        if (header.stage > (patch ? 4 : 2) || header.input_count != inputs.size() || inputs.size() > 32 ||
            (header.stage != 1 && !inputs.empty()) || header.bytes != code.size())
            throw std::runtime_error("invalid DX12 shader metadata");
        uint32_t locations = 0;
        for (auto a : inputs) {
            if (a.location >= 32 || a.element >= 32 || a.components == 0 || a.components > 4 ||
                (locations & (1u << a.location))) throw std::runtime_error("bad vertex fetch metadata");
            locations |= 1u << a.location;
        }
        validate_container(code, header.stage);
    }
    void write(std::ostream& out, bool patch = false) const {
        validate(patch);
        out.write(reinterpret_cast<const char*>(&header), sizeof header);
        if (!inputs.empty()) out.write(reinterpret_cast<const char*>(inputs.data()), inputs.size() * sizeof(Input));
        out.write(reinterpret_cast<const char*>(code.data()), code.size());
        if (!out) throw std::runtime_error("DXIL package write failed");
    }
};

class Programs {
    std::unordered_map<uint64_t, Program> entries, rectangles;
public:
    explicit Programs(std::istream& in) {
        auto read = [&](void* p, size_t bytes) {
            if (bytes && !in.read(static_cast<char*>(p), bytes)) throw std::runtime_error("truncated DXIL package");
        };
        auto id = package_id;
        read(id.data(), id.size());
        if (id != package_id) throw std::runtime_error("wrong DXIL package version");
        uint32_t n;
        read(&n, sizeof n);
        if (!n) throw std::runtime_error("empty DXIL package");
        for (uint32_t i = 0; i < n; ++i) {
            ProgramHeader h;
            read(&h, sizeof h);
            if (h.input_count > 32 || h.bytes > 64u * 1024 * 1024) throw std::runtime_error("oversized DXIL record");
            auto [it, inserted] = (h.stage == 2 ? rectangles : entries).try_emplace(h.key);
            if (!inserted) throw std::runtime_error("duplicate shader variant key");
            Program& p = it->second;
            p.header = h;
            p.inputs.resize(h.input_count);
            read(p.inputs.data(), p.inputs.size() * sizeof(Input));
            p.code.resize(h.bytes);
            read(p.code.data(), p.code.size());
            p.validate();
        }
        if (in.peek() != EOF || in.bad()) throw std::runtime_error("trailing data in DXIL package");
    }
    const Program& get(uint64_t key, bool vertex) const {
        const auto& p = entries.at(key);
        if (p.header.stage != unsigned(vertex)) throw std::invalid_argument("wrong DX12 shader stage");
        return p;
    }
    const Program& rectangle(uint32_t outputs) const { return rectangles.at(outputs & ~kReadsMatrices); }
    size_t size() const { return entries.size(); }
};
}
