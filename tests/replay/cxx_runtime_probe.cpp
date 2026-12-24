// Probe of verify_cxx_runtime.py: runs the executable's JSON library (the one part of it that throws and catches)
// with one of two C++ runtimes behind its imports, libc.prx's own or native/src/pc_cxx_runtime.cpp, on a heap that
// fails when it is told to, and keeps everything a run did for comparison.
#include <setjmp.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "nid.h"
#include "pc_cxx_runtime.h"

namespace d1 {
void log(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    std::vfprintf(stderr, fmt, a);
    va_end(a);
    std::fputc('\n', stderr);
}
std::string describe_addr(uint64_t a) {
    char b[32];
    std::snprintf(b, sizeof b, "%#llx", static_cast<unsigned long long>(a));
    return b;
}
}  // namespace d1

namespace {
constexpr uint32_t kTerminated = 0xffffff06;  // probe_call's answer then

// ---- what a run did
struct Event {
    uint64_t kind, a, b;  // 1 allocation, 2 free, 3 exception allocated, 4 handler entered, 5 handler left, 6 terminate
    bool operator==(const Event&) const = default;
};
std::vector<Event> g_events;

// ---- the JSON library's heap: addresses handed out in order and never again, so two equal runs give equal bytes
alignas(16) char g_arena[1 << 20];
size_t g_used;
int64_t g_fail_at = -1;  // the allocation that fails (counted from the start of the run), -1: none
bool g_fail_after;       // and every one after it
int64_t g_allocations;
void* heap_alloc(void*, size_t size, void*) {
    const int64_t n = g_allocations++;
    const bool fails = g_fail_at >= 0 && (n == g_fail_at || (g_fail_after && n > g_fail_at));
    void* p = fails || g_used + size + 16 > sizeof g_arena ? nullptr : g_arena + g_used;
    if (p) g_used += (size + 31) & ~size_t(15);
    g_events.push_back({1, size, uint64_t(p)});
    return p;
}
void heap_free(void*, void* p, void*) { g_events.push_back({2, uint64_t(p), 0}); }
void* const g_heap_vtable[4] = {nullptr, nullptr, reinterpret_cast<void*>(heap_alloc), reinterpret_cast<void*>(heap_free)};
const void* g_heap = g_heap_vtable;

// ---- the runtime under test
void* (*g_allocate)(size_t);
void* (*g_begin)(void*);
void (*g_end)();
void* allocate_exception(size_t size) {
    g_events.push_back({3, uint64_t(__builtin_return_address(0)), size});
    return g_allocate(size);
}
void* begin_catch(void* e) {
    void* object = g_begin(e);
    // the int the executable throws, or a standard exception's what()
    uint64_t value = 0xffffffff;
    if (*static_cast<int*>(object) != -1) value = std::hash<std::string>{}((*static_cast<const char* (***)(void*)>(object))[2](object));
    g_events.push_back({4, uint64_t(__builtin_return_address(0)), value});
    return object;
}
void end_catch() {
    g_events.push_back({5, uint64_t(__builtin_return_address(0)), 0});
    g_end();
}

// std::terminate, called by the executable for an exception out of a cleanup: ends the run instead.
jmp_buf g_run;
void terminated() {
    g_events.push_back({6, 0, 0});
    _longjmp(g_run, 1);
}

// ---- the system functions libc.prx's runtime uses
alignas(16) thread_local char t_tls[0x500];
thread_local bool t_tls_ready;
const void* g_tls_image;
size_t g_tls_image_size;
struct TlsIndex { uint64_t module, offset; };
void* tls_get_addr(TlsIndex* i) {
    if (!t_tls_ready) {
        std::memcpy(t_tls, g_tls_image, g_tls_image_size);
        t_tls_ready = true;
    }
    return t_tls + i->offset;
}
int once(int* state, void (*f)()) {
    if (!*state) {
        *state = 1;
        f();
    }
    return 0;
}
int nothing() { return 0; }
void* map_memory(void*, size_t size, int, int, int, long) {
    return mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
}
struct Module { uint64_t base, size, text_size, eh_frame_hdr; } g_modules[2];
int module_info(uint64_t address, int, uint8_t* o) {  // (ModuleInfoEx, native/src/engine_memory.cpp)
    for (const auto& m : g_modules) {
        if (address - m.base >= m.size) continue;
        std::memset(o, 0, 424);
        const uint64_t size = 424;
        std::memcpy(o, &size, 8);
        std::memcpy(o + 0x148, &m.eh_frame_hdr, 8);
        std::memcpy(o + 0x160, &m.base, 8);
        std::memcpy(o + 0x168, &m.text_size, 4);
        const uint32_t one = 1;
        std::memcpy(o + 0x1a0, &one, 4);
        return 0;
    }
    return -1;
}
int raise_system_exception(unsigned code) {
    std::fprintf(stderr, "libc.prx raised %#x\n", code);
    std::abort();
}

}  // namespace

