// The probe for verify_libc_stdlib.py: d1-native's native C library functions (native/src/pc_libc_stdlib.h),
// for the test to run beside libc.prx's own; and an errno for libc.prx's __error import.
#include <cerrno>
#include <cstdint>
#include <vector>

#include "pc_libc_stdlib.h"

using namespace d1::pc_libc;

namespace {
int g_libc_errno;
}

// The comparator both sorts call: by a 32-bit key at the start of each element, or (random mode) by
// answers drawn from a seed whatever the elements (any comparator's behaviour, so every branch of the sort
// is reached; an answer about the array's first element is 0, which keeps the unguarded insertion inside
// it). Every call is logged by the two elements' offsets.
// A third mode is McIlroy's adversary ("A Killer Adversary for Quicksort"): elements (by the id at +4) start
// as "gas", and a value is frozen only when two gas elements meet, so pivots come out near the bottom and the
// sort runs out of divisions (its heap sort).
namespace {
const uint8_t* g_array;
uint64_t g_cmp_seed, g_cmp_log, g_cmp_calls;
int g_cmp_mode;
std::vector<int64_t> g_value;
int64_t g_solid, g_candidate;
constexpr int64_t kGas = INT64_MAX;
int64_t element_id(const void* p) { uint32_t id; __builtin_memcpy(&id, static_cast<const uint8_t*>(p) + 4, 4); return id; }
}
__attribute__((sysv_abi)) int32_t probe_compare(const void* a, const void* b) {
    const uint64_t oa = uint64_t(static_cast<const uint8_t*>(a) - g_array), ob = uint64_t(static_cast<const uint8_t*>(b) - g_array);
    g_cmp_log = ((g_cmp_log ^ oa) * 0x100000001B3ull ^ ob) * 0x100000001B3ull, ++g_cmp_calls;
    if (g_cmp_mode >= 2) {  // (3: frozen values in fours, so the heap sort meets equal elements)
        const int64_t x = element_id(a), y = element_id(b);
        if (g_value[x] == kGas && g_value[y] == kGas) g_value[x == g_candidate ? x : y] = g_cmp_mode == 3 ? g_solid++ >> 2 : g_solid++;
        if (g_value[x] == kGas) g_candidate = x;
        else if (g_value[y] == kGas) g_candidate = y;
        return g_value[x] < g_value[y] ? -1 : g_value[x] > g_value[y];
    }
    if (g_cmp_mode == 1) {
        g_cmp_seed = g_cmp_seed * 6364136223846793005ull + 1442695040888963407ull;
        if (b == g_array) return 0;
        return int32_t((g_cmp_seed >> 33) % 3) - 1;
    }
    int32_t x, y;
    __builtin_memcpy(&x, a, 4), __builtin_memcpy(&y, b, 4);
    return x < y ? -1 : x > y;
}

extern "C" {
uint64_t probe_compare_fn() { return uint64_t(&probe_compare); }
void probe_compare_case(const uint8_t* array, uint64_t seed, int mode, uint64_t n) {
    g_array = array, g_cmp_seed = seed, g_cmp_mode = mode, g_cmp_log = 0, g_cmp_calls = 0;
    g_value.assign(n, kGas), g_solid = 0, g_candidate = 0;
}
uint64_t probe_compare_log() { return g_cmp_log; }
uint64_t probe_compare_calls() { return g_cmp_calls; }
void native_qsort(void* base, uint64_t n, uint64_t size) { sort_array(base, n, size, &probe_compare); }
int* probe_libc_error() { return &g_libc_errno; }
int probe_libc_errno_get() { return g_libc_errno; }
void probe_libc_errno_set(int v) { g_libc_errno = v; }
int probe_errno_get() { return errno; }
void probe_errno_set(int v) { errno = v; }
uint64_t probe_libc_error_fn() { return uint64_t(&probe_libc_error); }

int32_t native_rand() { return rand_next(); }
void native_srand(uint32_t s) { rand_seed(s); }
int32_t native_strcasecmp(const char* a, const char* b) { return compare_folded(a, b); }
uint64_t native_lower() { return uint64_t(lower_table()); }
uint64_t native_upper() { return uint64_t(upper_table()); }
int64_t native_strtol(const char* s, char** e, int32_t b) { return to_long(s, e, b); }
uint64_t native_strtoul(const char* s, char** e, int32_t b) { return to_unsigned_long(s, e, b); }
}
