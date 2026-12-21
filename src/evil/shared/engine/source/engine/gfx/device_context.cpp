// cmdlist_begin (007dcce0): the device takes its next command-list record, resets it, registers it with
// the ordering system (026e4840) and starts recording on the context the globals name, with that
// context's cached state invalidated. The file path is a proposal (docs/source-tree.md); the names are
// made up (records/names.tsv).
#include "engine/gfx/device_context.h"

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <utility>

namespace d1::engine::gfx {

namespace {
constexpr uint64_t kOrdering = 0x026e4840;  // the ordering system the records and contexts register with
}  // namespace

// device_save_state (007db900): a render view's saved device state, for a list that inherits it
// (cmdlist_begin_inherit). Scalar state and the four colour targets' and the depth target's blocks and
// record ids are copied field by field (the table below, from the original's stores); each stage's 16
// samplers (16 bytes) and textures (32 bytes) are copied from the objects the device's slots point to,
// with a byte per slot saying whether one was bound; then the context's cached state (+0xc0, 0xbb0 bytes)
// and its 48 KiB block (at the pointer at +0xc8); and +0x1784 the globals' +0xb4 with bit 0 flipped.
D1_GAME_ABI void device_save_state(SavedDeviceState* saved, GfxDevice* device) {
    auto* out = reinterpret_cast<uint8_t*>(saved);
    const auto* dev = reinterpret_cast<const uint8_t*>(device);
    static constexpr struct { uint16_t to, from, bytes; } kFields[] = {
        {0x000, 0x2578, 40}, {0x028, 0x25b4, 17}, {0x03c, 0x25c8, 8},  {0x044, 0x25e8, 4},  {0x048, 0x0024, 1},
        {0x049, 0x0026, 1},  {0x04c, 0x26e4, 176}, {0x128, 0x27c4, 16}, {0x13c, 0x26b0, 52}, {0x170, 0x1d28, 16},
        {0x180, 0x25ac, 8},  {0x188, 0x25d0, 24}, {0x1a0, 0x25f0, 4}};
    for (const auto& f : kFields) std::memcpy(out + f.to, dev + f.from, f.bytes);
    for (int s = 0; s < 7; ++s)
        for (int i = 0; i < 16; ++i) {
            const void* p;
            std::memcpy(&p, dev + 0x21F8 + (s * 16 + i) * 8, 8);
            out[0x8A4 + s * 16 + i] = p != nullptr;
            if (p) std::memcpy(out + 0x1A4 + s * 0x100 + i * 16, p, 16);
        }
    for (int s = 0; s < 7; ++s)
        for (int i = 0; i < 16; ++i) {
            const void* p;
            std::memcpy(&p, dev + 0x1E78 + (s * 16 + i) * 8, 8);
            out[0x1714 + s * 16 + i] = p != nullptr;
            if (p) std::memcpy(out + 0x914 + s * 0x200 + i * 32, p, 32);
        }
    const uint8_t* context;
    std::memcpy(&context, dev + 0x50, 8);
    std::memcpy(out + 0x1788, context + 0xC0, 0xBB0);
    const void* block;
    std::memcpy(&block, context + 0xC8, 8);
    std::memcpy(out + 0x2338, block, 0xC000);
    const uint8_t* globals;
    std::memcpy(&globals, dev, 8);
    uint32_t v;
    std::memcpy(&v, globals + 0xB4, 4);
    v ^= 1;
    std::memcpy(out + 0x1784, &v, 4);
}
D1_FAITHFUL(007db900, device_save_state);

// device_default_resources (007dc7b0): the device's default textures and sampler, made at the end of
// gfx_device_init. A 256x256 8_8_8_8 texture filled with 0xFF (white, at 026df294) and one filled with 0
// (black, at 026df2b4: what unbinding a slot binds), each in GPU memory of its own; the default sampler (at
// 026df2d4); and the device's words +0x27c4..+0x27ec and +0x27f0..+0x2840 zeroed (target_flags and what follows).
// device_default_resources's sampler block (inline in the original): the default S# at 026df2d4.
void default_sampler_init() {
    void* s = &image_global<uint8_t>(0x026df2d4);
    game_function<D1_GAME_ABI void(void*)>(0x00f82bd0)(s);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f82c00)(s, 2);
    game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t)>(0x00f82d00)(s, 1, 1);
    game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t)>(0x00f82cb0)(s, 6, 6, 6);
    game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t)>(0x00f82da0)(s, 0, 0);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f82d20)(s, 4);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f81ee0)(s, 0);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f82d40)(s, 0);
    game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t)>(0x00f82c20)(s, 0, 0x7FFFFFFF);
}

D1_GAME_ABI void device_default_resources(GfxDevice* device) {
    image_global<uint8_t>(0x026df292) = game_function<D1_GAME_ABI uint8_t()>(0x00f848f0)();
    for (const auto [texture, fill] : {std::pair{0x026df294u, 0xFF}, std::pair{0x026df2b4u, 0x00}}) {
        void* t = &image_global<uint8_t>(texture);
        const uint32_t bytes = game_function<D1_GAME_ABI uint32_t(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                                                                   uint32_t, uint32_t)>(0x00f83530)(t, 0x100, 0x100, 1, 1, 0xFAC00A, 8, 0, 0);
        uint8_t* memory = game_function<D1_GAME_ABI uint8_t*(uint64_t, uint32_t)>(0x000b4a60)(bytes, 0xE);
        game_function<D1_GAME_ABI void*(void*, int, size_t)>(0x012aa980)(memory, fill, bytes);
        game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f841b0)(t, uint32_t(uint64_t(memory) >> 8));
        game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f839a0)(t, 0x10);
    }
    default_sampler_init();
    std::memset(reinterpret_cast<uint8_t*>(device) + 0x27C4, 0, 0x27EC - 0x27C4);  // (+0x27ec..+0x27f0 kept)
    std::memset(reinterpret_cast<uint8_t*>(device) + 0x27F0, 0, 0x2840 - 0x27F0);
}

D1_FAITHFUL(007dc7b0, device_default_resources);

D1_GAME_ABI CmdListRecord* cmdlist_begin(GfxDevice* device) {
    GfxGlobals* g = device->globals;
    const uint32_t index = g->next_record++;
    CmdListRecord* r = &g->records[index];
    game_function<D1_GAME_ABI void(CmdListRecord*)>(0x0006ac60)(r);
    // ready = 0, as an atomic compare-and-exchange loop (the original's lock cmpxchg)
    int32_t seen = __atomic_load_n(&r->ready, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&r->ready, &seen, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
    }
    r->order_slot = 0;
    r->submit_count = 0;
    r->final_close = 0;
    r->count_730 = 0;
    r->count_830 = 0;
    r->count_930 = 0;
    std::memset(r->dcb_ranges, 0, 0x604);
    game_function<D1_GAME_ABI void(void*, int32_t*)>(0x007ef890)(&image_global<uint8_t>(kOrdering), &r->order_slot);
    device->record = r;
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007dc270)(device, 0);
    const uint32_t ci = g->context_index;
    GfxContext* c = &device->contexts[ci];
    device->context = c;
    c->cached_1cb = 0xFF;
    c->cached_1c9 = 0xFFFF;
    c->cached_1c5 = 0xFFFFFFFF;
    c->cached_f2 = 0xFF;
    c->cached_f0 = 0xFFFF;
    c->cached_d0[3] = -1;
    c->cached_d0[2] = -1;
    c->cached_d0[1] = -1;
    c->cached_d0[0] = -1;
    std::memset(c->cached_fa, 0xFF, sizeof c->cached_fa);
    r->context_index = g->context_index;
    game_function<D1_GAME_ABI void(void*, GfxContext**)>(0x007ef9c0)(&image_global<uint8_t>(kOrdering), &device->context);
    return r;
}

D1_FAITHFUL(007dcce0, cmdlist_begin);

namespace {
// The device's u32 fields convert to float through a 64-bit signed conversion (exact for every u32).
inline float to_float(uint32_t v) { return float(int64_t(uint64_t(v))); }
// vminss a, b: a when a < b, else b (b when either is NaN).
inline float min_ss(float a, float b) { return a < b ? a : b; }
}  // namespace

namespace {
// A viewport (x, y, w, h, depth range) and scissor on the device and its context: the viewport's scale and
// offset, the window offset that centres the scissor in 16-pixel units, and the guard band
// (cmdlist_begin_inherit, set_viewport_scissor; set_viewport the viewport part alone).
void apply_viewport_only(GfxDevice* device, uint32_t vx, uint32_t vy, uint32_t vw, uint32_t vh, float zmin, float zmax) {
    using Ctx = GfxContext;
    // The viewport: scale and offset of x, y, z.
    const float half = image_global<float>(0x0165fe40);
    const float one = image_global<float>(0x0165fe44);
    const float neg_half = image_global<float>(0x0165fe48);
    const float w_half = to_float(vw) * half;
    const float hf = to_float(vh);
    const float depth = zmax - zmin;
    float scale[3], offset[3];
    scale[0] = w_half;
    scale[1] = hf * neg_half;
    offset[2] = zmin / depth;
    scale[2] = one / depth;
    offset[0] = to_float(vx) + w_half;
    offset[1] = to_float(vy) + hf * half;
    device->viewport_xywh[0] = vx;
    device->viewport_xywh[1] = vy;
    device->viewport_xywh[2] = vw;
    device->viewport_xywh[3] = vh;
    device->viewport_z[0] = zmin;
    device->viewport_z[1] = zmax;
    game_function<D1_GAME_ABI void(Ctx*, uint32_t, const float*, const float*)>(0x00f80340)(device->context, 0, scale,
                                                                                            offset);
}

void apply_viewport(GfxDevice* device, uint32_t vx, uint32_t vy, uint32_t vw, uint32_t vh, float zmin, float zmax,
                    uint32_t sx, uint32_t sy, uint32_t sw, uint32_t sh) {
    using Ctx = GfxContext;
    apply_viewport_only(device, vx, vy, vw, vh, zmin, zmax);
    const float half = image_global<float>(0x0165fe40);
    const float neg_half = image_global<float>(0x0165fe48);

    // The scissor, the window offset that centres it in 16-pixel units, and the guard band.
    game_function<D1_GAME_ABI void(Ctx*, uint32_t, uint32_t, uint32_t, uint32_t)>(0x00f80440)(device->context, sx, sy,
                                                                                              sw, sh);
    const float sixteenth = image_global<float>(0x0165fe4c);
    const float sw_half = to_float(sw) * half;
    const float cx = to_float(sx) + sw_half;
    const int32_t ox = int32_t(std::floor(cx * sixteenth + half));
    const float shf = to_float(sh);
    const float cy = to_float(sy) + shf * half;
    const int32_t oy = int32_t(std::floor(cy * sixteenth + half));
    game_function<D1_GAME_ABI void(Ctx*, int32_t, int32_t)>(0x00f7ebb0)(device->context, ox, oy);
    const float far_edge = image_global<float>(0x0165fe50);
    const float near_edge = image_global<float>(0x0165fe54);
    const float hw = std::fabs(sw_half);
    const float hh = std::fabs(shf * neg_half);
    const float ox16 = float(int32_t(uint32_t(ox) << 4));
    const float oy16 = float(int32_t(uint32_t(oy) << 4));
    const float xclip = min_ss(((cx - hw) - ox16) + near_edge, ox16 + ((far_edge - hw) - cx)) / hw;
    const float yclip = min_ss(((cy - hh) - oy16) + near_edge, oy16 + ((far_edge - hh) - cy)) / hh;
    game_function<D1_GAME_ABI void(Ctx*, float, float)>(0x00f7ec30)(device->context, xclip, yclip);
    device->scissor[0] = sx;
    device->scissor[1] = sy;
    device->scissor[2] = sw;
    device->scissor[3] = sh;
}
}  // namespace

D1_GAME_ABI void cmdlist_begin_inherit(GfxDevice* device, CmdListRecord* record, uint64_t,
                                       const SavedDeviceState* saved) {
    using Ctx = GfxContext;
    device->record = record;
    void* ordering = &image_global<uint8_t>(kOrdering);
    if (saved == nullptr) {
        game_function<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007dc270)(device, 0);
        const uint32_t ci = device->globals->context_index;
        Ctx* c = &device->contexts[ci];
        device->context = c;
        c->cached_1cb = 0xFF;
        c->cached_1c9 = 0xFFFF;
        c->cached_1c5 = 0xFFFFFFFF;
        c->cached_f2 = 0xFF;
        c->cached_f0 = 0xFFFF;
        c->cached_d0[3] = -1;
        c->cached_d0[2] = -1;
        c->cached_d0[1] = -1;
        c->cached_d0[0] = -1;
        std::memset(c->cached_fa, 0xFF, sizeof c->cached_fa);
        record->context_index = device->globals->context_index;
        game_function<D1_GAME_ABI void(void*, Ctx**)>(0x007ef9c0)(ordering, &device->context);
        return;
    }
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007dc270)(device, 1);
    device->context = &device->contexts[saved->context_index];
    record->context_index = saved->context_index;
    Ctx* c = device->context;
    c->view_data = saved->view_data;
    // The cached state, +0xd0..+0x1cc, except the two 7-byte entries at +0xf3 and +0x1be.
    auto* cb = reinterpret_cast<uint8_t*>(c);
    std::memcpy(cb + 0xD0, saved->context_cache + 0x00, 0x23);
    std::memcpy(cb + 0xFA, saved->context_cache + 0x2A, 0xC4);
    std::memcpy(cb + 0x1C5, saved->context_cache + 0xF5, 7);
    game_function<D1_GAME_ABI void(void*, Ctx**)>(0x007ef9c0)(ordering, &device->context);

    auto set_target = game_function<D1_GAME_ABI void(Ctx*, uint32_t, const RenderTargetRegs*)>(0x00f8f0e0);
    if (device->context != nullptr) {
        for (uint32_t i = 0; i < 4; i++) {
            const uint32_t flags = saved->target_flags[i];
            set_target(device->context, i, &saved->targets[i]);
            device->targets[i] = saved->targets[i];
            device->target_flags[i] = flags;
            if (i < 3 && device->context == nullptr) break;
        }
        if (device->context != nullptr) {
            game_function<D1_GAME_ABI void(Ctx*, const DepthTargetRegs*)>(0x00f7eec0)(device->context, &saved->depth);
            device->depth = saved->depth;
        }
    }
    device->state_25ac = saved->state_180;
    device->state_25b0 = saved->state_184;
    device->flag_26 = saved->flag_49;
    device->stencil_preset = saved->state_2c;
    device->stencil_ref = saved->state_44;
    device->flag_24 = saved->flag_48;
    for (int i = 0; i < 6; i++) device->state_25d0[i] = saved->state_188[i];

    apply_viewport(device, saved->viewport_xywh[0], saved->viewport_xywh[1], saved->viewport_xywh[2],
                   saved->viewport_xywh[3], saved->viewport_z[0], saved->viewport_z[1], saved->scissor[0],
                   saved->scissor[1], saved->scissor[2], saved->scissor[3]);

    if (device->context != nullptr) {
        // stencil_ref and stencil_preset were set from the same fields above, so this never calls (B0011).
        const uint32_t v = saved->state_44;
        if (device->stencil_ref != v || device->stencil_preset != saved->state_2c) {
            game_function<D1_GAME_ABI void(GfxDevice*, uint32_t, uint32_t)>(0x007e0de0)(device, saved->state_2c, v);
            device->stencil_ref = v;
        }
    }
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007de4a0)(device, saved->preset_28);
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007de590)(device, saved->preset_34);
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007de640)(device, saved->preset_30);

    // Depth bounds: only when the enable changes, and then not when the bounds are the same (B0010).
    const uint8_t on = saved->depth_bounds_on;
    if (device->depth_bounds_on != on) {
        const float lo = saved->depth_bounds[0], hi = saved->depth_bounds[1];
        if (!(device->depth_bounds[0] == lo && device->depth_bounds[1] == hi)) {
            game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81dd0)(&device->state_25d0[3], on);
            game_function<D1_GAME_ABI void(Ctx*, float, float)>(0x00f7ea80)(device->context, lo, hi);
            device->depth_bounds_on = on;
            device->depth_bounds[0] = lo;
            device->depth_bounds[1] = hi;
        }
    }

    // The shaders and the constant engine's state.
    Ctx* c0 = device->context;
    uintptr_t cue = 0xC0;  // (no context: the original goes on with this address)
    if (c0 != nullptr) {
        game_function<D1_GAME_ABI void(Ctx*, uint32_t)>(0x00f7f790)(c0, 0);
        game_function<D1_GAME_ABI void(Ctx*, uint32_t)>(0x00f7f840)(c0, 0);
        game_function<D1_GAME_ABI void(Ctx*, uint32_t)>(0x00f80730)(c0, 0xFFFF);
        game_function<D1_GAME_ABI void(Ctx*, uint32_t)>(0x00f7f7e0)(c0, 0);
        cue = reinterpret_cast<uintptr_t>(c0) + 0xC0;
        game_function<D1_GAME_ABI void(uintptr_t, uint32_t, uint32_t, uint32_t, uint32_t)>(0x00f8b500)(cue, 2, 0, 1, 0);
        auto bind_ps = game_function<D1_GAME_ABI void(uintptr_t, const void*)>(0x00f8b8c0);
        const void* ps = saved->ps;
        if (device->ps != ps) {
            bind_ps(reinterpret_cast<uintptr_t>(device->context) + 0xC0, ps);
            device->ps = ps;
            ps = saved->ps;
        }
        if (reinterpret_cast<uintptr_t>(ps) < 2) bind_ps(cue, nullptr);
        auto bind_vs = game_function<D1_GAME_ABI void(uintptr_t, const void*, uint32_t, uint64_t)>(0x00f8b790);
        const VsWrapper* vs = saved->vs;
        if (device->vs != vs) {
            const uintptr_t to = reinterpret_cast<uintptr_t>(device->context) + 0xC0;
            if (vs == nullptr) bind_vs(to, nullptr, 0, 0);
            else bind_vs(to, vs->gnm_vs, vs->modifier, vs->fetch_shader);
            device->vs = vs;
            vs = saved->vs;
        }
        // (1 counts as none here, but is read above when it differs from the device's: B0012)
        if (reinterpret_cast<uintptr_t>(vs) < 2) bind_vs(cue, nullptr, 0, 0);
        auto set_mode = game_function<D1_GAME_ABI void(Ctx*, uint32_t)>(0x00f7fe20);
        uint32_t* mode_slot = reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(c0) + 0x3A8);
        *mode_slot = device->state_25f0;
        set_mode(c0, device->state_25f0);
        const uint32_t mode = saved->cue_mode;
        if (device->state_25f0 != mode) {
            Ctx* c1 = device->context;
            *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(c1) + 0x3A8) = mode;
            set_mode(c1, mode);
            if (mode != 0xAD && mode != 0xB0) {
                game_function<D1_GAME_ABI void(Ctx*, uint32_t, uint32_t)>(0x00f7fa90)(device->context, 0, 0);
            }
            device->state_25f0 = mode;
        }
    }

    // Samplers and textures, 7 Gnm stages by 16 slots, set where they differ from what the device last set
    // (an invalid texture: the dummy at 026df2b4).
    auto set_sampler = game_function<D1_GAME_ABI void(uintptr_t, int32_t, int32_t, uint32_t, const void*)>(0x00f8b410);
    auto set_texture = game_function<D1_GAME_ABI void(uintptr_t, int32_t, int32_t, uint32_t, const void*)>(0x00f8afd0);
    auto texture_valid = game_function<D1_GAME_ABI bool(const void*)>(0x00f84710);
    for (int32_t stage = 0; stage < 7; stage++) {
        for (int32_t slot = 0; slot < 16; slot++) {
            const void* smp0 = saved->samplers[stage][slot];
            if (saved->sampler_set[stage][slot] == 0) {
                set_sampler(cue, stage, slot, 1, nullptr);
            } else if (smp0 != device->samplers[stage][slot]) {
                device->samplers[stage][slot] = smp0;
                set_sampler(reinterpret_cast<uintptr_t>(device->context) + 0xC0, stage, slot, 1, smp0);
            }
            const void* tex = saved->textures[stage][slot];
            if (saved->texture_set[stage][slot] == 0) {
                set_texture(cue, stage, slot, 1, nullptr);
            } else if (tex != device->textures[stage][slot]) {
                const void* use = texture_valid(tex) ? tex : &image_global<uint8_t>(0x026df2b4);
                set_texture(reinterpret_cast<uintptr_t>(device->context) + 0xC0, stage, slot, 1, use);
                device->textures[stage][slot] = use;
            }
        }
    }
}

