// See pc_libc_process.h. libc.prx's addresses are given where its behaviour is reproduced.
#include "pc_libc_process.h"

#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <random>
#include <unordered_map>
#include <vector>

#include "port.h"
#include "nid.h"
#include "pc_libc_stdio.h"
#include "runtime.h"

// setjmp stores the caller's registers and returns 0; longjmp puts them back and returns there with `value` (1 for
// 0). MXCSR's exception flags stay as they are at the longjmp, its control bits come back (0x30e91..0x30ea9).
asm(R"(
    .text
    .globl d1_setjmp
d1_setjmp:
    movq (%rsp), %rdx
    movq %rdx, 0x00(%rdi)
    movq %rbx, 0x08(%rdi)
    movq %rsp, 0x10(%rdi)
    movq %rbp, 0x18(%rdi)
    movq %r12, 0x20(%rdi)
    movq %r13, 0x28(%rdi)
    movq %r14, 0x30(%rdi)
    movq %r15, 0x38(%rdi)
    fnstcw 0x40(%rdi)
    stmxcsr 0x44(%rdi)
    xorl %eax, %eax
    ret
    .globl d1_longjmp
d1_longjmp:
    stmxcsr -4(%rsp)
    movl 0x44(%rdi), %eax
    andl $0xffffffc0, %eax
    movl -4(%rsp), %ecx
    andl $0x3f, %ecx
    orl %eax, %ecx
    movl %ecx, -4(%rsp)
    ldmxcsr -4(%rsp)
    movl %esi, %eax
    movq 0x00(%rdi), %rcx
    movq 0x08(%rdi), %rbx
    movq 0x10(%rdi), %rsp
    movq 0x18(%rdi), %rbp
    movq 0x20(%rdi), %r12
    movq 0x28(%rdi), %r13
    movq 0x30(%rdi), %r14
    movq 0x38(%rdi), %r15
    fldcw 0x40(%rdi)
    testl %eax, %eax
    jne 1f
    incl %eax
1:  movq %rcx, (%rsp)
    ret
)");

namespace d1 {
namespace {

struct ExitHandler {
    const void* fn;
    uint64_t arg;
};
std::mutex g_exit_m;
std::vector<ExitHandler>& exit_handlers() {
    static auto* v = new std::vector<ExitHandler>;  // (never destroyed: the host's own exit may still run them)
    return *v;
}
int add_exit_handler(const void* fn, uint64_t arg) {
    std::lock_guard lk(g_exit_m);
    exit_handlers().push_back({fn, arg});
    return 0;
}
// atexit 0x301f0, __cxa_atexit 0x303c0 (its third argument, the module, matters only to a module that unloads)
int at_exit(const void* fn) { return add_exit_handler(fn, 0); }
int cxa_at_exit(const void* fn, uint64_t arg, const void*) { return add_exit_handler(fn, arg); }

// 0x30610: the handlers, then the process ends. The console raises a system notification of the exit first.
[[noreturn]] void exit_process(int code) {
    log("the game called exit(%d)", code);
    pc_libc::run_exit_handlers();
    pc_libc::stream_flush(nullptr);  // (the game's streams, 0x30656)
    std::fflush(nullptr);
    _exit(code);
}
// 0x0a190: main returned (a system notification on the console; exit follows)
void main_returned(int code) { log("the game's main returned %d", code); }
// 0x30150: nothing
void init_env() {}

// The compiler's stack protector: every function with an array on the stack puts this value behind it and looks, before
// it returns, whether it is still there. Random at each start, so that no input can bring it along; the lowest byte 0,
// so that a string that runs over ends in it.
uint64_t* stack_guard() {
    static uint64_t value = [] {
        std::random_device random;
        return (uint64_t(random()) << 32 | random()) & ~uint64_t(0xff);
    }();
    return &value;
}
[[noreturn]] void stack_smashed() {
    log("a function wrote past the end of an array on its stack: %s",
        describe_addr(reinterpret_cast<uint64_t>(__builtin_return_address(0))).c_str());
    __builtin_trap();  // (to the crash report)
}

const uint32_t g_need_libc = 1;  // Need_sceLibc: only its presence is asked for

}  // namespace

namespace pc_libc {
void run_exit_handlers() {
    for (;;) {
        ExitHandler h;
        {
            std::lock_guard lk(g_exit_m);
            if (exit_handlers().empty()) return;
            h = exit_handlers().back();
            exit_handlers().pop_back();
        }
        d1_call_guest(h.fn, h.arg, 0, 0);
    }
}
}  // namespace pc_libc

void* native_process_import(const std::string& nid, bool is_object) {
    static const std::string need = nid_of("Need_sceLibc");
    static const std::string guard = nid_of("__stack_chk_guard");
    if (is_object) return nid == need ? const_cast<uint32_t*>(&g_need_libc) : nid == guard ? static_cast<void*>(stack_guard()) : nullptr;
    static const std::unordered_map<std::string, void*> entries{
        {nid_of("atexit"), guest_entry<&at_exit>()},
        {nid_of("__cxa_atexit"), guest_entry<&cxa_at_exit>()},
        {nid_of("exit"), guest_entry<&exit_process>()},
        {nid_of("catchReturnFromMain"), guest_entry<&main_returned>()},
        {nid_of("_init_env"), guest_entry<&init_env>()},
        {nid_of("__stack_chk_fail"), guest_entry<&stack_smashed>()},
        {nid_of("setjmp"), reinterpret_cast<void*>(&pc_libc::d1_setjmp)},
        {nid_of("longjmp"), reinterpret_cast<void*>(&pc_libc::d1_longjmp)},
    };
    const auto it = entries.find(nid);
    return it == entries.end() ? nullptr : it->second;
}

}  // namespace d1
