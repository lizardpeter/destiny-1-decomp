// Marshal four-lane results and both in/out arguments using the game's system V calling convention.
#include <cstring>
#include <xmmintrin.h>

#include "d1/image.h"

using V = __m128;
using In = const V*;
using Out = V*;

extern "C" int packed_motion_call(uint64_t va, void* address, void* state) {
    V a[8], result = _mm_setzero_ps();
    std::memcpy(a, state, sizeof(a));
    switch (va) {
    case 0x92c40:
        result = reinterpret_cast<D1_GAME_ABI V (*)(In, In, In)>(address)(a, a + 1, a + 2);
        break;
    case 0x99a20:
        result = reinterpret_cast<D1_GAME_ABI V (*)(In, In, In, In, In, In, Out, Out)>(address)(
            a, a + 1, a + 2, a + 3, a + 4, a + 5, a + 6, a + 7);
        break;
    case 0x99b30:
        reinterpret_cast<D1_GAME_ABI void (*)(In, In, In, In, Out, Out)>(address)(
            a, a + 1, a + 2, a + 3, a + 4, a + 5);
        break;
    case 0x99bd0:
        result = reinterpret_cast<D1_GAME_ABI V (*)(In, In, In, In, In, In, In)>(address)(
            a, a + 1, a + 2, a + 3, a + 4, a + 5, a + 6);
        break;
    case 0x99db0:
    case 0x9a020:
        result = reinterpret_cast<D1_GAME_ABI V (*)(Out, In)>(address)(a, a + 1);
        break;
    case 0x99f80:
        result = reinterpret_cast<D1_GAME_ABI V (*)(In, In)>(address)(a, a + 1);
        break;
    case 0x9a300:
        result = reinterpret_cast<D1_GAME_ABI V (*)(In, In, In, In)>(address)(a, a + 1, a + 2, a + 3);
        break;
    case 0x9af50:
        result = reinterpret_cast<D1_GAME_ABI V (*)(In)>(address)(a);
        break;
    case 0x9afa0:
        result = reinterpret_cast<D1_GAME_ABI V (*)(In, In, In, In, In)>(address)(a, a + 1, a + 2, a + 3, a + 4);
        break;
    default:
        return -1;
    }
    std::memcpy(state, a, sizeof(a));
    std::memcpy(static_cast<char*>(state) + sizeof(a), &result, sizeof(result));
    return 0;
}
