// The executable's C++ runtime (src/pc_cxx_runtime.cpp). Two sets of System V code throw and catch through it:
// three hand-written functions with hand-written unwind and exception tables in the executable's own encodings,
// shaped like its functions (throw (int), catch (...)), on both systems; and on Linux, where the compiler's own
// code is of the same kind, compiled C++ whose references to the ABI's entries are renamed to the runtime's.
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "nid.h"
#include "os.h"
#include "pc_cxx_runtime.h"
#if !D1_WINDOWS
#include <link.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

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

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "failed: %s (line %d)\n", #c, __LINE__); std::exit(1); } } while (0)

// What the executable's import slots are: a pointer, reached through a jump. The objects are copied, because the
// code below refers to them by address.
extern "C" {
void* rt_slots[11];
int64_t rt_class[6], rt_single[6], rt_multiple[6];
void* rt_int[2];
D1_SYSV void hand_caught(void* object);
D1_SYSV int hand_catch(int value);  // (hand-written, below)
D1_SYSV int hand_throw(int value);
D1_SYSV void hand_middle(int value);
extern const uint8_t hand_begin[], hand_end[], hand_header[];
}
static const char* const kFunctions[11] = {
    "__cxa_allocate_exception", "__cxa_throw", "__cxa_rethrow", "__cxa_begin_catch", "__cxa_end_catch",
    "__cxa_call_unexpected", "__gxx_personality_v0", "_Unwind_Resume", "_ZSt14_Xlength_errorPKc",
    "_ZSt14_Xout_of_rangePKc", "_ZSt11_Xbad_allocv"};
asm(R"(
    .text
    .macro slot name index
    .globl \name
\name:
    jmp *rt_slots+8*\index(%rip)
    .endm
    slot rt_allocate 0
    slot rt_throw 1
    slot rt_rethrow 2
    slot rt_begin 3
    slot rt_end 4
    slot rt_unexpected 5
    slot rt_personality 6
    slot rt_resume 7
    slot rt_length_error 8
    slot rt_out_of_range 9
    slot rt_bad_alloc 10
)");

