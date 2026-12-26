#pragma once
#include "../gfx/dx12/assets.h"
#include "../src/device_lists.h"
#include "engine/gfx/device_context.h"

namespace d1::dx12 {
// Minimal synthetic headers for the existing asset loader. No game bytes.
// Both ends of the test derive their own keys through the engine registry.
struct Fixture {
    alignas(8) std::array<uint8_t, 128> mesh{}, color{}, sample{};
    const engine::gfx::VsWrapper* vertex() const { return reinterpret_cast<const engine::gfx::VsWrapper*>(mesh.data()); }
    Fixture() {
        // Fetch float4 from element 0 into v4..7 and export POS0.
        const uint32_t fetch[] = {0xc0880300, 0xbf8c007f, 0xe00c2000, 0x80040400, 0xbf8c0000, 0xbe802000};
        const uint32_t vs[] = {0xbe802100, 0xf80008cf, 0x07060504, 0xbf810000};
        mesh[0x14 + 3] = 1;
        mesh[0x14 + 8 + 0x1c + 4] = gcn::kUsagePtrVertexBufferTable;
        mesh[0x14 + 8 + 0x1c + 6] = 2;
        native_shader_built(mesh.data(), true, vs, sizeof vs, fetch, sizeof fetch);
        // Load cb0[0] into s16..19 and export it as MRT0.
        const uint32_t ps[] = {0xc2880500, 0xbf8c007f, 0x7e000210, 0x7e020211, 0x7e040212, 0x7e060213,
                               0xf800180f, 0x03020100, 0xbf810000};
        color[3] = 1;
        color[20] = 8 * 2;
        color[60] = gcn::kUsageImmConstBuffer;
        color[62] = 4;
        native_shader_built(color.data(), false, ps, sizeof ps, nullptr, 0);
        // Sample t0 via s0 at (0,0).
        const uint32_t textured[] = {0x7e000280, 0x7e020280, 0xf0800f00, 0x00020600, 0xf800180f, 0x09080706, 0xbf810000};
        sample[3] = 2;
        sample[20] = 16 * 2;
        sample[60] = gcn::kUsageImmSampler;
        sample[64] = gcn::kUsageImmResource;
        sample[66] = 8;
        native_shader_built(sample.data(), false, textured, sizeof textured, nullptr, 0);
    }
};
}
