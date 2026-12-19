#pragma once
// The executable's malloc replacement (00002450..00002670): the SDK's user-malloc hooks. The eboot's
// libc parameters (proc param +0x38 -> 019ee3d0) point at a replacement table (019ee448: size 0x70,
// version 1, then init, finalize, malloc, free, calloc, realloc, memalign, reallocalign, posix_memalign,
// malloc_stats, malloc_stats_fast, malloc_usable_size), which Sony's libc copies into its own allocator
// table at start (libc.prx 0x620): from then on every malloc, free, new and delete in libc.prx and its
// exports reaches these. On the console they run one mspace ("User Malloc") over 64 MiB of direct memory.
// The names follow the SDK's malloc-replacement convention; they are not in the binary (records/names.tsv).
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// The console's heap: the direct memory's physical offset and the mspace made over its mapping.
constexpr uint64_t kUserMallocPhysical = 0x01a21610;  // int64_t
constexpr uint64_t kUserMallocSpace = 0x01a21618;     // void* (0: none)
constexpr uint64_t kUserMallocBytes = 0x4000000;      // 64 MiB

// What malloc_stats / malloc_stats_fast fill (libc.prx 0x8a80 refuses another size or version with 1).
struct MallocManagedSize {
    uint16_t size;     // +0x00 0x28
    uint16_t version;  // +0x02 1
    uint32_t reserved;
    uint64_t max_system_size;      // +0x08
    uint64_t current_system_size;  // +0x10
    uint64_t max_inuse_size;       // +0x18
    uint64_t current_inuse_size;   // +0x20
};
static_assert(sizeof(MallocManagedSize) == 0x28);

// 00002450: the heap made; 0 when it is there, 1 when not.
D1_GAME_ABI uint32_t user_malloc_init();
// 00002510: the heap destroyed and its memory released; 0, or 1 when either fails.
D1_GAME_ABI uint32_t user_malloc_finalize();
D1_GAME_ABI void* user_malloc(size_t size);                                  // 00002550
D1_GAME_ABI void user_free(void* p);                                         // 00002570
D1_GAME_ABI void* user_calloc(size_t count, size_t size);                    // 00002590
D1_GAME_ABI void* user_realloc(void* p, size_t size);                        // 000025b0
D1_GAME_ABI void* user_memalign(size_t align, size_t size);                  // 000025d0
D1_GAME_ABI int32_t user_posix_memalign(void** out, size_t align, size_t size);  // 000025f0
D1_GAME_ABI void* user_reallocalign(void* p, size_t size, size_t align);     // 00002610
D1_GAME_ABI int32_t user_malloc_stats(MallocManagedSize* stats);             // 00002630
D1_GAME_ABI int32_t user_malloc_stats_fast(MallocManagedSize* stats);        // 00002650
D1_GAME_ABI size_t user_malloc_usable_size(void* p);                         // 00002670

}  // namespace d1::engine
