// ctypes cannot receive XMM0 as a vector. Pass all its bits back, together with the input state.
#include <cstring>
#include <xmmintrin.h>

#include "d1/image.h"

extern "C" int probe_geometry(uint64_t va, bool original, const void* inputs, void* result) {
    const void* address = nullptr;
    if (original) {
        address = reinterpret_cast<const void*>(d1::kImageBase + va);
    } else {
        for (auto* f = d1::reconstructed_functions(); f; f = f->next)
            if (!f->enhanced && f->va == va) address = f->fn;
    }
    if (!address) return -1;

    if (va == 0xa8670 || va == 0xa8690 || va == 0xa9a10 || va == 0xaa520) {
        float args[16], scalar;
        std::memcpy(args, inputs, sizeof(args));
        if (va == 0xa8670 || va == 0xa8690) {
            using Fn = D1_GAME_ABI float(const float*, const float*);
            scalar = reinterpret_cast<Fn*>(address)(args, args + 4);
        } else {
            using Fn = D1_GAME_ABI float(const float*);
            scalar = reinterpret_cast<Fn*>(address)(args);
        }
        std::memcpy(result, &scalar, sizeof(scalar));
        return std::memcmp(inputs, args, sizeof(args));
    }

    __m128 args[4], value;
    std::memcpy(args, inputs, sizeof(args));
    if (va == 0x999f0) {
        using Fn = D1_GAME_ABI __m128(const __m128*, const __m128*, const __m128*, const __m128*);
        value = reinterpret_cast<Fn*>(address)(args, args + 1, args + 2, args + 3);
    } else {
        using Fn = D1_GAME_ABI __m128(const __m128*, const __m128*, const __m128*);
        value = reinterpret_cast<Fn*>(address)(args, args + 1, args + 2);
    }
    std::memcpy(result, &value, sizeof(value));
    return std::memcmp(inputs, args, sizeof(args));
}
