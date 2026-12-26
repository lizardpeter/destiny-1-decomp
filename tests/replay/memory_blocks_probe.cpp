// Use the same registry as the runtime. A missing or duplicate entry fails the replay.
#include "d1/image.h"

extern "C" const void* memory_block_function(uint64_t va) {
    const void* result = nullptr;
    for (auto* entry = d1::reconstructed_functions(); entry; entry = entry->next) {
        if (entry->va != va || entry->enhanced) continue;
        if (result) return nullptr;
        result = entry->fn;
    }
    return result;
}
