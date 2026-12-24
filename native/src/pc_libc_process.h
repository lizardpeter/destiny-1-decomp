// The process side of the C library the executable calls: exit handlers, exit, main's return, setjmp / longjmp, and
// the compiler's stack guard.
#pragma once
#include <cstdint>
#include <string>

#include "os.h"

namespace d1 {

// The import's native function or object, or null when it is not one of these.
void* native_process_import(const std::string& nid, bool is_object);

namespace pc_libc {
// Runs the handlers registered so far, newest first (one registered by a handler runs next), each once.
void run_exit_handlers();
// The executable's jmp_buf (libc.prx 0x30e20 / 0x30e70), 0x48 bytes used: return address, rbx, rsp, rbp, r12-r15,
// x87 control word, MXCSR. The console also saves the signal mask at +0x48; there are no signals here.
extern "C" D1_SYSV int d1_setjmp(void* env);
extern "C" D1_SYSV void d1_longjmp(void* env, int value);
}  // namespace pc_libc
}  // namespace d1
