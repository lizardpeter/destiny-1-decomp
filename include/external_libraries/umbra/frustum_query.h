// Umbra (the occlusion culling library the game's visibility is made with): the query that tests every object of a scene
// against the camera's planes, without occlusion. Layouts as far as the query goes; the names are made up
// (records/names.tsv), Umbra has no strings for them in this build.
#pragma once
#include <immintrin.h>

#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace umbra {

constexpr int32_t kMostPlanes = 22;  // the 6 of the camera and 16 of the caller's

// A camera made ready for a query (00f57de0): its planes, and which corner of a box is farthest along each.
struct alignas(16) CullCamera {
    float to_clip[4][4];                  // +0x000
    float clip_columns[4][4];              // +0x040 (an identity until 00f57de0)
    float planes[kMostPlanes][4];         // +0x080
    float test_planes[kMostPlanes][4];    // +0x1e0 the same again, what the tests read
    uint32_t farther[kMostPlanes][4];     // +0x340 per component all ones where the plane is above 0: the box's maximum
    float eye[3];                         // +0x4a0
    int32_t plane_count;                  // +0x4ac
    uint8_t unknown_4b0[0x10];
    float expansion[4];                   // +0x4c0 padding for occlusion tests
    uint8_t unknown_4d0[4];
    int32_t order[kMostPlanes];           // +0x4d4 the planes in the order they are tested
    uint8_t unknown_52c[4];
    float bounds_min[4];                  // +0x530 of what the camera sees (or everything)
    float bounds_max[4];                  // +0x540
    uint8_t unknown_550[0x20];
    int32_t clip_bounds[4];
    uint8_t unknown_580[0x10];
};
static_assert(sizeof(CullCamera) == 0x590);
static_assert(offsetof(CullCamera, planes) == 0x80);
static_assert(offsetof(CullCamera, test_planes) == 0x1e0);
static_assert(offsetof(CullCamera, farther) == 0x340);
static_assert(offsetof(CullCamera, plane_count) == 0x4ac);
static_assert(offsetof(CullCamera, order) == 0x4d4);
static_assert(offsetof(CullCamera, bounds_min) == 0x530);
static_assert(offsetof(CullCamera, clip_bounds) == 0x570);

struct ObjectBox { float min[3], max[3]; };
// What a point's distance to an object is measured to, and the squared distances the object is drawn between.
struct ObjectRange { float min[3], near_squared, max[3], far_squared; };
static_assert(sizeof(ObjectBox) == 0x18 && sizeof(ObjectRange) == 0x20);

// A scene's precomputed data; offsets from its start, 0 for none.
struct Tome {
    uint8_t unknown_00[0x40];
    int32_t object_count;    // +0x40
    uint32_t boxes_at;       // +0x44 ObjectBox
    uint32_t ranges_at;      // +0x48 ObjectRange
};
static_assert(offsetof(Tome, ranges_at) == 0x48);
struct Query { const Tome* tome; };

struct ObjectList {
    int32_t* objects;
    int32_t capacity;  // +0x8
    int32_t count;     // +0xc goes on past the capacity, which the query then reports
};
struct DistanceParameters {
    float point[3];
    float scale;        // +0x0c of the distances, up to 1; none if not above 0
    uint8_t has_point;  // +0x10 else the camera's
};
static_assert(offsetof(DistanceParameters, has_point) == 0x10);

// A query while it runs (00f55650 to 00f55780), and where its results go (00f53da0 to 00f54310).
struct alignas(16) QueryScope {
    const Query* query;
    uint8_t unknown_08[0x2c];
    uint32_t error;  // +0x34
    uint8_t unknown_38[0x38];
};
struct alignas(16) QueryOutput {
    QueryScope* scope;
    ObjectList* visible;   // +0x08
    void* unknown_10;
    const uint32_t* skip;  // +0x18 a bit per object that isn't to be tested
    uint8_t unknown_20[0x20];
};
static_assert(sizeof(QueryScope) == 0x70 && offsetof(QueryScope, error) == 0x34);
static_assert(sizeof(QueryOutput) == 0x40 && offsetof(QueryOutput, skip) == 0x18);

// The objects of a query and what they are tested with.
struct ObjectTests {
    const CullCamera* camera;
    const ObjectBox* boxes;
    const ObjectRange* ranges;  // null: none has any, and `far_squared` is every object's, around the origin
    float far_squared;
    int32_t count;
    const uint32_t* skip;
    float point[3];
    float scale;
};

// 01220cc0: whether a box (w 1 in both corners) isn't wholly outside of a plane or of the camera's bounds.
D1_GAME_ABI bool box_visible(const CullCamera* camera, __m128 box_min, __m128 box_max);
// 00f52c30: the objects in view and in their range of distance, in order. Returns 0 or an error.
D1_GAME_ABI uint32_t query_frustum(float distance, const Query* query, uint32_t flags, const void* visibility, const void* camera,
                                   const DistanceParameters* parameters, int32_t part, int32_t parts);
// The same with `test` for its loop over the objects.
uint32_t query_frustum_with(float distance, const Query* query, uint32_t flags, const void* visibility, const void* camera,
                            const DistanceParameters* parameters, int32_t part, int32_t parts,
                            void (*test)(const ObjectTests& tests, ObjectList* visible));
// The original's loop: an object at a time.
void test_objects(const ObjectTests& tests, ObjectList* visible);

}  // namespace umbra
