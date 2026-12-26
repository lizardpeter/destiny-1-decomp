// Windows integration. Run beside the offline shader package.
#include "dx12_fixture.h"
#include "../gfx/dx12/display.h"
#include "../gfx/dx12/context.h"
#include "engine/gfx/device_draw.h"
#include "engine/gfx/render_target_records.h"
#include <memory>
#include <future>
#include <exception>
#include "device_lists.h"
#include "native_input.h"
// Deterministic input sample at queue submission.
void d1::input::mouse_totals(int32_t& x, int32_t& y) { x = 2; y = 0; }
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
        uint32_t completed = 0;
        std::array<std::array<std::array<uint64_t, 16>, 2>, 12> results{};
        Display display(device, false);
        if (d1::native_display_open() != 1 || d1::native_flip_completion().arg != -1) return 16;
        d1::native_display_register_buffers(nullptr, 3, 128, 128, 128);
        const float positions[][4] = {{-0.75f,-0.75f,0,1}, {0,0.75f,0,1}, {0.75f,-0.75f,0,1}};
        const uint16_t indices[] = {0,0,1,2};
        Geometry geometry;
        gfx::VertexBufferData vb{};
        vb.bytes = sizeof positions;
        vb.address = uint64_t(positions);
        vb.stride = 16;
        vb.vertices = 3;
        gfx::VertexBufferData dynamic = vb;
        dynamic.kind = 1;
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
        const Formats mrt{{0xfac00a, 0xfac70c}, true};
        pipelines.prepare(vertex, solid, declaration, state, mrt);
        pipelines.prepare(vertex, textured, declaration, state, mrt);
        if (pipelines.size() != 4) return 18;
        pipelines.prepare(vertex, solid, declaration, state, {}, true);
        if (pipelines.size() != 5) return 22;
        std::array<uint8_t, 32> texture{}, old{}, page{};
        std::array<uint32_t, 4> sampler{0x92u, 0u, 0u, 0u};  // clamp, point
        auto duplicate = sampler;
        const float red[4] = {1,0,0,1};
        const float clear[] = {1,0,1,1};
        gfx::GfxGlobals ring{};
        gfx::SavedDeviceState saved{};
        ring.ring_head = ring.ring_tail = UINT32_MAX - 1;
        for (UINT i = 0; i < 12; ++i) {
            UINT size = i < 6 ? 128 : 97;
            device.resize(size, size);
            device.begin(clear, 0.0f, 18);
            const bool offscreen = i >= 4;
            UINT output = 0, dest = 0, depth = 0, extra = 0, intermediate = 0;
            {
                gfx::GfxDevice engine{};
                engine.flag_26 = 1;
                Context context(device, geometry, pipelines, engine);
                if (offscreen) {
                    const auto side = uint16_t(size);
                    dest = d1::native_display_record(i % 3, size, size);
                    d1::NativeTargetFill t{2, side, side, 1, false, 0xfac00a, 0};
                    output = d1::native_render_target_filled(t);
                    intermediate = d1::native_render_target_filled(t);
                    if (output == intermediate || !d1::native_render_target_bound(output) ||
                        d1::native_render_target_binding(2) != intermediate) return 19;
                    const auto view = gfx::native_target_mark(d1::native_render_target_view(t, d1::NativeTargetSource::Target));
                    const std::array<uint32_t, 8> sampled{view};
                    if (!d1::native_texture_named(sampled.data())) return 20;
                    depth = d1::native_render_target_filled({3, side, side, 1, true, 0x204704, 0});
                    if (i >= 10) extra = d1::native_render_target_filled({4, side, side, 1, false, 0xfac70c, 0});
                }
                if (!i || i == 4 || i == 7) {
                    old = texture;
                    if (!d1::native_engine_texture_create(texture.data(), 7, 0xfac00a, 3, 2, 1)) return 10;
                    if (d1::native_texture_named(old.data())) return 11;
                    d1::native_engine_texture_freed(old.data());
                    if (!d1::native_texture_named(texture.data())) return 12;
                }
                const uint32_t row[3] = {0xff00ff00,0xff00ff00,0xff00ff00};
                d1::native_engine_texture_write(texture.data(), reinterpret_cast<const uint8_t*>(row), 0, sizeof row, 2);
                if (!i) {
                    if (!d1::native_engine_texture_create(page.data(), 8, 0xfac023, 8, 8, 4)) return 13;
                    uint32_t w, h;
                    if (!d1::native_texture_build_size(8, &w, &h) || w != 8 || h != 8) return 14;
                    // BC1 solid green blocks, including the last sub-block mips.
                    uint64_t blocks[7]{};
                    for (auto& block : blocks) block = 0x07e0;
                    d1::native_texture_built(8, reinterpret_cast<uint8_t*>(blocks + 4), 1, 3);
                    d1::native_texture_built(8, reinterpret_cast<uint8_t*>(blocks), 0, 1);
                }
                d1::native_sampler_loaded(sampler.data());
                d1::native_sampler_loaded(duplicate.data());
                if (sampler != duplicate || sampler[3] != Sampler::tag) return 7;
                if (!i) {
                    d1::native_resource_publish_begin();
                    d1::native_buffer_bound(&vb, 1, false, false);
                    d1::native_resource_publish_end();
                    d1::native_buffer_bound(&ib, 2, true, false);
                } else if (i == 2) {
                    auto ref = ib.native_buffer;
                    ib.wide = 1;
                    ib.address = uint64_t(wide_indices);
                    d1::native_buffer_bound(&ib, 2, true, true);
                    if (ib.native_buffer != ref) return 5;
                }
            }
            d1::native_dx12_frame_begin();
            for (unsigned j = 0; j < 4; ++j) {
                auto& r = ring.records[j];
                r.ready = 0;
                r.final_close = j == 3;
                gfx::queue_record(ring, r);
            }
            if (d1::native_dx12_finish_frame(ring)) return 8;
            {
                gfx::GfxDevice engine{};
                Context context(device, geometry, pipelines, engine);
                gfx::set_viewport_enhanced(&engine, 0, 0, size, size, 0.0f, 1.0f);
                d1::device_list_begin(uint64_t(&engine));
                if (i) {
                    try {
                        d1::device_list_inherit(uint64_t(&engine), uint64_t(&saved));
                        return 15;
                    } catch (const std::logic_error&) {}
                }
                if (offscreen) {
                    const UINT colors[4] = {output, extra};
                    d1::device_list_targets(uint64_t(&engine), colors, depth);
                    if (d1::device_list_depth(uint64_t(&engine)) != depth) return 21;
                }
                engine.textures[1][0] = i < 6 ? texture.data() : page.data();
                engine.samplers[1][0] = sampler.data();
                d1::native_ctx_resources(uint64_t(&engine), engine.textures, engine.samplers);
                // The winning solid draw inherits this row. It stays black
                // unless submission applies the last two mouse counts.
                auto* tint = gfx::alloc_constant_buffer_enhanced(&engine, 1, 0, sizeof red);
                const float black[] = {0,0,0,1};
                std::memcpy(tint, black, sizeof black);
                const auto scene = d1::native_latch_scene({{0,0}, {0.5f,1}, {-1,-1}, {1,1}});
                const float* which[] = {static_cast<const float*>(tint)};
                auto* row = d1::native_latch_rows(uint64_t(&engine), scene, 1, which);
                if (!row) throw std::runtime_error("camera row rejected");
                std::memcpy(row->c[0], black, sizeof black);
                row->c[1][0] = 1;
                d1::device_list_save(uint64_t(&engine), uint64_t(&saved));
                d1::native_ctx_textures_clear(uint64_t(&engine));
                d1::device_list_close(uint64_t(&engine), uint64_t(&ring.records[0]));
                gfx::publish_record(ring.records[0]);
            }
            std::array<std::exception_ptr, 3> errors{};
            auto record = [&](unsigned pass) {
                try {
                    gfx::GfxDevice engine{};
                    engine.flag_26 = 1;
                    Context context(device, geometry, pipelines, engine);
                    d1::native_ctx_context(uint64_t(&engine), &engine.contexts[0]);
                    d1::native_ctx_raster(uint64_t(&engine), 0.0f, 0.0f);
                    d1::device_list_begin(uint64_t(&engine));
                    d1::device_list_inherit(uint64_t(&engine), uint64_t(&saved));
                    d1::device_list_new_pass(uint64_t(&engine));
                    if (!pass) d1::native_clear(uint64_t(&engine), 0xcc, {{0,0,1,1}, 1, 17, 255});
                    gfx::set_vertex_layout_enhanced(&engine, layout.get());
                    gfx::set_vs_enhanced(&engine, vertex);
                    if (pass == 1) {
                        const auto ref = dynamic.native_buffer;
                        auto* data = d1::native_vertex_buffer_memory(&dynamic, &dynamic.native_buffer, dynamic.bytes);
                        if (ref && ref != dynamic.native_buffer) throw std::runtime_error("changed dynamic handle");
                        std::memcpy(data, positions, sizeof positions);
                        dynamic.address = uint64_t(data);
                        d1::native_vertex_stream(uint64_t(&engine), 0, 1, &dynamic, 0, 3);
                        // Discard immediately. The bound address must remain valid until the frame fence.
                        auto* replacement = d1::native_vertex_buffer_memory(&dynamic, &dynamic.native_buffer, dynamic.bytes);
                        if (replacement == data) throw std::runtime_error("reused live vertex allocation");
                        std::memset(replacement, 0, dynamic.bytes);
                        dynamic.address = uint64_t(replacement);
                    } else d1::native_vertex_stream(uint64_t(&engine), 0, 1, &vb, 0, 3);
                    d1::native_index_buffer(uint64_t(&engine), 2, &ib);
                    if (pass != 1) {
                        auto* tint = gfx::alloc_constant_buffer_enhanced(&engine, 1, 0, sizeof red);
                        const float yellow[4] = {1,1,0,1};
                        std::memcpy(tint, yellow, sizeof yellow);
                    }
                    auto fixed = state;
                    fixed.stencil_ref = pass == 0 ? 18 : 17;
                    d1::native_ctx_fixed(uint64_t(&engine), &fixed);
                    uint32_t ticket = 0;
                    if (pass < 2) {
                        auto& counters = results[i][pass];
                        d1::native_occlusion_counters(uint64_t(&engine), false, ticket,
                            {uint64_t(counters.data()), 1, [](uint64_t ptr, uint64_t, uint64_t samples) {
                                d1::publish_samples(reinterpret_cast<uint64_t*>(ptr), samples);
                            }});
                    }
                    if (pass == 0) {
                        // Wrong stencil reference must reject yellow.
                        gfx::set_ps_enhanced(&engine, solid);
                        gfx::draw_enhanced(&engine, 3, 3);
                    } else if (pass == 1) {
                        gfx::set_ps_enhanced(&engine, i & 1 ? textured : solid);
                        if (i == 2) d1::native_draw_fullscreen(uint64_t(&engine), 0);
                        else if (i == 4) d1::native_draw_inline(uint64_t(&engine), 3, 1, positions, sizeof positions[0], 0);
                        else if (i == 5) d1::native_draw_quads(uint64_t(&engine), 3, 0, 1, 0);
                        else if (i == 10) {
                            const float quad[][4] = {{-0.75f,-0.75f,0,1},{-0.75f,0.75f,0,1},
                                                      {0.75f,0.75f,0,1},{0.75f,-0.75f,0,1}};
                            d1::native_draw_inline(uint64_t(&engine), 7, 1, quad, sizeof quad[0], 0);
                        } else if (i & 1) gfx::draw_instanced_enhanced(&engine, 3, 3, 0, 1);
                        else gfx::draw_indexed_instanced_enhanced(&engine, 3, 3, 0, 0, 0, 1);
                    } else {
                        // This wins at equal depth if submitted before pass 1.
                        gfx::set_ps_enhanced(&engine, i & 1 ? solid : textured);
                        gfx::draw_indexed_enhanced(&engine, 3, 0, 1, 3);
                    }
                    if (pass < 2) d1::native_occlusion_counters(uint64_t(&engine), true, ticket, {});
                    if (!pass) {
                        // The stencil-rejected query has zero samples. If predication
                        // fails the yellow draw wins depth before pass 1.
                        fixed.stencil_ref = 17;
                        d1::native_ctx_fixed(uint64_t(&engine), &fixed);
                        d1::native_predicate_begin(uint64_t(&engine), ticket, true);
                        gfx::draw_enhanced(&engine, 3, 3);
                        d1::native_predicate_end(uint64_t(&engine));
                    }
                    if (pass == 2 && offscreen) {
                        d1::native_gpu_sync(uint64_t(&engine));
                        d1::native_render_target_copy(uint64_t(&engine), output, intermediate);
                        d1::native_compute_copy(uint64_t(&engine), intermediate, 0, 0, size, size, dest, 0, 0);
                    }
                    if (pass == 2) d1::native_end_of_pipe_interrupt(uint64_t(&engine));
                    d1::device_list_close(uint64_t(&engine), uint64_t(&ring.records[pass + 1]));
                    gfx::publish_record(ring.records[pass + 1]);
                    d1::native_ctx_context(uint64_t(&engine), nullptr);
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
            if (!d1::native_dx12_finish_frame(ring) || ring.ring_head != ring.ring_tail) return 9;
            if (i == 11) {
                gfx::GfxDevice engine{};
                Context context(device, geometry, pipelines, engine);
                d1::native_engine_texture_freed(texture.data());
                d1::native_engine_texture_freed(page.data());
                d1::native_buffer_free(ib.native_buffer, uint64_t(&ib));
                d1::native_buffer_free(vb.native_buffer, uint64_t(&vb));
                d1::native_buffer_free(dynamic.native_buffer, uint64_t(&dynamic));
            }
            if (i % 6 < 4) {
                d1::native_dx12_present(i + 1, &completed, i + 1);
                continue;
            }
            auto pixels = device.buffer(device.pitch() * size, D3D12_HEAP_TYPE_READBACK);
            display.present(i + 1, &completed, i + 1, &pixels);
            d1::native_wait_flips_done();
            constexpr auto valid = 1ull << 63;
            if (results[i][0][1] != valid || results[i][1][1] <= valid || results[i][1][15] != valid)
                return 23;
            const auto flip = d1::native_flip_completion();
            if (flip.pending_count || flip.arg != i + 1 || !flip.tsc || completed != i + 1 ||
                d1::native_gpu_finished() != i + 1) return 17;
            d1::native_wait_display_event();
            d1::native_wait_display_event();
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