D1_FAITHFUL(007dd6a0, cmdlist_begin_inherit);

D1_GAME_ABI void cmdlist_end(GfxDevice* device, uint64_t, int32_t kind) {
    const uint32_t need = kind == 1 ? 0x118 : 0x18;  // room for the end label (and the flip's)
    GfxContext* c = device->context;
    if (c->dcb_end - c->dcb_cursor < need) {
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(c, need, 2);
        c = device->context;
    }
    const bool flush_label = image_global<uint8_t>(0x026df291) == 0 || kind == 1;
    game_function<D1_GAME_ABI void(void*, bool, int32_t, CmdListRecord*, GfxContext*)>(0x007ef3a0)(
        &image_global<uint8_t>(kOrdering), flush_label, device->record->order_slot, device->record, c);
    if (kind == 1) {
        GfxGlobals* g = device->globals;
        g->prev_label = g->last_label;
        const uint8_t* labels = image_global<uint8_t*>(kOrdering);
        std::memcpy(&g->last_label, labels + uint64_t(uint32_t(device->record->order_slot)) * 8, 4);
        game_function<D1_GAME_ABI void(GfxContext*)>(0x00f81220)(device->context);
    }
    game_function<D1_GAME_ABI void(CmdListRecord*, GfxContext*, int32_t, uint32_t, int32_t)>(0x007db810)(
        device->record, device->context, 2, need, 1);
    device->context->dcb_begin = device->context->dcb_cursor;
    device->context->ccb_begin = device->context->ccb_cursor;
    device->record->final_close = kind != 0;
    int32_t seen = __atomic_load_n(&device->record->ready, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&device->record->ready, &seen, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
    }
    CmdListRecord* r = device->record;
    if (r->dcb_range_count != 0 || r->ccb_range_count != 0) {
        GfxGlobals* g = device->globals;
        ++g->ring_count;
        const uint32_t head = g->ring_head;
        g->ring[head & 0x3F] = r;
        ++g->queued;
        r->count_930 = head & 0x3F;
        ++g->ring_head;
        g->context_index ^= 1;
    }
    device->record = nullptr;
    device->context = nullptr;
}

D1_FAITHFUL(007dcec0, cmdlist_end);

// cmdlist_end_worker (007de950): close a worker list (one cmdlist_reserve queued in the ring before it
// was recorded). A list that recorded nothing gets no end label. When the main thread submits as it goes
// (018dcc30) and the GPU has caught up with the last flip's label, the ring is submitted now.
D1_GAME_ABI void cmdlist_end_worker(GfxDevice* device) {
    GfxContext* c = device->context;
    bool behind;
    if ((uint32_t(c->dcb_cursor) - uint32_t(c->dcb_begin) & 0xFFFFFFFCu) == 0 &&
        (uint32_t(c->ccb_cursor) - uint32_t(c->ccb_begin) & 0xFFFFFFFCu) == 0) {
        behind = true;  // (nothing recorded: no submit)
    } else {
        if (c->dcb_end - c->dcb_cursor < 0x18) {
            game_function<D1_GAME_ABI void(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(c, 0x18, 2);
            c = device->context;
        }
        const uint32_t flush = image_global<uint8_t>(0x026df291) ^ 1u;
        game_function<D1_GAME_ABI void(void*, uint32_t, int32_t, CmdListRecord*, GfxContext*)>(0x007ef3a0)(
            &image_global<uint8_t>(kOrdering), flush, device->record->order_slot, device->record, c);
        const uint32_t prev = device->globals->prev_label;
        const uint32_t completed = *image_global<uint32_t*>(kOrdering + 0x20);
        game_function<D1_GAME_ABI void(CmdListRecord*, GfxContext*, int32_t, uint32_t, int32_t)>(0x007db810)(
            device->record, device->context, 3, 0x18, 1);
        device->context->dcb_begin = device->context->dcb_cursor;
        behind = (completed - prev) >> 31;
        device->context->ccb_begin = device->context->ccb_cursor;
    }
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    int32_t seen = __atomic_load_n(&device->record->ready, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&device->record->ready, &seen, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
    }
    device->context = nullptr;
    device->record = nullptr;
    if (image_global<uint8_t>(0x018dcc30) != 0 && !behind)  // (a tail call, through the address: whichever is installed)
        game_function<D1_GAME_ABI bool(GfxDevice*)>(0x007dd060)(device);
}

D1_FAITHFUL(007de950, cmdlist_end_worker);

// cmdlist_reserve (007dea90): reset a worker's record and queue it in the submit ring now, before it is
// recorded, so the ring keeps the engine's order however the workers finish; flips the context index.
D1_GAME_ABI void cmdlist_reserve(GfxDevice* device, CmdListRecord* r) {
    device->globals->threaded = image_global<uint8_t>(0x018dcc30);
    game_function<D1_GAME_ABI void(CmdListRecord*)>(0x0006ac60)(r);
    int32_t seen = __atomic_load_n(&r->ready, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&r->ready, &seen, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
    }
    r->order_slot = 0;
    r->submit_count = 0;
    r->final_close = 0;
    r->count_730 = 0;
    r->count_830 = 0;
    r->count_930 = 0;
    std::memset(r->dcb_ranges, 0, 0x604);
    GfxGlobals* g = device->globals;
    ++g->ring_count;
    const uint32_t head = device->globals->ring_head;
    device->globals->ring[head & 0x3F] = r;
    ++device->globals->queued;
    r->count_930 = head & 0x3F;
    ++device->globals->ring_head;
    device->globals->context_index ^= 1;
    game_function<D1_GAME_ABI void(void*, int32_t*)>(0x007ef890)(&image_global<uint8_t>(kOrdering), &r->order_slot);
}

D1_FAITHFUL(007dea90, cmdlist_reserve);

D1_GAME_ABI void set_render_targets(GfxDevice* device, const RenderTargetSet* set) {
    if (device->context == nullptr) return;
    auto set_target = game_function<D1_GAME_ABI void(GfxContext*, uint32_t, const RenderTargetRegs*)>(0x00f8f0e0);
    for (uint32_t i = 0; i < 4; i++) {
        bool bind = false;
        if (set->enabled[i] == 1) {
            // the target's data format: a color format the device renders (1..0x16, not 0xd or 0xf), that
            // both Gnm checks accept
            uint32_t format = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00f82b00)(&set->targets[i]);
            const uint32_t f = format & 0xFF;
            bind = f <= 0x16 && f != 0 && (f | 2) != 0xF &&
                   game_function<D1_GAME_ABI bool(uint32_t*, uint32_t)>(0x00f7d980)(&format, 0) &&
                   game_function<D1_GAME_ABI bool(uint32_t*, uint32_t)>(0x00f7d780)(&format, 0) && uint8_t(format) != 0;
        }
        if (bind) {
            if (device->context != nullptr) {
                const uint32_t flags = set->target_flags[i];
                set_target(device->context, i, &set->targets[i]);
                device->targets[i] = set->targets[i];
                device->target_flags[i] = flags;
            }
        } else if (device->context != nullptr) {
            set_target(device->context, i, nullptr);
            device->targets[i] = RenderTargetRegs{};
            device->target_flags[i] = 0;
        }
    }
    auto set_depth = game_function<D1_GAME_ABI void(GfxContext*, const DepthTargetRegs*)>(0x00f7eec0);
    if (set->depth_enabled == 1 && game_function<D1_GAME_ABI int(const DepthTargetRegs*)>(0x00f7e440)(&set->depth) != 0) {
        if (device->context != nullptr) {
            set_depth(device->context, &set->depth);
            device->depth = set->depth;
        }
    } else if (device->context != nullptr) {
        set_depth(device->context, nullptr);
        device->depth = DepthTargetRegs{};
    }
    if (set->width != 0 && set->height != 0)
        game_function<D1_GAME_ABI void(GfxDevice*, uint32_t, uint32_t, uint32_t, uint32_t, float, float)>(0x007dfac0)(
            device, 0, 0, set->width, set->height, 0.0f, image_global<float>(0x0165fe98));  // set_viewport_scissor_scissor
}

D1_FAITHFUL(007dfd10, set_render_targets);

D1_GAME_ABI void bind_single_rt(GfxDevice* device, const RenderTargetRegs* target) {
    GfxContext* c = device->context;
    auto set_target = game_function<D1_GAME_ABI void(GfxContext*, uint32_t, const RenderTargetRegs*)>(0x00f8f0e0);
    set_target(c, 0, target);
    set_target(c, 1, nullptr);
    set_target(c, 2, nullptr);
    set_target(c, 3, nullptr);
    game_function<D1_GAME_ABI void(GfxContext*, const DepthTargetRegs*)>(0x00f7eec0)(c, nullptr);
    auto init_reg = game_function<D1_GAME_ABI void(uint32_t*)>(0x00992780);
    uint32_t depth_control;  // depth test and write off, compare 7 (always)
    init_reg(&depth_control);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t)>(0x00f81d60)(&depth_control, 0, 7);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81ec0)(&depth_control, 7);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81b40)(&depth_control, 0);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81b30)(&depth_control, 0);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e950)(c, depth_control);
    uint32_t blend;  // blending off
    init_reg(&blend);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f819f0)(&blend, 0);
    auto set_blend = game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t)>(0x00f7e7c0);
    for (uint32_t i = 0; i < 4; i++) set_blend(c, i, blend);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e740)(c, 0xF);
    const uint32_t w = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00263ef0)(target);
    const uint32_t h = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00f82690)(target);
    const float half = image_global<float>(0x0165fe9c);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t, uint32_t, float, float)>(0x00f8f4b0)(
        c, 0, 0, w, h, half, half);
}

D1_FAITHFUL(007e0240, bind_single_rt);

D1_GAME_ABI void restore_viewport_and_targets(GfxDevice* device) {
    const float zmin = device->viewport_z[0];
    const float depth = device->viewport_z[1] - zmin;
    const float scale = image_global<float>(0x0165fea0) / depth;
    const float offset = zmin / depth;
    GfxContext* c = device->context;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t, uint32_t, float, float)>(0x00f8f4b0)(
        c, device->viewport_xywh[0], device->viewport_xywh[1], device->viewport_xywh[2], device->viewport_xywh[3], scale,
        offset);
    const uint8_t* presets = &image_global<uint8_t>(0x015d16c0);
    uint32_t mask;
    std::memcpy(&mask, presets + uint64_t(device->blend_preset) * 0x24 + 0x20, 4);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e740)(c, mask);
    auto set_blend = game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t)>(0x00f7e7c0);
    for (uint32_t i = 0; i < 4; i++) set_blend(c, i, device->state_25d0[2]);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e950)(c, device->state_25d0[3]);
    auto set_target = game_function<D1_GAME_ABI void(GfxContext*, uint32_t, const RenderTargetRegs*)>(0x00f8f0e0);
    for (uint32_t i = 0; i < 5; i++) set_target(c, i, &device->targets[i]);
    game_function<D1_GAME_ABI void(GfxContext*, const DepthTargetRegs*)>(0x00f7eec0)(c, &device->depth);
    const uintptr_t cue = reinterpret_cast<uintptr_t>(c) + 0xC0;
    device->vs = reinterpret_cast<const VsWrapper*>(uintptr_t(1));  // (1: none, so the next set_vs / set_ps binds; B0012)
    device->ps = reinterpret_cast<const void*>(uintptr_t(1));
    game_function<D1_GAME_ABI void(uintptr_t, const uint8_t*, uint32_t, uint64_t)>(0x00f8b790)(cue, nullptr, 0, 0);
    game_function<D1_GAME_ABI void(uintptr_t, uint64_t)>(0x00f8b8c0)(cue, 0);
    const uint32_t mode = device->state_25f0;
    GfxContext* c1 = device->context;
    std::memcpy(reinterpret_cast<uint8_t*>(c1) + 0x3A8, &mode, 4);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7fe20)(c1, mode);
}

D1_FAITHFUL(007e0430, restore_viewport_and_targets);

namespace {
// What a tag handle names (the engine's handle table, *01a238a0: 0x40 bytes per block; the low 13 bits are
// the element in the block).
const uint8_t* resolve_tag(uint32_t handle) {
    const int32_t hi = int32_t(handle) >> 13;
    const uint64_t block = uint64_t((uint32_t(hi) >> 18 | 0x3FF) & uint32_t(hi)) << 6;
    const uint8_t* table = *image_global<const uint8_t* const*>(0x01a238a0);
    const uint8_t* base;
    int32_t size, mask;
    std::memcpy(&base, table + block + 0x10, 8);
    std::memcpy(&size, table + block + 0x30, 4);
    std::memcpy(&mask, table + block + 0x34, 4);
    const uint64_t at = uint64_t(uint32_t((handle & 0x1FFF) * uint32_t(size)));
    uint64_t gen;
    std::memcpy(&gen, base + at + 8, 8);
    return base + at - (uint64_t(int64_t(mask)) & gen);
}
}  // namespace

D1_GAME_ABI void set_vertex_layout(GfxDevice* device, const VertexLayout* layout) {
    if (layout == nullptr || device->layout == layout) return;
    device->layout = layout;
    for (int i = 0; i < 32; i++) {
        device->stream_handle[i] = 0xFFFFFFFF;
        device->stream_offset[i] = 0xFFFFFFFF;
    }
}

