// Retail libc leaf import adapter: explicit allowlist, never a global symbol
// override. The host C runtime supplies the actual optimized implementations.
#include "pc_libc_leaf.h"
#include "pc_libc_wide.h"
#include "pc_libc_math.h"
#include "pc_libc_stdlib.h"
#include "pc_libc_printf.h"
#include "pc_libc_strtod.h"
#include "os.h"
#include "port.h"
#include "nid.h"
#include <string>
#include <unordered_map>

namespace d1 {
namespace {
// The formatted-output imports (pc_libc_printf.cpp). The variadic ones are entered with the game's own System
// V call: every argument register is a parameter, and they are read back as a va_list of that call (the
// register save area in the order va_start lays it out, the overflow area just above the return address).
using pc_libc::SysvVaList;
struct RegSave {
    uint64_t gp[6];
    struct { double v; uint64_t pad; } fp[8];
};
static_assert(sizeof(RegSave) == 176);
void save_fp(RegSave& r, double x0, double x1, double x2, double x3, double x4, double x5, double x6, double x7) {
    const double x[8] = {x0, x1, x2, x3, x4, x5, x6, x7};
    for (int i = 0; i < 8; ++i) r.fp[i] = {x[i], 0};
}
// snprintf (libc.prx 0x14690): (out, n, fmt, ...)
D1_SYSV int32_t print_bounded(char* out, size_t n, const char* fmt, uint64_t a3, uint64_t a4, uint64_t a5,
                              double x0, double x1, double x2, double x3, double x4, double x5, double x6, double x7) {
    RegSave r{{reinterpret_cast<uint64_t>(out), n, reinterpret_cast<uint64_t>(fmt), a3, a4, a5}, {}};
    save_fp(r, x0, x1, x2, x3, x4, x5, x6, x7);
    const SysvVaList ap{24, 48, static_cast<uint8_t*>(__builtin_frame_address(0)) + 16, reinterpret_cast<uint8_t*>(&r)};
    return pc_libc::format_bounded(out, n, fmt, &ap);
}
// sprintf (0x147b0): (out, fmt, ...)
D1_SYSV int32_t print_unbounded(char* out, const char* fmt, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                                double x0, double x1, double x2, double x3, double x4, double x5, double x6, double x7) {
    RegSave r{{reinterpret_cast<uint64_t>(out), reinterpret_cast<uint64_t>(fmt), a2, a3, a4, a5}, {}};
    save_fp(r, x0, x1, x2, x3, x4, x5, x6, x7);
    const SysvVaList ap{16, 48, static_cast<uint8_t*>(__builtin_frame_address(0)) + 16, reinterpret_cast<uint8_t*>(&r)};
    return pc_libc::format_unbounded(out, fmt, &ap);
}
// vsnprintf (0x16740): the game's va_list is a pointer to its System V structure
int32_t print_bounded_list(char* out, size_t n, const char* fmt, const SysvVaList* ap) {
    return pc_libc::format_bounded(out, n, fmt, ap);
}
}  // namespace

void* native_libc_leaf(const std::string& nid, bool include_math) {
    using namespace pc_libc;
    static const std::unordered_map<std::string, void*> entries{
        {nid_of("memcpy"), guest_entry<&copy>()},
        {nid_of("memmove"), guest_entry<&move>()},
        {nid_of("memset"), guest_entry<&fill>()},
        {nid_of("memcmp"), guest_entry<&compare>()},
        {nid_of("memchr"), guest_entry<&find_byte>()},
        {nid_of("strlen"), guest_entry<&length>()},
        {nid_of("wcslen"), guest_entry<&wide_length16>()},
        {nid_of("strcmp"), guest_entry<&compare_string>()},
        {nid_of("strncmp"), guest_entry<&compare_prefix>()},
        {nid_of("strstr"), guest_entry<&find_string>()},
        {nid_of("strchr"), guest_entry<&find_char>()},
        {nid_of("strrchr"), guest_entry<&find_last_char>()},
        {nid_of("strcpy"), guest_entry<&copy_string>()},
        {nid_of("strncpy"), guest_entry<&copy_prefix>()},
        {nid_of("strcat"), guest_entry<&append>()},
        {nid_of("strncat"), guest_entry<&append_prefix>()},
        {nid_of("strspn"), guest_entry<&span>()},
        {nid_of("strcspn"), guest_entry<&reject_span>()},
        {nid_of("strpbrk"), guest_entry<&find_any>()},
        {nid_of("strlcpy"), guest_entry<&copy_bounded>()},
        // libc.prx's own behaviour, checked against its code (pc_libc_stdlib.h, tests/replay/verify_libc_stdlib.py)
        {nid_of("rand"), guest_entry<&rand_next>()},
        {nid_of("srand"), guest_entry<&rand_seed>()},
        {nid_of("strcasecmp"), guest_entry<&compare_folded>()},
        {nid_of("_Getptolower"), guest_entry<&lower_table>()},
        {nid_of("_Getptoupper"), guest_entry<&upper_table>()},
        {nid_of("strtol"), guest_entry<&to_long>()},
        {nid_of("_Stoll"), guest_entry<&to_long>()},
        {nid_of("_Stoul"), guest_entry<&to_unsigned_long>()},
        {nid_of("_Stoull"), guest_entry<&to_unsigned_long>()},
        {nid_of("qsort"), guest_entry<&sort_array>()},
        {nid_of("snprintf"), reinterpret_cast<void*>(&print_bounded)},
        {nid_of("sprintf"), reinterpret_cast<void*>(&print_unbounded)},
        {nid_of("vsnprintf"), guest_entry<&print_bounded_list>()},
        {nid_of("strtod"), guest_entry<&read_double>()},
        {nid_of("_Stod"), guest_entry<&read_double_scaled>()}
    };
    const auto it = entries.find(nid);
    if (it != entries.end()) return it->second;
    if (!include_math) return nullptr;
    // Math is opt-in until original-vs-host floating-point behavior and
    // the retail errno/exception environment have been compared in-game.
    static const std::unordered_map<std::string, void*> math{
        {nid_of("expf"), guest_entry<&exp_f>()},
        {nid_of("powf"), guest_entry<&pow_f>()},
        {nid_of("asinf"), guest_entry<&asin_f>()},
        {nid_of("acosf"), guest_entry<&acos_f>()},
        {nid_of("atan2f"), guest_entry<&atan2_f>()},
        {nid_of("lrintf"), guest_entry<&lrint_f>()},
        {nid_of("fmodf"), guest_entry<&fmod_f>()},
        {nid_of("tanf"), guest_entry<&tan_f>()},
        {nid_of("exp2f"), guest_entry<&exp2_f>()},
        {nid_of("modff"), guest_entry<&modf_f>()},
        {nid_of("frexpf"), guest_entry<&frexp_f>()},
        {nid_of("ldexpf"), guest_entry<&ldexp_f>()},
        {nid_of("atanf"), guest_entry<&atan_f>()},
        {nid_of("fmod"), guest_entry<&fmod_d>()},
        {nid_of("pow"), guest_entry<&pow_d>()},
        {nid_of("exp2"), guest_entry<&exp2_d>()},
        {nid_of("tan"), guest_entry<&tan_d>()},
        {nid_of("difftime"), guest_entry<&diff_time>()},
        {nid_of("time"), guest_entry<&time_now>()},
        {nid_of("_FSin"), guest_entry<&dinkum_fsin>()},
        {nid_of("_Sin"), guest_entry<&dinkum_sin>()},
        {nid_of("_FLog"), guest_entry<&dinkum_flog>()},
        {nid_of("_Log"), guest_entry<&dinkum_log>()},
        {nid_of("_FDtest"), guest_entry<&dinkum_fdtest>()}
    };
    const auto mi = math.find(nid);
    return mi == math.end() ? nullptr : mi->second;
}
} // namespace d1
