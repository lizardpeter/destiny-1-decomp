#pragma once
// What libc.prx's formatters and its scanner have in common (pc_libc_printf.cpp, pc_libc_wprintf.cpp,
// pc_libc_scanf.cpp): the reading of the game's va_list, the x87 control word its arithmetic runs under, the C
// locale's multibyte conversion, and the 80-bit helpers. Defined in pc_libc_printf.cpp where not inline.
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "pc_libc_printf.h"

namespace d1::pc_libc {

// The game's va_list, read as libc.prx reads it (an integer register slot while gp_offset <= 40, a vector
// slot while fp_offset <= 160, else the overflow area; a long double always from the overflow area, aligned).
inline uint64_t va_word(SysvVaList& ap) {
    uint64_t v;
    if (ap.gp_offset <= 40) {
        std::memcpy(&v, ap.reg_save + ap.gp_offset, 8);
        ap.gp_offset += 8;
    } else {
        std::memcpy(&v, ap.overflow, 8);
        ap.overflow += 8;
    }
    return v;
}
inline uint32_t va_int(SysvVaList& ap) {  // (4 bytes of the slot)
    uint32_t v;
    if (ap.gp_offset <= 40) {
        std::memcpy(&v, ap.reg_save + ap.gp_offset, 4);
        ap.gp_offset += 8;
    } else {
        std::memcpy(&v, ap.overflow, 4);
        ap.overflow += 8;
    }
    return v;
}
inline long double va_double(SysvVaList& ap) {
    double d;
    if (ap.fp_offset <= 160) {
        std::memcpy(&d, ap.reg_save + ap.fp_offset, 8);
        ap.fp_offset += 16;
    } else {
        std::memcpy(&d, ap.overflow, 8);
        ap.overflow += 8;
    }
    return d;
}
inline long double va_long_double(SysvVaList& ap) {
    uint8_t* at = reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(ap.overflow) + 15) & ~uintptr_t(15));
    ap.overflow = at + 16;
    long double v;
    std::memcpy(&v, at, sizeof v);
    return v;
}

// the control word libc.prx's arithmetic runs under: all exceptions masked, 64-bit precision, nearest
struct X87Extended {
    uint16_t saved;
    X87Extended() {
        __asm__ volatile("fnstcw %0" : "=m"(saved));
        const uint16_t want = 0x037F;
        __asm__ volatile("fldcw %0" : : "m"(want));
    }
    ~X87Extended() { __asm__ volatile("fldcw %0" : : "m"(saved)); }
};

// The C locale's multibyte conversion state (UTF-8).
struct MbState {
    uint64_t wc;     // the character so far
    uint8_t pad[2];  // (+8)
    int8_t pending;  // +10 continuation bytes still to come
    uint8_t rest[5];
};
inline constexpr int kConsoleEilseq = 86;  // (the console's EILSEQ, which the game reads; the hosts' differ)
// _Mbtowc in the C locale (0x18650): the bytes read, 0 for a NUL, -1 invalid (errno 86), -2 incomplete.
int32_t multibyte_to_wide(uint16_t* out, const char* s, int64_t n, MbState& st);
// The constraint handler (0xf740) as the formatters reach it: the message on the error stream; the
// conversion's result.
int32_t report_constraint(const char* message);
// _LDunscale (0x253e0): x scaled to [0.5, 1), its binary exponent in *exp; 2 NaN, 1 infinity, 0 zero, -1
// otherwise. _LDscale (0x247b0): x times 2^lexp, a subnormal result rounded to nearest even.
int16_t unscale_long_double(int16_t* exp, long double* x);
int16_t scale_long_double(long double* x, int64_t lexp);

}  // namespace d1::pc_libc
