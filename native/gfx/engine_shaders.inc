// Engine shaders (resource type 9: vertex shader, 0x7D48C0; type 8: pixel shader, 0x7D4B90) as native
// shaders: the part of the Vulkan backend that the engine's shader resource callbacks drive
// (docs/native-port-plan.md, "Native backend", step 1). Compiled in nrender.cpp's translation unit
// (#include), after the GCN shader header's parser.
//
// At the engine's bind of a shader resource, the shader's description (its header, game data as the
// package stores it) and its program bytes (and a vertex shader's fetch program) are taken once and kept
// by the native shader; the engine object then carries the native shader's id where the console build
// kept the program's GPU address: the address's low word the id, its high word the mark (on the console
// the high word holds address bits 40 and up, which are 0). Draws name the shader by that id; nothing
// reads the object's header or the engine's memory after the bind.

struct NativeShader {
    uint32_t handle = UINT32_MAX;  // the engine's resource handle
    uint32_t gen = 0;              // bumped when the id goes to another shader
    GnmShader g;                   // its description; code and fetch point into the copies below
    std::vector<uint8_t> code, fetch;
};
constexpr uint32_t kEngineShaderMark = 0xD15A0000u;
constexpr uint32_t kMaxEngineShaders = 1u << 17;
std::unique_ptr<std::atomic<NativeShader*>[]> g_shaders = std::make_unique<std::atomic<NativeShader*>[]>(kMaxEngineShaders);
std::mutex g_shaders_m;
uint32_t g_shaders_next = 1;  // (id 0: none)
std::vector<uint32_t> g_shaders_free;
std::atomic<uint64_t> g_shaders_bound{0}, g_shaders_rejected{0};

// where the object keeps the program address: the vertex shader's Gnm header is at +0x14
constexpr size_t shader_address_field(bool vs) { return vs ? 0x1C : 0x08; }

// The native shader an engine shader object carries.
const NativeShader* engine_shader(const uint8_t* obj, bool vs) {
    if (!obj || uint64_t(obj) < 0x10000) return nullptr;
    const size_t at = shader_address_field(vs);
    if (rd32(obj + at + 4) != kEngineShaderMark) return nullptr;
    const uint32_t id = rd32(obj + at);
    return id && id < kMaxEngineShaders ? g_shaders[id].load(std::memory_order_acquire) : nullptr;
}
// Its identity for caches (id and generation; 0: not an engine shader).
uint64_t engine_shader_key(const uint8_t* obj, bool vs) {
    const NativeShader* s = engine_shader(obj, vs);
    if (!s) return 0;
    return uint64_t(s->gen) << 32 | rd32(obj + shader_address_field(vs)) | 1ull << 63;
}
// Ahead of time (package_scan): a shader read from a package file, described by the scanner's own copy of its
// header and program, translated before the engine loads it (game data converted ahead of time).
thread_local const uint8_t* t_ahead_obj = nullptr;
thread_local GnmShader t_ahead_desc;
// Its description (empty for an object that is no engine shader).
const GnmShader& engine_shader_desc(const uint8_t* obj, bool vs) {
    static const GnmShader none;
    if (obj && obj == t_ahead_obj) return t_ahead_desc;
    const NativeShader* s = engine_shader(obj, vs);
    return s ? s->g : none;
}

// A native shader for an engine shader object: its description from the object's header (vertex: at +0x14),
// its program and a vertex shader's fetch program copied from where the engine has them now; the object
// carries the id from here on. handle: the engine resource's (UINT32_MAX: built by the engine, never released).
void engine_shader_register(uint8_t* obj, uint32_t handle, bool vs, const uint8_t* code, uint32_t code_bytes,
                            const uint8_t* fetch, uint32_t fetch_bytes) {
    if (!obj || !code) { ++g_shaders_rejected; return; }
    auto* s = new NativeShader;
    s->handle = handle;
    s->g = parse_shader(obj, vs);  // (the header's address fields are not used)
    s->code.assign(code, code + code_bytes);
    if (fetch && fetch_bytes) s->fetch.assign(fetch, fetch + fetch_bytes);
    s->g.code = s->code.data(), s->g.code_size = code_bytes;
    s->g.fetch = s->fetch.empty() ? nullptr : s->fetch.data();
    s->g.fetch_size = uint32_t(s->fetch.size());
    uint32_t id;
    {
        std::lock_guard lk(g_shaders_m);
        if (!g_shaders_free.empty()) id = g_shaders_free.back(), g_shaders_free.pop_back();
        else if (g_shaders_next < kMaxEngineShaders) id = g_shaders_next++;
        else { delete s; ++g_shaders_rejected; return; }
        NativeShader* old = g_shaders[id].load(std::memory_order_relaxed);
        s->gen = old ? old->gen + 1 : 1;
        g_shaders[id].store(s, std::memory_order_release);
        // (an earlier description under this id stays allocated: a draw recorded before may still read it)
    }
    const size_t at = shader_address_field(vs);
    std::memcpy(obj + at, &id, 4);
    std::memcpy(obj + at + 4, &kEngineShaderMark, 4);
    ++g_shaders_bound;
}

// The engine bound a shader resource (handle) to the memory its program was loaded into (address).
void engine_shader_bind(uint8_t* obj, uint32_t handle, uint64_t address, bool vs) {
    if (!obj || address < 0x10000) { ++g_shaders_rejected; return; }
    const uint8_t* code = reinterpret_cast<const uint8_t*>(address);
    const uint8_t* fetch = nullptr;
    uint32_t fetch_size = 0;
    if (vs && rd32(obj + 0x10) != 2) {  // (0x7D48C0: the fetch program is at the object's +4 offset, unless kind 2)
        fetch = code + rd32(obj + 4);
        fetch_size = rd32(obj) & 0x7FFFFF;
        if (fetch_size) {
            const gcn::Program fp = gcn::decode(fetch, fetch_size);
            if (fp.ended && !fp.insts.empty()) fetch_size = fp.insts.back().pc + fp.insts.back().size;
        } else {
            fetch = nullptr;
        }
    }
    engine_shader_register(obj, handle, vs, code, parse_shader(obj, vs).code_size, fetch, fetch_size);
}

// The engine released a package's pool: its shaders' ids can go to other shaders.
void engine_shaders_released(uint32_t pool) {
    std::lock_guard lk(g_shaders_m);
    for (uint32_t id = 1; id < g_shaders_next; ++id) {
        NativeShader* s = g_shaders[id].load(std::memory_order_relaxed);
        if (!s || s->handle == UINT32_MAX) continue;
        const int32_t hi = int32_t(s->handle) >> 13;
        if (((uint32_t(hi) >> 18 | 0x3FF) & uint32_t(hi)) != pool) continue;
        s->handle = UINT32_MAX;
        g_shaders_free.push_back(id);
    }
}