D1_FAITHFUL(007deb70, set_vertex_layout);

namespace {
// The container vertex layouts are allocated from: the table at 01ad5000 (its entries at its own +0, each
// +0x10 bytes), the entry the engine globals name at +0x28e6.
uint64_t layout_container() {
    const uint64_t table = kImageBase + 0x01ad5000;
    const uint16_t entry = *reinterpret_cast<const uint16_t*>(image_global<uint64_t>(0x026e2e88) + 0x28e6);
    return table + *reinterpret_cast<const uint64_t*>(table) + uint64_t(entry) * *reinterpret_cast<const uint64_t*>(table + 0x10);
}
}  // namespace

D1_GAME_ABI VertexLayout* vertex_layout_create(const VertexLayout::Element* elements, int32_t count, const uint32_t* strides) {
    auto* l = static_cast<VertexLayout*>(game_function<D1_GAME_ABI void*(uint64_t)>(0x000b0550)(layout_container()));
    if (l == nullptr) return nullptr;
    game_function<D1_GAME_ABI void*(void*, const void*, size_t)>(0x012aa7c0)(l->elements, elements, size_t(int64_t(count) * 8));  // memcpy
    l->count = uint32_t(count);
    for (int i = 0; i < 4; i++) l->stride[i] = strides[i];
    return l;
}
D1_FAITHFUL(007e5860, vertex_layout_create);

D1_GAME_ABI void vertex_layout_destroy(VertexLayout* layout) {
    if (layout != nullptr) game_function<D1_GAME_ABI void(uint64_t, void*)>(0x000b0620)(layout_container(), layout);
}
D1_FAITHFUL(007e58f0, vertex_layout_destroy);

D1_GAME_ABI void set_vertex_stream(GfxDevice* device, uint32_t handle, uint16_t stream, uint32_t offset, int32_t vertices) {
    if (handle == 0xFFFFFFFF) return;
    if (device->stream_handle[stream] == handle && device->stream_offset[stream] == offset) return;
    const VertexLayout* layout = device->layout;
    if (layout == nullptr) return;
    const uint32_t stride = layout->stride[stream];
    if (stride == 0) return;
    const auto* vb = reinterpret_cast<const VertexBufferData*>(resolve_tag(handle));
    const uint64_t address = vb->address;
    int32_t n = vb->vertices;
    if (offset != 0) {
        n = vertices;
        if (vertices == 0) n = vb->vertices - int32_t(offset / stride);
    }
    uint8_t buffers[32][16];  // V#s
    uint32_t count = layout->count;
    for (uint32_t i = 0; i < count; i++) {
        if (layout->elements[i].stream != stream) continue;
        game_function<D1_GAME_ABI void(void*, uint64_t, uint32_t, uint32_t, int32_t)>(0x00f7cf90)(
            buffers[i], uint64_t(uint32_t(layout->elements[i].offset + offset)) + address, layout->elements[i].format,
            stride, n);
        game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f7d010)(buffers[i], 0x10);
        game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b600)(
            reinterpret_cast<uint8_t*>(device->context) + 0xC0, 2, i, 1, buffers[i]);
        count = layout->count;
    }
    device->stream_handle[stream] = handle;
    device->stream_offset[stream] = offset;
}

D1_FAITHFUL(007dec20, set_vertex_stream);

D1_GAME_ABI void set_index_buffer(GfxDevice* device, uint32_t handle) {
    if (device->index_handle == handle) return;
    device->index_handle = handle;
    const auto* ib = reinterpret_cast<const IndexBufferData*>(resolve_tag(handle));
    device->index_buffer = ib;
    const uint32_t wide = ib->wide;
    GfxContext* c = device->context;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7f790)(c, wide);
    if (device->index_reset != 0)
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f80730)(c, wide == 0 ? 0xFFFF : 0xFFFFFFFF);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7f840)(c, device->index_buffer->count);
    game_function<D1_GAME_ABI void(GfxContext*, uint64_t)>(0x00f7f7e0)(c, device->index_buffer->address);
}

D1_FAITHFUL(007dee30, set_index_buffer);

D1_GAME_ABI void set_texture(GfxDevice* device, int32_t api_stage, uint32_t slot, const void* t) {
    // The engine's stage numbers (1..7) map to Gnm stages; anything else sets nothing.
    static constexpr int32_t kGnmStage[8] = {-1, 1, 2, 3, 5, 0, 6, 4};
    if (api_stage < 1 || api_stage > 7) return;
    const int32_t stage = kGnmStage[api_stage];
    const void* dummy = image_global<const void*>(0x01a1f4b8);
    if (t == nullptr) t = dummy;
    if (t == device->textures[stage][slot]) return;
    if (!game_function<D1_GAME_ABI bool(const void*)>(0x00f84710)(t)) t = dummy;
    game_function<D1_GAME_ABI void(uintptr_t, int32_t, uint32_t, uint32_t, const void*)>(0x00f8afd0)(
        reinterpret_cast<uintptr_t>(device->context) + 0xC0, stage, slot, 1, t);
    device->textures[stage][slot] = t;
}

D1_FAITHFUL(007def20, set_texture);

namespace {
auto set_textures_cue() { return game_function<D1_GAME_ABI void(uintptr_t, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8afd0); }
uintptr_t cue_of(GfxDevice* device) { return reinterpret_cast<uintptr_t>(device->context) + 0xC0; }
}  // namespace

D1_GAME_ABI void set_texture_gnm_stage(GfxDevice* device, uint32_t stage, uint32_t slot, const void* t) {
    const void* dummy = image_global<const void*>(0x01a1f4b8);
    if (t == nullptr) t = dummy;
    if (t == device->textures[stage][slot]) return;
    if (!game_function<D1_GAME_ABI bool(const void*)>(0x00f84710)(t)) t = dummy;
    set_textures_cue()(cue_of(device), stage, slot, 1, t);
    device->textures[stage][slot] = t;
}

D1_FAITHFUL(007de8c0, set_texture_gnm_stage);

D1_GAME_ABI void set_ps_texture_from_tag(GfxDevice* device, uint32_t slot, uint32_t handle) {
    const void* t = game_function<D1_GAME_ABI const void*(const uint8_t*)>(0x00057f80)(resolve_tag(handle));
    const void* dummy = image_global<const void*>(0x01a1f4b8);
    if (t == nullptr) t = dummy;
    if (t == device->textures[1][slot]) return;
    if (!game_function<D1_GAME_ABI bool(const void*)>(0x00f84710)(t)) t = dummy;
    set_textures_cue()(cue_of(device), 1, slot, 1, t);
    device->textures[1][slot] = t;
}

D1_FAITHFUL(007df250, set_ps_texture_from_tag);

D1_GAME_ABI void set_ps_texture(GfxDevice* device, uint32_t slot, const void* t) {
    const void* dummy = image_global<const void*>(0x01a1f4b8);
    if (t == nullptr) t = dummy;
    if (t == device->textures[1][slot]) return;
    if (!game_function<D1_GAME_ABI bool(const void*)>(0x00f84710)(t)) t = dummy;
    set_textures_cue()(cue_of(device), 1, slot, 1, t);
    device->textures[1][slot] = t;
}

D1_FAITHFUL(007df310, set_ps_texture);

D1_GAME_ABI void set_ps_texture_null(GfxDevice* device, uint32_t slot) {
    // Compares with the dummy pointer (*01a1f4b8) but binds the dummy texture at 026df2b4, and ignores the
    // validity check's answer (B0014).
    if (device->textures[1][slot] == image_global<const void*>(0x01a1f4b8)) return;
    const void* t = &image_global<uint8_t>(0x026df2b4);
    game_function<D1_GAME_ABI bool(const void*)>(0x00f84710)(t);
    set_textures_cue()(cue_of(device), 1, slot, 1, t);
    device->textures[1][slot] = t;
}

D1_FAITHFUL(007e1110, set_ps_texture_null);

namespace {
// count samplers (16 bytes each) from first, on a Gnm stage; bound when any slot's cached pointer differs.
// The cache steps the pointer by one byte per slot, not one sampler (B0013).
void set_samplers(GfxDevice* device, uint32_t stage, uint16_t first, uint32_t count, const uint8_t* samplers) {
    if (uint16_t(count) == 0) return;
    bool changed = false;
    uint16_t slot = first;
    const uint8_t* p = samplers;
    uint16_t n = uint16_t(count);
    do {
        if (p != device->samplers[stage][slot]) {
            device->samplers[stage][slot] = p;
            changed = true;
        }
        ++p;
        ++slot;
    } while (--n != 0);
    if (changed)
        game_function<D1_GAME_ABI void(uintptr_t, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b410)(
            cue_of(device), stage, first, count, samplers);
}
}  // namespace

D1_GAME_ABI void set_samplers_ps(GfxDevice* d, uint16_t first, uint32_t count, const void* s) { set_samplers(d, 1, first, count, static_cast<const uint8_t*>(s)); }
D1_FAITHFUL(007df420, set_samplers_ps);
D1_GAME_ABI void set_samplers_vs(GfxDevice* d, uint16_t first, uint32_t count, const void* s) { set_samplers(d, 2, first, count, static_cast<const uint8_t*>(s)); }
D1_FAITHFUL(007df4b0, set_samplers_vs);
D1_GAME_ABI void set_samplers_es(GfxDevice* d, uint16_t first, uint32_t count, const void* s) { set_samplers(d, 4, first, count, static_cast<const uint8_t*>(s)); }
D1_FAITHFUL(007df540, set_samplers_es);
D1_GAME_ABI void set_samplers_gs(GfxDevice* d, uint16_t first, uint32_t count, const void* s) { set_samplers(d, 3, first, count, static_cast<const uint8_t*>(s)); }
D1_FAITHFUL(007df5c0, set_samplers_gs);

D1_GAME_ABI void* alloc_constant_buffer(GfxDevice* device, uint32_t stage, uint32_t slot, uint32_t bytes) {
    void* data = game_function<D1_GAME_ABI void*(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(device->context, bytes, 4);
    uint8_t buffer[16];  // V#
    game_function<D1_GAME_ABI void(void*, void*, uint32_t)>(0x00f7d180)(buffer, data, bytes);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f7d010)(buffer, 0x10);
    game_function<D1_GAME_ABI void(uintptr_t, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b500)(cue_of(device), stage,
                                                                                                    slot, 1, buffer);
    return data;
}

D1_FAITHFUL(007df630, alloc_constant_buffer);

namespace {
uint32_t u32_at(uint64_t va) { uint32_t v; std::memcpy(&v, &image_global<uint8_t>(va), 4); return v; }
template <class T> T load(const uint8_t* p) { T v; std::memcpy(&v, p, sizeof v); return v; }
}  // namespace

D1_GAME_ABI void set_blend_preset(GfxDevice* device, uint32_t preset) {
    if (device->blend_preset == preset) return;
    const uint8_t* row = &image_global<uint8_t>(0x015d16c0) + uint64_t(preset) * 0x24;
    uint32_t* blend = &device->state_25d0[2];
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f819f0)(blend, row[4]);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t, uint32_t)>(0x00f81a10)(
        blend, load<uint32_t>(row + 8), load<uint32_t>(row + 0x10), load<uint32_t>(row + 0xC));
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t, uint32_t)>(0x00f81a30)(
        blend, load<uint32_t>(row + 0x14), load<uint32_t>(row + 0x1C), load<uint32_t>(row + 0x18));
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f7e410)(blend, 1);
    auto set_blend = game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t)>(0x00f7e7c0);
    for (uint32_t i = 0; i < 4; i++) set_blend(device->context, i, device->state_25d0[2]);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e740)(device->context, load<uint32_t>(row + 0x20));
    device->blend_preset = preset;
}

D1_FAITHFUL(007de4a0, set_blend_preset);

D1_GAME_ABI void set_depth_preset(GfxDevice* device, uint32_t preset) {
    if (device->depth_preset == preset) return;
    const uint8_t* row = &image_global<uint8_t>(0x015d2390) + uint64_t(preset) * 0x10;
    uint32_t* depth = &device->state_25d0[1];
    const uint32_t func = load<uint32_t>(row + 4);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t)>(0x00f81a90)(depth, func, func);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f7e100)(depth, load<uint32_t>(row + 8));
    const uint32_t no_clear = row[0xC] ^ 1u;
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t)>(0x00f81c50)(&device->state_25d0[0], no_clear, no_clear);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f80790)(device->context, device->state_25d0[1]);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f80640)(device->context, device->state_25d0[0]);
    device->depth_preset = preset;
}

D1_FAITHFUL(007de590, set_depth_preset);

D1_GAME_ABI void set_poly_offset_preset(GfxDevice* device, uint32_t preset) {
    if (device->poly_offset_preset == preset || device->context == nullptr) return;
    const uint8_t* row = &image_global<uint8_t>(0x015d2420) + uint64_t(preset) * 0xC;
    float scale = load<float>(row + 8);
    const float units = load<float>(row + 4);
    const float units2 = units + units;
    const uint32_t on = units2 != 0.0f;  // (vcmpneqss: NaN counts as on)
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t)>(0x00f81ad0)(&device->state_25d0[1], on, on);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f80790)(device->context, device->state_25d0[1]);
    scale = scale * image_global<float>(0x0165fe78);
    game_function<D1_GAME_ABI void(GfxContext*, float, float)>(0x00f808a0)(device->context, scale, units2);
    game_function<D1_GAME_ABI void(GfxContext*, float, float)>(0x00f80910)(device->context, scale, units2);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f80830)(device->context, device->state_25ac);
    device->poly_offset_preset = preset;
}

D1_FAITHFUL(007de640, set_poly_offset_preset);

D1_GAME_ABI void set_depth_bounds(GfxDevice* device, uint8_t on, float lo, float hi) {
    // Only when the enable changes, and then not when the bounds are the same (B0010, as cmdlist_begin_inherit).
    if (device->depth_bounds_on == on) return;
    if (device->depth_bounds[0] == lo && device->depth_bounds[1] == hi) return;
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81dd0)(&device->state_25d0[3], on);
    game_function<D1_GAME_ABI void(GfxContext*, float, float)>(0x00f7ea80)(device->context, lo, hi);
    device->depth_bounds_on = on;
    device->depth_bounds[0] = lo;
    device->depth_bounds[1] = hi;
}

D1_FAITHFUL(007de710, set_depth_bounds);

D1_GAME_ABI void set_primitive_setup(GfxDevice* device, uint32_t mode) {
    if (device->state_25f0 == mode) return;
    GfxContext* c = device->context;
    std::memcpy(reinterpret_cast<uint8_t*>(c) + 0x3A8, &mode, 4);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7fe20)(c, mode);
    if (mode != 0xAD && mode != 0xB0)
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t)>(0x00f7fa90)(device->context, 0, 0);
    device->state_25f0 = mode;
}

D1_FAITHFUL(007de860, set_primitive_setup);

namespace {
// The stencil state a preset uses: from the table at *01a1f4c0 (0x28 bytes each) when the device's +0x25b0 is
// 1, else the built-in one at 015d1e38.
const uint8_t* stencil_state(GfxDevice* device, uint32_t preset) {
    if (device->state_25b0 == 1)
        return image_global<const uint8_t*>(0x01a1f4c0) + uint64_t(u32_at(0x018ded80 + uint64_t(preset) * 4)) * 0x28;
    return &image_global<uint8_t>(0x015d1e38);
}
// The stencil part of the depth-stencil control, the stencil ops and masks and the reference bytes, from st.
void apply_stencil(GfxDevice* device, const uint8_t* st, bool ref_from_state, uint8_t ref) {
    uint32_t* dsc = &device->state_25d0[3];
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81b30)(dsc, st[4]);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81b80)(dsc, st[4]);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81ec0)(dsc, load<uint32_t>(st + 8));
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81d90)(dsc, load<uint32_t>(st + 0x18));
    auto ops = game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t, uint32_t)>;
    ops(0x00f81e50)(&device->state_25d0[4], load<uint32_t>(st + 0x10), load<uint32_t>(st + 0xC), load<uint32_t>(st + 0x14));
    ops(0x00f81e70)(&device->state_25d0[4], load<uint32_t>(st + 0x20), load<uint32_t>(st + 0x1C), load<uint32_t>(st + 0x24));
    auto* refs = reinterpret_cast<uint8_t*>(&device->state_25d0[5]);
    device->state_25d0[5] = 0;
    refs[1] = st[5];
    refs[2] = st[6];
    if (ref_from_state && st[4] == 0) {
        refs[0] = 0;
        refs[3] = 0;
    } else {
        refs[0] = ref;
        refs[3] = ref;
    }
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e950)(device->context, device->state_25d0[3]);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e840)(device->context, device->state_25d0[5]);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e9b0)(device->context, device->state_25d0[4]);
}
}  // namespace

