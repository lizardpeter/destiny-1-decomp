// Windows integration. Run beside the offline shader package.
#include "dx12_fixture.h"
#include "../gfx/dx12/context.h"
#include "engine/gfx/device_draw.h"
#include <memory>
#include <future>
#include <exception>
#include "device_lists.h"
#include <cstdio>
#include <fstream>
#include <stdexcept>
using namespace d1::dx12;
int main(int argc, char** argv) try {
    bool warp = argc == 2 && !std::strcmp(argv[1], "--warp");
    HWND window = CreateWindowExW(0, L"STATIC", L"D1 DX12", WS_OVERLAPPEDWINDOW, 0, 0, 320, 240,
                                  nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!window) return 1;
    {
        Device device(window, 128, 128, warp);
        const float positions[][4] = {{-0.75f,-0.75f,0,1}, {0,0.75f,0,1}, {0.75f,-0.75f,0,1}};
        const uint16_t indices[] = {0,0,1,2};
        Geometry geometry;
        gfx::VertexBufferData vb{};
        vb.bytes = sizeof positions;
        vb.address = uint64_t(positions);
        vb.stride = 16;
        vb.vertices = 3;
        gfx::IndexBufferData ib{};
        ib.count = 4;
        ib.address = uint64_t(indices);
        const uint32_t wide_indices[] = {0,0,1,2};
        gfx::VertexLayout::Element element{0x70e, 0, 0, {}};
        const uint32_t strides[] = {16,0,0,0};
        std::unique_ptr<gfx::VertexLayout, decltype(&gfx::vertex_layout_destroy_enhanced)> layout(
            gfx::vertex_layout_create_enhanced(&element, 1, strides), &gfx::vertex_layout_destroy_enhanced);
        auto& declaration = *static_cast<Layout*>(layout.get());
        std::ifstream package("shaders.d1dx", std::ios::binary);
        Programs programs(package);
        Pipelines pipelines(device, programs);
        Fixture fixture;
        auto* vertex = fixture.vertex();
        auto* solid = fixture.color.data();
        auto* textured = fixture.sample.data();
        d1::NativeFixedState state{};
        state.flags = state.DepthTest | state.DepthWrite | state.StencilTest;
        state.depth_compare = 1;  // LESS: a second draw at the same depth must fail
        state.front_zfail_cmp = state.back_zfail_cmp = 2 << 4;  // EQUAL
        state.stencil_compare_mask = 255;
        state.stencil_ref = 17;
        state.write_mask = 15;
        pipelines.prepare(vertex, solid, declaration, state);
        pipelines.prepare(vertex, textured, declaration, state);
        state.stencil_ref = 18;
        pipelines.prepare(vertex, solid, declaration, state);
        if (pipelines.size() != 2) return 6;
        Texture texture{7, {}};
        std::array<uint32_t, 4> sampler{0x92u, 0u, 0u, 0u};  // clamp, point
        auto duplicate = sampler;
        const float red[4] = {1,0,0,1};
        const float clear[] = {0,0,1,1};
        for (UINT i = 0; i < 12; ++i) {
            UINT size = i < 6 ? 128 : 97;
            device.resize(size, size);
            device.begin(clear, 1.0f, 17);
            if (!i) texture.resource = device.upload_rgba(texture.descriptor, 1, 1, std::array<uint32_t,1>{0xff00ff00});
            {
                gfx::GfxDevice engine{};
                engine.flag_26 = 1;
                Context context(device, geometry, pipelines, engine);
                d1::native_sampler_loaded(sampler.data());
                d1::native_sampler_loaded(duplicate.data());
                if (sampler != duplicate || sampler[3] != Sampler::tag) return 7;
                if (!i) {
                    d1::native_buffer_bound(&vb, 1, false, false);
                    d1::native_buffer_bound(&ib, 2, true, false);
                } else if (i == 2) {
                    auto ref = ib.native_buffer;
                    ib.wide = 1;
                    ib.address = uint64_t(wide_indices);
                    d1::native_buffer_bound(&ib, 2, true, true);
                    if (ib.native_buffer != ref) return 5;
                }
            }
            device.start_lists(3);
            std::array<Record, 3> records{};
            std::array<Record*, 3> order{&records[0], &records[1], &records[2]};
            std::array<std::exception_ptr, 3> errors{};
            auto record = [&](unsigned pass) {
                try {
                    gfx::GfxDevice engine{};
                    engine.flag_26 = 1;
                    Context context(device, geometry, pipelines, engine);
                    d1::device_list_begin(uint64_t(&engine));
                    d1::native_ctx_texture(uint64_t(&engine), 1, 0, &texture);
                    d1::native_ctx_sampler(uint64_t(&engine), 1, 0, sampler.data());
                    gfx::set_viewport_enhanced(&engine, 0, 0, size, size, 0.0f, 1.0f);
                    gfx::set_vertex_layout_enhanced(&engine, layout.get());
                    gfx::set_vs_enhanced(&engine, vertex);
                    d1::native_vertex_stream(uint64_t(&engine), 0, 1, &vb, 0, 3);
                    d1::native_index_buffer(uint64_t(&engine), 2, &ib);
                    auto* tint = gfx::alloc_constant_buffer_enhanced(&engine, 1, 0, sizeof red);
                    const float yellow[4] = {1,1,0,1};
                    std::memcpy(tint, pass == 1 ? red : yellow, sizeof red);
                    auto fixed = state;
                    fixed.stencil_ref = pass == 0 ? 18 : 17;
                    d1::native_ctx_fixed(uint64_t(&engine), &fixed);
                    if (pass == 0) {
                        // Wrong stencil reference must reject yellow.
                        gfx::set_ps_enhanced(&engine, solid);
                        gfx::draw_enhanced(&engine, 3, 3);
                    } else if (pass == 1) {
                        gfx::set_ps_enhanced(&engine, i & 1 ? textured : solid);
                        if (i & 1) gfx::draw_instanced_enhanced(&engine, 3, 3, 0, 1);
                        else gfx::draw_indexed_instanced_enhanced(&engine, 3, 3, 0, 0, 0, 1);
                    } else {
                        // This wins at equal depth if submitted before pass 1.
                        gfx::set_ps_enhanced(&engine, i & 1 ? solid : textured);
                        gfx::draw_indexed_enhanced(&engine, 3, 0, 1, 3);
                    }
                    d1::device_list_close(uint64_t(&engine), uint64_t(&records[pass]));
                } catch (...) {
                    errors[pass] = std::current_exception();
                }
            };
            if (i % 6 == 4) {
                // Force reverse claim and completion order on a readback frame.
                record(2);
                record(1);
                record(0);
            } else {
                auto last = std::async(std::launch::async, record, 2);
                auto middle = std::async(std::launch::async, record, 1);
                record(0);
                middle.get();
                last.get();
            }
            for (auto& error : errors) if (error) std::rethrow_exception(error);
            device.finish_lists(order);
            if (i == 11) {
                gfx::GfxDevice engine{};
                Context context(device, geometry, pipelines, engine);
                d1::native_buffer_free(ib.native_buffer, uint64_t(&ib));
                d1::native_buffer_free(vb.native_buffer, uint64_t(&vb));
            }
            if (i % 6 < 4) {
                device.present(false);
                continue;
            }
            auto pixels = device.buffer(device.pitch() * size, D3D12_HEAP_TYPE_READBACK);
            device.present(false, &pixels);
            void* ptr;
            check(pixels.resource->Map(0, nullptr, &ptr));
            auto p = static_cast<const uint32_t*>(ptr);
            uint32_t edge = p[0], center = p[size / 2 * (device.pitch() / 4) + size / 2];
            D3D12_RANGE none{};
            pixels.resource->Unmap(0, &none);
            if (edge != 0xffff0000 || center != (i & 1 ? 0xff00ff00 : 0xff0000ff)) {
                std::fprintf(stderr, "frame %u: edge %08x center %08x\n", i, edge, center);
                return 2;
            }
        }
        device.drain();
    }
    DestroyWindow(window);
    if (GetModuleHandleW(L"vulkan-1.dll")) return 3;
    std::puts("DX12 mesh, texture, clear, resize and readback passed");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 4;
}
