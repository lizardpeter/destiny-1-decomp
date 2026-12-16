// The engine's built-in shaders (include/engine/gfx/builtin_shaders.h). The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/builtin_shaders.h"

#include <cstring>

#include "engine/gfx/fetch_shader.h"

namespace d1::engine::gfx {

namespace {
auto engine_alloc() { return game_function<D1_GAME_ABI uint8_t*(uint64_t, uint32_t)>(0x000b49b0); }
auto gpu_alloc() { return game_function<D1_GAME_ABI uint8_t*(uint64_t, uint32_t)>(0x000b4a60); }
template <class T> void put(void* base, uint32_t off, T v) { std::memcpy(static_cast<uint8_t*>(base) + off, &v, sizeof v); }
}  // namespace

D1_GAME_ABI void shader_blob_parse(ShaderBlob* out, const uint8_t* blob) {
    uint32_t first, at;
    uint16_t extra;
    std::memcpy(&first, blob + 0x34, 4);
    std::memcpy(&extra, blob + 0x38, 2);
    std::memcpy(&at, blob + 0x3c, 4);
    out->header = reinterpret_cast<const uint32_t*>(blob + 0x34);
    out->code = blob + 0x34 + at;
    out->code_bytes = uint32_t(extra) * 0x10 + (first & 0x7FFFFF);
}
D1_FAITHFUL(00f8e910, shader_blob_parse);

D1_GAME_ABI void* builtin_vertex_shader(const uint8_t* blob) {
    ShaderBlob p;
    shader_blob_parse(&p, blob);
    const auto* h = reinterpret_cast<const uint8_t*>(p.header);
    const uint32_t header_bytes = ((uint32_t(h[0x24]) + h[3]) * 4 + 0x2B + uint32_t(h[0x25]) * 2) & ~3u;
    const uint32_t object_bytes = header_bytes + 0x18;
    uint8_t* object = engine_alloc()(object_bytes, 0xE);
    uint8_t* result = object;
    if (object != nullptr) {
        const uint32_t code_bytes = p.code_bytes;
        const uint32_t fetch_bytes = uint32_t(fetch_shader_size(p.header));
        const uint32_t code_room = (code_bytes + 3) & ~3u;
        uint8_t* memory = gpu_alloc()(code_room + fetch_bytes, 0xE);
        result = nullptr;
        if (memory != nullptr) {
            std::memset(object, 0, object_bytes);
            std::memcpy(object + 0x14, p.header, header_bytes);
            std::memset(memory, 0, code_room + fetch_bytes);
            std::memcpy(memory, p.code, code_bytes);
            uint8_t* fetch = nullptr;
            if (fetch_bytes == 0) {
                put<uint32_t>(object, 4, 0);
            } else {
                fetch = memory + code_room;
                fetch_shader_generate(reinterpret_cast<uint32_t*>(fetch), reinterpret_cast<uint32_t*>(object),
                                      reinterpret_cast<const uint32_t*>(object + 0x14), nullptr);
                put<uint32_t>(object, 4, code_room);
            }
            put<uint32_t>(object, 0x1C, uint32_t(uint64_t(memory) >> 8));
            put<uint32_t>(object, 0x20, uint32_t(uint64_t(memory) >> 40));
            put<uint64_t>(object, 8, uint64_t(fetch));
            result = object;
        }
        // (an object whose program memory could not be had is not freed: B0209)
    }
    return result;
}
D1_FAITHFUL(007e4fd0, builtin_vertex_shader);

D1_GAME_ABI void* builtin_pixel_shader(const uint8_t* blob) {
    ShaderBlob p;
    shader_blob_parse(&p, blob);
    const auto* h = reinterpret_cast<const uint8_t*>(p.header);
    const uint32_t header_bytes = (uint32_t(h[0x38]) * 2 + 0x3F + (p.header[0] >> 24) * 4) & ~3u;
    uint8_t* object = engine_alloc()(header_bytes, 0xE);
    uint8_t* result = object;
    if (object != nullptr) {
        const uint32_t code_bytes = p.code_bytes;
        uint8_t* memory = gpu_alloc()(code_bytes, 0xE);
        result = nullptr;
        if (memory != nullptr) {
            std::memset(object, 0, header_bytes);
            std::memcpy(object, p.header, header_bytes);
            std::memset(memory, 0, code_bytes);
            std::memcpy(memory, p.code, code_bytes);
            put<uint32_t>(object, 8, uint32_t(uint64_t(memory) >> 8));
            put<uint32_t>(object, 0xC, uint32_t(uint64_t(memory) >> 40));
            result = object;
        }
        // (B0209 as above)
    }
    return result;
}
D1_FAITHFUL(007e5120, builtin_pixel_shader);

D1_GAME_ABI void builtin_fullscreen_shaders(GfxDevice* device) {
    device->globals->fullscreen_vs = static_cast<const VsWrapper*>(
        game_function<D1_GAME_ABI void*(const uint8_t*)>(0x007e4fd0)(&image_global<uint8_t>(0x018deff0)));
    // (the pixel shader as builtin_pixel_shader builds it, inlined by the original)
    device->globals->fullscreen_ps = builtin_pixel_shader(&image_global<uint8_t>(0x018df228));
}
D1_FAITHFUL(007e5220, builtin_fullscreen_shaders);

}  // namespace d1::engine::gfx