D1_GAME_ABI void set_stencil_preset(GfxDevice* device, uint32_t preset, uint8_t ref) {
    const uint64_t row_index = u32_at(0x018dec70 + uint64_t(preset) * 4);
    const uint8_t* rows = &image_global<uint8_t>(device->flag_24 != 0 ? 0x015d1cd0 : 0x015d1d70);
    const uint8_t* st = stencil_state(device, preset);
    const uint8_t* row = rows + row_index * 0xC;
    uint32_t* dsc = &device->state_25d0[3];
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81b40)(dsc, row[4]);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t)>(0x00f81d60)(dsc, row[5], load<uint32_t>(row + 8));
    apply_stencil(device, st, true, ref);
    device->stencil_preset = preset;
}

D1_FAITHFUL(007e0de0, set_stencil_preset);

D1_GAME_ABI void set_stencil(GfxDevice* device, uint32_t preset) {
    if (device->stencil_preset == preset || device->context == nullptr) return;
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t, uint32_t)>(0x007e0de0)(device, preset, device->stencil_ref);
}

D1_FAITHFUL(007e0f70, set_stencil);

D1_GAME_ABI void set_stencil_ref(GfxDevice* device, uint32_t ref) {
    if (device->context == nullptr || device->stencil_ref == ref) return;
    apply_stencil(device, stencil_state(device, device->stencil_preset), false, uint8_t(ref));
    device->stencil_ref = ref;
}

D1_FAITHFUL(007e0f90, set_stencil_ref);

D1_GAME_ABI void set_index_reset(GfxDevice* device, uint8_t on) {
    if (device->context == nullptr || on == device->index_reset) return;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f806d0)(device->context, on);
    device->index_reset = on;
}

D1_FAITHFUL(007e2a80, set_index_reset);

D1_GAME_ABI void dispatch(GfxDevice* device, const void* cs, uint32_t x, uint32_t y, uint32_t z, int32_t wait) {
    GfxContext* c = device->context;
    c->flags |= 2;
    auto* cb = reinterpret_cast<uint8_t*>(c);
    auto set_cs = game_function<D1_GAME_ABI void(void*, const void*)>(0x00f8b980);
    set_cs(cb + 0xC0, cs);
    game_function<D1_GAME_ABI void(void*, GfxContext*, void*)>(0x00f8e680)(cb + 0xC0, c, cb + 0x80);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t)>(0x00f7f4a0)(c, x, y, z);
    game_function<D1_GAME_ABI void(void*, GfxContext*, void*)>(0x00f8e880)(cb + 0xC0, c, cb + 0x80);
    if (wait == 1) {
        GfxContext* w = device->context;
        auto* label = game_function<D1_GAME_ABI uint64_t*(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(w, 8, 3);
        *label = 0;
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint64_t*, uint32_t)>(0x00f81090)(w, 0x2F, label, 1);
        game_function<D1_GAME_ABI void(GfxContext*, uint64_t*, uint32_t, uint32_t, uint32_t)>(0x00f80e00)(
            w, label, 0xFFFFFFFF, 3, 1);
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t)>(0x00f80f10)(w, 0x38, 0, 1);
    }
    *reinterpret_cast<uint8_t*>(&c->flags) &= 0xFD;
    device->cache_1d48 = 0;
    set_cs(cb + 0xC0, nullptr);
}

D1_FAITHFUL(007e0780, dispatch);

D1_GAME_ABI void reset_device_state(GfxDevice* device, uint8_t full) {
    const auto none = reinterpret_cast<const void*>(uintptr_t(1));
    device->vs = reinterpret_cast<const VsWrapper*>(none);
    device->shader_1d20 = none;
    device->shader_1d38 = none;
    device->shader_1d40 = none;
    device->ps = none;
    device->cache_1d48 = 1;
    device->shader_1d50 = none;
    device->depth_bounds_on = 0;
    device->depth_bounds[1] = 0.0f;
    device->depth_bounds[0] = 0.0f;
    device->layout = nullptr;
    for (int i = 0; i < 32; i++) {
        device->stream_handle[i] = 0xFFFFFFFF;
        device->stream_offset[i] = 0;
    }
    std::memset(device->textures, 0, 0x700);  // (textures and samplers)
    device->index_handle = 0xFFFFFFFF;
    device->index_buffer = nullptr;
    device->state_25a8 = 0x0FFFFFFF;
    device->blend_preset = 0;
    device->depth_bounds[0] = 0.0f;
    device->depth_bounds_on = 0;
    device->poly_offset_preset = 0;
    device->depth_preset = 0;
    device->depth_bounds[1] = 1.0f;
    device->state_25f0 = 0;
    if (full != 0) {
        auto init_reg = game_function<D1_GAME_ABI void(uint32_t*)>(0x00992780);
        init_reg(&device->state_25d0[0]);
        game_function<D1_GAME_ABI void(uint32_t*)>(0x00f81a70)(&device->state_25d0[1]);
        init_reg(&device->state_25d0[2]);
        init_reg(&device->state_25d0[3]);
        init_reg(&device->state_25d0[4]);
        device->state_25d0[5] = 0;
        device->stencil_preset = 0;
        device->stencil_ref = 0xFFFFFFFF;
    }
    device->index_reset = 0;
    GfxContext* c = device->context;
    if (c == nullptr) return;
    auto set_target = game_function<D1_GAME_ABI void(GfxContext*, uint32_t, const RenderTargetRegs*)>(0x00f8f0e0);
    for (uint32_t i = 0; i < 4; i++) set_target(c, i, nullptr);
    game_function<D1_GAME_ABI void(GfxContext*, const DepthTargetRegs*)>(0x00f7eec0)(c, nullptr);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7f790)(c, 0);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7f840)(c, 0);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f80730)(c, 0xFFFF);
    game_function<D1_GAME_ABI void(GfxContext*, uint64_t)>(0x00f7f7e0)(c, 0);
    auto* cue = reinterpret_cast<uint8_t*>(c) + 0xC0;
    game_function<D1_GAME_ABI void(void*, const void*, uint32_t, uint64_t)>(0x00f8b790)(cue, nullptr, 0, 0);
    game_function<D1_GAME_ABI void(void*, const void*)>(0x00f8b8c0)(cue, nullptr);
    game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b500)(cue, 2, 0, 1, nullptr);
    const uint32_t mode = device->state_25f0;
    std::memcpy(reinterpret_cast<uint8_t*>(c) + 0x3A8, &mode, 4);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7fe20)(c, mode);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f806d0)(c, device->index_reset);
    auto set_textures = game_function<D1_GAME_ABI void(uintptr_t, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8afd0);
    for (uint32_t stage = 0; stage < 7; stage++)
        for (uint32_t slot = 0; slot < 16; slot++) set_textures(cue_of(device), stage, slot, 1, nullptr);
    auto set_samplers_cue = game_function<D1_GAME_ABI void(uintptr_t, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b410);
    for (uint32_t stage = 0; stage < 7; stage++)
        for (uint32_t slot = 0; slot < 16; slot++) set_samplers_cue(cue_of(device), stage, slot, 1, nullptr);
}

D1_FAITHFUL(007dc270, reset_device_state);

D1_GAME_ABI void set_viewport_scissor(GfxDevice* device, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float zmin, float zmax) {
    apply_viewport(device, x, y, w, h, zmin, zmax, x, y, w, h);
}

D1_FAITHFUL(007dfac0, set_viewport_scissor);

D1_GAME_ABI void set_viewport(GfxDevice* device, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float zmin, float zmax) {
    apply_viewport_only(device, x, y, w, h, zmin, zmax);
}

D1_FAITHFUL(007de370, set_viewport);

D1_GAME_ABI void set_ps(GfxDevice* device, const void* ps) {
    if (device->ps == ps) return;
    game_function<D1_GAME_ABI void(uintptr_t, const void*)>(0x00f8b8c0)(reinterpret_cast<uintptr_t>(device->context) + 0xC0,
                                                                         ps == nullptr ? nullptr : ps);
    device->ps = ps;
}

D1_FAITHFUL(007de7b0, set_ps);

D1_GAME_ABI void set_vs(GfxDevice* device, const VsWrapper* vs) {
    if (device->vs == vs) return;
    auto bind_vs = game_function<D1_GAME_ABI void(uintptr_t, const void*, uint32_t, uint64_t)>(0x00f8b790);
    const uintptr_t to = reinterpret_cast<uintptr_t>(device->context) + 0xC0;
    if (vs == nullptr) bind_vs(to, nullptr, 0, 0);
    else bind_vs(to, vs->gnm_vs, vs->modifier, vs->fetch_shader);
    device->vs = vs;
}

D1_FAITHFUL(007de800, set_vs);

namespace {
uint32_t prim_type(uint32_t prim) {
    uint32_t t;
    std::memcpy(&t, &image_global<uint8_t>(0x015d13c0) + uint64_t(prim) * 4, 4);
    return t;
}
// the constant engine's pre-draw (00f8df60) and post-draw (00f8e880) around a draw on context c
void pre_draw(GfxContext* c) {
    auto* b = reinterpret_cast<uint8_t*>(c);
    game_function<D1_GAME_ABI void(void*, GfxContext*, void*)>(0x00f8df60)(b + 0xC0, c, b + 0x80);
}
void post_draw(GfxContext* c) {
    auto* b = reinterpret_cast<uint8_t*>(c);
    game_function<D1_GAME_ABI void(void*, GfxContext*, void*)>(0x00f8e880)(b + 0xC0, c, b + 0x80);
}
auto set_prim() { return game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7f1e0); }
auto set_instances() { return game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7f890); }
auto draw_auto() { return game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7f260); }
auto draw_index() { return game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint64_t)>(0x00f7f320); }
}  // namespace

D1_GAME_ABI void draw_indexed(GfxDevice* device, uint32_t prim, uint64_t, int32_t first_index, uint32_t count) {
    if (device->flag_26 == 0) return;
    set_prim()(device->context, prim_type(prim));
    const uint64_t base = device->index_buffer->address;
    const uint32_t wide = device->index_buffer->wide;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7f840)(device->context, count);
    const uint64_t at = uint64_t(uint32_t((wide * 2 + 2) * uint32_t(first_index))) + base;
    game_function<D1_GAME_ABI void(GfxContext*, uint64_t)>(0x00f7f7e0)(device->context, at);
    GfxContext* c = device->context;
    pre_draw(c);
    draw_index()(c, count, at);
    post_draw(c);
}

D1_FAITHFUL(007e15d0, draw_indexed);

D1_GAME_ABI void draw_indexed_instanced(GfxDevice* device, uint32_t prim, uint32_t count, uint64_t, uint32_t instances,
                                        uint64_t, int32_t first_index) {
    if (device->flag_26 == 0) return;
    set_instances()(device->context, instances);
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t, uint64_t, int32_t, uint32_t)>(0x007e15d0)(device, prim, 0,
                                                                                                    first_index, count);
    set_instances()(device->context, 1);
}

D1_FAITHFUL(007e16a0, draw_indexed_instanced);

D1_GAME_ABI void draw_instanced(GfxDevice* device, uint32_t prim, uint32_t count, uint64_t, uint32_t instances) {
    if (device->flag_26 == 0) return;
    set_instances()(device->context, instances);
    set_prim()(device->context, prim_type(prim));
    GfxContext* c = device->context;
    pre_draw(c);
    draw_auto()(c, count);
    post_draw(c);
    set_instances()(device->context, 1);
}

D1_FAITHFUL(007e1710, draw_instanced);

D1_GAME_ABI void draw(GfxDevice* device, uint32_t prim, uint32_t count) {
    if (device->flag_26 == 0) return;
    set_prim()(device->context, prim_type(prim));
    GfxContext* c = device->context;
    pre_draw(c);
    draw_auto()(c, count);
    post_draw(c);
}

D1_FAITHFUL(007e17c0, draw);

namespace {
// indices (vertices) for prims primitives of type prim; 0 for an unknown type. Triangles (3) and type 6 are
// 3 per primitive.
int32_t prim_vertices(uint32_t prim, int32_t prims) {
    switch (prim) {
    case 0: return prims;
    case 1: return prims * 2;
    case 2: return prims + 1;
    case 3:
    case 6: return prims * 3;
    case 4:
    case 5: return prims + 2;
    case 7: return prims << 2;
    default: return 0;
    }
}
}  // namespace

D1_GAME_ABI void draw_quads(GfxDevice* device, uint32_t prim, uint32_t first, int32_t prims) {
    const int32_t n = prim_vertices(prim, prims);
    const uint64_t at = uint64_t(first) * 2 + uint64_t(device->globals->quad_indices);
    set_prim()(device->context, prim_type(prim));
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7f790)(device->context, 0);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f80730)(device->context, 0xFFFF);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7f840)(device->context, uint32_t(n));
    game_function<D1_GAME_ABI void(GfxContext*, uint64_t)>(0x00f7f7e0)(device->context, at);
    GfxContext* c = device->context;
    pre_draw(c);
    draw_index()(c, uint32_t(n), at);
    post_draw(c);
}

D1_FAITHFUL(007e1840, draw_quads);

D1_GAME_ABI void draw_inline(GfxDevice* device, uint32_t prim, int32_t prims, const void* data, int32_t stride) {
    const VertexLayout* layout = device->layout;
    if (layout == nullptr) return;
    const uint32_t type = prim_type(prim);
    GfxContext* c = device->context;
    const int32_t n = prim_vertices(prim, prims);
    auto* cue = reinterpret_cast<uint8_t*>(c) + 0xC0;
    uint8_t* v = game_function<D1_GAME_ABI uint8_t*(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(c, uint32_t(n * stride), 2);
    game_function<D1_GAME_ABI void*(void*, const void*, size_t)>(0x012aa7c0)(v, data, size_t(int64_t(n * stride)));  // memcpy
    uint8_t buffers[16][16];  // V#s
    for (uint32_t i = 0; i < layout->count; i++) {
        game_function<D1_GAME_ABI void(void*, const void*, uint32_t, int32_t, int32_t)>(0x00f7cf90)(
            buffers[i], v + layout->elements[i].offset, layout->elements[i].format, stride, n);
        game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b600)(cue, 2, i, 1, buffers[i]);
    }
    set_prim()(c, type);
    pre_draw(c);
    draw_auto()(c, uint32_t(n));
    post_draw(c);
    device->stream_handle[0] = 0xFFFFFFFF;
    device->stream_offset[0] = 0;
    device->index_handle = 0xFFFFFFFF;
}

D1_FAITHFUL(007e1960, draw_inline);

D1_GAME_ABI void draw_fullscreen(float u, float v, GfxDevice* device, int32_t w, int32_t h) {
    // The built-in vertex and pixel shaders (globals +0x132f0, +0x132f8), bound as set_vs / set_ps do.
    const VsWrapper* vs = device->globals->fullscreen_vs;
    if (device->vs != vs) {
        auto bind_vs = game_function<D1_GAME_ABI void(uintptr_t, const void*, uint32_t, uint64_t)>(0x00f8b790);
        if (vs == nullptr) bind_vs(cue_of(device), nullptr, 0, 0);
        else bind_vs(cue_of(device), vs->gnm_vs, vs->modifier, vs->fetch_shader);
        device->vs = vs;
    }
    const void* ps = device->globals->fullscreen_ps;
    if (device->ps != ps) {
        game_function<D1_GAME_ABI void(uintptr_t, const void*)>(0x00f8b8c0)(cue_of(device), ps == nullptr ? nullptr : ps);
        device->ps = ps;
    }
    // The vertex shader's constants: one over the size, and u, v.
    auto* cb = game_function<D1_GAME_ABI float*(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(device->context, 0x10, 4);
    if (cb != nullptr) {
        const float one = image_global<float>(0x0165feb8);
        cb[0] = one / float(w);
        cb[1] = one / float(h);
        cb[2] = u;
        cb[3] = v;
        uint8_t* buffer = device->globals->fullscreen_cb;  // (the V#, kept in the globals)
        game_function<D1_GAME_ABI void(void*, void*, uint32_t)>(0x00f7d180)(buffer, cb, 0xA0);
        game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f7d010)(buffer, 0x10);
        game_function<D1_GAME_ABI void(uintptr_t, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b500)(cue_of(device), 2, 0,
                                                                                                        1, buffer);
    }
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007de4a0)(device, 1);  // set_blend_preset
    if (device->depth_preset != 1) {  // (depth preset 1, written out)
        game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t)>(0x00f81a90)(&device->state_25d0[1], 2, 2);
        game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f7e100)(&device->state_25d0[1], 0);
        game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t)>(0x00f81c50)(&device->state_25d0[0], 0, 0);
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f80790)(device->context, device->state_25d0[1]);
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f80640)(device->context, device->state_25d0[0]);
        device->depth_preset = 1;
    }
    if (device->flag_26 == 0) return;
    set_prim()(device->context, 0x11);  // (a rect list)
    GfxContext* c = device->context;
    pre_draw(c);
    draw_auto()(c, 3);
    post_draw(c);
}

D1_FAITHFUL(007e2cb0, draw_fullscreen);

