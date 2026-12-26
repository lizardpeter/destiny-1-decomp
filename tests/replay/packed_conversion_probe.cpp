#include <xmmintrin.h>
#include "d1/image.h"

extern "C" void packed_load_call(void* address, const float* p, __m128* result) {
    *result = reinterpret_cast<D1_GAME_ABI __m128 (*)(const float*)>(address)(p);
}
