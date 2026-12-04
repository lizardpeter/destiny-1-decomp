// The original executable as the reconstruction sees it.
//
// d1-native maps eboot.bin at kImageBase, and so does the native replay harness (tests/replay/replay.py).
// Faithful code reads the game's globals where the game keeps them, through named-field structures
// (image_global), and calls functions that aren't reconstructed yet at their original address
// (game_function). A call to a reconstructed function also goes through its original address: the
// runtime patches that entry to the faithful function, or to its enhanced/ override, so every caller
// (original or reconstructed) reaches the same one.
#pragma once
#include <cstdint>

#if defined(__x86_64__) || defined(_M_X64)
// The game's own calling convention (PS4, System V), also on a Windows host.
#define D1_GAME_ABI __attribute__((sysv_abi))
#else
#error "the reconstruction is x86-64 only"
#endif

namespace d1 {

constexpr uint64_t kImageBase = 0x800000000ull;

// A global of the original executable, by its address (image-relative, as in records/).
template <class T>
inline T& image_global(uint64_t va) {
    return *reinterpret_cast<T*>(kImageBase + va);
}

// A function of the original executable, by its address.
template <class F>
inline F* game_function(uint64_t va) {
    return reinterpret_cast<F*>(kImageBase + va);
}

// The guest thread pointer: what the game's code reads at fs:[0] (its TCB; static TLS lies below it). The
// game's thread-local variables are this plus an offset the game keeps in a global. Defined by the runtime
// (d1-native: the current guest thread's TCB) and by the replay tests' probes.
void* guest_thread_pointer();

// Reconstructed functions register themselves, so the runtime can put them in place of the original.
// Faithful (src/) and enhanced (enhanced/) definitions of the same address may both be linked; the
// enhanced one wins in the enhanced build.
struct ReconstructedFunction {
    uint64_t va;
    const void* fn;
    const char* name;
    bool enhanced;
    const ReconstructedFunction* next;
};
inline const ReconstructedFunction*& reconstructed_head() {
    static const ReconstructedFunction* head = nullptr;
    return head;
}
inline const ReconstructedFunction* reconstructed_functions() { return reconstructed_head(); }
inline void register_reconstructed(ReconstructedFunction* f) {
    f->next = reconstructed_head();
    reconstructed_head() = f;
}

struct RegisterReconstructed {
    ReconstructedFunction entry;
    RegisterReconstructed(uint64_t va, const void* fn, const char* name, bool enhanced)
        : entry{va, fn, name, enhanced, nullptr} {
        register_reconstructed(&entry);
    }
};

}  // namespace d1

#define D1_CAT2(a, b) a##b
#define D1_CAT(a, b) D1_CAT2(a, b)
// D1_FAITHFUL(00ad300, fn) after a faithful function's definition; D1_ENHANCED in enhanced/.
#define D1_FAITHFUL(va, fn) \
    static ::d1::RegisterReconstructed D1_CAT(d1_reg_, __LINE__)(0x##va##ull, reinterpret_cast<const void*>(&fn), #fn, false)
#define D1_ENHANCED(va, fn) \
    static ::d1::RegisterReconstructed D1_CAT(d1_reg_, __LINE__)(0x##va##ull, reinterpret_cast<const void*>(&fn), #fn, true)