D1_GAME_ABI void bind_vs_constant_block(GfxDevice* device) {
    auto* cb = game_function<D1_GAME_ABI uint8_t*(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(device->context, 0xA0, 4);
    if (cb == nullptr) return;
    for (uint32_t i = 0; i < 0xA0; i += 8) {
        uint64_t q;
        std::memcpy(&q, device->vs_constants + i, 8);
        std::memcpy(cb + i, &q, 8);
    }
    uint32_t* vsharp = device->vs_constants_vsharp;
    game_function<D1_GAME_ABI void(void*, void*, uint32_t)>(0x00f7d180)(vsharp, cb, 0xA0);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f7d010)(vsharp, 0x10);
    game_function<D1_GAME_ABI void(uintptr_t, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b500)(cue_of(device), 2, 0, 1,
                                                                                                    vsharp);
}
D1_FAITHFUL(007e2b50, bind_vs_constant_block);

D1_GAME_ABI void clear_color_targets(Color4 color, GfxDevice* device, uint32_t mask) {
    // The targets a fast clear (007e2200) did not take; none left, nothing to draw.
    const uint32_t left = game_function<D1_GAME_ABI uint32_t(GfxDevice*, uint32_t)>(0x007e2200)(device, mask & 0x3C);
    if (left == 0) return;
    GfxContext* c = device->context;
    const uint32_t zero = 0;
    std::memcpy(reinterpret_cast<uint8_t*>(c) + 0x3A8, &zero, 4);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7fe20)(c, 0);
    auto init_reg = game_function<D1_GAME_ABI void(uint32_t*)>(0x00992780);
    uint32_t depth_control[2];  // depth test and write off, compare 7 (always)
    init_reg(depth_control);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t)>(0x00f81d60)(depth_control, 0, 7);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81ec0)(depth_control, 7);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81b40)(depth_control, 0);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81b30)(depth_control, 0);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e950)(c, depth_control[0]);
    // The write mask of the targets left (bits 2..5: targets 0..3) and the clear shader for that many.
    const uint32_t m0 = uint32_t(int32_t(left << 29) >> 31) & 0xF;
    const uint32_t m1 = (left & 8) ? m0 + 0xF0 : m0;
    const uint64_t n1 = (left & 0x10) ? 2 : (uint64_t(((left & 8) >> 3) ^ 1) ^ 1);
    const uint32_t m2 = (left & 0x10) ? (m1 | 0xF00) : m1;
    const uint32_t m3 = (left & 0x20) ? (m2 | 0xF000) : m2;
    const uint64_t last = (left & 0x20) ? 3 : n1;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e740)(c, m3);
    auto* cb = game_function<D1_GAME_ABI uint8_t*(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(c, 0x10, 4);
    std::memcpy(cb, &color, 16);
    uint8_t buffer[16];  // V#
    game_function<D1_GAME_ABI void(void*, void*, uint32_t)>(0x00f7d180)(buffer, cb, 0x10);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f7d010)(buffer, 0x10);
    auto* cue = reinterpret_cast<uint8_t*>(c) + 0xC0;
    auto set_cbs = game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b500);
    set_cbs(cue, 1, 0, 1, buffer);
    uint32_t blend[2];  // blending off
    init_reg(blend);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f819f0)(blend, 0);
    auto set_blend = game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t)>(0x00f7e7c0);
    for (uint32_t i = 0; i < 4; i++) set_blend(c, i, blend[0]);
    // The built-in clear shaders (globals +0x20 vertex, +0x28 + n*8 pixel), bound past the device's cache.
    uint8_t* g = reinterpret_cast<uint8_t*>(device->globals);
    const VsWrapper* vs;
    std::memcpy(&vs, g + 0x20, 8);
    game_function<D1_GAME_ABI void(void*, const void*, uint32_t, uint64_t)>(0x00f8b790)(cue, vs->gnm_vs, vs->modifier,
                                                                                      vs->fetch_shader);
    const void* ps;
    std::memcpy(&ps, g + 0x28 + last * 8, 8);
    game_function<D1_GAME_ABI void(void*, const void*)>(0x00f8b8c0)(cue, ps);
    set_prim()(c, 0x11);
    pre_draw(c);
    draw_auto()(c, 3);
    post_draw(c);
    // The device's own state again.
    uint32_t preset_mask;
    std::memcpy(&preset_mask, &image_global<uint8_t>(0x015d16e0) + uint64_t(device->blend_preset) * 0x24, 4);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e740)(c, preset_mask);
    for (uint32_t i = 0; i < 4; i++) set_blend(c, i, device->state_25d0[2]);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e950)(c, device->state_25d0[3]);
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007e0430)(device);  // restore_viewport_and_targets
    set_cbs(cue, 1, 0, 1, nullptr);
}

D1_FAITHFUL(007e2480, clear_color_targets);

D1_GAME_ABI void clear_depth_stencil(float depth, GfxDevice* device, uint32_t mask, uint8_t stencil) {
    GfxContext* c = device->context;
    const uint32_t zero = 0;
    std::memcpy(reinterpret_cast<uint8_t*>(c) + 0x3A8, &zero, 4);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7fe20)(c, 0);
    auto init_reg = game_function<D1_GAME_ABI void(uint32_t*)>(0x00992780);
    auto reg = game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>;
    uint32_t render[2], control[2];  // depth render control, depth-stencil control
    init_reg(render);
    init_reg(control);
    const uint32_t depth_bit = mask & 0x40, stencil_bit = mask & 0x80;
    if (stencil_bit != 0 &&
        game_function<D1_GAME_ABI int(const DepthTargetRegs*)>(0x00079280)(&device->depth) != 0) {  // (has stencil)
        reg(0x00f81b40)(render, 1);
        uint32_t ops[2];
        init_reg(ops);
        game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t, uint32_t)>(0x00f81e50)(ops, 3, 3, 3);
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e9b0)(c, ops[0]);
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e840)(c, uint32_t(device->stencil_write_mask) << 16 | 0xFF00FFFF);
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7eb50)(c, stencil);
        reg(0x00f81b30)(control, 1);
        reg(0x00f81ec0)(control, 7);
    } else {
        reg(0x00f81ec0)(control, 0);
    }
    if (depth_bit != 0) {
        reg(0x00f81b30)(render, 1);
        game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t)>(0x00f81d60)(control, 1, 7);
    } else {
        game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t)>(0x00f81d60)(control, 0, 7);
    }
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f80550)(c, render[0]);
    reg(0x00f81b40)(control, 1);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e950)(c, control[0]);
    game_function<D1_GAME_ABI void(GfxContext*, float)>(0x00f7eaf0)(c, depth);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e740)(c, 0);
    auto* cue = reinterpret_cast<uint8_t*>(c) + 0xC0;
    auto bind_ps = game_function<D1_GAME_ABI void(void*, const void*)>(0x00f8b8c0);
    auto bind_vs = game_function<D1_GAME_ABI void(void*, const void*, uint32_t, uint64_t)>(0x00f8b790);
    bind_ps(cue, nullptr);
    const VsWrapper* vs;
    std::memcpy(&vs, reinterpret_cast<uint8_t*>(device->globals) + 0x20, 8);
    bind_vs(cue, vs->gnm_vs, vs->modifier, vs->fetch_shader);
    set_prim()(c, 0x11);
    pre_draw(c);
    draw_auto()(c, 3);
    post_draw(c);
    uint32_t preset_mask;
    std::memcpy(&preset_mask, &image_global<uint8_t>(0x015d16e0) + uint64_t(device->blend_preset) * 0x24, 4);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e740)(c, preset_mask);
    init_reg(render);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f80550)(c, render[0]);
    if (stencil_bit != 0) {
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e840)(c, device->state_25d0[5]);
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e9b0)(c, device->state_25d0[4]);
    }
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e950)(c, device->state_25d0[3]);
    device->vs = reinterpret_cast<const VsWrapper*>(uintptr_t(1));  // (1: none, so the next set_vs / set_ps binds)
    device->ps = reinterpret_cast<const void*>(uintptr_t(1));
    bind_vs(cue, nullptr, 0, 0);
    bind_ps(cue, nullptr);
}

D1_FAITHFUL(007e2760, clear_depth_stencil);

D1_GAME_ABI void clear(GfxDevice* device, uint32_t mask) {
    if ((mask & 0x3C) != 0) {
        Color4 color;
        std::memcpy(&color, device->clear_color, 16);
        game_function<D1_GAME_ABI void(Color4, GfxDevice*, uint32_t)>(0x007e2480)(color, device, mask);
    }
    if ((mask & 0xC0) == 0) return;
    float depth = device->clear_depth;
    if (device->flag_24 == 0) depth = image_global<float>(0x0165feb4) - depth;
    game_function<D1_GAME_ABI void(float, GfxDevice*, uint32_t, uint8_t)>(0x007e2760)(depth, device, mask, device->clear_stencil);
}

D1_FAITHFUL(007e2a00, clear);

D1_GAME_ABI void clear_depth_by_draw(GfxDevice* device, const DepthTargetRegs* target) {
    if (!game_function<D1_GAME_ABI bool(const DepthTargetRegs*)>(0x00f7e4c0)(target)) return;
    GfxContext* c = device->context;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7fcd0)(c, 0x2C);
    game_function<D1_GAME_ABI void(GfxContext*, const DepthTargetRegs*)>(0x00f7eec0)(c, target);
    game_function<D1_GAME_ABI void(GfxContext*)>(0x00f7ea20)(c);
    auto init_reg = game_function<D1_GAME_ABI void(uint32_t*)>(0x00992780);
    uint32_t render[2];  // depth render control: clear depth and stencil
    init_reg(render);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81b70)(render, 1);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81b60)(render, 1);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f80550)(c, render[0]);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t)>(0x00f7e8d0)(c, 0, 0xCC);
    const uint32_t size = target->w[12];  // (width | height << 16)
    const float half = image_global<float>(0x0165fe7c);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t, uint32_t, float, float)>(0x00f8f4b0)(
        c, 0, 0, size & 0xFFFF, size >> 16, half, half);
    auto* cue = reinterpret_cast<uint8_t*>(c) + 0xC0;
    auto bind_ps = game_function<D1_GAME_ABI void(void*, const void*)>(0x00f8b8c0);
    auto bind_vs = game_function<D1_GAME_ABI void(void*, const void*, uint32_t, uint64_t)>(0x00f8b790);
    bind_ps(cue, nullptr);
    const VsWrapper* vs;
    std::memcpy(&vs, reinterpret_cast<uint8_t*>(device->globals) + 0x20, 8);
    bind_vs(cue, vs->gnm_vs, vs->modifier, vs->fetch_shader);
    set_prim()(c, 0x11);
    pre_draw(c);
    draw_auto()(c, 3);
    post_draw(c);
    // Wait for the clear to land (an end-of-pipe label and a wait on it).
    GfxContext* w = device->context;
    auto* label = game_function<D1_GAME_ABI uint32_t*(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(w, 4, 3);
    *label = 0;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t*, uint32_t, uint32_t, uint32_t, uint32_t)>(
        0x00f80c90)(w, 4, 0, label, 1, 1, 0, 0);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t*, uint32_t, uint32_t, uint32_t)>(0x00f80e00)(w, label, 0xFFFFFFFF, 3, 1);
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t, uint32_t, uint32_t, uint32_t, float, float)>(0x007dfac0)(
        device, device->viewport_xywh[0], device->viewport_xywh[1], device->viewport_xywh[2], device->viewport_xywh[3],
        device->viewport_z[0], device->viewport_z[1]);  // set_viewport_scissor: the device's again
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t)>(0x00f7e8d0)(c, 1, 0xCC);
    uint32_t plain[2];
    init_reg(plain);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f80550)(c, plain[0]);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e950)(c, device->state_25d0[3]);
    if (&device->depth != target) game_function<D1_GAME_ABI void(GfxContext*, const DepthTargetRegs*)>(0x00f7eec0)(c, &device->depth);
    device->vs = reinterpret_cast<const VsWrapper*>(uintptr_t(1));
    device->ps = reinterpret_cast<const void*>(uintptr_t(1));
    bind_vs(cue, nullptr, 0, 0);
    bind_ps(cue, nullptr);
}

D1_FAITHFUL(007df850, clear_depth_by_draw);

D1_GAME_ABI bool decompress_target(GfxDevice* device, const RenderTargetRegs* target, uint32_t shift) {
    // Only a target with compression to undo (00f82b70): flush and invalidate its range, then a built-in draw
    // over it in decompress mode (00f7e8d0 2), a wait, and the device's targets and state again.
    if (!game_function<D1_GAME_ABI bool(const RenderTargetRegs*)>(0x00f82b70)(target)) return false;
    GfxContext* c = device->context;
    const uint32_t base = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00057e60)(target);
    uint32_t format = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00f82b00)(target);
    const uint32_t bytes = game_function<D1_GAME_ABI uint32_t(uint32_t*)>(0x00f7d730)(&format);
    const uint32_t pitch = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00f82ae0)(target);
    const uint8_t log2_samples = game_function<D1_GAME_ABI uint8_t(const RenderTargetRegs*)>(0x00f826c0)(target);
    const uint32_t size = ((pitch * 0x40 + 0x40) * bytes << (log2_samples & 31)) >> 8;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(0x00f7fd40)(
        c, base, size, 0x40u << (shift & 31), 0, 0x2000000, 1);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7fcd0)(c, 0x2E);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t)>(0x00f7e8d0)(c, 2, 0xCC);
    game_function<D1_GAME_ABI void(GfxDevice*, const RenderTargetRegs*)>(0x007e0240)(device, target);  // bind_single_rt
    auto* cue = reinterpret_cast<uint8_t*>(c) + 0xC0;
    const VsWrapper* vs;
    std::memcpy(&vs, reinterpret_cast<uint8_t*>(device->globals) + 0x20, 8);
    game_function<D1_GAME_ABI void(void*, const void*, uint32_t, uint64_t)>(0x00f8b790)(cue, vs->gnm_vs, vs->modifier,
                                                                                      vs->fetch_shader);
    game_function<D1_GAME_ABI void(void*, const void*)>(0x00f8b8c0)(cue, nullptr);
    set_prim()(c, 0x11);
    pre_draw(c);
    draw_auto()(c, 3);
    post_draw(c);
    GfxContext* w = device->context;
    auto* label = game_function<D1_GAME_ABI uint32_t*(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(w, 4, 3);
    *label = 0;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t*, uint32_t, uint32_t, uint32_t, uint32_t)>(
        0x00f80c90)(w, 4, 0, label, 1, 1, 0, 0);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t*, uint32_t, uint32_t, uint32_t)>(0x00f80e00)(w, label, 0xFFFFFFFF, 3, 1);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t)>(0x00f7e8d0)(c, 1, 0xCC);
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007e0430)(device);  // restore_viewport_and_targets
    return true;
}

D1_FAITHFUL(007e2000, decompress_target);

D1_GAME_ABI void copy_texture(GfxDevice* device, const void* source, const RenderTargetRegs* target) {
    GfxContext* c = device->context;
    uint8_t texture[32];  // a T# over the source (00f83e80)
    game_function<D1_GAME_ABI void(void*, const void*, uint32_t)>(0x00f83e80)(texture, source, 0);
    game_function<D1_GAME_ABI void(GfxDevice*, const RenderTargetRegs*)>(0x007e0240)(device, target);  // bind_single_rt
    // The built-in copy shaders: the vertex shader at globals +0x48 (with +0x20's modifier and fetch shader), the
    // pixel shader +0x50 for formats that bit 0x1f8bf7 marks, else +0x60.
    uint8_t* g = reinterpret_cast<uint8_t*>(device->globals);
    const VsWrapper* vs20;
    const uint8_t* vs48;
    std::memcpy(&vs20, g + 0x20, 8);
    std::memcpy(&vs48, g + 0x48, 8);
    auto* cue = reinterpret_cast<uint8_t*>(c) + 0xC0;
    game_function<D1_GAME_ABI void(void*, const void*, uint32_t, uint64_t)>(0x00f8b790)(cue, vs48 + 0x14, vs20->modifier,
                                                                                      vs20->fetch_shader);
    uint32_t format = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00f82b00)(target);
    const uint32_t f = format & 0xFF;
    uint64_t ps_at = 0x60;
    if (f <= 0x16 && f != 0 && (f | 2) != 0xF &&
        game_function<D1_GAME_ABI bool(uint32_t*, uint32_t)>(0x00f7d980)(&format, 0) &&
        game_function<D1_GAME_ABI bool(uint32_t*, uint32_t)>(0x00f7d780)(&format, 0)) {
        const uint32_t k = uint32_t(uint8_t(format)) - 1;
        if (k < 0x15 && ((0x1F8BF7u >> k) & 1) != 0) ps_at = 0x50;
    }
    const void* ps;
    std::memcpy(&ps, g + ps_at, 8);
    game_function<D1_GAME_ABI void(void*, const void*)>(0x00f8b8c0)(cue, ps);
    set_textures_cue()(reinterpret_cast<uintptr_t>(cue), 1, 0, 1, texture);
    set_prim()(c, 0x11);
    pre_draw(c);
    draw_auto()(c, 3);
    post_draw(c);
    GfxContext* w = device->context;
    auto* label = game_function<D1_GAME_ABI uint32_t*(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(w, 4, 3);
    *label = 0;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t*, uint32_t, uint32_t, uint32_t, uint32_t)>(
        0x00f80c90)(w, 4, 0, label, 1, 1, 0, 0);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t*, uint32_t, uint32_t, uint32_t)>(0x00f80e00)(w, label, 0xFFFFFFFF, 3, 1);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t)>(0x00f80f10)(w, 0x38, 0, 1);
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007e0430)(device);  // restore_viewport_and_targets
    // The pixel shader's first texture as the device had it (none: the dummy).
    const void* t0 = device->textures[1][0];
    if (t0 == nullptr) t0 = image_global<const void*>(0x01a1f4b8);
    set_textures_cue()(cue_of(device), 1, 0, 1, t0);
}