// int hand_throw(int v): v >= 0 throws it, -1 a length_error, -2 an out_of_range, -3 a bad_alloc.
// void hand_middle(int v) throw (int): keeps a register across the call and has a cleanup.
// int hand_catch(int v): catch (...) { hand_caught(object); return -1000; }, inside a throw (int) as well for v != -1.
asm(R"(
    .data
    .balign 8
hand_personality_slot: .quad rt_personality
hand_int_slot: .quad rt_int
hand_text: .asciz "a text longer than sixteen characters"
    .globl hand_cleanups
hand_cleanups: .long 0
    .text
    .globl hand_begin, hand_end, hand_header, hand_catch, hand_middle, hand_throw
    .balign 16, 0x90
hand_begin:
hand_throw:
    push %rbp
    mov %rsp, %rbp
    push %rbx
    push %rax
    mov %edi, %ebx
    cmp $-1, %ebx
    je 1f
    cmp $-2, %ebx
    je 2f
    cmp $-3, %ebx
    je 3f
    mov $4, %edi
    call rt_allocate
    mov %ebx, (%rax)
    xor %ebx, %ebx
    mov hand_int_slot(%rip), %rsi
    mov %rax, %rdi
    xor %edx, %edx
    call rt_throw
1:  lea hand_text(%rip), %rdi
    call rt_length_error
2:  lea hand_text+30(%rip), %rdi
    call rt_out_of_range
3:  call rt_bad_alloc
hand_throw_end:
    .balign 16, 0x90
hand_middle:
    push %rbp
    mov %rsp, %rbp
    push %rbx
    push %rax
    lea hand_cleanups(%rip), %rbx
4:  call hand_throw
5:  ud2
6:  test %edx, %edx
    jns 7f
    mov %rax, %rdi
    call rt_unexpected
7:  lock incl (%rbx)
    mov %rax, %rdi
    call rt_resume
hand_middle_end:
    .balign 16, 0x90
hand_catch:
    push %rbp
    mov %rsp, %rbp
    push %rbx
    push %rax
    mov $0x1234567, %ebx
    test %edi, %edi
    js 9f
8:  call hand_middle
9:  call hand_throw
10: ud2
11: mov %rax, %rdi
    call rt_begin
    mov %rax, %rdi
    call hand_caught
    call rt_end
    cmp $0x1234567, %ebx
    jne 10b
    mov $-1000, %eax
    add $8, %rsp
    pop %rbx
    pop %rbp
    ret
hand_catch_end:
hand_end:
    .balign 4, 0
hand_middle_table:
    .byte 0xff, 0x9b
    .uleb128 13f - 12f
12: .byte 0x03
    .uleb128 15f - 14f
14: .long 4b - hand_middle, 5b - 4b, 6b - hand_middle
    .byte 3
    .long 6b - hand_middle, hand_middle_end - 6b, 0
    .byte 0
15: .byte 0, 0, 0x7f, 0x7d
    .balign 4, 0
    .long hand_int_slot - .
13: .byte 1, 0
    .balign 4, 0
hand_catch_table:
    .byte 0xff, 0x9b
    .uleb128 17f - 16f
16: .byte 0x03
    .uleb128 19f - 18f
18: .long 8b - hand_catch, 10b - 8b, 11b - hand_catch
    .byte 1
    .long 11b - hand_catch, hand_catch_end - 11b, 0
    .byte 0
19: .byte 1, 0
    .balign 4, 0
    .long 0
17:
    .balign 4, 0
hand_common:
    .long 21f - 20f
20: .long 0
    .byte 1
    .asciz "zPLR"
    .byte 1, 0x78, 16, 7, 0x9b
    .long hand_personality_slot - .
    .byte 0x1b, 0x1b
    .byte 0x0c, 7, 8, 0x90, 1
    .balign 4, 0
21:
    .macro hand_entry name table
\name\()_entry:
    .long 23f - 22f
22: .long 22b - hand_common
    .long \name - ., \name\()_end - \name
    .byte 4
    .long \table
    .byte 0x41, 0x0e, 16, 0x86, 2, 0x43, 0x0d, 6, 0x41, 0x83, 3
    .balign 4, 0
23:
    .endm
    hand_entry hand_throw 0
    hand_entry hand_middle "hand_middle_table - ."
    hand_entry hand_catch "hand_catch_table - ."
    .long 0
hand_header:
    .byte 1, 0x1b, 0x03, 0x3b
    .long hand_common - ., 3
    .long hand_throw - hand_header, hand_throw_entry - hand_header
    .long hand_middle - hand_header, hand_middle_entry - hand_header
    .long hand_catch - hand_header, hand_catch_entry - hand_header
)");
extern "C" std::atomic<int> hand_cleanups;

static thread_local int64_t caught_value;  // an int, or
static thread_local std::string caught_text;  // a standard exception's what()
D1_SYSV void hand_caught(void* object) {
    if (caught_value != -1) {
        caught_value = *static_cast<int*>(object);
        return;
    }
    using What = D1_SYSV const char* (*)(void*);
    caught_text = (*static_cast<What**>(object))[2](object);
}
static int64_t catch_int(int v) {
    caught_value = 0;
    CHECK(hand_catch(v) == -1000);
    return caught_value;
}
static std::string catch_standard(int which) {
    caught_value = -1;
    CHECK(hand_catch(which) == -1000);
    return caught_text;
}
static void on_threads(int count, void (*run)(int)) {
    std::vector<std::thread> threads;
    for (int t = 0; t < count; ++t) threads.emplace_back(run, t);
    for (auto& t : threads) t.join();
}

