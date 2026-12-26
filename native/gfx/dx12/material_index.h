#pragma once
#include <cstdint>
#include <istream>
#include <stdexcept>
#include <unordered_map>

namespace d1::dx12 {
// Stable package hashes only. Runtime shader generations are resolved
// during preparation, after the engine has loaded the material.
class MaterialIndex {
public:
    struct Pair { uint32_t vertex, pixel; };
    explicit MaterialIndex(std::istream& file) {
        auto word = [&]() {
            uint32_t value;
            if (!file.read(reinterpret_cast<char*>(&value), sizeof value))
                throw std::runtime_error("truncated DX12 material index");
            return value;
        };
        if (word() != 0x544d3144 || word() != 1) throw std::runtime_error("bad DX12 material index");
        const auto n = word();
        for (uint32_t i = 0; i < n; ++i) {
            const auto tag = word();
            const Pair shaders{word(), word()};
            if (!tag || tag == UINT32_MAX || !shaders.vertex || shaders.vertex == UINT32_MAX ||
                !shaders.pixel || !materials.emplace(tag, shaders).second)
                throw std::runtime_error("bad DX12 material record");
        }
        if (file.peek() != EOF || file.bad()) throw std::runtime_error("trailing DX12 material data");
    }
    const Pair& get(uint32_t tag) const { return materials.at(tag); }
    template<class Lookup> void verify(Lookup lookup) const {
        for (const auto& [tag, shaders] : materials) {
            lookup(shaders.vertex, true);
            if (shaders.pixel != UINT32_MAX) lookup(shaders.pixel, false);
        }
    }
    size_t size() const { return materials.size(); }
private:
    std::unordered_map<uint32_t, Pair> materials;
};
}