// Calls f(a, b, c) with values in the callee-saved registers and reports whether they came back.
extern "C" __attribute__((visibility("hidden"))) uint64_t probe_checked_call(void* f, uint64_t a, uint64_t b, uint64_t c, uint64_t* kept);
// Continues at a FreeBSD ucontext (libc.prx's unwinder enters landing pads with it).
extern "C" __attribute__((visibility("hidden"))) void probe_setcontext(const void* context);
asm(R"(
    .text
probe_setcontext:
    mov 0x58(%rdi), %rdx
    mov 0x78(%rdi), %rax
    mov 0x80(%rdi), %rbx
    mov 0x88(%rdi), %rbp
    mov 0xa0(%rdi), %r12
    mov 0xa8(%rdi), %r13
    mov 0xb0(%rdi), %r14
    mov 0xb8(%rdi), %r15
    mov 0xe0(%rdi), %rcx
    mov 0xf8(%rdi), %rsp
    jmp *%rcx
probe_checked_call:
    push %rbp
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    push %r8
    mov %rdi, %rax
    mov %rsi, %rdi
    mov %rdx, %rsi
    mov %rcx, %rdx
    mov $0x1111, %ebx
    mov $0x2222, %r12d
    mov $0x3333, %r13d
    mov $0x4444, %r14d
    mov $0x5555, %r15d
    mov %rsp, %rbp
    call *%rax
    pop %r8
    xor %ecx, %ecx
    lea 8(%rbp), %rbp
    cmp %rsp, %rbp
    jne 1f
    cmp $0x1111, %rbx
    jne 1f
    cmp $0x2222, %r12
    jne 1f
    cmp $0x3333, %r13
    jne 1f
    cmp $0x4444, %r14
    jne 1f
    cmp $0x5555, %r15
    jne 1f
    inc %ecx
1:  mov %rcx, (%r8)
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp
    ret
)");

