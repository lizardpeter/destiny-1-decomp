// Built only by bench_mesh_draw.py. Reuse the replay fixture with the device recorders silenced.
// The regular verify_mesh_draw.py checks correctness separately, including the matrices at each draw.
#include <chrono>
#include "mesh_draw_probe.cpp"

namespace d1::engine::gfx {
extern decltype(mesh_draw_enhanced) mesh_draw_before;
}

extern "C" void time_meshes(unsigned per_part, unsigned percent, unsigned cases, unsigned repeats, uint64_t* samples,
                            unsigned filter, const uint8_t* entries) {
    constexpr unsigned count = 230;
    probe_run(0, 13, 0, nullptr);  // just initialise the tag table and globals
    g_record = false;
    g_tags = 0, g_used = 0;
    g_context.device = reinterpret_cast<GfxDevice*>(g_device);
    g_scope = make_tag(make<uint8_t>(0x130));
    (&d1::image_global<int32_t>(0x02707ef0))[9] = g_scope;

    Mesh mesh{};
    mesh.flag_count = count;
    // Visibility is active on pass 1. Occlusion is active on pass 0.
    const unsigned pass = filter == 1 ? 1 : 0;
    mesh.pass[0].pass = int8_t(pass);
    auto* entry = &d1::image_global<uint8_t>(filter == 1 ? 0x00844d00 : 0x00844e40);
    if (filter) {
        for (auto& value : g_visible) value = uint8_t(next());
        for (auto& value : g_occluders) value = uint8_t(next());
        const void* occluders = g_occluders;
        std::memcpy(g_renderer + 0x1fba8, &occluders, sizeof occluders);
    }
    mesh.transforms = make_tag(make<float>(16 * count));
    auto* const p = make<MeshParts>(1);
    const int32_t tag = make_tag(p);
    point(mesh.pass[0].parts, &tag, 1);
    MeshMaterial material{};
    material.shaders = make_tag(make<uint8_t>(16));
    point(p->materials, &material, 1);
    MeshStream stream{};
    stream.vertices[0] = make_tag(make<uint8_t>(64));
    stream.vertices[1] = -1;
    stream.indices = make_tag(make<uint8_t>(64));
    stream.count = 300;
    point(p->streams, &stream, 1);

    MeshPart parts[count]{};
    uint8_t flags[count];
    for (g_case = 0; g_case < cases; ++g_case) {
        unsigned n = 0;
        for (unsigned i = 0; i < count;) {
            // per_part == 0: a mix of one-instance and longer parts.
            const unsigned length = per_part ? per_part : below(2) ? 1 : 1 + below(8);
            MeshPart& part = parts[n++];
            part.instances = uint16_t(length < count - i ? length : count - i);
            part.flags = part.transform = uint16_t(i);
            part.extra = INT32_MIN;
            i += part.instances;
        }
        point(p->parts, parts, n);
        for (auto& flag : flags) flag = below(100) < percent ? uint8_t(below(12)) : 0x1f;
        if (filter)
            for (unsigned i = 0; i < count; ++i) g_bits[i] = {uint16_t(next()), uint8_t(1u << below(8)), 0};
        for (unsigned order = 0; order < 2; ++order) {
            const bool old = (g_case ^ order) & 1;
            auto draw = old ? mesh_draw_before : mesh_draw_enhanced;
            // Set the replay image entry before the warm-up, outside the timed region.
            if (filter) std::memcpy(entry, entries + (old ? 0 : 12), 12);
            const auto run = [&] { draw(&mesh, &g_context, 0, flags, pass, g_bits, g_visible, g_renderer, 0, filter == 2); };
            run();
            const auto start = std::chrono::steady_clock::now();
            for (unsigned i = 0; i < repeats; ++i) run();
            samples[old * cases + g_case] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - start).count();
        }
    }
    g_record = true;
}
