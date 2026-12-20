#pragma once
// The text-to-double conversion of libc.prx (Dinkumware's _Stodx and what it calls: _Stopfx, _Stoflt,
// _Stoxflt, _Dtento, the double helpers _Dnorm / _Dunscale / _Dint / _Dscale / _Dtest, and the
// double-based extended-precision _Xp_* arithmetic), ported from libc.prx's machine code so the game's numbers
// read as they do on the console: at most 18 significant decimal digits (the 19th rounding the 18th up, with
// no carry), the value built from 9-digit chunks in three 26-bit places and scaled by powers of ten in that
// arithmetic, so results are not always correctly rounded. Checked against libc.prx itself
// (tests/replay/verify_libc_strtod.py).
#include <cstdint>

namespace d1::pc_libc {

// _Stodx (libc.prx 0x1a210): s read as a double, times 10^pten; *end past what was read (s when nothing);
// *perr (when given) bit 0 set on overflow or underflow to zero, as errno ERANGE.
double read_double_checked(const char* s, char** end, int64_t pten, int32_t* perr);
// _Stod (0x1a530): _Stodx without the error word.
double read_double_scaled(const char* s, char** end, int64_t pten);
// strtod (0x14dc0): _Stod with no scaling.
double read_double(const char* s, char** end);

// The arithmetic under it: the double-based extended precision, a value as n doubles summed (_Xp_setw
// 0x2ea60, _Xp_addh 0x2ebc0, _Xp_mulh 0x2f010, _Xp_mulx 0x2f390 with `scratch` 2n places, _Xp_getw 0x2e9b0),
// and _Dscale (0x20b50): x times 2^lexp, a subnormal result rounded to nearest even (0 zero, 1 infinity, 2 NaN,
// -1 otherwise).
void xpd_set(double* p, int n, double x);
void xpd_add(double* p, int n, double x);
void xpd_mul(double* p, int n, double x);
void xpd_mul_ext(double* p, int n, const double* q, int m, double* scratch);
double xpd_get(double* p, int n);
int16_t scale_double(double* x, int64_t lexp);

}  // namespace d1::pc_libc