extern "C" {
// Addresses for import slots: the functions above by name, the native runtime's by name, 0 for neither.
uint64_t probe_function(const char* name) {
    static const std::map<std::string, void*> functions{
        {"wrap:__cxa_allocate_exception", reinterpret_cast<void*>(allocate_exception)},
        {"wrap:__cxa_begin_catch", reinterpret_cast<void*>(begin_catch)},
        {"wrap:__cxa_end_catch", reinterpret_cast<void*>(end_catch)},
        {"memcpy", reinterpret_cast<void*>(static_cast<void* (*)(void*, const void*, size_t)>(std::memcpy))},
        {"memmove", reinterpret_cast<void*>(static_cast<void* (*)(void*, const void*, size_t)>(std::memmove))},
        {"memset", reinterpret_cast<void*>(static_cast<void* (*)(void*, int, size_t)>(std::memset))},
        {"memcmp", reinterpret_cast<void*>(static_cast<int (*)(const void*, const void*, size_t)>(std::memcmp))},
        {"_ZSt9terminatev", reinterpret_cast<void*>(terminated)},
        {"_Stod", reinterpret_cast<void*>(static_cast<double (*)(const char*, char**, long)>(
             [](const char* text, char** end, long) { return std::strtod(text, end); }))},
        {"fprintf", reinterpret_cast<void*>(static_cast<int (*)(void*, const char*)>(
             [](void*, const char* format) { return std::fputs(format, stderr); }))},
        {"malloc", reinterpret_cast<void*>(std::malloc)},
        {"calloc", reinterpret_cast<void*>(std::calloc)},
        {"realloc", reinterpret_cast<void*>(std::realloc)},
        {"free", reinterpret_cast<void*>(std::free)},
        {"__tls_get_addr", reinterpret_cast<void*>(tls_get_addr)},
        {"scePthreadOnce", reinterpret_cast<void*>(once)},
        {"scePthreadMutexInit", reinterpret_cast<void*>(nothing)},
        {"scePthreadMutexLock", reinterpret_cast<void*>(nothing)},
        {"scePthreadMutexUnlock", reinterpret_cast<void*>(nothing)},
        {"scePthreadKeyCreate", reinterpret_cast<void*>(nothing)},
        {"scePthreadSetspecific", reinterpret_cast<void*>(nothing)},
        {"_sigprocmask", reinterpret_cast<void*>(nothing)},
        {"__error", reinterpret_cast<void*>(static_cast<int* (*)()>([] { return &errno; }))},
        {"_is_signal_return", reinterpret_cast<void*>(nothing)},
        {"sigfillset", reinterpret_cast<void*>(nothing)},
        {"sigprocmask", reinterpret_cast<void*>(nothing)},
        {"mmap", reinterpret_cast<void*>(map_memory)},
        {"__Ux86_64_setcontext", reinterpret_cast<void*>(probe_setcontext)},
        {"getpagesize", reinterpret_cast<void*>(getpagesize)},
        {"msync", reinterpret_cast<void*>(msync)},
        {"sceKernelGetModuleInfoFromAddr", reinterpret_cast<void*>(module_info)},
        {"sceKernelDebugRaiseException", reinterpret_cast<void*>(raise_system_exception)},
        {"sceKernelDebugRaiseExceptionOnReleaseMode", reinterpret_cast<void*>(raise_system_exception)},
    };
    const auto it = functions.find(name);
    return it == functions.end() ? 0 : uint64_t(it->second);
}
uint64_t probe_native(const char* name, int is_object) {
    return uint64_t(d1::native_cxx_runtime_import(d1::nid_of(name), is_object != 0));
}
void probe_unbound(const char* name) {
    std::fprintf(stderr, "unbound import %s called\n", name);
    std::abort();
}
void probe_runtime(uint64_t allocate, uint64_t begin, uint64_t end) {
    g_allocate = reinterpret_cast<void* (*)(size_t)>(allocate);
    g_begin = reinterpret_cast<void* (*)(void*)>(begin);
    g_end = reinterpret_cast<void (*)()>(end);
}
void probe_module(int i, uint64_t base, uint64_t size, uint64_t text_size, uint64_t eh_frame_hdr) {
    g_modules[i] = {base, size, text_size, eh_frame_hdr};
    if (!i) d1::cxx_runtime_init(base, size, eh_frame_hdr);
}
void probe_tls_image(uint64_t image, uint64_t size) {
    g_tls_image = reinterpret_cast<const void*>(image);
    g_tls_image_size = size;
}

// ---- a run
void probe_reset() {
    std::memset(g_arena, 0, sizeof g_arena);
    g_used = 0;
    g_fail_at = -1;
    g_events.clear();
}
void probe_fail(int64_t at, int after) {
    g_fail_at = at;
    g_fail_after = after != 0;
    g_allocations = 0;
}
int64_t probe_allocations() { return g_allocations; }
const void* probe_heap() { return &g_heap; }
uint64_t probe_call(uint64_t f, uint64_t a, uint64_t b, uint64_t c, uint64_t* kept) {
    if (_setjmp(g_run)) {
        *kept = 1;
        return kTerminated;
    }
    return probe_checked_call(reinterpret_cast<void*>(f), a, b, c, kept);
}
uint64_t probe_events(const Event** events) {
    *events = g_events.data();
    return g_events.size();
}
uint64_t probe_arena(const char** arena) {
    *arena = g_arena;
    return g_used;
}

// ---- the unwind table: `count` rows of another decoder, each checked at its first and last address.
struct Row {
    uint64_t first, last;
    uint32_t cfa_reg;
    int32_t cfa_offset;
    uint32_t saved;
    int32_t offset[17];
};
int64_t probe_rows(const Row* rows, int64_t count, uint64_t base) {
    for (int64_t i = 0; i < count; ++i)
        for (uint64_t pc : {rows[i].first, rows[i].last}) {
            d1::CxxFrameRow row;
            if (!d1::cxx_runtime_frame_row(base + pc, row)) return i;
            if (row.cfa_reg != rows[i].cfa_reg || row.cfa_offset != rows[i].cfa_offset || row.saved != rows[i].saved) return i;
            for (int r = 0; r < 17; ++r)
                if (row.saved >> r & 1 && row.offset[r] != rows[i].offset[r]) return i;
        }
    return -1;
}
int probe_has_row(uint64_t pc) {
    d1::CxxFrameRow row;
    return d1::cxx_runtime_frame_row(pc, row);
}
}