D1_FAITHFUL(007e0040, copy_texture);

D1_GAME_ABI void resolve_depth(GfxDevice* device, const DepthTargetRegs* source, const DepthTargetRegs* dest) {
    auto pitch_of = game_function<D1_GAME_ABI int32_t(const DepthTargetRegs*)>(0x00f7e540);
    auto bytes_of = game_function<D1_GAME_ABI uint32_t(const DepthTargetRegs*)>(0x00f7e2e0);
    auto stencil_addr = game_function<D1_GAME_ABI uint32_t(const DepthTargetRegs*)>(0x00079280);
    // A T# over the source's surface, as 32-bit data (format 0xfac00a), and a color target over the destination.
    uint8_t texture[32];
    {
        const int32_t p = pitch_of(source);
        const uint32_t n = bytes_of(source);
        const uint32_t w = uint32_t(p * 8 + 8);
        const uint32_t h = n / uint32_t(pitch_of(source) * 8 + 8) >> 2;
        game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(
            0x00f83530)(texture, w, h, 1, 1, 0xFAC00A, 8, 0, 0);
        game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f841b0)(texture, stencil_addr(source));
    }
    GfxContext* c = device->context;
    uint8_t target[48];
    {
        const int32_t p = pitch_of(dest);
        const uint32_t n = bytes_of(dest);
        const uint32_t w = uint32_t(p * 8 + 8);
        const uint32_t h = n / uint32_t(pitch_of(dest) * 8 + 8) >> 2;
        game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint64_t, uint64_t)>(
            0x00f81f80)(target, w, h, 1, 0xFAC00A, 8, 0, 0, 0, 0);
        game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00c2e290)(target, stencil_addr(dest));
    }
    game_function<D1_GAME_ABI void(GfxDevice*, const void*)>(0x007e0240)(device, target);  // bind_single_rt
    uint8_t* g = reinterpret_cast<uint8_t*>(device->globals);
    const VsWrapper* vs20;
    const uint8_t* vs48;
    const void* ps;
    std::memcpy(&vs20, g + 0x20, 8);
    std::memcpy(&vs48, g + 0x48, 8);
    std::memcpy(&ps, g + 0x50, 8);
    auto* cue = reinterpret_cast<uint8_t*>(c) + 0xC0;
    game_function<D1_GAME_ABI void(void*, const void*, uint32_t, uint64_t)>(0x00f8b790)(cue, vs48 + 0x14, vs20->modifier,
                                                                                      vs20->fetch_shader);
    game_function<D1_GAME_ABI void(void*, const void*)>(0x00f8b8c0)(cue, ps);
    set_textures_cue()(reinterpret_cast<uintptr_t>(cue), 1, 0, 1, texture);
    set_prim()(c, 0x11);
    pre_draw(c);
    draw_auto()(c, 3);
    post_draw(c);
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007e0430)(device);  // restore_viewport_and_targets
    const void* t0 = device->textures[1][0];
    if (t0 == nullptr) t0 = image_global<const void*>(0x01a1f4b8);
    set_textures_cue()(cue_of(device), 1, 0, 1, t0);
}

D1_FAITHFUL(007e08a0, resolve_depth);

D1_GAME_ABI void copy_depth(GfxDevice* device, const DepthTargetRegs* source, const DepthTargetRegs* dest) {
    auto pitch_of = game_function<D1_GAME_ABI int32_t(const DepthTargetRegs*)>(0x00f7e540);
    auto height_of = game_function<D1_GAME_ABI int32_t(const DepthTargetRegs*)>(0x00f7e550);
    auto depth_addr = game_function<D1_GAME_ABI uint32_t(const DepthTargetRegs*)>(0x00066dc0);
    // A T# over the source's depth (format 0x204704), then the source cleared by draw (its compression undone).
    uint8_t texture[32];
    game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(
        0x00f83530)(texture, uint32_t(pitch_of(source) * 8 + 8), uint32_t(height_of(source) * 8 + 8), 1, 1, 0x204704, 8, 0, 0);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f841b0)(texture, depth_addr(source));
    game_function<D1_GAME_ABI void(GfxDevice*, const DepthTargetRegs*)>(0x007df850)(device, source);  // clear_depth_by_draw
    GfxContext* c = device->context;
    uint8_t target[48];  // a color target over the destination's depth
    game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint64_t, uint64_t)>(
        0x00f81f80)(target, uint32_t(pitch_of(dest) * 8 + 8), uint32_t(height_of(dest) * 8 + 8), 1, 0x204704, 8, 0, 0, 0, 0);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00c2e290)(target, depth_addr(dest));
    game_function<D1_GAME_ABI void(GfxDevice*, const void*)>(0x007e0240)(device, target);  // bind_single_rt
    auto* cue = reinterpret_cast<uint8_t*>(c) + 0xC0;
    uint8_t* g = reinterpret_cast<uint8_t*>(device->globals);
    const VsWrapper* vs20;
    const uint8_t* vs48;
    const void* ps;
    std::memcpy(&vs20, g + 0x20, 8);
    std::memcpy(&vs48, g + 0x48, 8);
    std::memcpy(&ps, g + 0x58, 8);
    auto bind_vs = game_function<D1_GAME_ABI void(void*, const void*, uint32_t, uint64_t)>(0x00f8b790);
    auto bind_ps = game_function<D1_GAME_ABI void(void*, const void*)>(0x00f8b8c0);
    bind_vs(cue, vs48 + 0x14, vs20->modifier, vs20->fetch_shader);
    bind_ps(cue, ps);
    set_textures_cue()(reinterpret_cast<uintptr_t>(cue), 1, 0, 1, texture);
    set_prim()(c, 0x11);
    pre_draw(c);
    draw_auto()(c, 3);
    post_draw(c);
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007e0430)(device);  // restore_viewport_and_targets
    auto stencil_addr = game_function<D1_GAME_ABI uint32_t(const DepthTargetRegs*)>(0x00079280);
    if (stencil_addr(source) != 0 && stencil_addr(dest) != 0)
        game_function<D1_GAME_ABI void(GfxDevice*, const DepthTargetRegs*, const DepthTargetRegs*)>(0x007e08a0)(device, source,
                                                                                                             dest);  // resolve_depth
    game_function<D1_GAME_ABI void(GfxDevice*, const DepthTargetRegs*)>(0x007df850)(device, dest);  // clear_depth_by_draw
    device->vs = reinterpret_cast<const VsWrapper*>(uintptr_t(1));
    device->ps = reinterpret_cast<const void*>(uintptr_t(1));
    bind_vs(cue, nullptr, 0, 0);
    bind_ps(cue, nullptr);
    const void* t0 = device->textures[1][0];
    if (t0 == nullptr) t0 = image_global<const void*>(0x01a1f4b8);
    set_textures_cue()(cue_of(device), 1, 0, 1, t0);
}

D1_FAITHFUL(007e0ae0, copy_depth);

D1_GAME_ABI void gpu_flush_wait(GfxDevice* device) {
    // An end-of-pipe label, a wait on it, and a cache flush (event 0x38): the GPU finishes what came before.
    GfxContext* c = device->context;
    auto* label = game_function<D1_GAME_ABI uint32_t*(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(c, 4, 3);
    *label = 0;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t*, uint32_t, uint32_t, uint32_t, uint32_t)>(
        0x00f80c90)(c, 4, 0, label, 1, 1, 0, 0);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t*, uint32_t, uint32_t, uint32_t)>(0x00f80e00)(c, label, 0xFFFFFFFF, 3, 1);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t)>(0x00f80f10)(c, 0x38, 0, 1);
}

D1_FAITHFUL(007e03a0, gpu_flush_wait);

D1_GAME_ABI void unbind_texture_everywhere(GfxDevice* device, const void* texture) {
    // Every stage and slot bound to texture gets the dummy texture instead (before it is freed or rendered to).
    const void* dummy = &image_global<uint8_t>(0x026df2b4);
    for (uint32_t stage = 0; stage < 7; stage++)
        for (uint32_t slot = 0; slot < 16; slot++) {
            const void*& t = device->textures[stage][slot];
            if (t == texture && t != dummy) {
                game_function<D1_GAME_ABI bool(const void*)>(0x00f84710)(dummy);
                set_textures_cue()(cue_of(device), stage, slot, 1, dummy);
                t = dummy;
            }
        }
}

D1_FAITHFUL(007e1510, unbind_texture_everywhere);

D1_GAME_ABI void occlusion_begin(GfxDevice* device, OcclusionQuery* const* query) {
    // A query not in flight: its 16 counters zeroed, counting on (ZPASS into them), predication off.
    OcclusionQuery* q = *query;
    if (q->busy != 0 || device->context == nullptr) return;
    GfxContext* c = device->context;
    uint64_t* counters = q->counters;
    for (int i = 0; i < 16; i++) counters[i] = 0;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint64_t*)>(0x00f80ae0)(c, 0, counters);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t)>(0x00f805c0)(c, 0, 1, 0);
}

D1_FAITHFUL(007e12c0, occlusion_begin);

D1_GAME_ABI void occlusion_end(GfxDevice* device, OcclusionQuery* const* query) {
    OcclusionQuery* q = *query;
    if (q->busy != 0 || device->context == nullptr) return;
    GfxContext* c = device->context;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint64_t*)>(0x00f80ae0)(c, 1, q->counters);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t)>(0x00f805c0)(c, 0, 0, 0);
}

D1_FAITHFUL(007e1390, occlusion_end);

D1_GAME_ABI void predicate_begin(GfxDevice* device, OcclusionQuery* const* query) {
    OcclusionQuery* q = *query;
    if (q->busy != 0) return;
    game_function<D1_GAME_ABI void(GfxContext*, uint64_t*, uint32_t, uint32_t)>(0x00f809f0)(device->context, q->counters, 1, 1);
}

D1_FAITHFUL(007e14b0, predicate_begin);

D1_GAME_ABI void predicate_end(GfxDevice* device, OcclusionQuery* const* query) {
    if ((*query)->busy != 0) return;
    game_function<D1_GAME_ABI void(GfxContext*)>(0x00f80a80)(device->context);
}

D1_FAITHFUL(007e14d0, predicate_end);

D1_GAME_ABI void cmdlist_end_and_submit(GfxDevice* device) {
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t)>(0x00f80d70)(device->context, 4, 0);
    // (the original leaves rsi as the interrupt call left it: cmdlist_end ignores that argument)
    game_function<D1_GAME_ABI void(GfxDevice*, uint64_t, int32_t)>(0x007dcec0)(device, 0, 1);
    game_function<D1_GAME_ABI bool(GfxDevice*)>(0x007dd060)(device);
}

D1_FAITHFUL(007dce80, cmdlist_end_and_submit);

D1_GAME_ABI void compute_copy(GfxDevice* device, const void* source, int32_t sx, int32_t sy, int32_t w, int32_t h,
                              const void* dest, int32_t dx, int32_t dy) {
    // The built-in copy compute shader (globals +0x68) over 8x8 tiles of w by h, its constants {dx, dy, sx, sy,
    // w, h}, the source as texture 0 and the destination as RW texture 0; waits for it.
    GfxContext* c = device->context;
    auto* k = game_function<D1_GAME_ABI int32_t*(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(c, 0x18, 4);
    k[0] = dx;
    k[1] = dy;
    k[2] = sx;
    k[3] = sy;
    k[4] = w;
    k[5] = h;
    uint8_t buffer[16];
    game_function<D1_GAME_ABI void(void*, void*, uint32_t)>(0x00f7d180)(buffer, k, 0x18);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f7d010)(buffer, 0x10);
    auto* cue = reinterpret_cast<uint8_t*>(c) + 0xC0;
    auto set_cbs = game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b500);
    set_cbs(cue, 0, 0, 1, buffer);
    uint8_t src[32], dst[32];
    auto texture_of = game_function<D1_GAME_ABI void(void*, const void*, uint32_t)>(0x00f83e80);
    auto set_type = game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f839a0);
    texture_of(src, source, 0);
    set_type(src, 0x10);
    texture_of(dst, dest, 0);
    set_type(dst, 0x6D);
    set_textures_cue()(reinterpret_cast<uintptr_t>(cue), 0, 0, 1, src);
    auto set_rw = game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b1f0);
    set_rw(cue, 0, 0, 1, dst);
    const void* cs;
    std::memcpy(&cs, reinterpret_cast<uint8_t*>(device->globals) + 0x68, 8);
    game_function<D1_GAME_ABI void(GfxDevice*, const void*, int32_t, int32_t, uint32_t, int32_t)>(0x007e0780)(
        device, cs, (w + 7) / 8, (h + 7) / 8, 1, 1);  // dispatch, waiting
    set_textures_cue()(reinterpret_cast<uintptr_t>(cue), 0, 0, 1, nullptr);
    set_rw(cue, 0, 0, 1, nullptr);
    set_cbs(cue, 0, 0, 1, nullptr);
}

D1_FAITHFUL(007e05c0, compute_copy);

D1_GAME_ABI void flush_render_targets(GfxDevice* device, const RenderTargetSet* set) {
    // Each enabled color target of a format the device renders: flush its range from the color caches
    // (00f7fd40, action 0x38) so it can be read as a texture.
    GfxContext* c = device->context;
    for (uint32_t i = 0; i < 4; i++) {
        if (set->enabled[i] != 1) continue;
        const RenderTargetRegs* t = &set->targets[i];
        uint32_t format = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00f82b00)(t);
        const uint32_t f = format & 0xFF;
        if (f > 0x16 || f == 0 || (f | 2) == 0xF) continue;
        if (!game_function<D1_GAME_ABI bool(uint32_t*, uint32_t)>(0x00f7d980)(&format, 0)) continue;
        if (!game_function<D1_GAME_ABI bool(uint32_t*, uint32_t)>(0x00f7d780)(&format, 0) || uint8_t(format) == 0) continue;
        const uint32_t base = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00057e60)(t);
        uint32_t format2 = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00f82b00)(t);
        const uint32_t bytes = game_function<D1_GAME_ABI uint32_t(uint32_t*)>(0x00f7d730)(&format2);
        const uint32_t pitch = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00f82ae0)(t);
        const uint8_t log2_samples = game_function<D1_GAME_ABI uint8_t(const RenderTargetRegs*)>(0x00f826c0)(t);
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(0x00f7fd40)(
            c, base, ((pitch * 0x40 + 0x40) * bytes << (log2_samples & 31)) >> 8, 0x40, 0x38, 0x2000000, 1);
    }
}

D1_FAITHFUL(007df6e0, flush_render_targets);

D1_GAME_ABI void device_frame_reset(GfxDevice* device) {
    // The context's command buffers rewound (Gnmx reset, the constant engine's ring), then every cached state.
    game_function<D1_GAME_ABI void(GfxContext*)>(0x00f8ede0)(device->context);
    GfxContext* c = device->context;
    auto* cb = reinterpret_cast<uint8_t*>(c);
    uint64_t ring;
    std::memcpy(&ring, cb + 0x40, 8);
    if (ring != 0) game_function<D1_GAME_ABI void(void*)>(0x00f84db0)(cb + 0x40);
    game_function<D1_GAME_ABI void(GfxContext*)>(0x00f7e5e0)(c);
    const uint16_t z16 = 0;
    const uint32_t z32 = 0;
    std::memcpy(cb + 0xC84, &z16, 2);
    std::memcpy(cb + 0xC80, &z32, 4);
    game_function<D1_GAME_ABI void(GfxDevice*, uint8_t)>(0x007dc270)(device, 1);  // reset_device_state
}

D1_FAITHFUL(007dcaf0, device_frame_reset);

namespace {
uint32_t unorm(float v, float scale) { return uint32_t(int64_t(v * scale)); }  // (cvttss2si to 64 bits)
}  // namespace