static void hand_written() {
    d1::cxx_runtime_init(uint64_t(hand_begin), uint64_t(hand_end - hand_begin) + 4096, uint64_t(hand_header));
    CHECK(catch_int(77) == 77 && hand_cleanups == 1);
    CHECK(catch_standard(-1) == "a text longer than sixteen characters");
    CHECK(catch_standard(-2) == "racters");
    CHECK(catch_standard(-3) == "bad allocation");
    on_threads(8, [](int t) {
        for (int i = 0; i < 5000; ++i) {
            CHECK(catch_int(t * 10000 + i) == t * 10000 + i);
            CHECK(catch_standard(-1 - i % 3).size() == (i % 3 == 0 ? 37u : i % 3 == 1 ? 7u : 14u));
        }
    });
    CHECK(hand_cleanups == 40001);
    d1::CxxFrameRow row;
    CHECK(!d1::cxx_runtime_frame_row(uint64_t(&hand_written), row));
    CHECK(d1::cxx_runtime_frame_row(uint64_t(hand_begin), row) && row.cfa_reg == 7 && row.cfa_offset == 8);
    std::printf("hand-written functions: int, length_error, out_of_range, bad_alloc through a cleanup and throw (int), 8 threads: passed\n");
}

#if !D1_WINDOWS
// ------------------------------------------------------------------ compiled code
// (__cxa_get_exception_ptr is not among the executable's imports; catching by value needs it. It is libc.prx's,
// 0x4a530: the handler's address, 0x10 before the unwind header)
asm(R"(
    .text
rt_exception_ptr:
    mov -0x10(%rdi), %rax
    ret
    .set __cxa_get_exception_ptr, rt_exception_ptr
    .set __cxa_allocate_exception, rt_allocate
    .set __cxa_throw, rt_throw
    .set __cxa_rethrow, rt_rethrow
    .set __cxa_begin_catch, rt_begin
    .set __cxa_end_catch, rt_end
    .set __cxa_call_unexpected, rt_unexpected
    .set __gxx_personality_v0, rt_personality
    .set _Unwind_Resume, rt_resume
    .set _ZTVN10__cxxabiv117__class_type_infoE, rt_class
    .set _ZTVN10__cxxabiv120__si_class_type_infoE, rt_single
    .set _ZTVN10__cxxabiv121__vmi_class_type_infoE, rt_multiple
    .set _ZTIi, rt_int
)");
#define GUEST __attribute__((noinline))
namespace {
thread_local int destroyed, copies;
thread_local unsigned order;  // (the last guards that went, a digit each)
struct Guard {
    int id;
    ~Guard() { order = order * 10 + unsigned(id); }
};
struct Base { int b = 1; virtual ~Base() { ++destroyed; } Base() = default; Base(const Base& o) : b(o.b) { ++copies; } };
struct Side { int s = 2; virtual ~Side() = default; };
struct Derived : Base { int d = 3; };
struct Two : Side, Derived { int t = 4; };          // Base at an offset
struct Virtual : virtual Side, virtual Base { int v = 5; };  // through the vtable's offsets
struct Hidden : Side, private Base {};              // not a Base to a handler
struct Plain { double x[5]; };

GUEST void thrower(int kind) {
    Guard g{1};
    switch (kind) {
    case 0: throw 42;
    case 1: throw Derived{};
    case 2: throw Two{};
    case 3: throw Virtual{};
    case 4: throw Hidden{};
    case 5: throw Plain{{1, 2, 3, 4, 5}};
    }
}
// Keeps values in the callee-saved registers and an odd stack size over the call.
GUEST long middle(int kind, long a, long b, long c, long d, long e) {
    Guard g{2};
    volatile char room[333];
    room[kind] = char(kind);
    thrower(kind);
    return a * b + c * d + e + room[kind];
}
GUEST long outer(int kind) {
    Guard g{3};
    return middle(kind, kind + 1, kind + 2, kind + 3, kind + 4, kind + 5);
}
GUEST int by_reference(int kind) {
    try { outer(kind); }
    catch (int v) { return v; }
    catch (Base& b) { return 100 + b.b; }
    catch (const Side& s) { return 200 + s.s; }
    catch (...) { return 300; }
    return 0;
}
GUEST int by_value(int kind) {
    try { outer(kind); }
    catch (Side s) {  // (a copy, cut to its type)
        return 200 + s.s; }
    catch (Base b) { return 100 + b.b; }
    catch (Plain p) { return int(p.x[4]); }
    return 0;
}
GUEST int thrown_again(int kind) {
    try {
        try { outer(kind); }
        catch (Side&) { return -1; }
        catch (...) { Guard g{4}; throw; }
    } catch (Base& b) {
        b.b = 9;
        try { throw; } catch (Derived& d) { return 1000 + d.b + d.d; }
    } catch (int v) { return v + 1; }
    return 0;
}
GUEST int nested(int depth) {  // an exception thrown and caught in the handler of another
    try { throw depth; }
    catch (int v) {
        int inner = depth ? nested(depth - 1) : 0;
        try { throw Derived{}; } catch (Base& b) { inner += b.b; }
        try { throw; } catch (int w) { return w == v ? inner + v : -100000; }
    }
}
GUEST int replaced() {  // a new exception out of a handler
    try {
        try { throw Derived{}; } catch (Base&) { throw 5; }
    } catch (int v) { return v; }
}
GUEST long sum_in_loop(int n) {
    long total = 0;
    for (int i = 0; i < n; ++i)
        try { outer(i % 6); total += 1000; } catch (int v) { total += v; } catch (...) { ++total; }
    return total;
}
int compare_throws(const void*, const void*) { throw 6; }

void use_own_table() {
    dl_iterate_phdr([](dl_phdr_info* i, size_t, void*) {
        uint64_t size = 0, header = 0;
        for (int p = 0; p < i->dlpi_phnum; ++p) {
            const auto& h = i->dlpi_phdr[p];
            if (h.p_type == PT_LOAD) size = std::max<uint64_t>(size, h.p_vaddr + h.p_memsz);
            if (h.p_type == PT_GNU_EH_FRAME) header = i->dlpi_addr + h.p_vaddr;
        }
        // (a fixed-address executable starts at its first segment, which size counts from 0)
        d1::cxx_runtime_init(i->dlpi_addr, size, header);
        return 1;  // the first is the executable
    }, nullptr);
}
// Runs f in a child that must end by abort(), and returns what it wrote to stderr.
template <class F> std::string aborts(F f) {
    int pipe_fd[2];
    CHECK(pipe(pipe_fd) == 0);
    const pid_t child = fork();
    if (!child) {
        dup2(pipe_fd[1], 2);
        close(pipe_fd[0]);
        const rlimit none{0, 0};
        setrlimit(RLIMIT_CORE, &none);
        f();
        _exit(0);
    }
    close(pipe_fd[1]);
    std::string text;
    char b[512];
    for (ssize_t n; (n = read(pipe_fd[0], b, sizeof b)) > 0;) text.append(b, size_t(n));
    close(pipe_fd[0]);
    int status;
    waitpid(child, &status, 0);
    if (!WIFSIGNALED(status) || WTERMSIG(status) != SIGABRT) {
        std::fprintf(stderr, "the child ended with status %#x and wrote: %s\n", status, text.c_str());
        std::exit(1);
    }
    return text;
}
bool has(const std::string& text, const char* part) {
    if (text.find(part) != std::string::npos) return true;
    std::fprintf(stderr, "not in the child's log: \"%s\". The log:\n%s", part, text.c_str());
    return false;
}

void use_up_memory() {
    rlimit limit{256 << 20, 256 << 20};
    setrlimit(RLIMIT_AS, &limit);
    for (size_t size = 16 << 20; size >= 16; size /= 2)
        while (void* p = std::malloc(size)) *static_cast<void* volatile*>(p) = p;
}

void compiled() {
    use_own_table();
    CHECK(by_reference(0) == 42 && order == 123);
    CHECK(by_reference(1) == 101 && by_reference(2) == 101 && by_reference(3) == 101);
    CHECK(by_reference(4) == 202 && by_reference(5) == 300);
    CHECK(destroyed == 4 && copies == 0);  // (the four with a Base)
    order = destroyed = 0;
    CHECK(by_value(1) == 101 && copies == 1 && destroyed == 2);
    CHECK(by_value(2) == 202 && by_value(3) == 202 && by_value(5) == 5 && copies == 1);
    order = 0;
    CHECK(thrown_again(1) == 1012 && order == 1234);
    CHECK(thrown_again(0) == 43 && thrown_again(2) == -1);
    CHECK(nested(20) == 21 + 210);
    CHECK(replaced() == 5);
    static std::atomic<int> done;
    on_threads(8, [](int) { if (sum_in_loop(6000) == 1000 * 42 + 5000 && nested(30) == 31 + 465) ++done; });
    CHECK(done == 8);
    std::printf("compiled functions: base, virtual and private bases, by value, thrown again, nested, 8 threads: passed\n");

    std::string text = aborts([] { hand_throw(9); });
    CHECK(has(text, "uncaught exception of type int (9)") && has(text, "no handler"));
    text = aborts([] { hand_throw(-1); });
    CHECK(has(text, "uncaught exception of type std::length_error (a text longer than sixteen characters)"));
    // the handler is there, but qsort is between: an exception cannot pass it
    text = aborts([] {
        int two[2] = {2, 1};
        try { std::qsort(two, 2, sizeof(int), compare_throws); } catch (int) { _exit(7); }
    });
    CHECK(has(text, "uncaught exception of type int (6)") && has(text, "cannot pass it"));
    text = aborts([]() noexcept { outer(0); });
#ifndef __clang__  // (clang calls std::terminate from a handler of its own)
    CHECK(has(text, "it left a place that may not throw"));
#endif
    CHECK(has(aborts([] { reinterpret_cast<void (*)()>(rt_slots[4])(); }), "no exception caught"));
    CHECK(has(aborts([] { reinterpret_cast<void (*)()>(rt_slots[2])(); }), "no exception caught"));
    // memory runs out: the kept buffers serve, one after the other and at most 16 together
    text = aborts([] {
        use_up_memory();
        if (nested(14) != 15 + 105) _exit(8);
        if (sum_in_loop(600) != 100 * 42 + 500) _exit(9);
        nested(17);
    });
    CHECK(has(text, "out of memory attempting to allocate an exception"));
    d1::cxx_runtime_init(uint64_t(hand_begin), uint64_t(hand_end - hand_begin) + 4096, uint64_t(hand_header));
    text = aborts([] { hand_middle(-1); });
    CHECK(has(text, "a function threw std::length_error, which its exception specification excludes"));
    std::printf("stops: no handler, a host function in between, noexcept, no exception caught, out of memory, a violated specification: passed\n");
}
}  // namespace
#endif

int main() {
    for (int i = 0; i < 11; ++i) {
        rt_slots[i] = d1::native_cxx_runtime_import(d1::nid_of(kFunctions[i]), false);
        CHECK(rt_slots[i] && !d1::native_cxx_runtime_import(d1::nid_of(kFunctions[i]), true));
    }
    auto copy = [](void* to, size_t size, const char* name) {
        const void* from = d1::native_cxx_runtime_import(d1::nid_of(name), true);
        CHECK(from);
        std::memcpy(to, from, size);
    };
    copy(rt_class, 48, "_ZTVN10__cxxabiv117__class_type_infoE");
    copy(rt_single, 48, "_ZTVN10__cxxabiv120__si_class_type_infoE");
    copy(rt_multiple, 48, "_ZTVN10__cxxabiv121__vmi_class_type_infoE");
    copy(rt_int, 16, "_ZTIi");
    CHECK(!d1::native_cxx_runtime_import(d1::nid_of("__cxa_pure_virtual"), false));

    hand_written();
#if !D1_WINDOWS
    compiled();
#endif
    return 0;
}
