// The vertex fetch shader generator (include/engine/gfx/fetch_shader.h): console SDK library code linked into the
// eboot. The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/fetch_shader.h"

#include <cstring>

namespace d1::engine::gfx {

D1_GAME_ABI void fetch_shader_plan(FetchShaderBuild* b, const uint32_t* regs, int32_t inputs, const uint32_t* step,
                                   uint8_t vertex_base_sgpr, uint8_t instance_base_sgpr) {
    const uint32_t r2 = regs[2], r3 = regs[3];
    const uint32_t mode = step == nullptr ? r2 & 0x3000000 : 0x3000000;
    const uint32_t first = (((r3 >> 12 | r3 >> 7) & 1) + 3 + (r3 >> 11 & 1) + (r3 >> 10 & 1) + (r3 >> 9 & 1) + (r3 >> 8 & 1) +
                            (r3 & 1) + (r3 >> 1 & 0x1F) + (r3 >> 12 & 1) + (r3 >> 7 & 1) + (r3 >> 24 & 1)) & ~3u;
    uint32_t room = ((r2 >> 3 & 0x78) + 8) - first;
    const uint32_t none = room == 0;
    room = (room >> 2) + none * 2;
    b->size = uint16_t(uint16_t((uint32_t(inputs) - 1 + room) / room) * 4 + uint16_t(inputs) * 0xC +
                       (vertex_base_sgpr == 0 ? -4 : 0) + (instance_base_sgpr != 0 ? 4 : 0) + 0x10);
    b->first_vgpr = first;
    b->per_batch = room;
    b->step = step;
    b->vertex_base_sgpr = vertex_base_sgpr;
    b->instance_base_sgpr = instance_base_sgpr;
    b->flags = 0;
    b->vgpr_count = (((r2 >> 6) + none) & 0xF) << 6 | mode;
}
D1_FAITHFUL(00f82fe0, fetch_shader_plan);

D1_GAME_ABI void fetch_shader_write(uint32_t* out, const FetchShaderBuild* b) {
    // the step registers an input's step value names (0: the vertex index in VGPR 0)
    const uint32_t step_vgpr[4] = {0, 3, uint32_t((b->flags & 1) + 1), 2};
    uint32_t table_sgpr = 0xFFFFFFFF;  // the vertex buffer table's SGPR (usage slot type 0x17)
    for (uint32_t k = 0; k < b->slots; ++k)
        if (b->slot_table[k * 4] == 0x17) table_sgpr = b->slot_table[k * 4 + 2];
    uint32_t n = 0;
    if (b->vertex_base_sgpr != 0) out[0] = b->vertex_base_sgpr | 0x4A000000u, n = 1;
    if (b->instance_base_sgpr != 0) out[n] = b->instance_base_sgpr | 0x4A060600u, ++n;
    uint32_t limit = b->inputs;
    if (limit != 0) {
        uint32_t loaded = 0, written = 0;
        do {
            uint32_t k = 0;
            if (b->per_batch != 0) {
                while (loaded < limit) {
                    const uint8_t semantic = b->input_table[loaded * 4];
                    uint32_t slot = semantic;
                    if (b->remap != nullptr) {  // (the remap count takes the place of the limit until the batch ends)
                        limit = b->remap_count;
                        uint32_t j = 0;
                        if (limit == 0) {
                            slot = semantic;
                        } else {
                            do {
                                slot = j;
                                if (limit <= slot) break;
                                ++j;
                            } while (b->remap[slot] != semantic);
                        }
                    }
                    out[n] = ((k * 4 + b->first_vgpr) & 0x7F) << 15 | (slot & 0x3F) << 2 | (table_sgpr & 0x7E) << 8 | 0xC0800100u;
                    ++loaded, ++n, ++k;
                    if (b->per_batch <= k) break;
                    limit = b->inputs;
                }
            }
            out[n] = 0xBF8C007Fu;  // s_waitcnt lgkmcnt(0)
            uint32_t next = n + 1;
            if (written < loaded) {
                uint32_t i = 0;
                do {
                    const uint32_t a = written + i;
                    const uint32_t step = b->step != nullptr ? step_vgpr[b->step[a]] | 0x80000000u : 0x80000000u;
                    const uint8_t* in = b->input_table + uint64_t(a) * 4;
                    out[n + 1 + 2 * i] = ((uint32_t(in[2]) * 0x40000 + 0x1FC0000) & 0x1FC0000) | 0xE0002000u;
                    out[n + 2 + 2 * i] = (((b->first_vgpr >> 2) + i) & 0x1F) << 16 | uint32_t(in[1]) << 8 | step;
                    ++i;
                } while (loaded - written != i);
                next = next + loaded * 2 - written * 2;
                written = loaded;
            }
            n = next;
            limit = b->inputs;
        } while (written < limit);
    }
    out[n] = 0xBF8C0000u;      // s_waitcnt
    out[n + 1] = 0xBE802000u;  // s_setpc_b64
    out[n + 2] = b->remap_count != 0 ? b->remap_count : b->inputs;
}
D1_FAITHFUL(00f83180, fetch_shader_write);

D1_GAME_ABI uint64_t fetch_shader_size(const uint32_t* vs_header) {
    FetchShaderBuild b{};
    const auto* h = reinterpret_cast<const uint8_t*>(vs_header);
    fetch_shader_plan(&b, vs_header + 2, h[0x24], nullptr, h[0x27] & 0xF, h[0x27] >> 4);
    return b.size;
}
D1_FAITHFUL(00f8e960, fetch_shader_size);

D1_GAME_ABI void fetch_shader_generate(uint32_t* out, uint32_t* object, const uint32_t* vs_header, const uint32_t* step) {
    FetchShaderBuild b{};
    const auto* h = reinterpret_cast<const uint8_t*>(vs_header);
    fetch_shader_plan(&b, vs_header + 2, h[0x24], step, h[0x27] & 0xF, h[0x27] >> 4);
    b.inputs = h[0x24];
    b.slots = vs_header[0] >> 24;
    b.slot_table = h + 0x28;
    b.input_table = h + uint64_t(b.slots) * 4 + 0x28;
    fetch_shader_write(out, &b);
    *object = b.vgpr_count;
}
D1_FAITHFUL(00f8e9d0, fetch_shader_generate);

}  // namespace d1::engine::gfx