D1_GAME_ABI void set_fast_clear_color(Color4 color, GfxDevice* device, uint32_t bits, uint32_t target) {
    // The clear color packed for a target of bits per pixel (8: 2-2-2, 16: 4-4-4-4, 32: 8-8-8-8, 64: 8-8-8-8
    // twice; others 0) for the color target's fast clear.
    uint32_t packed[2] = {0, 0};
    const float r = color[0], g = color[1], b = color[2], a = color[3];
    if (bits < 0x40) {
        if (bits == 8) {
            const float k = image_global<float>(0x0165feac);
            packed[0] = unorm(b, k) << 4 | (unorm(g, k) << 2 | unorm(r, k));
        } else if (bits == 0x10) {
            const float k = image_global<float>(0x0165fea8);
            packed[0] = unorm(a, k) << 12 | (unorm(b, k) << 8 | (unorm(g, k) << 4 | unorm(r, k)));
        } else if (bits == 0x20) {
            const float k = image_global<float>(0x0165fea4);
            packed[0] = unorm(a, k) << 24 | (unorm(b, k) << 16 | (unorm(g, k) << 8 | unorm(r, k)));
        }
    } else if (bits == 0x40) {
        const float k = image_global<float>(0x0165fea4);
        packed[0] = unorm(a, k) << 24 | (unorm(b, k) << 16 | (unorm(g, k) << 8 | unorm(r, k)));
        packed[1] = packed[0];
    }
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, const uint32_t*)>(0x00f7ed40)(device->context, target, packed);
}

D1_FAITHFUL(007e1b60, set_fast_clear_color);

D1_GAME_ABI void clear_by_compute(GfxDevice* device, void* dest, uint32_t bytes, const void* pattern, uint32_t pattern_bytes) {
    // Fill dest (bytes, as dwords) with pattern (pattern_bytes) by the built-in compute fill (globals +0x70, or
    // +0x78 for a pattern length other than a power of two), 64 dwords a group; waits for it.
    GfxContext* c = device->context;
    const uint32_t n = bytes >> 2;
    uint8_t rw[16], src[16], k[16];
    game_function<D1_GAME_ABI void(void*, void*, uint32_t, uint32_t)>(0x00f7d0a0)(rw, dest, 0x4404, n);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f7d010)(rw, 0x6D);
    auto* cue = reinterpret_cast<uint8_t*>(c) + 0xC0;
    game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b2e0)(cue, 0, 0, 1, rw);
    uint32_t m = pattern_bytes >> 2;
    game_function<D1_GAME_ABI void(void*, const void*, uint32_t, uint32_t)>(0x00f7d0a0)(src, pattern, 0x4404, m);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f7d010)(src, 0x10);
    game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b0c0)(cue, 0, 0, 1, src);
    auto* consts = game_function<D1_GAME_ABI uint32_t*(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(c, 8, 2);
    const uint32_t odd = (m + 0x3FFFFFFF) & m;
    m -= odd == 0 ? 1 : 0;
    consts[0] = n;
    consts[1] = m;
    game_function<D1_GAME_ABI void(void*, void*, uint32_t)>(0x00f7d180)(k, consts, 8);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f7d010)(k, 0x10);
    auto set_cbs = game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, const void*)>(0x00f8b500);
    set_cbs(cue, 0, 0, 1, k);
    const void* cs;
    std::memcpy(&cs, reinterpret_cast<uint8_t*>(device->globals) + (odd != 0 ? 0x78 : 0x70), 8);
    game_function<D1_GAME_ABI void(GfxDevice*, const void*, uint32_t, uint32_t, uint32_t, int32_t)>(0x007e0780)(
        device, cs, (n + 0x3F) >> 6, 1, 1, 1);  // dispatch, waiting
    set_cbs(cue, 0, 0, 1, nullptr);
}

D1_FAITHFUL(007e1d10, clear_by_compute);

D1_GAME_ABI bool fast_clear_target(Color4 color, GfxDevice* device, const RenderTargetRegs* target, uint32_t slot) {
    // A target with compression metadata (00f82b70): its metadata (CMASK) zeroed by the compute fill, its fast
    // clear color set, and a wait. false: it has none.
    if (!game_function<D1_GAME_ABI bool(const RenderTargetRegs*)>(0x00f82b70)(target)) return false;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7fcd0)(device->context, 0x31);
    const uint32_t meta = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x002836d0)(target);
    const int32_t blocks = game_function<D1_GAME_ABI int32_t(const RenderTargetRegs*)>(0x00f82ba0)(target);
    auto alloc = game_function<D1_GAME_ABI uint32_t*(GfxContext*, uint32_t, int32_t)>(0x00f7feb0);
    uint32_t* zero = alloc(device->context, 4, 2);
    *zero = 0;
    game_function<D1_GAME_ABI void(GfxDevice*, uint64_t, uint32_t, const void*, uint32_t)>(0x007e1d10)(
        device, uint64_t(meta) << 8, uint32_t(blocks << 7) + 0x80, zero, 4);  // clear_by_compute
    uint32_t format = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00f82b00)(target);
    const uint32_t bits = game_function<D1_GAME_ABI uint32_t(uint32_t*)>(0x00f7d710)(&format);
    game_function<D1_GAME_ABI void(Color4, GfxDevice*, uint32_t, uint32_t)>(0x007e1b60)(color, device, bits, slot);
    GfxContext* w = device->context;
    auto* label = alloc(w, 4, 3);
    *label = 0;
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t*, uint32_t, uint32_t, uint32_t, uint32_t)>(
        0x00f80c90)(w, 4, 0, label, 1, 1, 0, 0);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t*, uint32_t, uint32_t, uint32_t)>(0x00f80e00)(w, label, 0xFFFFFFFF, 3, 1);
    return true;
}

D1_FAITHFUL(007e1ea0, fast_clear_target);

namespace {
// SceVideoOutFlipStatus, the fields this reads.
struct FlipStatus {
    uint64_t count, process_time, tsc;
    int64_t arg;
    uint64_t submit_tsc, reserved;
    int32_t gc_queue, flip_pending;
    int32_t current_buffer, reserved2;
};
static_assert(sizeof(FlipStatus) == 0x40);
int sample_index(int64_t n) { return int(int32_t(n)) % 8; }  // (C remainder of the low 32 bits, as the original)
}  // namespace

D1_GAME_ABI bool device_submit_queued(GfxDevice* device) {
    GfxGlobals* g = device->globals;
    if (g->threaded) {
        game_function<D1_GAME_ABI void(uint32_t, uint32_t)>(0x000f2c60)(g->lock, 0);
        g = device->globals;
    }
    FlipStatus fs;
    game_function<D1_GAME_ABI int(int32_t, FlipStatus*)>(0x012aba50)(g->video_out, &fs);  // sceVideoOutGetFlipStatus
    g = device->globals;
    if (fs.arg >= 0) {  // when the flip with this argument happened (the first time it is seen)
        const int start = sample_index(g->sample_count);
        bool found = false;
        int i = start;
        do {
            FlipSample& sm = g->samples[i];
            if (fs.arg == sm.arg && (found = true, sm.flip_tsc == 0)) {
                sm.flip_tsc = fs.tsc;
                sm.gc_queue = fs.gc_queue;
                sm.flip_pending = fs.flip_pending;
            }
            i = (i + 1) % 8;
        } while (i != start && !found);
    }
    g = device->globals;
    uint32_t tail = g->ring_tail;
    while (tail - g->ring_head > 0x80000000u) {
        CmdListRecord* r = g->ring[tail & 0x3F];
        g = device->globals;
        if (r->ready == 0) break;
        g->ring[tail & 0x3F] = nullptr;
        ++device->globals->ring_tail;
        // the GPU must have reached the list before the last flip's (no more than two frames queued)
        while (g = device->globals, int32_t(*image_global<uint32_t*>(0x026e4860) - g->prev_label) < 0)
            if (!game_function<D1_GAME_ABI bool()>(0x000fb860)()) game_function<D1_GAME_ABI int(uint32_t)>(0x012ab3b0)(300);
        int result;
        if (!r->final_close) {
            result = game_function<D1_GAME_ABI int(int32_t, void*, void*, void*, void*)>(0x00f84740)(
                r->submit_count, r->dcb_ranges, &r->dcb_range_count, r->dcb_ranges + 0x200, &r->ccb_range_count);
        } else {
            const uint64_t now = game_function<D1_GAME_ABI uint64_t()>(0x00068e80)();
            const int64_t n = __atomic_fetch_add(&g->sample_count, 1, __ATOMIC_SEQ_CST);
            const int64_t arg = __atomic_fetch_add(&g->flip_count, 1, __ATOMIC_SEQ_CST);
            FlipSample& sm = g->samples[sample_index(n)];
            sm = FlipSample{};
            sm.arg = arg + 1;
            sm.submit_tsc = now;
            g = device->globals;
            // the flip rate: every other vertical blank while frames take longer than 57 ms
            const int start = sample_index(g->sample_count);
            int i = start;
            do {
                const FlipSample& s2 = g->samples[i];
                if (s2.flip_tsc != 0) {
                    const int64_t a = s2.arg;
                    if (g->last_arg < a || (a < 1000 && g->last_arg > 1000000)) {
                        const uint64_t submitted = s2.submit_tsc;
                        const int64_t freq = game_function<D1_GAME_ABI int64_t()>(0x00068ea0)();
                        if (g->flip_rate == 0) g->flip_rate = 1;
                        else if (image_global<double>(0x0165fe38) < double(uint64_t(s2.flip_tsc - submitted)) / double(freq)) {
                            g->flip_rate = 0;
                            game_function<D1_GAME_ABI uint64_t()>(0x00068e80)();
                        }
                        g->last_flip_tsc = s2.flip_tsc;
                        g->last_arg = a;
                    }
                }
                i = (i + 1) % 8;
            } while (i != start);
            game_function<D1_GAME_ABI int(int32_t, int32_t)>(0x012aba60)(device->globals->video_out, g->flip_rate);  // sceVideoOutSetFlipRate
            result = game_function<D1_GAME_ABI int(int32_t, void*, void*, void*, void*, int32_t, int32_t, int32_t, int64_t)>(0x00f84750)(
                r->submit_count, r->dcb_ranges, &r->dcb_range_count, r->dcb_ranges + 0x200, &r->ccb_range_count,
                device->globals->video_out, device->globals->display_buffer, 1, arg + 1);
        }
        if (result != 0 && r->final_close) {
            // the flip was refused: submit the flip again on its own, from a fresh list on the record's context
            device->record = r;
            GfxContext* c = &device->contexts[r->context_index];
            device->context = c;
            r->submit_count = 0;
            const uint32_t size = game_function<D1_GAME_ABI uint32_t(void*)>(0x007efc00)(&image_global<uint8_t>(kOrdering));
            uint64_t dcb;
            std::memcpy(&dcb, r->dcb_ranges, 8);
            game_function<D1_GAME_ABI void(GfxContext*, uint64_t, uint32_t, int, int)>(0x00f7d2f0)(c, dcb, size, 0, 0);
            uint8_t* cb = reinterpret_cast<uint8_t*>(device->context);
            std::memcpy(cb + 0xC88, cb, 8);
            const uint64_t dcb_end = dcb + (size & ~3u);
            std::memcpy(cb + 0xCA0, &dcb_end, 8);
            uint64_t ccb;
            std::memcpy(&ccb, r->dcb_ranges + 0x200, 8);
            const uint32_t csize = game_function<D1_GAME_ABI uint32_t(void*)>(0x007efc00)(&image_global<uint8_t>(kOrdering));
            game_function<D1_GAME_ABI void(void*, uint64_t, uint32_t, int, int)>(0x00f7d2f0)(cb + 0x80, ccb, csize, 0, 0);
            cb = reinterpret_cast<uint8_t*>(device->context);
            std::memcpy(cb + 0xC98, cb + 0x80, 8);
            const uint64_t ccb_end = (size & ~3u) + ccb;
            std::memcpy(cb + 0xCB0, &ccb_end, 8);
            game_function<D1_GAME_ABI void(GfxContext*)>(0x00f8ede0)(device->context);
            uint8_t* ctx = reinterpret_cast<uint8_t*>(device->context);
            uint64_t cue;
            std::memcpy(&cue, ctx + 0x40, 8);
            if (cue) game_function<D1_GAME_ABI void(void*)>(0x00f84db0)(ctx + 0x40);
            game_function<D1_GAME_ABI void(void*)>(0x00f7e5e0)(ctx);
            const uint16_t z16 = 0;
            const uint32_t z32 = 0;
            std::memcpy(ctx + 0xC84, &z16, 2), std::memcpy(ctx + 0xC80, &z32, 4);
            const uint8_t* labels = image_global<uint8_t*>(kOrdering);
            uint32_t label;
            std::memcpy(&label, labels + uint64_t(uint32_t(r->order_slot)) * 8, 4);
            game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t*, uint32_t, uint32_t, uint32_t, uint32_t)>(0x00f80c90)(
                device->context, 4, 0, image_global<uint32_t*>(0x026e4860), 1, label, 0, 0);
            game_function<D1_GAME_ABI void(GfxContext*)>(0x00f81220)(device->context);
            game_function<D1_GAME_ABI void(CmdListRecord*, GfxContext*, int32_t, uint32_t, int32_t)>(0x007db810)(
                device->record, device->context, 4, 0xFFFFFFFF, 1);
            device->context->dcb_begin = device->context->dcb_cursor;
            device->context->ccb_begin = device->context->ccb_cursor;
            game_function<D1_GAME_ABI int(int32_t, void*, void*, void*, void*, int32_t, int32_t, int32_t, int64_t)>(0x00f84750)(
                r->submit_count, r->dcb_ranges, &r->dcb_range_count, r->dcb_ranges + 0x200, &r->ccb_range_count,
                device->globals->video_out, device->globals->display_buffer, 1, 0);
            device->record = nullptr;
            device->context = nullptr;
        }
        g = device->globals;
        tail = g->ring_tail;
    }
    if (g->threaded) game_function<D1_GAME_ABI void(uint32_t, uint32_t)>(0x000f2dc0)(g->lock, 0);
    return true;
}

D1_FAITHFUL(007dd060, device_submit_queued);

D1_GAME_ABI void wait_for_flip(GfxDevice* device) {
    if (device->flips_started == 0) return;
    uint8_t event[32];
    int32_t got;
    game_function<D1_GAME_ABI int32_t(void*, void*, int32_t, int32_t*, uint32_t*)>(0x012abaf0)(device->globals->flip_queue, event, 1,
                                                                                          &got, nullptr);  // sceKernelWaitEqueue
    for (;;) {
        alignas(8) uint8_t status[0x40];  // (SceVideoOutFlipStatus)
        game_function<D1_GAME_ABI int32_t(int32_t, void*)>(0x012aba50)(device->globals->video_out, status);
        int64_t arg;
        uint64_t tsc;
        int32_t queued, pending;
        std::memcpy(&tsc, status + 0x10, 8);
        std::memcpy(&arg, status + 0x18, 8);
        std::memcpy(&queued, status + 0x30, 4);
        std::memcpy(&pending, status + 0x34, 4);
        GfxGlobals* g = device->globals;
        // (the start slot: the C remainder of the count's low 32 bits by 8, adjusted by the 64-bit sign)
        const int32_t low = int32_t(g->sample_count);
        const int32_t adjust = int32_t(uint32_t(uint64_t(g->sample_count >> 63)) >> 29);
        const int start = low - int32_t((uint32_t(adjust) + uint32_t(low)) & 0xFFFFFFF8u);
        if (arg >= 0) {
            bool found = false;
            int i = start;
            do {
                FlipSample& sm = g->samples[i];
                if (arg == sm.arg && (found = true, sm.flip_tsc == 0)) {
                    sm.flip_tsc = tsc;
                    sm.gc_queue = queued;
                    sm.flip_pending = pending;
                }
                const int next = i + 1;
                i = next - int32_t((uint32_t(next) + (uint32_t(next >> 31) >> 29)) & 0xFFFFFFF8u);
            } while (i != start && !found);
        }
        if (queued < 3) break;
        game_function<D1_GAME_ABI int32_t(uint32_t)>(0x012ab3b0)(1);  // sceKernelUsleep
    }
}

D1_FAITHFUL(007e5450, wait_for_flip);

D1_GAME_ABI bool frame_submit_done(GfxDevice* device) {
    const uint32_t next = uint32_t(device->globals->display_buffer) + 1;
    device->globals->display_buffer = int32_t(next - (next / 3) * 3);
    if (device->flips_started == 0 && device->globals->display_buffer == 0) device->flips_started = 1;
    if (device->splash_pending != 0) {
        game_function<D1_GAME_ABI int32_t()>(0x012abb10)();  // sceSystemServiceHideSplashScreen
        device->splash_pending = 0;
    }
    device->globals->shown_buffer = device->globals->display_buffer;
    game_function<D1_GAME_ABI int32_t()>(0x00f84810)();  // sceGnmSubmitDone
    game_function<D1_GAME_ABI void()>(0x0092bae0)();
    return true;
}

D1_FAITHFUL(007e56c0, frame_submit_done);

