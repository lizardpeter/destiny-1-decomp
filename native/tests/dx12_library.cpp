// Host checks on real DXC output, independent of Windows and the GPU.
#include "dx12_fixture.h"
#include "../gfx/dx12/sampler.h"
#include "../gfx/dx12/material.h"
#include "../gfx/dx12/material_index.h"
#include <sstream>
#include <cstdio>

using namespace d1::dx12;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "failed at %d: %s\n", __LINE__, #x); return 1; } } while (0)
template<class F> bool rejected(F fn) {
    try { fn(); } catch (const std::exception&) { return true; }
    return false;
}
int main(int argc, char** argv) {
    CHECK(argc == 2);
    std::ifstream file(argv[1], std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(file), {}};
    std::istringstream in(bytes);
    Programs package(in);
    CHECK(package.size() == 3);
    const uint32_t records[]{0x544d3144, 1, 2, 10, 11, 12, 20, 11, UINT32_MAX};
    const std::string tags(reinterpret_cast<const char*>(records), sizeof records);
    auto load = [](const std::string& data) {
        std::istringstream input(data);
        return MaterialIndex(input);
    };
    auto techniques = load(tags);
    CHECK(techniques.size() == 2 && techniques.get(20).pixel == UINT32_MAX);
    CHECK(rejected([&] { techniques.get(99); }));
    CHECK(rejected([&] { load(tags.substr(0, tags.size()-1)); }));
    CHECK(rejected([&] { load(tags + "x"); }));
    CHECK(rejected([&] { load(tags.substr(0, 24) + tags.substr(12, 12)); }));
    unsigned lookups = 0;
    techniques.verify([&](uint32_t tag, bool vs) {
        if (tag != (vs ? 11u : 12u)) throw std::runtime_error("wrong material shader");
        ++lookups;
    });
    CHECK(lookups == 3);
    Fixture fixture;
    auto mesh_key = package_key(fixture.vertex(), true);
    auto color_key = package_key(fixture.color.data(), false);
    auto sample_key = package_key(fixture.sample.data(), false);
    const auto& vs = package.get(mesh_key, true);
    const auto& gs = package.rectangle(vs.header.outputs);
    CHECK(gs.header.stage == 2 && !gs.code.empty());
    CHECK(rejected([&] { validate_container(gs.code, 1); }));
    CHECK(rejected([&] { package.rectangle(~vs.header.outputs); }));
    const auto& ps = package.get(color_key, false);
    const auto& sample = package.get(sample_key, false);
    CHECK(vs.inputs.size() == 1 && vs.inputs.front().element == 0 && vs.inputs.front().components == 4);
    CHECK(rejected([&] { package.get(mesh_key, false); }));
    CHECK(rejected([&] { package.get(0, true); }));
    CHECK(rejected([&] { validate_container(vs.code, false); }));
    CHECK(rejected([&] { validate_container(sample.code, true); }));
    auto broken = [](const std::string& data) {
        return rejected([&] { std::istringstream stream(data); Programs p(stream); });
    };
    CHECK(broken(bytes + "x"));
    CHECK(broken(bytes.substr(0, bytes.size() - 1)));
    for (size_t i = 0; i < 64; ++i) CHECK(broken(bytes.substr(0, i)));
    auto wrong = bytes;
    wrong[0] ^= 1;
    CHECK(broken(wrong));
    wrong = bytes;
    const size_t header = package_id.size() + sizeof(uint32_t);
    const size_t second = header + sizeof(ProgramHeader) + vs.inputs.size() * sizeof(Input) + vs.code.size();
    std::memcpy(wrong.data() + second, &mesh_key, sizeof mesh_key);
    CHECK(broken(wrong));
    wrong = bytes;
    wrong[header + sizeof(ProgramHeader) + sizeof(Input)] ^= 1;
    CHECK(broken(wrong));

    Requirements color(vs.header, ps.header), textured(vs.header, sample.header);
    CHECK(color.constants == 0x10000u && !color.textures);
    CHECK(textured.textures == 0x10000u && textured.samplers == 0x10000u);
    Bindings bindings;
    CHECK(rejected([&] { bindings.require(color, 1); }));
    bindings.require(color, 1u << 16);
    bindings.set(1, 0, false, 7, true);
    CHECK(rejected([&] { bindings.require(textured, 0); }));
    bindings.set(1, 0, true, 0, true);
    bindings.require(textured, 0);
    CHECK(bindings.dirty == 0x10000u && bindings.words[16] == 7);
    bindings.dirty = 0;
    bindings.set(1, 0, true, 0, true);
    CHECK(!bindings.dirty);
    bindings.set(1, 15, true, 1023, true);
    bindings.set(1, 15, false, 16383, true);
    bindings.set(2, 0, false, 8, true);
    CHECK(bindings.dirty == 0x80000001 && bindings.words[31] == 0x03ff3fff && bindings.words[0] == 8);
    bindings.set(1, 0, true, 0, false);
    CHECK(rejected([&] { bindings.require(textured, 0); }));
    CHECK(rejected([&] { bindings.set(2, 16, false, 0, true); }));
    CHECK(rejected([&] { bindings.set(3, 0, false, 0, true); }));
    CHECK(rejected([&] { bindings.set(1, 0, true, 1024, true); }));
    CHECK(rejected([&] { bindings.set(1, 0, false, 16384, true); }));

    d1::NativeFixedState state{};
    PipelineKey base(mesh_key, color_key, 1, state);
    std::unordered_map<PipelineKey, int, PipelineKey::Hash> cache{{base, 1}};
    CHECK(!cache.contains({mesh_key, color_key, 1, state, {}, true}));
    Formats two{{0xfac00a, 0xfac70c}, true};
    CHECK(!cache.contains({mesh_key, color_key, 1, state, two}));
    CHECK(!cache.contains({mesh_key, color_key, 1, state, Formats{{0xfac00a}, false}}));
    CHECK(rejected([] { Formats{{0, 0xfac00a}, true}.count(); }));
    Region crop{1, 2, 7, 6, 0, 0};
    CHECK(crop.fits(8, 8, 7, 6));
    CHECK(!crop.fits(8, 8, 6, 6));
    crop.dx = INT32_MAX;
    CHECK(!crop.fits(8, 8, 8, 8));
    crop.dx = -1;
    CHECK(!crop.fits(8, 8, 8, 8));
    state.stencil_ref = 17;
    CHECK(cache.contains({mesh_key, color_key, 1, state}));
    CHECK(!cache.contains({mesh_key, sample_key, 1, state}));
    CHECK(!cache.contains({mesh_key, color_key, 2, state}));
    state.flags = state.DepthBias;
    const auto bias = Bias::make(2.0f, 1.5f);
    const PipelineKey biased(mesh_key, color_key, 1, state, {}, false, bias);
    CHECK(biased != PipelineKey(mesh_key, color_key, 1, state));
    CHECK(rejected([] { Bias::make(1e30f, 0); }));
    state.flags = state.DepthTest;
    CHECK(!cache.contains({mesh_key, color_key, 1, state}));
    // Exercise a package bind, a relocation, then the same id reused by a
    // different generation. Program keys must survive object relocation.
    auto bound = fixture.color;
    const auto& original = d1::nb::engine_shader_desc(fixture.color.data(), false);
    bound[0] = uint8_t(original.code_size);
    d1::native_shader_bound(bound.data(), 1, uint64_t(original.code), false, false);
    const auto before = shader_handle(bound.data(), false);
    CHECK(before && package_key(bound.data(), false) == color_key);
    d1::native_shader_bound(bound.data(), 1, uint64_t(original.code), false, true);
    CHECK(shader_handle(bound.data(), false) == before);
    d1::nb::engine_shaders_released(0);
    d1::native_shader_bound(bound.data(), 1, uint64_t(original.code), false, false);
    const auto after = shader_handle(bound.data(), false);
    CHECK(uint32_t(before) == uint32_t(after) && before != after);
    CHECK(package_key(bound.data(), false) == color_key);

    uint32_t asset[] = {2u | (1u << 3) | (4u << 6) | (4u << 9), 128u | (768u << 12),
                        0x3f00u | (3u << 20) | (1u << 22) | (2u << 26), 2u << 30};
    auto filter = SamplerState::asset(asset);
    CHECK(filter.address[0] == SamplerState::Edge && filter.address[1] == SamplerState::Mirror);
    CHECK(filter.address[2] == SamplerState::Border && filter.border == 2);
    CHECK(filter.low == 128 && filter.high == 768 && filter.bias == -256 && filter.anisotropy == 16);
    CHECK(filter.min_linear && filter.mag_linear && filter.mip_linear);
    asset[2] = 0;
    filter = SamplerState::asset(asset);
    CHECK(filter.high == filter.low && filter.anisotropy == 1 && !filter.mip_linear);

    std::puts("DXIL package, material keys and shader bindings: ok");
}
