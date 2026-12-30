// What the game calls (../render_api.h), on the one renderer.
#include "renderer.h"

namespace d1::ng {

bool init(const Options& opt) {
    g = new Renderer;
    if (!g->init(opt)) {
        delete g;
        g = nullptr;
        return false;
    }
    return true;
}
bool active() { return g != nullptr; }
uint8_t* constant_memory(uint64_t size) { return g ? g->open_constant_memory(size) : nullptr; }
uint64_t record_serial() { return g ? g->submit_seq.load() : 0; }

uint32_t constant_alignment() {
    return g ? g->cb_alignment() : 256;
}

bool records_done(uint64_t serial) {
    return !g || serial < g->records_floor.load(std::memory_order_acquire);
}

// Time the queue thread waits for the renderer lock (statistics; read by the slow-frame report).
static std::unique_lock<std::mutex> queue_lock() {
    const uint64_t t = now_ns();
    std::unique_lock lk(g->m);
    g_queue_lock_wait_ns += now_ns() - t;
    return lk;
}

// A list's recording is big and there are some 30 lists a frame: finished ones are used again.
static std::mutex g_recordings_m;
static std::vector<Renderer::ListRecording*> g_recordings;

static void recording_free(Renderer::ListRecording* r) {
    r->reset();
    std::lock_guard lk(g_recordings_m);
    g_recordings.push_back(r);
}

ListRecording* recording_new() {
    if (!g) return nullptr;
    {
        std::lock_guard lk(g_recordings_m);
        if (!g_recordings.empty()) {
            auto* r = g_recordings.back();
            g_recordings.pop_back();
            return reinterpret_cast<ListRecording*>(r);
        }
    }
    return reinterpret_cast<ListRecording*>(new Renderer::ListRecording);
}

void recording_open(ListRecording* l) { if (g && l) g->recording_open(list_of(l)); }
void recording_sync(ListRecording* l, const uint32_t* refs, uint8_t mask) { if (g && l) g->recording_sync(list_of(l), refs, mask); }
void recording_targets(ListRecording* l, const uint32_t* c, uint32_t d) { if (g && l) g->recording_targets(list_of(l), c, d); }
void recording_bind(ListRecording* l, unsigned what, uint32_t slots) { if (l) Renderer::recording_bind(list_of(l), what, slots); }
void recording_clear(ListRecording* l, const Bound& d, uint32_t mask, const NativeClearValues& v) { if (g && l) g->recording_clear(list_of(l), d, mask, v); }
void recording_read_back(ListRecording* l, uint32_t src, uint64_t memory, uint32_t pitch) { if (g && l) g->recording_read_back(list_of(l), src, memory, pitch); }
void recording_copy(ListRecording* l, uint32_t src, uint32_t dst, const uint32_t* rect) { if (g && l) g->recording_copy(list_of(l), src, dst, rect); }
void recording_zpass(ListRecording* l, uint64_t dest) { if (g && l) g->recording_zpass(list_of(l), dest); }
void recording_predicate(ListRecording* l, uint64_t base, bool visible) { if (g && l) g->recording_predicate(list_of(l), base, visible); }

bool recording_end(ListRecording* l, uint32_t& handle) {
    if (!g || !l) return false;
    auto* r = reinterpret_cast<Renderer::ListRecording*>(l);
    const bool ok = g->recording_end(*r, handle);
    nb::camera_latch().recorded(l, ok ? handle : UINT32_MAX);
    recording_free(r);
    return ok;
}

void recording_abort(ListRecording* l) {
    if (!g || !l) return;
    auto* r = reinterpret_cast<Renderer::ListRecording*>(l);
    g->recording_abort(*r), nb::camera_latch().recorded(l, UINT32_MAX);
    recording_free(r);
}

void engine_texture_bind(void* obj, uint32_t handle, uint64_t address, bool repoint) {
    if (g) g->engine_texture_event(obj, handle, repoint ? Renderer::TexEvent::repoint : Renderer::TexEvent::bind, address, 0);
}

void engine_texture_write(const void* obj, const uint8_t* src, uint32_t stride, uint32_t row_bytes, uint32_t rows) {
    if (g) g->engine_texture_write(obj, src, stride, row_bytes, rows);
}

uint64_t texture_bytes(uint32_t format, uint32_t w, uint32_t h, uint32_t mips) {
    const auto fi = fmt::data_format(format & 63);
    if (fmt::vk_format(format & 63, format >> 8 & 15) == VK_FORMAT_UNDEFINED || !fi.bpp || !w || !h || !mips) return 0;
    uint64_t n = 0;
    for (uint32_t k = 0; k < mips; ++k)
        n += fi.block ? engine_texture_build_mip_bytes(fi.bpp / 8, w, h, k) : uint64_t(std::max(1u, w >> k)) * std::max(1u, h >> k) * (fi.bpp / 8);
    return n;
}
bool engine_texture_create(void* o, uint32_t h, uint32_t f, uint32_t w, uint32_t ht, uint32_t m) { return g && g->engine_texture_create(o, h, f, w, ht, m); }

void engine_texture_mips(void* obj, uint32_t handle, uint64_t low, uint64_t high) {
    if (g) g->engine_texture_event(obj, handle, Renderer::TexEvent::mips, low, high);
}
bool engine_texture_resident(const void* obj) { return g && g->engine_texture_resident(obj); }
void engine_textures_released(uint32_t pool, const void* made) { if (g) g->engine_textures_released(pool, made); }

void engine_texture_built(void* obj, uint32_t handle, const uint8_t* blocks, uint32_t first_level, uint32_t levels) {
    if (g) g->engine_texture_built(obj, handle, blocks, first_level, levels);
}

bool engine_texture_size(void* obj, uint32_t handle, uint32_t* width, uint32_t* height) {
    if (!g || !g->ntex_on) return false;
    std::unique_lock w(g->ntex_mu);
    uint32_t id;
    const auto* e = g->engine_texture_entry(obj, handle, false, id);
    if (!e) return false;
    *width = e->asset.full_width, *height = e->asset.full_height;
    return true;
}

void resolve_material(Bound& d, unsigned parts, uint32_t slots) {
    if (g) g->resolve_material(d, parts, slots);
}

uint64_t material_generation() {
    // (each counter only grows, so the sum changes whenever one of them does)
    return g ? g->ntex_gen.load(std::memory_order_acquire) + g->shader_mask_epoch.load(std::memory_order_acquire) +
                   g->nbuf_gen.load(std::memory_order_acquire)
             : 0;
}

void engine_shader_bound(void* obj, uint32_t handle, uint64_t address, bool vs) {
    engine_shader_bind(static_cast<uint8_t*>(obj), handle, address, vs);
    const auto* o = static_cast<const uint8_t*>(obj);
    if (const uint64_t key = engine_shader_key(o, vs); key && g)
        g->prefetch({vs, uint64_t(o), key});
}
void engine_shaders_pool_released(uint32_t pool) { engine_shaders_released(pool); }

void engine_shader_built(void* obj, bool vs, const void* code, uint32_t code_bytes, const void* fetch, uint32_t fetch_bytes) {
    engine_shader_register(static_cast<uint8_t*>(obj), UINT32_MAX, vs, static_cast<const uint8_t*>(code), code_bytes,
                           static_cast<const uint8_t*>(fetch), fetch_bytes);
    const auto* o = static_cast<const uint8_t*>(obj);
    const uint64_t key = engine_shader_key(o, vs);
    if (!key || !g) return;
    {  // (converted here, before anything is drawn: these are not in the packages)
        nb::ShaderLibrary::Writer out(g->shader_library);
        nb::convert_shader(g->shader_library, out, engine_shader_desc(o, vs), vs);
    }
    g->prefetch({vs, uint64_t(o), key});
}
bool engine_shader_carried(const void* obj, bool vs) { return engine_shader(static_cast<const uint8_t*>(obj), vs) != nullptr; }

void engine_buffers_released(uint32_t pool) {
    if (g) g->engine_buffers_released(pool);
}
void* dynamic_buffer_memory(uint64_t object, uint32_t& ref, uint64_t bytes) { return g ? g->dynamic_buffer_memory(object, ref, bytes) : nullptr; }
void buffer_free(uint32_t ref, uint64_t object) { if (g) g->buffer_free(ref, object); }

uint32_t engine_buffer_bind(uint32_t ref, uint64_t object, uint32_t handle, uint64_t base, uint64_t size) {
    return g ? g->engine_buffer_bind(ref, object, handle, base, size) : ref;
}

uint32_t display_record(uint32_t index, uint32_t w, uint32_t h) {
    if (!g) return nb::kNoFill;
    std::lock_guard lk(g->m);
    return g->display_record(index, w, h);
}

uint32_t target_filled(const NativeTargetFill& t) {
    if (!g || t.id >= nb::kRecords) return nb::kNoFill;
    std::lock_guard lk(g->m);
    return g->target_filled(t);
}

uint32_t target_view(const NativeTargetFill& t, NativeTargetSource source) {
    if (!g || t.id >= nb::kRecords) return nb::kNoFill;
    std::lock_guard lk(g->m);
    return g->target_view(t, source);
}
void sampler_loaded(void* descriptor) { if (g) g->samplers.load(descriptor); }

void target_written(uint32_t id, const uint8_t* rows, uint32_t pitch) { if (g && rows) g->target_written(id, rows, pitch); }
uint64_t texture_source_writes() { return g ? g->source_writes.exchange(0) : 0; }

void submit_recorded(uint32_t list) {
    if (!g) return;
    auto lk = queue_lock();
    g->submit_recorded(list);
}

void discard_recorded(uint32_t handle) {
    if (!g) return;
    std::lock_guard lk(g->m);
    g->discard_recorded(handle);
}

void flip(uint64_t addr, uint32_t w, uint32_t h, uint64_t frame, bool dump) {
    if (!g) return;
    std::lock_guard lk(g->m);
    ++g->st.frames;
    if (dump && addr) g->dump(addr, w, h, frame);  // (first: a frame drawn in the window's image is the window's once shown)
    else g->frame_first_submit = g->submit_seq.load();
    if (addr) g->present(addr);
    g->end_frame();
}
void set_display_gamma(float gamma) { g_display_gamma = gamma; }

uint64_t last_frame_serial() {
    if (!g) return 0;
    std::lock_guard lk(g->m);
    return g->serial_next - 1;
}

bool wait_frame_serial(uint64_t serial) {
    if (!g || !serial) return false;
    VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
    wi.semaphoreCount = 1, wi.pSemaphores = &g->timeline, wi.pValues = &serial;
    return vkWaitSemaphores(g->ctx.device, &wi, UINT64_MAX) == VK_SUCCESS;
}
struct ShaderConverter::Out { nb::ShaderLibrary::Writer w; };
ShaderConverter::ShaderConverter() : out_(g ? new Out{nb::ShaderLibrary::Writer(g->shader_library)} : nullptr) {}
ShaderConverter::~ShaderConverter() = default;

int ShaderConverter::convert(const uint8_t* obj, bool vs) {
    return out_ ? nb::convert_shader(g->shader_library, out_->w, parse_shader(obj, vs), vs) : -1;
}

void hold_shader_library() {
    if (g) g->shader_library.hold();
}
void shader_library_state(uint64_t& shaders, uint64_t& bytes) {
    shaders = g ? g->shader_library.size() : 0, bytes = g ? g->shader_library.file_bytes() : 0;
}

bool precompile_shaders(uint32_t part, std::atomic<uint32_t>& done) {
    return g && g->shader_library.read_chunk(part, [&](bool vs, const gcn::Result& r) { g->precompile_shader(vs, r), ++done; });
}
void save_precompiled() { if (g) g->save_precompiled(); }

}  // namespace d1::ng
