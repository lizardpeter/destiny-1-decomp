#include "pc_libc_math.h"
#include <cfenv>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>
using namespace d1::pc_libc;
static void require(bool v) { if (!v) { std::fputs("native math regression failed\n", stderr); std::abort(); } }
int main() {
    require(exp_f(0) == 1 && pow_f(2, 10) == 1024 && exp2_f(-4) == 0.0625f);
    require(fmod_f(-7, 4) == -3 && fmod_d(-7, 4) == -3);
    require(pow_d(2, 40) == 1099511627776.0 && exp2_d(40) == 1099511627776.0);
    require(diff_time(INT64_C(4102444800), INT64_C(4102444790)) == 10);
    {
        int64_t out = 0;
        const int64_t t = time_now(&out), host = int64_t(std::time(nullptr));
        require(out == t && t > INT64_C(1700000000) && host - t <= 1 && time_now(nullptr) >= t);
    }
    require(dinkum_fsin(0.5f, 0) == std::sin(0.5f) && dinkum_fsin(0.5f, 1) == std::cos(0.5f));
    require(dinkum_sin(0.5, 0) == std::sin(0.5) && dinkum_sin(0.5, 1) == std::cos(0.5));
    require(dinkum_flog(1000.0f, 1) == 3.0f && dinkum_flog(8.0f, -1) == 3.0f && dinkum_flog(1.0f, 0) == 0.0f);
    require(dinkum_log(1000.0, 1) == 3.0 && dinkum_log(8.0, -1) == 3.0 && dinkum_log(1.0, 0) == 0.0);
    {
        const float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
        const float sub = std::numeric_limits<float>::denorm_min(), one = 1.0f, zero = -0.0f;
        require(dinkum_fdtest(&inf) == 1 && dinkum_fdtest(&nan) == 2 && dinkum_fdtest(&sub) == -2);
        require(dinkum_fdtest(&one) == -1 && dinkum_fdtest(&zero) == 0);
        // every seventh float bit pattern against libc.prx's _FDtest as its machine code reads the value (0x2b040: the upper
        // half-word's exponent and top mantissa bits, then the lower half-word)
        auto retail = [](uint32_t b) -> int32_t {
            const uint16_t hi = uint16_t(b >> 16), lo = uint16_t(b);
            if ((hi & 0x7F80) == 0x7F80) return (hi & 0x7F) || lo ? 2 : 1;
            if (!(hi & 0x7FFF) && !lo) return 0;
            return int16_t(0xFFFE | ((hi & 0x7F80) != 0));
        };
        for (uint64_t b = 0; b <= 0xFFFFFFFFull; b += 7) {
            float f;
            const uint32_t w = uint32_t(b);
            __builtin_memcpy(&f, &w, 4);
            require(dinkum_fdtest(&f) == retail(w));
        }
    }
    require(std::isnan(asin_f(2)) && std::isnan(acos_f(-2)));
    require(std::signbit(atan_f(-0.0f)) && std::signbit(tan_f(-0.0f)) && std::signbit(tan_d(-0.0)));
    require(std::signbit(atan2_f(-0.0f, 1.0f)));
    const int prior = std::fegetround();
    require(std::fesetround(FE_TONEAREST) == 0);
    volatile float half = 2.5f;
    require(lrint_f(half) == 2);
    require(std::fesetround(FE_UPWARD) == 0 && lrint_f(half) == 3);
    require(std::fesetround(FE_DOWNWARD) == 0 && lrint_f(half) == 2);
    require(std::fesetround(FE_TOWARDZERO) == 0 && lrint_f(-half) == -2);
    require(std::fesetround(prior) == 0);
    require(lrint_f(4294967296.0f) == INT64_C(4294967296));
    std::mt19937 rng(0xD10133);
    for (unsigned i = 0; i < 100000; ++i) {
        const float x = float(int(rng() % 2000000) - 1000000) / 8;
        int e = 0;
        const float fraction = frexp_f(x, &e);
        require(ldexp_f(fraction, e) == x);
        float whole = 0;
        const float part = modf_f(x, &whole);
        require(whole + part == x && std::abs(part) < 1);
        require(lrint_f(whole) == int64_t(whole));
    }
    std::puts("100000 native scalar math cases, rounding modes, 64-bit widths and boundary checks passed");
}
