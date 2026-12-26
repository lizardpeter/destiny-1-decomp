// Lookup through the runtime's registry. Each mapping must be unique and faithful.
#include "d1/image.h"

extern "C" const void* math_entry(uint64_t va) {
    const void* result = nullptr;
    for (auto* entry = d1::reconstructed_functions(); entry; entry = entry->next) {
        if (entry->va != va || entry->enhanced) continue;
        if (result) return nullptr;
        result = entry->fn;
    }
    return result;
}
