// The graphics layer's resource bind and re-point callbacks (include/engine/gfx/resource_callbacks.h).
//
// Each leaf resolves the tag handle inline (the tag table at *01a238a0, engine/tag/tag_handle.h) and writes
// the memory's address into the resource object, in the form the console's GPU reads (a T# base, a shader's
// program address words) or as the engine's own fields (a buffer's address and element count, through the
// buffer's setters). Calls to other functions, reconstructed or not, go through their original addresses.
#include "engine/gfx/resource_callbacks.h"

#include "engine/tag/tag_handle.h"

namespace d1::engine::gfx {

namespace {
uint8_t* object_of(uint32_t handle) { return const_cast<uint8_t*>(tag_data(int32_t(handle))); }
template <class T>
T& at(uint8_t* object, uint64_t offset) { return *reinterpret_cast<T*>(object + offset); }
using Leaf = D1_GAME_ABI bool(uint32_t, uint64_t);
bool leaf(uint64_t va, uint32_t handle, uint64_t address) { return game_function<Leaf>(va)(handle, address); }
// 007d59f0: an empty function the leaves call with the address (an assert compiled out).
void check_address(uint64_t address) { game_function<D1_GAME_ABI void(uint64_t)>(0x007d59f0)(address); }
}  // namespace

D1_GAME_ABI bool gfx_resource_bind(uint32_t type, uint32_t handle, uint64_t address) {
    switch (type) {
    case 1: case 2: case 3: return leaf(0x007d4d40, handle, address);
    case 4: return leaf(0x007d4c30, handle, address);
    case 6: return leaf(0x007d4cb0, handle, address);
    case 7: return leaf(0x007d4da0, handle, address);
    case 8: return leaf(0x007d4b90, handle, address);
    case 9: return leaf(0x007d48c0, handle, address);
    case 10: return leaf(0x007d4ab0, handle, address);
    case 11: case 14: return leaf(0x007d4970, handle, address);
    case 12: case 13: return leaf(0x007d49f0, handle, address);
    case 16: return leaf(0x00001f70, handle, address);
    case 18:
        game_function<D1_GAME_ABI void(uint8_t*, uint64_t)>(0x00073d50)(object_of(handle), address);
        return true;
    default: return false;
    }
}
D1_FAITHFUL(007d2e80, gfx_resource_bind);

// The re-point callback differs in the textures', buffers' and geometry shaders' leaves, and has no case 14.
D1_GAME_ABI bool gfx_resource_rebind(uint32_t type, uint32_t handle, uint64_t address) {
    switch (type) {
    case 1: case 2: case 3: return leaf(0x007d4840, handle, address);
    case 4: return leaf(0x007d4720, handle, address);
    case 6: return leaf(0x007d47b0, handle, address);
    case 7: return leaf(0x007d4da0, handle, address);
    case 8: return leaf(0x007d4b90, handle, address);
    case 9: return leaf(0x007d48c0, handle, address);
    case 10: return leaf(0x007d4aa0, handle, address);
    case 11: return leaf(0x007d4970, handle, address);
    case 12: case 13: return leaf(0x007d49f0, handle, address);
    case 16: return leaf(0x00001f70, handle, address);
    case 18:
        game_function<D1_GAME_ABI void(uint8_t*, uint64_t)>(0x00073d50)(object_of(handle), address);
        return true;
    default: return false;
    }
}
D1_FAITHFUL(007d3160, gfx_resource_rebind);

// Textures: the T#'s base address (007d61a0). The first bind checks neither the handle, the object nor the
// address (B0220).
D1_GAME_ABI bool texture_bind(uint32_t handle, uint64_t address) {
    game_function<D1_GAME_ABI void(uint8_t*, uint64_t)>(0x007d61a0)(object_of(handle), address);
    return true;
}
D1_FAITHFUL(007d4d40, texture_bind);

D1_GAME_ABI bool texture_rebind(uint32_t handle, uint64_t address) {
    uint8_t* t = object_of(handle);
    if (t == nullptr || address == 0) return false;
    check_address(address);
    game_function<D1_GAME_ABI void(uint8_t*, uint64_t)>(0x007d61a0)(t, address);
    return true;
}
D1_FAITHFUL(007d4840, texture_rebind);

// Vertex buffers: the address (007d64a0), then the vertex count, bytes / stride (00162b80; the remainder
// is left in the third argument register; a stride of 0 faults, B0221).
D1_GAME_ABI bool vertex_buffer_bind(uint32_t handle, uint64_t address) {
    if (handle == 0xFFFFFFFF || address == 0) return false;
    uint8_t* vb = object_of(handle);
    game_function<D1_GAME_ABI void(uint8_t*, uint64_t)>(0x007d64a0)(vb, address);
    const uint32_t bytes = at<uint32_t>(vb, 0), stride = at<uint32_t>(vb, 4);
    game_function<D1_GAME_ABI void(uint8_t*, uint32_t, uint64_t)>(0x00162b80)(vb, bytes / stride, bytes % stride);
    return true;
}
D1_FAITHFUL(007d4c30, vertex_buffer_bind);

D1_GAME_ABI bool vertex_buffer_rebind(uint32_t handle, uint64_t address) {
    if (handle == 0xFFFFFFFF || address == 0) return false;
    uint8_t* vb = object_of(handle);
    check_address(address);
    game_function<D1_GAME_ABI void(uint8_t*, uint64_t)>(0x007d64a0)(vb, address);
    return true;
}
D1_FAITHFUL(007d4720, vertex_buffer_rebind);

// Index buffers: the first bind sets the count (bytes at +8 / the index width, signed), address and width
// (007d27d0); a re-point the address (000781e0).
D1_GAME_ABI bool index_buffer_bind(uint32_t handle, uint64_t address) {
    if (handle == 0xFFFFFFFF || address == 0) return false;
    uint8_t* ib = object_of(handle);
    const int64_t bytes = at<int64_t>(ib, 8);
    const uint32_t width = (ib[1] & 1u) * 2 + 2;
    game_function<D1_GAME_ABI void(uint8_t*, uint32_t, uint64_t, uint32_t)>(0x007d27d0)(
        ib, uint32_t(bytes / int64_t(width)), address, width);
    return true;
}
D1_FAITHFUL(007d4cb0, index_buffer_bind);

D1_GAME_ABI bool index_buffer_rebind(uint32_t handle, uint64_t address) {
    if (handle == 0xFFFFFFFF || address == 0) return false;
    uint8_t* ib = object_of(handle);
    check_address(address);
    game_function<D1_GAME_ABI void(uint8_t*, uint64_t)>(0x000781e0)(ib, address);
    return true;
}
D1_FAITHFUL(007d47b0, index_buffer_rebind);

// A buffer (type 7): its V# (00f7d050).
D1_GAME_ABI bool buffer_bind(uint32_t handle, uint64_t address) {
    uint8_t* b = object_of(handle);
    if (b == nullptr || address == 0) return false;
    game_function<D1_GAME_ABI void(uint8_t*, uint64_t)>(0x00f7d050)(b, address);
    return true;
}
D1_FAITHFUL(007d4da0, buffer_bind);

// Shaders: the program's address words (address >> 8 and >> 40) in the shader's header.
D1_GAME_ABI bool pixel_shader_bind(uint32_t handle, uint64_t address) {
    uint8_t* s = object_of(handle);
    if (s == nullptr || address == 0) return false;
    at<uint32_t>(s, 0x0C) = 0xFFFFFFFF;
    check_address(address);
    at<uint32_t>(s, 0x08) = uint32_t(address >> 8);
    at<uint32_t>(s, 0x0C) = uint32_t(address >> 40);
    return true;
}
D1_FAITHFUL(007d4b90, pixel_shader_bind);

// A vertex shader also keeps the address of what follows the program (+4 bytes on), unless its kind (+0x10)
// is 2.
D1_GAME_ABI bool vertex_shader_bind(uint32_t handle, uint64_t address) {
    uint8_t* s = object_of(handle);
    if (s == nullptr || address == 0) return false;
    at<uint32_t>(s, 0x20) = 0xFFFFFFFF;
    check_address(address);
    at<uint32_t>(s, 0x1C) = uint32_t(address >> 8);
    at<uint32_t>(s, 0x20) = uint32_t(address >> 40);
    at<uint64_t>(s, 0x08) = at<int32_t>(s, 0x10) == 2 ? 0 : address + at<uint32_t>(s, 4);
    return true;
}
D1_FAITHFUL(007d48c0, vertex_shader_bind);

// A geometry shader: two programs, the second at the first's address plus its header's variable part
// (counted by the header's byte 3), rounded down to 256 bytes.
D1_GAME_ABI bool geometry_shader_bind(uint32_t handle, uint64_t address) {
    uint8_t* s = object_of(handle);
    if (s == nullptr || address == 0) return false;
    const uint32_t n = at<uint32_t>(s, 0) >> 24;
    const uint32_t b5d = s[n * 4 + 0x5D], b5c = s[n * 4 + 0x5C], b3b = s[n * 4 + 0x3B];
    at<uint32_t>(s, 0x0C) = 0xFFFFFFFF;
    at<uint32_t>(s, uint64_t(s[3]) * 4 + 0x44) = 0xFFFFFFFF;
    const uint32_t meta = (((b3b + b5c) << 2) + b5d * 2 + 0x2B) & 0xFFFFFFFCu;
    at<uint32_t>(s, 0x08) = uint32_t(address >> 8);
    at<uint32_t>(s, 0x0C) = uint32_t(address >> 40);
    const uint64_t second = address + uint64_t((meta + n * 4 + 0x137) & 0xFFFFFF00u);
    const uint64_t k = s[3];
    at<uint32_t>(s, k * 4 + 0x40) = uint32_t(second >> 8);
    at<uint32_t>(s, k * 4 + 0x44) = uint32_t(second >> 40);
    return true;
}
D1_FAITHFUL(007d4ab0, geometry_shader_bind);

D1_GAME_ABI bool geometry_shader_rebind(uint32_t handle, uint64_t address) { return leaf(0x007d4ab0, handle, address); }
D1_FAITHFUL(007d4aa0, geometry_shader_rebind);

D1_GAME_ABI bool shader_bind_11(uint32_t handle, uint64_t address) {
    uint8_t* s = object_of(handle);
    if (s == nullptr || address == 0) return false;
    at<uint32_t>(s, 0x18) = uint32_t(address >> 8);
    at<uint32_t>(s, 0x1C) = uint32_t(address >> 40);
    at<uint64_t>(s, 0x08) = uint64_t(at<uint32_t>(s, 4)) + address;
    return true;
}
D1_FAITHFUL(007d4970, shader_bind_11);

D1_GAME_ABI bool shader_bind_12(uint32_t handle, uint64_t address) {
    uint8_t* s = object_of(handle);
    if (s == nullptr || address == 0) return false;
    at<uint32_t>(s, 0x08) = uint32_t(address >> 8);
    at<uint32_t>(s, 0x0C) = uint32_t(address >> 40);
    return true;
}
D1_FAITHFUL(007d49f0, shader_bind_12);

D1_GAME_ABI void gfx_resource_release(uint32_t type, uint32_t handle) {
    if (handle == 0xFFFFFFFF) return;
    if (type >= 1 && type <= 3) game_function<D1_GAME_ABI void(uint32_t)>(0x007d43e0)(handle);
    else if (type >= 4 && type <= 16) game_function<D1_GAME_ABI void(uint32_t)>(0x007d2a10)(handle);
}
D1_FAITHFUL(007d2fe0, gfx_resource_release);

// A streamed texture (+0x34) with every mip bound drops to its low chain: the mips again from the T#'s current
// base (00057e60, in 256-byte units).
D1_GAME_ABI void texture_release(uint32_t handle) {
    uint8_t* t = object_of(handle);
    if (t[0x34] == 0) return;
    const uint8_t bound = t[0x31];
    if (bound != uint8_t(game_function<D1_GAME_ABI uint32_t(uint8_t*)>(0x00f84640)(t) + 1)) return;
    const uint32_t base = game_function<D1_GAME_ABI uint32_t(uint8_t*)>(0x00057e60)(t);
    game_function<D1_GAME_ABI void(uint32_t, uint64_t, uint64_t)>(0x007d4480)(handle, uint64_t(base) << 8, 0);
}
D1_FAITHFUL(007d43e0, texture_release);

// The T# is built again (00f83530 for 2D and cubes, kind +0x40 2; 00f83ab0 for volumes, kind 3) from the
// texture's size (+0x28 width, +0x2a height, +0x2c depth) and mips (+0x31): all of them at high, or the low
// chain at low (one mip fewer, each side halved but at least 1, rounded up to 4 when +0x35 is set).
D1_GAME_ABI void gfx_texture_set_resident_mips(uint32_t handle, uint64_t low, uint64_t high) {
    uint8_t* t = object_of(handle);
    if (t == nullptr) return;
    using Get = D1_GAME_ABI uint32_t(uint8_t*);
    game_function<D1_GAME_ABI void(uint8_t*)>(0x00f82e30)(t);
    game_function<D1_GAME_ABI void(uint8_t*)>(0x00f841f0)(t);
    game_function<D1_GAME_ABI void(uint8_t*)>(0x00f841d0)(t);
    const uint32_t a = game_function<Get>(0x00f846b0)(t), b = game_function<Get>(0x00f84620)(t), c = game_function<Get>(0x00f84690)(t);
    const uint32_t w = at<uint16_t>(t, 0x28), d = at<uint16_t>(t, 0x2c), h = at<uint16_t>(t, 0x2a), kind = at<uint32_t>(t, 0x40);
    auto build_2d = game_function<D1_GAME_ABI void(uint8_t*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(0x00f83530);
    auto build_3d = game_function<D1_GAME_ABI void(uint8_t*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(0x00f83ab0);
    uint64_t base;
    if (high != 0) {
        const uint32_t levels = t[0x31];
        if (kind == 2) build_2d(t, w, h, 1, levels, a, b, 0, 1);
        else if (kind == 3) build_3d(t, w, h, d, levels, a, b);
        else build_2d(t, w, h, 1, levels, a, b, c, 0);
        base = high;
    } else {
        uint32_t h2 = h >> 1, w2 = w >> 1;
        if (w <= 3) w2 = 1;
        if (h2 <= 1) h2 = 1;
        if (t[0x35] != 0) h2 = (h2 + 3) & 0xFFFC, w2 = (w2 + 3) & 0xFFFC;
        const uint32_t levels = uint32_t(t[0x31]) - 1;
        h2 &= 0xFFFF, w2 &= 0xFFFF;
        if (kind == 2) build_2d(t, w2, h2, 1, levels, a, b, 0, 1);
        else if (kind == 3) build_3d(t, w2, h2, d > 3 ? d >> 1 : 1, levels, a, b);
        else build_2d(t, w2, h2, 1, levels, a, b, c, 0);
        base = low;
    }
    game_function<D1_GAME_ABI void(uint8_t*, uint32_t)>(0x00f841b0)(t, uint32_t(base >> 8));
}
D1_FAITHFUL(007d4480, gfx_texture_set_resident_mips);

D1_GAME_ABI bool texture_resident(uint32_t handle) {
    uint8_t* t = object_of(handle);
    const uint8_t bound = t[0x31];
    return bound == uint8_t(game_function<D1_GAME_ABI uint32_t(uint8_t*)>(0x00f84640)(t) + 1);
}
D1_FAITHFUL(007d5520, texture_resident);

D1_GAME_ABI void resource_flags(uint32_t flags, uint32_t* a, uint32_t* b) {
    const uint32_t v = ((flags >> 1) & 1) ^ 1;
    *a = v;
    *b = v;
}
D1_FAITHFUL(007d55c0, resource_flags);

}  // namespace d1::engine::gfx
