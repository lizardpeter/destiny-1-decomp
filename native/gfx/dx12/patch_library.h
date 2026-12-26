#pragma once
#include "library.h"

namespace d1::dx12 {
class PatchLibrary {
  public:
    struct Technique {
        uint32_t tag, vertex, hull, domain;
        uint64_t pixel;
    };
    static_assert(sizeof(Technique) == 24);
    explicit PatchLibrary(std::istream& in, const Programs& raster) {
        auto read = [&](void* dst, size_t n) {
            if (n && !in.read(static_cast<char*>(dst), n))
                throw std::runtime_error("truncated patch library");
        };
        char magic[8];
        uint32_t count, records;
        read(magic, sizeof magic);
        read(&count, sizeof count);
        read(&records, sizeof records);
        if (std::memcmp(magic, "D1PATCH1", 8) || !count || !records || count > 65536 || records > 1000000)
            throw std::runtime_error("bad patch library header");
        for (unsigned i = 1; i <= count; ++i) {
            Program p;
            auto& h = p.header;
            read(&h, sizeof h);
            if (h.key != i || (h.stage != 1 && h.stage != 3 && h.stage != 4) || h.bytes > (16u << 20) ||
                h.input_count > 32)
                throw std::runtime_error("invalid patch stage header");
            p.inputs.resize(h.input_count);
            p.code.resize(h.bytes);
            read(p.inputs.data(), p.inputs.size() * sizeof(Input));
            read(p.code.data(), p.code.size());
            p.validate(true);
            programs.push_back(std::move(p));
        }
        while (records--) {
            Technique t{};
            read(&t, sizeof t);
            if (!t.tag || t.tag == UINT32_MAX || !techniques.emplace(t.tag, t).second ||
                stage(t.vertex).header.stage != 1 || stage(t.hull).header.stage != 3 ||
                stage(t.domain).header.stage != 4)
                throw std::runtime_error("invalid patch technique");
            if (t.pixel)
                raster.get(t.pixel, false);
        }
        if (in.peek() != EOF || in.bad())
            throw std::runtime_error("trailing patch data");
    }
    const Program& stage(uint32_t id) const { return programs.at(id - 1); }
    const Technique& get(uint32_t tag) const { return techniques.at(tag); }
    size_t size() const { return techniques.size(); }

  private:
    std::unordered_map<uint32_t, Technique> techniques;
    std::vector<Program> programs;
};
} // namespace d1::dx12
