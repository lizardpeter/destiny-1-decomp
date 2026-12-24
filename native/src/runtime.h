#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "loader.h"
#include "os.h"

namespace d1 {

struct Runtime {
    std::vector<Module> modules;  // [0] = eboot
    std::string app0;             // host directory backing /app0
    std::string data_root;        // host directory for /temp0, /download0, /data, ...
};

Runtime& rt();

// Threads that run guest code need their own PS4 TCB (GS base).

// Call guest code fn(a0, a1, a2) from a terminal frame-pointer frame.
extern "C" D1_SYSV uint64_t d1_call_guest(const void* fn, uint64_t a0, uint64_t a1, uint64_t a2);
extern "C" D1_SYSV uint64_t d1_call_guest4(const void* fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);

// Run a guest thread's entry fn(arg); d1_guest_exit(*slot, value) makes it return value.
extern "C" D1_SYSV uint64_t d1_call_guest_exitable(const void* fn, uint64_t arg, uint64_t* slot);
extern "C" D1_SYSV [[noreturn]] void d1_guest_exit(uint64_t saved_sp, uint64_t value);

// Everything that writes to the game's code has: from here on the code, the constants beside it and the hooks' stubs can't be
// written, and its data can't be run. A stray write there is a crash report, not a game that goes on with other code.
void seal_code();

// Resolve an address to "module+0xoff".
std::string describe_addr(uint64_t a);

}  // namespace d1
