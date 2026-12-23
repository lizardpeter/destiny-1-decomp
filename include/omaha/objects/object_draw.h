// What drawing takes from the world's objects. Once per frame, when the simulation is done with it, the feature renderers
// copy ("extract") what they need of every visible object: a rigid object's matrix with object_matrix (002dde50); a
// skinned one's root and bones through its animated component's functions (00354ef0, 00354d60), into a record from
// skinned_extract_make (00893df0; its caller is the extraction, 008961e0). Bones are relative to the root.
// On the PC (P0137) these give the place between the last two ticks.
// Names and the file path are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::omaha {

// A place in the world, or relative to another one.
struct alignas(16) Transform {
    float rotation[4];  // a quaternion, w last
    float position[3];
    float scale;
};
static_assert(sizeof(Transform) == 0x20);

struct SkinnedExtract {
    uint8_t unknown_00[0x18];
    int32_t bones;              // +0x18
    uint32_t unknown_1c;
    Transform* bone;            // +0x20
    uint8_t unknown_28[8];
    Transform root;             // +0x30
    uint8_t unknown_50[0x20];
    void* unknown_70;           // +0x70 0x50 more bytes, when asked for
    uint8_t unknown_78[8];
};
static_assert(offsetof(SkinnedExtract, bone) == 0x20 && offsetof(SkinnedExtract, root) == 0x30);
static_assert(offsetof(SkinnedExtract, unknown_70) == 0x70 && sizeof(SkinnedExtract) == 0x80);

struct RenderObject {
    uint32_t handle;            // +0x00
    uint32_t object;            // +0x04 the object it draws
    uint8_t unknown_08[0x60];
    int32_t skinned_index;      // +0x68 its place in the frame's list of records
};
static_assert(offsetof(RenderObject, skinned_index) == 0x68);

// A component and the functions of its type.
struct ComponentRef {
    const uint8_t* type;
    uint8_t* self;
};
// Bones next to each other in one of the component's lists.
struct BoneRange {
    uint8_t list;
    uint8_t first;              // (counted over all lists)
    uint8_t count;
    uint8_t flags;
};
constexpr uint8_t kInFirstPerson = 1;  // which: seen from inside, placed on the view (each frame)

// 002dde50: the object's place as a matrix (rows: the three axes, then the position).
D1_GAME_ABI float* object_matrix(float* out, uint32_t object);
// 00354ef0, 00354d60: the component's root; some of its bones (false: it has none there).
D1_GAME_ABI void component_root(const ComponentRef* component, uint8_t which, Transform* out);
D1_GAME_ABI bool component_bones(const ComponentRef* component, const BoneRange* range, uint8_t which, Transform* out);
// 00893df0: a skinned object's record for the frame, all zero, from the frame's memory.
D1_GAME_ABI SkinnedExtract* skinned_extract_make(const RenderObject* object, void* memory, uint8_t* frame, bool more);
// The same; check: null when the frame's memory is full, instead of writing to null.
SkinnedExtract* skinned_extract_make_with(const RenderObject* object, void* memory, uint8_t* frame, bool more, bool check);

// The place of an object now (002ddbe0), and a place as a matrix.
void object_place(Transform* out, uint32_t object);
void transform_matrix(float* out, const Transform& place);

}  // namespace d1::omaha
