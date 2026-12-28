// Drawing a mesh. Names and layouts are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "engine/gfx/shader_constants.h"

namespace d1::engine::gfx {

// One mesh for one pass: parts that share vertex buffers and materials, each drawn once per instance.
struct MeshPart {
    uint16_t instances;    // +0x00
    uint16_t flags;        // +0x02 the first of its instances' flags (one byte each)
    uint16_t material;     // +0x04 in MeshParts::materials
    uint16_t layout;       // +0x06 a number for the material's vertex layout: the same, nothing to bind again
    uint16_t stream;       // +0x08 in MeshParts::streams
    uint16_t transform;    // +0x0a the first of its instances' matrices
    uint16_t material_lod; // +0x0c and +0x0e: passed to the draw, which doesn't read them
    uint16_t unknown_0e;
    int32_t extra;         // +0x10 where its part of the object's own stream begins (its size; INT32_MIN: it reads none)
    int32_t extra_stride;  // +0x14 and how far each instance goes on in it
};
static_assert(sizeof(MeshPart) == 0x18);
struct MeshMaterial {
    int8_t layout;   // +0x0 the vertex layout (0082e420)
    uint8_t unknown_1[3];
    int32_t shaders; // +0x4 the technique's tag; -1: not drawn
};
struct MeshStream {
    int32_t vertices[2]; // +0x00 vertex buffers (tags; the second may be -1)
    int32_t indices;     // +0x08
    uint8_t unknown_0c[2];
    uint8_t kind;        // +0x0e
    uint8_t unknown_0f;
    uint32_t first, count; // +0x10 of its indices
};
static_assert(sizeof(MeshMaterial) == 8 && sizeof(MeshStream) == 0x18);
struct MeshParts {
    uint8_t unknown_00[8];
    TagArray materials;  // +0x08
    TagArray streams;    // +0x18
    TagArray parts;      // +0x28
};
static_assert(offsetof(MeshParts, parts) == 0x28);
struct Mesh {
    uint8_t unknown_00[8];
    int32_t flag_count;  // +0x08 bytes of flags its instances have
    uint8_t unknown_0c[4];
    TagArray bounds;     // +0x10 its instances' spheres, four to an entry (engine/gfx/instance_flags.h)
    uint8_t unknown_20[4];
    int32_t transforms;  // +0x24 their matrices (a tag)
    uint8_t unknown_28[8];
    struct Pass {
        int8_t pass;
        uint8_t unknown_1[7];
        TagArray parts;  // tags of MeshParts
    } pass[5];           // +0x30
    int64_t extra;       // +0xa8 not 0: its objects may have a vertex stream of their own
};
static_assert(offsetof(Mesh, bounds) == 0x10);
static_assert(offsetof(Mesh, transforms) == 0x24);
static_assert(offsetof(Mesh, pass) == 0x30);
static_assert(offsetof(Mesh, extra) == 0xa8);

// 00845f10: a mesh's parts for one pass, as its instances' flags say (flags: copied, changed by what is seen). 0.
D1_GAME_ABI uint64_t mesh_draw(const Mesh* mesh, RenderContext* context, uint64_t unused, const uint8_t* flags, uint32_t pass,
                               const void* state, const void* visible, const uint8_t* renderer, uint32_t object, uint8_t occlusion);

}  // namespace d1::engine::gfx
