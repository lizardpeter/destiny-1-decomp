#pragma once
// The formatted output of libc.prx (Dinkumware's _Printf and what it calls: _Putfld, _Puttxt, _Litob,
// _Ldtob, _Genld, the 80-bit helpers and the extended-precision _Xp_* arithmetic, the C locale's UTF-8
// conversions), ported from libc.prx's machine code so the game's text comes out as on the console: its own
// digit generation (about 22 exact digits, then zeros), round-half-up, %p without 0x, the C locale's UTF-8,
// a format ending in an invalid multibyte character ending the output there. Checked against libc.prx itself
// (tests/replay/verify_libc_printf.py). The arguments come from the game's System V va_list.
#include <cstddef>
#include <cstdint>

namespace d1::pc_libc {

// The game's va_list (System V x86-64): what a va_list names.
struct SysvVaList {
    uint32_t gp_offset, fp_offset;
    uint8_t* overflow;
    uint8_t* reg_save;
};
// _Printf's output function: takes (arg, text, length), returns the next arg, nullptr to stop with an error.
using PrintPut = void* (*)(void* arg, const char* text, size_t length);

// _Printf (libc.prx 0x189a0): the characters written, or a negative value on error. `secure`: the printf_s
// rules (%n refused, a null %s refused).
int32_t format(PrintPut put, void* arg, const char* fmt, const SysvVaList* ap, bool secure);

// vsnprintf (0x16740): at most n - 1 characters and a NUL (none when n is 0); the full length.
int32_t format_bounded(char* out, size_t n, const char* fmt, const SysvVaList* ap);
// vsprintf (sprintf's put, 0x14890): no bound; NUL-terminated when not negative.
int32_t format_unbounded(char* out, const char* fmt, const SysvVaList* ap);

// The extended-precision arithmetic under the float conversions: a value held as n long doubles summed, each
// of 32 significant bits below the one above (the last wider). _Xp_setw (0x2d340), _Xp_addh (0x2d410),
// _Xp_mulh (0x2d880), _Xp_mulx (0x2dca0, `scratch` 2n places).
void xp_set(long double* p, int n, long double x);
void xp_add(long double* p, int n, long double x);
void xp_mul(long double* p, int n, long double x);
void xp_mul_ext(long double* p, int n, const long double* q, int m, long double* scratch);

}  // namespace d1::pc_libc
