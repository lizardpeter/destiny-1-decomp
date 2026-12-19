#pragma once
#include <cmath>
#include <cstdint>
#include <ctime>

namespace d1::pc_libc {
// Explicit retail scalar widths: Windows long is 32-bit, retail long is 64-bit.
// Native libm is not promised bit-identical to the original console libm.
inline float exp_f(float x) { return std::exp(x); }
inline float pow_f(float x, float y) { return std::pow(x, y); }
inline float asin_f(float x) { return std::asin(x); }
inline float acos_f(float x) { return std::acos(x); }
inline float atan2_f(float y, float x) { return std::atan2(y, x); }
inline int64_t lrint_f(float x) { return std::llrint(x); }
inline float fmod_f(float x, float y) { return std::fmod(x, y); }
inline float tan_f(float x) { return std::tan(x); }
inline float exp2_f(float x) { return std::exp2(x); }
inline float modf_f(float x, float* whole) { return std::modf(x, whole); }
inline float frexp_f(float x, int* exponent) { return std::frexp(x, exponent); }
inline float ldexp_f(float x, int exponent) { return std::ldexp(x, exponent); }
inline float atan_f(float x) { return std::atan(x); }
inline double fmod_d(double x, double y) { return std::fmod(x, y); }
inline double pow_d(double x, double y) { return std::pow(x, y); }
inline double exp2_d(double x) { return std::exp2(x); }
inline double tan_d(double x) { return std::tan(x); }
// Dinkumware's internals the game's inline <cmath> calls (libc.prx 0x411a0, 0x40ea0, 0x39300, 0x38920,
// 0x2b040): sine or cosine by the quadrant offset, the logarithm by base selector, float classification.
inline float dinkum_fsin(float x, uint32_t cosine) { return cosine ? std::cos(x) : std::sin(x); }
inline double dinkum_sin(double x, uint32_t cosine) { return cosine ? std::cos(x) : std::sin(x); }
// (selector > 0: base 10, 0: natural, < 0: base 2)
inline float dinkum_flog(float x, int32_t base) { return base > 0 ? std::log10(x) : base == 0 ? std::log(x) : std::log2(x); }
inline double dinkum_log(double x, int32_t base) { return base > 0 ? std::log10(x) : base == 0 ? std::log(x) : std::log2(x); }
// Dinkumware's codes: 0 zero, -1 finite, -2 subnormal, 1 infinity, 2 NaN
inline int32_t dinkum_fdtest(const float* x) {
    uint32_t b;
    __builtin_memcpy(&b, x, 4);
    const uint32_t e = (b >> 23) & 0xFF, m = b & 0x7FFFFF;
    if (e == 0xFF) return m ? 2 : 1;
    if (e == 0) return m ? -2 : 0;
    return -1;
}
// time(): seconds since 1970 (time_t is 64-bit on the console and on both PC hosts)
inline int64_t time_now(int64_t* out) {
    const int64_t t = static_cast<int64_t>(std::time(nullptr));
    if (out) *out = t;
    return t;
}
inline double diff_time(int64_t later, int64_t earlier) {
    static_assert(sizeof(std::time_t) == 8);
    return std::difftime(static_cast<std::time_t>(later), static_cast<std::time_t>(earlier));
}
} // namespace d1::pc_libc
