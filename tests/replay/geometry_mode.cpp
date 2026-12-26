// Set the starting floating-point mode for this isolated geometry replay process.
#include <xmmintrin.h>

extern "C" unsigned geometry_denormals(unsigned bits) {
    constexpr unsigned mask = 0x8040;  // FTZ (output) and DAZ (input)
    _mm_setcsr((_mm_getcsr() & ~mask) | (bits & mask));
    return _mm_getcsr() & mask;
}
