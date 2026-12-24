// The process side of the C library (src/pc_libc_process.cpp): exit handlers run newest first, each once, with
// their argument, and one registered by a handler runs next; setjmp / longjmp keep the executable's jmp_buf layout,
// every callee-saved register, the value (1 for 0), the x87 control word and MXCSR's control bits.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "nid.h"
#include "pc_libc_process.h"
#include "pc_libc_stdio.h"

extern "C" D1_SYSV uint64_t d1_call_guest(const void* fn, uint64_t a0, uint64_t, uint64_t) {
    reinterpret_cast<D1_SYSV void (*)(uint64_t)>(const_cast<void*>(fn))(a0);
    return 0;
}
namespace d1 {
std::string describe_addr(uint64_t) { return "?"; }
void log(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    std::vfprintf(stderr, fmt, a);
    va_end(a);
}
namespace pc_libc {
int32_t stream_flush(Stream*) { return 0; }  // (exit's; the streams have their own test)
}
}  // namespace d1

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "failed: %s (line %d)\n", #c, __LINE__); return 1; } } while (0)

static std::vector<uint64_t> g_ran;
static D1_SYSV int (*g_at_exit)(const void*);
static D1_SYSV void record(uint64_t v) { g_ran.push_back(v); }
static D1_SYSV void plain() { g_ran.push_back(1000); }
static D1_SYSV void adds_another() {
    g_ran.push_back(2000);
    g_at_exit(reinterpret_cast<const void*>(&plain));
}

// Calls setjmp with marked callee-saved registers, wrecks them and the control words, jumps back, and reports what
// came back: out[0] the value, out[1..5] rbx r12-r15, out[6] the x87 control word, out[7] MXCSR.
extern "C" D1_SYSV void test_jump(void* env, uint64_t value, uint64_t* out);
asm(R"(
    .text
test_jump:
    pushq %rbp
    movq %rsp, %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    subq $40, %rsp
    movq %rdx, (%rsp)
    movq %rdi, 8(%rsp)
    movq %rsi, 16(%rsp)
    fnstcw 24(%rsp)
    stmxcsr 28(%rsp)
    movq $0x11, %rbx
    movq $0x12, %r12
    movq $0x13, %r13
    movq $0x14, %r14
    movq $0x15, %r15
    callq d1_setjmp
    testl %eax, %eax
    jne 1f
    xorl %ebx, %ebx
    xorl %r12d, %r12d
    xorl %r13d, %r13d
    xorl %r14d, %r14d
    xorl %r15d, %r15d
    movl $0x0f7f, 32(%rsp)
    fldcw 32(%rsp)
    movl $0xffa1, 32(%rsp)
    ldmxcsr 32(%rsp)
    movq 8(%rsp), %rdi
    movq 16(%rsp), %rsi
    subq $64, %rsp
    callq d1_longjmp
1:  movq (%rsp), %rdx
    movslq %eax, %rax
    movq %rax, 0(%rdx)
    movq %rbx, 8(%rdx)
    movq %r12, 16(%rdx)
    movq %r13, 24(%rdx)
    movq %r14, 32(%rdx)
    movq %r15, 40(%rdx)
    movq $0, 48(%rdx)
    movq $0, 56(%rdx)
    fnstcw 48(%rdx)
    stmxcsr 56(%rdx)
    fldcw 24(%rsp)
    ldmxcsr 28(%rsp)
    addq $40, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret
)");

int main() {
    using namespace d1;
    auto import = [](const char* n) { return native_process_import(nid_of(n), false); };
    auto cxa = reinterpret_cast<D1_SYSV int (*)(const void*, uint64_t, const void*)>(import("__cxa_atexit"));
    g_at_exit = reinterpret_cast<D1_SYSV int (*)(const void*)>(import("atexit"));
    CHECK(cxa && g_at_exit && import("exit") && import("_init_env") && import("catchReturnFromMain"));
    CHECK(import("setjmp") && import("longjmp") && !import("fopen"));
    auto* need = static_cast<uint32_t*>(native_process_import(nid_of("Need_sceLibc"), true));
    CHECK(need && *need == 1 && !native_process_import(nid_of("exit"), true));

    auto* guard = static_cast<uint64_t*>(native_process_import(nid_of("__stack_chk_guard"), true));
    CHECK(guard && *guard && !(*guard & 0xff) && import("__stack_chk_fail"));
    const uint64_t first = *guard;
    CHECK(native_process_import(nid_of("__stack_chk_guard"), true) == guard && *guard == first);

    for (uint64_t i = 0; i < 1000; ++i) CHECK(cxa(reinterpret_cast<const void*>(&record), i, nullptr) == 0);
    CHECK(g_at_exit(reinterpret_cast<const void*>(&adds_another)) == 0);
    pc_libc::run_exit_handlers();
    CHECK(g_ran.size() == 1002 && g_ran[0] == 2000 && g_ran[1] == 1000);
    for (uint64_t i = 0; i < 1000; ++i) CHECK(g_ran[2 + i] == 999 - i);
    pc_libc::run_exit_handlers();
    CHECK(g_ran.size() == 1002);
    std::vector<std::thread> pool;
    for (int t = 0; t < 8; ++t)
        pool.emplace_back([&] { for (uint64_t i = 0; i < 500; ++i) cxa(reinterpret_cast<const void*>(&record), i, nullptr); });
    for (auto& t : pool) t.join();
    g_ran.clear();
    pc_libc::run_exit_handlers();
    CHECK(g_ran.size() == 4000);

    for (uint64_t value : {0ull, 1ull, 7ull, 0xFFFFFFFFull}) {
        alignas(16) uint8_t env[0x60];
        std::memset(env, 0xCC, sizeof env);
        uint64_t out[8] = {};
        test_jump(env, value, out);
        CHECK(out[0] == (value ? uint64_t(int64_t(int32_t(value))) : 1));
        for (int i = 0; i < 5; ++i) CHECK(out[1 + i] == uint64_t(0x11 + i));
        uint16_t cw;
        uint32_t mx;
        std::memcpy(&cw, env + 0x40, 2), std::memcpy(&mx, env + 0x44, 4);
        CHECK(out[6] == cw && cw != 0x0f7f);
        CHECK(out[7] == ((mx & 0xffffffc0u) | 0x21));  // control bits back, exception flags as they were at the jump
        CHECK(env[0x48] == 0xCC);
    }
    std::puts("C library process entries: ok");
    return 0;
}