D1_GAME_ABI bool gfx_shutdown(GfxDevice* device) {
    if (device->globals->video_out >= 0) {
        auto pending = game_function<D1_GAME_ABI int32_t(int32_t)>(0x012abae0);  // sceVideoOutIsFlipPending
        while (pending(device->globals->video_out) != 0) {
            uint8_t event[32];
            int32_t got;
            game_function<D1_GAME_ABI int32_t(void*, void*, int32_t, int32_t*, uint32_t*)>(0x012abaf0)(device->globals->flip_queue,
                                                                                                  event, 1, &got, nullptr);
        }
        game_function<D1_GAME_ABI int32_t(int32_t)>(0x012abb00)(device->globals->video_out);  // sceVideoOutClose
    }
    game_function<D1_GAME_ABI void(uint16_t)>(0x000b0850)(device->display_handle);
    __atomic_exchange_n(&device->state_14, 0u, __ATOMIC_SEQ_CST);
    __atomic_exchange_n(&device->state_10, 1u, __ATOMIC_SEQ_CST);
    return true;
}

D1_FAITHFUL(007e5330, gfx_shutdown);

namespace {
template <class T>
void put(void* base, uint32_t off, T v) { std::memcpy(static_cast<uint8_t*>(base) + off, &v, sizeof v); }
template <class T>
T get(const void* base, uint32_t off) { T v; std::memcpy(&v, static_cast<const uint8_t*>(base) + off, sizeof v); return v; }
// A built-in shader (00f8e910 parses the embedded blob): its header and code copied into memory of their own
// (000b49b0 / 000b4a60), the header pointing at the code. None when either allocation fails.
void* load_builtin_shader(uint64_t blob) {
    struct Parsed { const uint32_t* header; const void* code; uint32_t code_bytes; } p;
    game_function<D1_GAME_ABI void(Parsed*, const void*)>(0x00f8e910)(&p, &image_global<uint8_t>(blob));
    const uint32_t header_bytes = (uint32_t(reinterpret_cast<const uint8_t*>(p.header)[0x38]) * 2 + (p.header[0] >> 24) * 4 + 0x3F) & ~3u;
    auto* header = game_function<D1_GAME_ABI uint8_t*(uint64_t, uint32_t)>(0x000b49b0)(header_bytes, 0xE);
    if (header == nullptr) return nullptr;
    const uint32_t code_bytes = p.code_bytes;
    auto* code = game_function<D1_GAME_ABI uint8_t*(uint64_t, uint32_t)>(0x000b4a60)(code_bytes, 0xE);
    if (code == nullptr) return nullptr;
    std::memset(header, 0, header_bytes);
    std::memcpy(header, p.header, header_bytes);
    std::memset(code, 0, code_bytes);
    std::memcpy(code, p.code, p.code_bytes);
    put<uint32_t>(header, 8, uint32_t(uint64_t(code) >> 8));
    put<uint32_t>(header, 0xC, uint32_t(uint64_t(code) >> 40));
    return header;
}
}  // namespace

D1_GAME_ABI bool gfx_device_init(GfxDevice* device, GfxGlobals* globals) {
    image_global<GfxDevice*>(0x026e2e88) = device;
    device->display_width = 1920;
    device->display_height = 1080;
    device->globals = globals;
    put<uint32_t>(device, 0x28, 0);
    if (__atomic_load_n(&image_global<uint32_t>(0x026e2cdc), __ATOMIC_SEQ_CST) == 0) {  // (the ordering system, once)
        std::memset(&image_global<uint8_t>(0x026e2c08), 0, 0xD8);
        image_global<uint32_t>(0x026e2cb8) = 10;
        __atomic_exchange_n(&image_global<uint64_t>(0x026e2c08), 0ull, __ATOMIC_SEQ_CST);
        __atomic_exchange_n(&image_global<uint64_t>(0x026e2c10), 0ull, __ATOMIC_SEQ_CST);
        __atomic_exchange_n(&image_global<uint64_t>(0x026e2c18), 0ull, __ATOMIC_SEQ_CST);
        for (uint64_t a : {0x026e2c20ull, 0x026e2cd0ull, 0x026e2cd4ull, 0x026e2cd8ull})
            __atomic_exchange_n(&image_global<uint32_t>(a), 0u, __ATOMIC_SEQ_CST);
        __atomic_exchange_n(&image_global<uint32_t>(0x026e2cdc), 1u, __ATOMIC_SEQ_CST);
    }
    put<uint64_t>(device, 0x25AC, 0x100000003ull);
    const uint32_t depth_format = game_function<D1_GAME_ABI uint32_t(uint32_t)>(0x00f7d5a0)(3);
    const uint32_t ctx_kind = game_function<D1_GAME_ABI uint32_t()>(0x00f8a990)();
    void* ctx0_dcb = game_function<D1_GAME_ABI void*(uint64_t, uint32_t)>(0x000b48f0)(ctx_kind, 0xE);
    void* ctx1_dcb = game_function<D1_GAME_ABI void*(uint64_t, uint32_t)>(0x000b48f0)(ctx_kind, 0xE);
    GfxGlobals* g = device->globals;
    g->buffer_state[0] = g->buffer_state[1] = g->buffer_state[2] = 0;
    g->last_label = 0;
    g->prev_label = 0;
    GfxGlobals* locked = device->globals;
    locked->lock = game_function<D1_GAME_ABI uint32_t(const void*)>(0x000f2bb0)(&image_global<uint8_t>(0x01947f08));
    device->globals->ring_tail = 0;
    device->globals->ring_head = 0;
    device->globals->ring_count = 0;
    std::memset(device->globals->ring, 0, sizeof device->globals->ring);
    game_function<D1_GAME_ABI void()>(0x000f6550)();
    auto context_init = game_function<D1_GAME_ABI void(GfxContext*, void*, void*, uint32_t, uint64_t, uint64_t, uint64_t, uint32_t)>(0x00f8eba0);
    context_init(&device->contexts[0], ctx0_dcb, get<void*>(globals, 0x08), get<uint32_t>(globals, 0x18), 0, 0, 0, 0);
    context_init(&device->contexts[1], ctx1_dcb, get<void*>(globals, 0x10), get<uint32_t>(globals, 0x18), 0, 0, 0, 0);
    uint32_t color_format, depth_target_format;
    auto format = game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t, uint32_t)>(0x00f859b0);
    format(&color_format, 1, 0xF2E00A, 1);
    format(&depth_target_format, 4, depth_format, 1);
    const uint64_t height = device->display_height & 0xFFFF;
    const uint32_t width = device->display_width;
    alignas(8) uint8_t mode[8] = {};
    game_function<D1_GAME_ABI void(void*)>(0x007ed1c0)(mode);
    const uint64_t size = uint64_t(uint16_t(width)) | height << 16;
    game_function<D1_GAME_ABI void(GfxDevice*, uint64_t, uint64_t, uint64_t)>(0x008180f0)(
        device, uint64_t(get<uint32_t>(mode, 0)) | uint64_t(get<uint16_t>(mode, 4)) << 32, size, size);
    uint64_t buffers[3];
    for (int k = 0; k < 3; ++k) {  // (the display buffers' render targets and memory)
        RenderTargetRegs* rt = &device->display_targets[k];
        const uint32_t bytes = game_function<D1_GAME_ABI uint32_t(RenderTargetRegs*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                                                                  uint32_t, uint32_t, uint64_t, uint64_t)>(0x00f81f80)(
            rt, device->display_width, device->display_height, 1, 0xF2E00A, color_format, 0, 0, 0, 0);
        auto* memory = game_function<D1_GAME_ABI uint8_t*(uint64_t, uint32_t)>(0x000b4a60)(bytes, 0xE);
        buffers[k] = uint64_t(memory);
        std::memset(memory, 0xFF, bytes);
        game_function<D1_GAME_ABI void(RenderTargetRegs*, uint32_t)>(0x00c2e290)(rt, uint32_t(uint64_t(memory) >> 8));
        game_function<D1_GAME_ABI void(RenderTargetRegs*, uint32_t)>(0x00f82aa0)(rt, 0);
        game_function<D1_GAME_ABI void(RenderTargetRegs*, uint32_t)>(0x00417af0)(rt, 0);
    }
    device->globals->display_buffer = 0;
    device->flips_started = 0;
    device->globals->video_out = game_function<D1_GAME_ABI int32_t(int32_t, int32_t, int32_t, const void*)>(0x012aba90)(0xFF, 0, 0, nullptr);
    if (const int32_t vo = device->globals->video_out; vo < 0) {  // (sceVideoOutOpen failed)
        const char* message = &image_global<const char>(0x0165ff1a);
        if (auto report = image_global<void (*)(int, const char*, ...)>(0x01a231f0)) {
            report(0, message, vo);
        } else {
            game_function<D1_GAME_ABI void(const char*, ...)>(0x0005c750)(message, vo);
            *reinterpret_cast<volatile uint32_t*>(uintptr_t(1)) = 0x2A;  // (the console build's deliberate crash)
        }
    }
    game_function<D1_GAME_ABI int32_t(void**, const char*)>(0x012abaa0)(&device->globals->flip_queue, &image_global<const char>(0x0165ff59));
    game_function<D1_GAME_ABI int32_t(void*, uint64_t, void*)>(0x00f84780)(device->globals->flip_queue, 0x40, nullptr);
    game_function<D1_GAME_ABI int32_t(void*, int32_t, void*)>(0x012abab0)(device->globals->flip_queue, device->globals->video_out, nullptr);
    device->globals->shown_buffer = 0;
    put<uint32_t>(device->globals, 0x98, 3);
    put<uint32_t>(device->globals, 0xA8, 1);
    auto attribute = game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(0x012abac0);
    alignas(8) uint8_t first_attribute[40];  // (the original's, overwritten before anything reads it)
    attribute(first_attribute, 0x80000000u, 0, 0, device->display_width, device->display_height, device->display_width);
    game_function<D1_GAME_ABI int32_t(int32_t, int32_t)>(0x012aba60)(device->globals->video_out, 1);
    RenderTargetRegs* first = &device->display_targets[0];
    const uint32_t buffer_width = game_function<D1_GAME_ABI uint32_t(RenderTargetRegs*)>(0x00263ef0)(first);
    const uint32_t buffer_height = game_function<D1_GAME_ABI uint32_t(RenderTargetRegs*)>(0x00f82690)(first);
    const int32_t pitch_tiles = game_function<D1_GAME_ABI int32_t(RenderTargetRegs*)>(0x00f82ad0)(first);
    alignas(8) uint8_t buffer_attribute[40];
    attribute(buffer_attribute, 0x80000000u, 0, 0, buffer_width, buffer_height, uint32_t(pitch_tiles * 8 + 8));
    game_function<D1_GAME_ABI int32_t(int32_t, int32_t, const uint64_t*, int32_t, const void*)>(0x012abad0)(
        device->globals->video_out, 0, buffers, 3, buffer_attribute);
    auto* indices = game_function<D1_GAME_ABI uint16_t*(uint64_t, uint32_t)>(0x000b4a60)(0x20000, 0xE);
    device->globals->quad_indices = indices;
    for (uint32_t i = 0; i < 0x10000; ++i) const_cast<uint16_t*>(device->globals->quad_indices)[i] = uint16_t(i);
    device->display_handle = game_function<D1_GAME_ABI uint16_t(uint32_t, uint32_t, uint32_t, uint32_t, const char*)>(0x000b0730)(
        1, 0x94, 0xA0, 0xE, &image_global<const char>(0x0165ff69));
    for (float& c : device->clear_color) c = 0.0f;
    device->clear_depth = 1.0f;
    device->flag_24 = 1;
    device->clear_stencil = 0;
    put<uint64_t>(device, 0x2C, ~0ull);
    auto vs_wrapper = game_function<D1_GAME_ABI void*(const void*)>(0x007e4fd0);
    put<void*>(device->globals, 0x20, vs_wrapper(&image_global<uint8_t>(0x018e0fb8)));
    put<void*>(device->globals, 0x28, load_builtin_shader(0x018e10c4));
    put<void*>(device->globals, 0x30, load_builtin_shader(0x018e1248));
    put<void*>(device->globals, 0x38, load_builtin_shader(0x018e1410));
    put<void*>(device->globals, 0x40, load_builtin_shader(0x018e1614));
    put<void*>(device->globals, 0x48, vs_wrapper(&image_global<uint8_t>(0x018e185c)));
    put<void*>(device->globals, 0x50, load_builtin_shader(0x018e1968));
    put<void*>(device->globals, 0x60, load_builtin_shader(0x018e1aa4));
    put<void*>(device->globals, 0x58, load_builtin_shader(0x018e1be0));
    put<void*>(device->globals, 0x68, load_builtin_shader(0x018e1d1c));
    put<void*>(device->globals, 0x78, load_builtin_shader(0x018e21fc));
    put<void*>(device->globals, 0x70, load_builtin_shader(0x018e1fcc));
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007e5220)(device);
    __atomic_exchange_n(&device->state_10, 1u, __ATOMIC_SEQ_CST);
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007dc7b0)(device);
    return true;
}

D1_FAITHFUL(007e40a0, gfx_device_init);

D1_GAME_ABI bool device_frame_begin(GfxDevice* device) {
    FlipStatus fs;
    game_function<D1_GAME_ABI int(int32_t, FlipStatus*)>(0x012aba50)(device->globals->video_out, &fs);  // sceVideoOutGetFlipStatus
    GfxGlobals* g = device->globals;
    const int64_t n = g->sample_count;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (fs.arg >= 0) {  // the flip with this argument: its time, the first time it is seen
        const int start = sample_index(n);
        bool found = false;
        int i = start;
        do {
            FlipSample& sm = g->samples[i];
            if (fs.arg == sm.arg && (found = true, sm.flip_tsc == 0)) {
                sm.flip_tsc = fs.tsc;
                sm.gc_queue = fs.gc_queue;
                sm.flip_pending = fs.flip_pending;
            }
            i = (i + 1) % 8;
        } while (i != start && !found);
    }
    device->globals->next_record = 0;
    device->globals->ring_count = 0;
    device->globals->buffer_state[device->globals->display_buffer] = 0;
    device->globals->threaded = 0;
    device->globals->queued = 0;
    game_function<D1_GAME_ABI CmdListRecord*(GfxDevice*)>(0x007dcce0)(device);  // cmdlist_begin
    // device_frame_reset, inlined
    game_function<D1_GAME_ABI void(GfxContext*)>(0x00f8ede0)(device->context);
    GfxContext* c = device->context;
    auto* cb = reinterpret_cast<uint8_t*>(c);
    uint64_t ring;
    std::memcpy(&ring, cb + 0x40, 8);
    if (ring != 0) game_function<D1_GAME_ABI void(void*)>(0x00f84db0)(cb + 0x40);
    game_function<D1_GAME_ABI void(GfxContext*)>(0x00f7e5e0)(c);
    const uint16_t z16 = 0;
    const uint32_t z32 = 0;
    std::memcpy(cb + 0xC84, &z16, 2);
    std::memcpy(cb + 0xC80, &z32, 4);
    game_function<D1_GAME_ABI void(GfxDevice*, uint8_t)>(0x007dc270)(device, 1);  // reset_device_state
    return true;
}

D1_FAITHFUL(007dcb50, device_frame_begin);

D1_GAME_ABI bool present_prepare(GfxDevice* device, const uint16_t* resolution) {
    game_function<D1_GAME_ABI bool(GfxDevice*)>(0x007dcb50)(device);  // device_frame_begin
    game_function<D1_GAME_ABI void(GfxContext*, int32_t, int32_t)>(0x00f811c0)(device->context, device->globals->video_out,
                                                                              device->globals->display_buffer);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f7e740)(device->context, 0xFFFF);
    uint32_t reg[2];
    game_function<D1_GAME_ABI void(uint32_t*)>(0x00f81c70)(reg);
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f81c80)(reg, 0);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t)>(0x00f804f0)(device->context, reg[0]);
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t, uint32_t, uint32_t, uint32_t, float, float)>(0x007dfac0)(
        device, 0, 0, device->display_width, device->display_height, 0.0f, image_global<float>(0x0165fef0));  // set_viewport_scissor
    const auto* current = game_function<D1_GAME_ABI const uint16_t*(uint32_t)>(0x00818ec0)(1);
    if (resolution[0] != current[0] || resolution[1] != current[1]) {
        game_function<D1_GAME_ABI void()>(0x00818240)();
        uint32_t lo;
        std::memcpy(&lo, resolution, 4);
        game_function<D1_GAME_ABI void(uint64_t)>(0x00818250)(uint64_t(resolution[2]) << 32 | lo);
        game_function<D1_GAME_ABI void()>(0x00818300)();
    }
    game_function<D1_GAME_ABI void(const RenderTargetRegs*)>(0x00818e20)(&device->display_targets[device->globals->display_buffer]);
    game_function<D1_GAME_ABI void(GfxContext*, uint32_t, const RenderTargetRegs*)>(0x00f8f0e0)(
        device->context, 0, &device->display_targets[device->globals->display_buffer]);
    return true;
}

D1_FAITHFUL(007e5590, present_prepare);

}  // namespace d1::engine::gfx
