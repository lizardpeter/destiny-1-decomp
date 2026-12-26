#include "omaha/animation/world_bones.h"

using Remap = decltype(d1::omaha::world_bones)*;
constexpr uint32_t callback = 0x003197a0, dispatcher = 0x00354d20, slot = 0x108;
#include "bone_map_probe.h"
#include "bone_job_probe.h"

extern "C" bool world_jobs(Remap original, int count, int mode, unsigned samples, unsigned repeats, uint64_t* times) {
    return pose_jobs<Fixture, 1>(original, entry(false), entry(true), count, mode, samples, repeats, times);
}
