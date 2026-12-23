// Linker, import thunks, call tracing, TLS and crash reporting.
#include "runtime.h"
#include "pc_guest_tls.h"
#include "guest_call4_asm.h"
#include "host_heap.h"
#include "d1/image.h"

#include "os.h"
#if D1_WINDOWS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "crash_filter.h"
#else
#include <asm/prctl.h>
#include <pthread.h>
#include <dlfcn.h>
#include <signal.h>
#include <sys/syscall.h>
#include <ucontext.h>
#endif
#include <unistd.h>

#include <algorithm>
#include <utility>
#include <atomic>
#include <cstdarg>
#include <cstring>
#include <map>
#include <set>
#include <mutex>
#include <csignal>
#include <exception>
#include <stdexcept>
#include <unordered_map>

#include "hle.h"
#include "pc_libc_process.h"
#include "nid.h"

namespace d1 {

// ------------------------------------------------------------------ logging
// (recursive: the crash handler reports a fault that happened inside log, a bad %s, on the same thread)
static std::recursive_mutex g_log_mutex;
static FILE* g_log_file = nullptr;
void log_to_file(const std::string& path) {
    std::lock_guard lk(g_log_mutex);
    g_log_file = std::fopen(path.c_str(), "w");
}
void log(const char* fmt, ...) {
    std::lock_guard lk(g_log_mutex);
    va_list ap;
    va_start(ap, fmt);
    if (g_log_file) {
        va_list cp;
        va_copy(cp, ap);
        std::vfprintf(g_log_file, fmt, cp);
        va_end(cp);
        std::fputc('\n', g_log_file);
        std::fflush(g_log_file);
    }
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}

std::vector<HleEntry>& hle_registry() {
    static std::vector<HleEntry> r;
    return r;
}

Runtime& rt() {
    static Runtime r;
    return r;
}

// Names for NIDs we do not implement (generated from records/import_names.tsv).
static const std::pair<const char*, const char*> kImportNames[] = {
#include "import_names.inc"
};

std::string describe_addr(uint64_t a) {
    for (auto& m : rt().modules)
        if (m.contains(a)) {
            char b[160];
            std::snprintf(b, sizeof b, "%s+0x%llx", m.name.c_str(), (unsigned long long)(a - m.base));
            return b;
        }
#ifndef _WIN32
    // host code: library and nearest exported symbol
    Dl_info di{};
    if (dladdr(reinterpret_cast<void*>(a), &di) && di.dli_fname) {
        char b[512];
        const char* lib = std::strrchr(di.dli_fname, '/');
        std::snprintf(b, sizeof b, "0x%llx %s+0x%llx (%s)", (unsigned long long)a, lib ? lib + 1 : di.dli_fname,
                      (unsigned long long)(a - uint64_t(di.dli_fbase)), di.dli_sname ? di.dli_sname : "?");
        return b;
    }
#endif
    char b[32];
    std::snprintf(b, sizeof b, "0x%llx", (unsigned long long)a);
    return b;
}

// ------------------------------------------------------------------ import thunks + tracing
struct ImportInfo {
    std::string name;     // symbol name (or NID when unknown)
    std::string library;  // importing library name
    std::string importer; // module that imports it
    void* target;         // HLE function (traced) or nullptr (unimplemented)
    std::atomic<uint64_t> calls{0};
};
static std::vector<ImportInfo*> g_imports;

static std::atomic<uint64_t> g_seq{0};
struct TraceRec { uint64_t seq; uint32_t idx; uint32_t tid; uint64_t a0, a1, a2; };
static constexpr int kRing = 256;
static TraceRec g_ring[kRing];
static bool g_trace_all = false;
static bool g_abort_on_unimpl = false;

static uint32_t gettid32() { return os::thread_id(); }

// Called from d1_import_entry with the System V convention.
extern "C" D1_SYSV void d1_log_call(uint64_t idx, uint64_t* regs) {
    // regs: rdi, rsi, rdx, rcx, r8, r9
    ImportInfo* ii = g_imports[idx];
    uint64_t n = ii->calls.fetch_add(1);
    uint64_t s = g_seq.fetch_add(1);
    g_ring[s % kRing] = {s, uint32_t(idx), gettid32(), regs[0], regs[1], regs[2]};
    if (g_trace_all || (!ii->target && n < 3))
        log("[%u] %s %s(%#llx, %#llx, %#llx)%s", gettid32(), ii->target ? "call" : "UNIMPL",
            ii->name.c_str(), regs[0], regs[1], regs[2], ii->target ? "" : " -> 0");
    if (!ii->target && g_abort_on_unimpl) {
        log("aborting on first unimplemented import %s (%s)", ii->name.c_str(), ii->library.c_str());
        _exit(3);
    }
}

// Common entry for all import thunks. r11 = import index, r10 = target (0 = unimplemented).
// Saves integer + vector argument registers and AL (vararg count), logs, then tail-jumps.
extern "C" void d1_import_entry();
asm(R"(
    .text
    .globl d1_import_entry
d1_import_entry:
    push %rbp
    mov %rsp, %rbp
    and $-16, %rsp
    sub $208, %rsp
    mov %rdi, 0(%rsp)
    mov %rsi, 8(%rsp)
    mov %rdx, 16(%rsp)
    mov %rcx, 24(%rsp)
    mov %r8, 32(%rsp)
    mov %r9, 40(%rsp)
    mov %rax, 48(%rsp)
    mov %r10, 56(%rsp)
    movdqu %xmm0, 64(%rsp)
    movdqu %xmm1, 80(%rsp)
    movdqu %xmm2, 96(%rsp)
    movdqu %xmm3, 112(%rsp)
    movdqu %xmm4, 128(%rsp)
    movdqu %xmm5, 144(%rsp)
    movdqu %xmm6, 160(%rsp)
    movdqu %xmm7, 176(%rsp)
    mov %r11, %rdi
    mov %rsp, %rsi
    call d1_log_call
    mov 0(%rsp), %rdi
    mov 8(%rsp), %rsi
    mov 16(%rsp), %rdx
    mov 24(%rsp), %rcx
    mov 32(%rsp), %r8
    mov 40(%rsp), %r9
    mov 48(%rsp), %rax
    mov 56(%rsp), %r10
    movdqu 64(%rsp), %xmm0
    movdqu 80(%rsp), %xmm1
    movdqu 96(%rsp), %xmm2
    movdqu 112(%rsp), %xmm3
    movdqu 128(%rsp), %xmm4
    movdqu 144(%rsp), %xmm5
    movdqu 160(%rsp), %xmm6
    movdqu 176(%rsp), %xmm7
    mov %rbp, %rsp
    pop %rbp
    test %r10, %r10
    jz 1f
    jmp *%r10
1:
    xor %eax, %eax
    ret
)");

static uint8_t* g_thunk_mem = nullptr;
static size_t g_thunk_used = 0;
static constexpr size_t kThunkArea = 4 << 20;

static void* make_thunk(uint64_t idx, void* target, bool force_trace = false) {
    if (!g_thunk_mem) {
        g_thunk_mem = static_cast<uint8_t*>(os::alloc(0, kThunkArea, os::kRead | os::kWrite | os::kExec, false));
        if (!g_thunk_mem) throw std::runtime_error("cannot allocate import thunks");
    }
    if (g_thunk_used > kThunkArea - 48) throw std::runtime_error("import thunk area exhausted");
    uint8_t* p = g_thunk_mem + g_thunk_used;
    // Implemented imports jump straight to their implementation: the logging entry (register
    // save, two shared atomic counters, the crash-report ring) costs on every one of the
    // hundreds of thousands of import calls a second (semaphores, clocks, memory) and bounces
    // a cache line between all game threads. D1_TRACE / D1_CALL_STATS=1 keep the logging
    // entry (call ring in crash reports, import call counts).
    static const bool slow = getenv("D1_TRACE") || getenv("D1_CALL_STATS") || getenv("D1_ABORT_ON_UNIMPL");
    if (target && !slow && !force_trace) {
        uint8_t code[] = {0xFF, 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};  // jmp [rip+0] ; dq target
        uint64_t t = reinterpret_cast<uint64_t>(target);
        std::memcpy(code + 6, &t, 8);
        std::memcpy(p, code, sizeof code);
        g_thunk_used += 16;
        return p;
    }
    // mov r11, imm64 ; mov r10, imm64 ; jmp [rip+0] ; dq d1_import_entry
    uint8_t code[] = {0x49, 0xBB, 0, 0, 0, 0, 0, 0, 0, 0, 0x49, 0xBA, 0, 0, 0, 0, 0, 0, 0, 0,
                      0xFF, 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    uint64_t t = reinterpret_cast<uint64_t>(target), e = reinterpret_cast<uint64_t>(&d1_import_entry);
    std::memcpy(code + 2, &idx, 8);
    std::memcpy(code + 12, &t, 8);
    std::memcpy(code + 26, &e, 8);
    std::memcpy(p, code, sizeof code);
    g_thunk_used += 48;
    return p;
}

// ------------------------------------------------------------------ guest calls
// Guest code walks frame-pointer chains (callstack capture for allocation tracking) several
// levels deep. Calls into the guest start from a terminal frame whose saved rbp points to
// itself and whose return address is 0, so any walk ends cleanly instead of running into
// host frames.
asm(R"(
    .data
    .balign 16
    .globl d1_root_frame
d1_root_frame:
    .quad d1_root_frame
    .quad 0
    .text
    .globl d1_call_guest
d1_call_guest:
    push %rbp
    push %rbx
    mov %rsp, %rbx
    and $-16, %rsp
    lea d1_root_frame(%rip), %rbp
    mov %rdi, %rax
    mov %rsi, %rdi
    mov %rdx, %rsi
    mov %rcx, %rdx
    call *%rax
    mov %rbx, %rsp
    pop %rbx
    pop %rbp
    ret
)");

// Thread entry that scePthreadExit can leave early: d1_call_guest_exitable saves its stack
// pointer in *slot; d1_guest_exit(saved, value) returns from it with `value`, skipping the
// game's frames instead of unwinding them (they have no host unwind information).
asm(R"(
    .text
    .globl d1_call_guest_exitable
d1_call_guest_exitable:
    push %rbp
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp, (%rdx)
    mov %rsp, %rbx
    and $-16, %rsp
    lea d1_root_frame(%rip), %rbp
    mov %rdi, %rax
    mov %rsi, %rdi
    call *%rax
    mov %rbx, %rsp
1:
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp
    ret
    .globl d1_guest_exit
d1_guest_exit:
    mov %rdi, %rsp
    mov %rsi, %rax
    jmp 1b
)");

// ------------------------------------------------------------------ TLS
// PS4 (FreeBSD amd64, TLS variant II): fs:[0] is the TCB self-pointer and the main
// executable's static TLS block sits immediately below the TCB. Guest code reads the
// TCB with `mov r64, fs:[0]`. On Linux the loader rewrites that prefix to GS (glibc keeps
// FS) and GS points at the TCB. On Windows GS is the thread environment block, so the
// instruction becomes `mov r64, gs:[TlsSlots + 8*slot]`, a TlsAlloc slot holding the TCB:
// same length, no call, no stack use.
struct Tcb {
    Tcb* self;
    void* dtv;
    uint64_t reserved[30];
};
static uint64_t g_static_tls_size = 0;
static pc_tls::Image tls_image(const Module& m) {
    return {reinterpret_cast<const void*>(m.tls_init), m.tls_filesz, m.tls_memsz, m.tls_align};
}
#if D1_WINDOWS
static DWORD g_tls_slot = TLS_OUT_OF_INDEXES;
static uint32_t tls_slot_disp() {  // gs-relative offset of the slot in the TEB
    if (g_tls_slot == TLS_OUT_OF_INDEXES) {
        g_tls_slot = TlsAlloc();
        if (g_tls_slot >= 64) {
            if (g_tls_slot != TLS_OUT_OF_INDEXES) TlsFree(g_tls_slot);
            g_tls_slot = TLS_OUT_OF_INDEXES;
            throw std::runtime_error("no low TLS slot free for the guest TCB");
        }
    }
    return 0x1480 + g_tls_slot * 8;
}
#endif
static thread_local pc_tls::DynamicBlocks* t_dtv = nullptr;
static thread_local Tcb* t_tcb = nullptr;

void* tls_create_thread_block() {
    const Module& exe = rt().modules[0];
    // Static TLS size is published once by link_all, before guest threads start.
    auto block = std::make_unique<pc_tls::StaticBlock>(tls_image(exe), sizeof(Tcb));
    if (block->extent() != g_static_tls_size) throw std::logic_error("TLS layout mismatch");
    auto* tcb = new (block->tcb()) Tcb{};
    tcb->self = tcb;
    // Preserve the transitional process lifetime: host pthread-key destructors
    // can enter guest code after the thread trampoline has returned.
    (void)block.release();
    return tcb;
}

void tls_set_current(void* tcb) {
#if D1_WINDOWS
    if (!TlsSetValue(g_tls_slot, tcb)) throw std::runtime_error("TlsSetValue failed");
#else
    if (syscall(SYS_arch_prctl, ARCH_SET_GS, reinterpret_cast<uint64_t>(tcb)) != 0)
        throw std::runtime_error("arch_prctl(ARCH_SET_GS) failed");
#endif
    t_tcb = static_cast<Tcb*>(tcb);
}

// include/d1/image.h: the current guest thread's TCB (what the game reads at fs:[0]).
void* guest_thread_pointer() { return t_tcb; }

void tls_destroy_thread_block(void*) { /* leaked deliberately in the prototype */ }

// __tls_get_addr(tls_index*): dynamic TLS for modules loaded after the executable.
struct TlsIndex { uint64_t modid; uint64_t offset; };
static void* tls_get_addr(TlsIndex* ti) {
    if (!ti || !t_tcb || !ti->modid) return nullptr;
    const auto& modules = rt().modules;
    if (!modules.empty() && ti->modid == uint64_t(modules.front().tls_modid)) {
        if (ti->offset >= modules.front().tls_memsz) return nullptr;
        return reinterpret_cast<uint8_t*>(t_tcb) - g_static_tls_size + ti->offset;
    }
    for (const auto& m : modules) {
        if (uint64_t(m.tls_modid) != ti->modid) continue;
        try {
            if (!t_dtv) t_dtv = new pc_tls::DynamicBlocks;
            return t_dtv->get(ti->modid, ti->offset, tls_image(m));
        } catch (const std::bad_alloc&) {
            log("__tls_get_addr: allocation failed for module %llu", (unsigned long long)ti->modid);
            return nullptr;
        }
    }
    log("__tls_get_addr: unknown module id %llu", (unsigned long long)ti->modid);
    return nullptr;
}
HLE("__tls_get_addr", tls_get_addr)

static size_t patch_fs_tcb(Module& m) {
    // 64 [48|4C] 8B <modrm mod=00 rm=100> 25 00 00 00 00   mov r64, qword ptr fs:[0]
    size_t n = 0;
    auto* p = reinterpret_cast<uint8_t*>(m.text_lo);
    const size_t len = m.text_hi - m.text_lo;
    for (size_t i = 0; i + 9 <= len; ++i) {
        if (p[i] == 0x64 && (p[i + 1] == 0x48 || p[i + 1] == 0x4C) && p[i + 2] == 0x8B &&
            (p[i + 3] & 0xC7) == 0x04 && p[i + 4] == 0x25 && !p[i + 5] && !p[i + 6] && !p[i + 7] && !p[i + 8]) {
            p[i] = 0x65;  // FS -> GS
#if D1_WINDOWS
            const uint32_t disp = tls_slot_disp();
            std::memcpy(p + i + 5, &disp, 4);
#endif
            ++n;
        }
    }
    return n;
}

// ------------------------------------------------------------------ linker
void* native_libc_leaf(const std::string& nid, bool include_math); // pc_libc_imports.cpp
void* native_cxxabi_import(const std::string& nid);                // pc_cxxabi.cpp
void* native_cxx_runtime_import(const std::string& nid, bool is_object);  // pc_cxx_runtime.cpp
void* native_stdio_import(const std::string& nid, bool is_object);        // pc_libc_stdio.cpp
void* native_text_import(const std::string& nid, bool is_object);         // pc_libc_text.cpp

// The C and C++ runtime the executable imports as "libc" (the console's libc.prx, which is not loaded): all of it
// is native code.
static void* native_c_runtime(const std::string& nid, bool is_object) {
    if (!is_object) {
        if (void* p = native_libc_leaf(nid, true)) return p;
        if (void* p = native_heap_import(nid.c_str())) return p;
        if (void* p = native_cxxabi_import(nid)) return p;
    }
    if (void* p = native_process_import(nid, is_object)) return p;
    if (void* p = native_stdio_import(nid, is_object)) return p;
    if (void* p = native_text_import(nid, is_object)) return p;
    return native_cxx_runtime_import(nid, is_object);
}

// Imports whose only callers in the executable are replaced: bound to an entry that stops the game with the
// import's name if anything ever reaches it, instead of to the HLE's code. Each
// is retired only when every one of its callers (every CALL of its stub; nothing takes the stub's address)
// has an enhanced override linked (the one exception, ATRAC9's, is explained at its rows); in a faithful
// build it stays bound as before.
struct RetiredImport {
    const char* lib;
    const char* name;
    const char* patch;
    uint32_t callers[9];
};
static constexpr RetiredImport kRetired[] = {
    {"libc", "sceLibcMspaceCreate", "P0066", {0x2450}},
    {"libc", "sceLibcMspaceDestroy", "P0066", {0x2510}},
    {"libc", "sceLibcMspaceMalloc", "P0066", {0x2550}},
    {"libc", "sceLibcMspaceFree", "P0066", {0x2570}},
    {"libc", "sceLibcMspaceCalloc", "P0066", {0x2590}},
    {"libc", "sceLibcMspaceRealloc", "P0066", {0x25b0}},
    {"libc", "sceLibcMspaceMemalign", "P0066", {0x25d0}},
    {"libc", "sceLibcMspacePosixMemalign", "P0066", {0x25f0}},
    {"libc", "sceLibcMspaceReallocalign", "P0066", {0x2610}},
    {"libc", "sceLibcMspaceMallocStats", "P0066", {0x2630}},
    {"libc", "sceLibcMspaceMallocStatsFast", "P0066", {0x2650}},
    {"libc", "sceLibcMspaceMallocUsableSize", "P0066", {0x2670}},
    // the console's direct memory and virtual ranges: user_malloc_init / finalize (P0066), region_commit,
    // region_reserve, page_alloc, page_free (P0063)
    {"libkernel", "sceKernelGetDirectMemorySize", "P0063, P0066", {0x2450, 0xb4630, 0x1279200}},
    {"libkernel", "sceKernelAllocateDirectMemory", "P0063, P0066", {0x2450, 0xb4630, 0x1279200}},
    {"libkernel", "sceKernelMapDirectMemory", "P0063, P0066", {0x2450, 0xb4630, 0x1279200}},
    {"libkernel", "sceKernelReleaseDirectMemory", "P0063, P0066", {0x2510, 0x1279290}},
    {"libkernel", "sceKernelReserveVirtualRange", "P0063", {0xb4780}},
    {"libkernel", "sceKernelSetVirtualRangeName", "P0063", {0xb4630, 0xb4780}},
    // the memory queries: memory_report_refresh, page_free; crc32_lanes_update_checked, hash_update_checked
    {"libkernel", "sceKernelVirtualQuery", "P0063, P0072", {0x58490, 0x1279290}},
    {"libkernel", "sceKernelQueryMemoryProtection", "P0072", {0x2aec30, 0x2aed70}},
    // the engine's clocks and thread naming: clock_ticks, wall_clock_us (P0076); thread_set_name (P0075)
    {"libkernel", "sceKernelReadTsc", "P0076", {0x68e80}},
    {"libkernel", "sceKernelClockGettime", "P0076", {0x89bf0}},
    {"libkernel", "scePthreadRename", "P0075", {0xf7e40}},
    // the engine's platform file layer (P0077): file_operation_done, file_platform_init / shutdown,
    // file_delete, file_read, file_write, directory_delete, file_size; temp_storage_mount
    {"libSceFios2", "sceFiosOpGetActualCount", "P0077", {0x802e0}},
    {"libSceFios2", "sceFiosOpDelete", "P0077", {0x802e0}},
    {"libSceFios2", "sceFiosInitialize", "P0077", {0x803a0}},
    {"libSceFios2", "sceFiosTerminate", "P0077", {0x804c0}},
    {"libSceFios2", "sceFiosDeleteSync", "P0077", {0x80640, 0x8a1a0}},
    {"libSceFios2", "sceFiosFHPread", "P0077", {0x80670}},
    {"libSceFios2", "sceFiosFHPwrite", "P0077", {0x80740}},
    {"libSceFios2", "sceFiosDirectoryDeleteSync", "P0077", {0x807f0}},
    {"libSceFios2", "sceFiosFHGetSize", "P0077", {0x809f0}},
    // Havok's files (P0111), with the engine's own (P0077): file_open, file_close, temp_storage_mount. All of FIOS is gone.
    // (Havok's 00c3e6b0, which opened a file to write, is reached only from 00c37590.)
    {"libSceFios2", "sceFiosFHOpenSync", "P0077, P0111", {0x805a0, 0x8a1a0, 0xc37590, 0xc3e990}},
    {"libSceFios2", "sceFiosFHCloseSync", "P0077, P0111", {0x80610, 0x8a1a0, 0xc3e790, 0xc3e800, 0xc3e840, 0xc3ea70, 0xc3eae0}},
    {"libSceFios2", "sceFiosFHWriteSync", "P0077, P0111", {0x8a1a0, 0xc3e840}},
    {"libSceFios2", "sceFiosFHReadSync", "P0111", {0xc3eb20, 0xc3eb60}},
    {"libSceFios2", "sceFiosFHSeek", "P0111", {0xc3e960, 0xc3eb60, 0xc3ebc0}},
    {"libSceFios2", "sceFiosFHTell", "P0111", {0xc3e980}},
    {"libSceFios2", "sceFiosFHSyncSync", "P0111", {0xc3e930}},
    {"libSceFios2", "sceFiosStatSync", "P0111", {0xc37610, 0xc37830}},
    {"libSceFios2", "sceFiosFileDeleteSync", "P0111", {0xc375d0}},
    {"libSceFios2", "sceFiosDirectoryCreate", "P0111", {0xc375f0}},
    {"libSceFios2", "sceFiosDHOpenSync", "P0111", {0xc37690}},
    {"libSceFios2", "sceFiosDHReadSync", "P0111", {0xc37830}},
    {"libSceFios2", "sceFiosDHCloseSync", "P0111", {0xc37790, 0xc37830, 0xc379c0}},
    {"libSceAppContent", "sceAppContentTemporaryDataMount2", "P0077", {0x8a1a0}},
    {"libSceAppContent", "sceAppContentTemporaryDataUnmount", "P0077", {0x8a1a0}},
    {"libSceAppContent", "sceAppContentTemporaryDataGetAvailableSpaceKb", "P0077", {0x8a1a0}},
    // the engine's descriptor file API (P0079): fs_write, fs_puts, fs_copy; fs_gets, fs_at_end, fs_seek,
    // fs_tell; fs_truncate; fs_rmdir (libc.prx's own imports of them stay)
    {"libkernel", "sceKernelWrite", "P0079", {0x8cab0, 0x8cc40, 0x8d140}},
    {"libkernel", "sceKernelLseek", "P0079", {0x8caf0, 0x8cdf0, 0x8ce80, 0x8cea0}},
    {"libkernel", "sceKernelTruncate", "P0079", {0x8ccf0}},
    {"libkernel", "sceKernelRmdir", "P0079", {0x8cf90}},
    // the engine's gamepad module and boot-time button check (P0081): the PC controller device
    {"libScePad", "scePadInit", "P0081", {0x8a040, 0xada40}},
    {"libScePad", "scePadOpen", "P0081", {0x8a040, 0xada40}},
    {"libScePad", "scePadRead", "P0081", {0x8a040}},
    {"libScePad", "scePadClose", "P0081", {0x8a040, 0xada40, 0xadbd0}},
    {"libScePad", "scePadReadState", "P0081", {0xae0c0}},
    {"libScePad", "scePadGetControllerInformation", "P0081", {0xada40, 0xae0c0}},
    {"libScePad", "scePadSetVibration", "P0081", {0xae260}},
    {"libScePad", "scePadSetLightBar", "P0081", {0xae390}},
    // the brightness setting (P0088): display_gamma_apply
    {"libSceVideoOut", "sceVideoOutColorSettingsSetGamma_", "P0088", {0x7e0d70}},
    {"libSceVideoOut", "sceVideoOutAdjustColor_", "P0088", {0x7e0d70}},
    // Wwise's sinks and audio frame (P0085): sink_open, sink_close, audio_frame
    {"libSceAudioOut", "sceAudioOutInit", "P0085", {0xf03960}},
    {"libSceAudioOut", "sceAudioOutOpen", "P0085", {0xf03960}},
    {"libSceAudioOut", "sceAudioOutSetVolume", "P0085", {0xf03960}},
    {"libSceAudioOut", "sceAudioOutOutput", "P0085", {0xf03af0}},
    {"libSceAudioOut", "sceAudioOutClose", "P0085", {0xf03af0}},
    {"libSceAudioOut", "sceAudioOutOutputs", "P0085", {0xf03550}},
    // the hardware decoder, started, stopped and run by sound_engine_start, sound_engine_stop and audio_frame.
    // Its other callers (the ATRAC9 voices, 00f03e70, 00f03ee0, 00f1c3b0, 00f1c7e0) are reached only through the
    // codec sound_engine_start registered: the callers here are what makes them reachable.
    {"libSceAjm", "sceAjmInitialize", "P0085", {0xf034a0}},
    {"libSceAjm", "sceAjmModuleRegister", "P0085", {0xf034a0}},
    {"libSceAjm", "sceAjmModuleUnregister", "P0085", {0xf034e0}},
    {"libSceAjm", "sceAjmFinalize", "P0085", {0xf034e0}},
    {"libSceAjm", "sceAjmBatchStartBuffer", "P0085", {0xf03550}},
    {"libSceAjm", "sceAjmBatchWait", "P0085", {0xf03550}},
    {"libSceAjm", "sceAjmBatchErrorDump", "P0085", {0xf03550}},
    {"libSceAjm", "sceAjmInstanceCreate", "P0085", {0xf034a0}},
    {"libSceAjm", "sceAjmInstanceDestroy", "P0085", {0xf034a0}},
    {"libSceAjm", "sceAjmBatchJobControlBufferRa", "P0085", {0xf034a0}},
    {"libSceAjm", "sceAjmBatchJobRunSplitBufferRa", "P0085", {0xf034a0}},
    // The system software: the engine asks the PC (native_system.h).
    {"libSceCommonDialog", "sceCommonDialogInitialize", "P0095", {0x2280}},
    {"libSceSystemServiceSuspend", "sceSystemServiceEnableSuspendNotification", "P0095", {0x2280}},
    {"libSceSystemServiceSuspend", "sceSystemServiceDeclareReadyForSuspend", "P0095", {0x67490}},
    {"libSceSystemService", "sceSystemServiceReceiveEvent", "P0095", {0x295460}},
    {"libSceSystemService", "sceSystemServiceParamGetInt", "P0095", {0x291870}},
    {"libSceSystemService", "sceSystemServiceHideSplashScreen", "P0095", {0x7e56c0}},
    {"libSceGnmDriver", "sceGnmSubmitDone", "P0095", {0x7e56c0, 0x5b0e0}},
    {"libSceImeDialog", "sceImeDialogInit", "P0096", {0x295f10}},
    {"libSceImeDialog", "sceImeDialogGetStatus", "P0096", {0x295d80}},
    {"libSceImeDialog", "sceImeDialogGetResult", "P0096", {0x295d80}},
    {"libSceImeDialog", "sceImeDialogTerm", "P0096", {0x295d80}},
    {"libSceImeDialog", "sceImeDialogAbort", "P0096", {0x295d80}},
    {"libSceNpTrophy", "sceNpTrophyGetTrophyUnlockState", "P0097", {0x2f28a0}},
    // Voice chat (native_voice.h). The ports' own functions (00b47ba0..00b48040) and the thread that used them
    // (00b4a430, which 00b48280 starts) are reached from these alone.
    {"libSceVoice", "sceVoiceInit", "P0098", {0xb48280}},
    {"libSceVoice", "sceVoiceGetResourceInfo", "P0098", {0xb48280}},
    {"libSceVoice", "sceVoiceStart", "P0098", {0xb48280}},
    {"libSceVoice", "sceVoiceCreatePort", "P0098", {0xb48280}},
    {"libSceVoice", "sceVoiceConnectIPortToOPort", "P0098", {0xb48280}},
    {"libSceVoice", "sceVoiceStop", "P0098", {0xb489b0}},
    {"libSceVoice", "sceVoiceEnd", "P0098", {0xb489b0}},
    {"libSceVoice", "sceVoiceDeletePort", "P0098", {0xb489b0}},
    {"libSceVoice", "sceVoiceDisconnectIPortFromOPort", "P0098", {0xb489b0}},
    {"libSceVoice", "sceVoiceGetPortAttr", "P0098", {0xb48ea0}},
    {"libSceVoice", "sceVoiceResetPort", "P0098", {0xb48f80, 0xb4c260}},
    {"libSceVoice", "sceVoiceSetVolume", "P0098", {0xb4c260, 0xb49c00}},
    {"libSceVoice", "sceVoiceSetMuteFlag", "P0098", {0xb48f80, 0xb49040, 0xb49210, 0xb49290, 0xb490d0, 0xb49550, 0xb49640, 0xb4c260, 0xb48280}},
    {"libSceVoice", "sceVoiceGetPortInfo", "P0098", {0xb49310, 0xb4c260, 0xb499a0, 0xb48280}},
    {"libSceVoice", "sceVoiceReadFromOPort", "P0098", {0xb49310, 0xb48280}},
    {"libSceVoice", "sceVoiceWriteToIPort", "P0098", {0xb4c260, 0xb48280}},
    {"libSceNpParty", "sceNpPartyTerminate", "P0098", {0xb489b0}},
    {"libSceNpParty", "sceNpPartyCheckCallback", "P0098", {0xb48ea0}},
    {"libSceUserService", "sceUserServiceGetLoginUserIdList", "P0098", {0xb48280}},
    // Who plays: the settings' name and the port's server (native_identity.h). The online questions' jobs (01014d40, 01014f10,
    // 00247950, 00247d60, 00248020) are only made by 00245f30 and queued by the users' functions; 0122a8b0..0122c070 are the
    // auth client 002a6a00 made. The NP Toolkit's auth service (00fb9ed0) answers messages 0x64 and 0x65, which nothing sends.
    {"libSceNpManager", "sceNpGetState", "P0105", {0x2467a0, 0x79f850}},
    {"libSceNpManager", "sceNpGetGamePresenceStatus", "P0101", {0x2467a0}},
    {"libSceNpManager", "sceNpNotifyPlusFeature", "P0101", {0x2467a0}},
    {"libSceNpManager", "sceNpGetAccountCountry", "P0101", {0x2473e0}},
    {"libSceNpManager", "sceNpCreateRequest", "P0101", {0x247470}},
    {"libSceNpManager", "sceNpCheckNpAvailability", "P0101", {0x247470, 0x2467a0}},
    {"libSceNpManager", "sceNpCheckPlus", "P0101", {0x245f30, 0x2467a0, 0x246060, 0x2472d0, 0x247340, 0x247f60}},
    {"libSceNpManager", "sceNpGetParentalControlInfo", "P0101", {0x245f30, 0x2467a0, 0x247f60}},
    {"libSceNpManager", "sceNpCreateAsyncRequest", "P0101", {0x245f30, 0x2467a0, 0x246060, 0x2472d0, 0x247340, 0x247f60}},
    {"libSceNpManager", "sceNpPollAsync", "P0101", {0x245f30, 0x2467a0, 0x246060, 0x2472d0, 0x247340, 0x247f60}},
    {"libSceNpManager", "sceNpAbortRequest", "P0101", {0x245f30, 0x2467a0, 0x246060, 0x2472d0, 0x247340, 0x247f60}},
    {"libSceNpManager", "sceNpDeleteRequest", "P0101", {0x245f30, 0x2467a0, 0x246060, 0x2472d0, 0x247340, 0x247f60, 0x247470}},
    {"libSceNpAuth", "sceNpAuthCreateAsyncRequest", "P0101", {0x2a6a00}},
    {"libSceNpAuth", "sceNpAuthCreateRequest", "P0101", {0x2a6a00}},
    {"libSceNpAuth", "sceNpAuthGetAuthorizationCode", "P0101", {0x2a6a00}},
    {"libSceNpAuth", "sceNpAuthPollAsync", "P0101", {0x2a6a00}},
    {"libSceNpAuth", "sceNpAuthDeleteRequest", "P0101", {0x2a6a00}},
    {"libSceNpCommerce", "sceNpCommerceDialogGetStatus", "P0101", {0x246560}},
    {"libSceUserService", "sceUserServiceTerminate", "P0101", {0x246560}},
    {"libSceUserService", "sceUserServiceInitialize", "P0101", {0x245f30, 0x687d0, 0x8a040, 0xada40}},
    {"libSceUserService", "sceUserServiceGetUserName", "P0101", {0x2467a0, 0x687d0}},
    {"libSceSystemService", "sceSystemServiceGetStatus", "P0105", {0x79f850, 0x67490, 0x295460, 0x295d80, 0x296010}},
    {"libSceErrorDialog", "sceErrorDialogInitialize", "P0105", {0x79f850}},
    {"libSceErrorDialog", "sceErrorDialogOpen", "P0105", {0x79f850}},
    // What is installed (P0104). 000bbe60, 000bbd50 and 000bc0a0 are reached only through the job 000bb950 or 000bbc10
    // makes, 001e59e0, 001e5a30 and 001e5af0 only through the object 001e58e0 makes: their makers are the callers here.
    {"libSceAppContent", "sceAppContentInitialize", "P0104", {0x8a040}},
    {"libSceAppContent", "sceAppContentDownloadDataGetAvailableSpaceKb", "P0104", {0x8a040, 0x8a470}},
    {"libSceAppContent", "sceAppContentDownloadDataFormat", "P0104", {0xbb170}},
    {"libSceAppContent", "sceAppContentAddcontMount", "P0104", {0xbc4d0, 0xbb950}},
    {"libSceAppContent", "sceAppContentAddcontUnmount", "P0104", {0xbb060, 0xbc640, 0xbb950}},
    {"libSceAppContent", "sceAppContentGetAddcontInfoList", "P0104", {0xbb950, 0xbbc10}},
    {"libSceAppContent", "sceAppContentGetEntitlementKey", "P0104", {0xbbc10}},
    {"libSceAppContent", "sceAppContentAppParamGetInt", "P0104", {0x296990}},
    {"libScePlayGo", "scePlayGoInitialize", "P0104", {0xbad30}},
    {"libScePlayGo", "scePlayGoTerminate", "P0104", {0xbacc0}},
    {"libScePlayGo", "scePlayGoOpen", "P0104", {0xbad30, 0x1e58e0}},
    {"libScePlayGo", "scePlayGoClose", "P0104", {0xbad30, 0x1e58e0}},
    {"libScePlayGo", "scePlayGoSetLanguageMask", "P0104", {0xbad30}},
    {"libScePlayGo", "scePlayGoGetToDoList", "P0104", {0xbad30, 0x1e58e0}},
    {"libScePlayGo", "scePlayGoGetInstallSpeed", "P0104", {0x1e58e0}},
    {"libScePlayGo", "scePlayGoSetInstallSpeed", "P0104", {0x1e58e0}},
    {"libScePlayGo", "scePlayGoGetEta", "P0104", {0x1e58e0}},
    {"libScePlayGo", "scePlayGoGetProgress", "P0104", {0x1e58e0}},
    // Crashes (P0108): 000be840, 000c0a30 and 000c0ae0 are reached only from 000be7f0. The GPU's: 008061a0.
    {"libSceCoredump", "sceCoredumpRegisterCoredumpHandler", "P0108", {0xbe7f0}},
    {"libSceCoredump", "sceCoredumpWriteUserData", "P0108", {0xbe7f0}},
    {"libSceCoredump", "sceCoredumpConfigDumpMode", "P0108", {0xc0cd0}},
    {"libkernel_exception", "sceKernelInstallExceptionHandler", "P0108", {0xbe7f0}},
    {"libkernel_exception", "sceKernelRemoveExceptionHandler", "P0108", {0xbe7f0, 0xbe970}},
    {"libkernel_exception", "sceKernelAddGpuExceptionEvent", "P0041", {0x8061a0}},
    // the engine's and DemonWare's sockets (P0103) and the engine's questions about the network (P0107). An address here that
    // is not itself the import's caller (0x2e6ce0 and so on) is the only way to it.
    {"libScePosix", "socket", "P0103", {0xa0310}},
    {"libScePosix", "recv", "P0103", {0xa0400}},
    {"libScePosix", "shutdown", "P0103", {0xa0410}},
    {"libScePosix", "close", "P0103", {0xa0420}},
    {"libScePosix", "select", "P0103", {0x2e7410, 0x2e77a0, 0x2e78c0}},       // through 0xa0440
    {"libScePosix", "recvfrom", "P0103", {0xa0450}},
    {"libScePosix", "accept", "P0103", {0xa04d0}},
    {"libScePosix", "listen", "P0103", {0xa0530}},
    {"libScePosix", "connect", "P0103", {0x2e6ce0}},                          // through 0xa0540
    {"libScePosix", "bind", "P0103", {0xa0570}},
    {"libScePosix", "getsockopt", "P0103", {0x2e78c0}},                       // through 0xa05d0
    {"libScePosix", "setsockopt", "P0103", {0x2e6910, 0xa06b0, 0xa0700}},     // the first through 0xa05e0
    {"libScePosix", "sendto", "P0103", {0xa05f0}},
    {"libScePosix", "getsockname", "P0103", {0xa0650}},
    {"libSceNet", "sceNetSend", "P0103", {0xa0340, 0x12a9e50}},
    {"libSceNet", "sceNetSendmsg", "P0103", {0xa0350}},
    {"libSceNet", "sceNetGetSockInfo", "P0103", {0xa0a10}},
    {"libSceNet", "sceNetSocket", "P0103", {0x123f870, 0x12a99d0}},
    {"libSceNet", "sceNetSetsockopt", "P0103", {0x123f870, 0x1240180, 0x12401d0, 0x12a99d0}},
    // 14 callers, more than a row has room for: also 0x12a99d0, 0x12a9b60, 0x12a9c80, 0x12a9e50, 0x12a9f00, 0x12a9f80,
    // 0x12aa0a0, all overridden with P0103 (make the array longer, or split the row)
    {"libSceNet", "sceNetErrnoLoc", "P0103", {0x123f870, 0x123faf0, 0x123fbc0, 0x123fcf0, 0x123fdf0, 0x123ff10, 0x123ffd0, 0x12a99d0, 0x12aa0a0}},
    {"libSceNet", "sceNetSocketClose", "P0103", {0x123f870, 0x123fac0, 0x12a99d0, 0x12a9b40}},
    {"libSceNet", "sceNetHtons", "P0103", {0x123faf0, 0x123fbc0, 0x12a9b60, 0x12a9c80, 0x12a9da0}},
    {"libSceNet", "sceNetNtohs", "P0103", {0x123fcf0, 0x12a9da0}},
    {"libSceNet", "sceNetBind", "P0103", {0x123faf0, 0x12a9b60}},
    {"libSceNet", "sceNetSendto", "P0103", {0x123fbc0}},
    {"libSceNet", "sceNetRecvfrom", "P0103", {0x123fcf0}},
    {"libSceNet", "sceNetResolverCreate", "P0103", {0x123fdf0}},
    {"libSceNet", "sceNetResolverDestroy", "P0103", {0x123ff10}},
    {"libSceNet", "sceNetResolverStartNtoa", "P0103", {0x123ffd0}},
    {"libSceNet", "sceNetResolverAbort", "P0103", {0x1240170}},
    {"libSceNet", "sceNetInetNtop", "P0103", {0x12402d0, 0x1240310}},
    {"libSceNet", "sceNetListen", "P0103", {0x12a9b60}},
    {"libSceNet", "sceNetConnect", "P0103", {0x12a9c80}},
    {"libSceNet", "sceNetAccept", "P0103", {0x12a9da0}},
    {"libSceNet", "sceNetRecv", "P0103", {0x12a9f00}},
    {"libSceNet", "sceNetGetsockopt", "P0103", {0x12a9f80, 0x12aa0a0}},
    {"libSceNet", "sceNetEpollCreate", "P0103", {0x12aa0a0}},
    {"libSceNet", "sceNetEpollControl", "P0103", {0x12aa0a0}},
    {"libSceNet", "sceNetEpollWait", "P0103", {0x12aa0a0}},
    {"libSceNet", "sceNetEpollDestroy", "P0103", {0x12aa0a0}},
    {"libSceNet", "sceNetGetMacAddress", "P0107", {0x68910}},
    // the engine's scattered kernel and platform calls (P0119, P0120)
    {"libkernel", "sceKernelMprotect", "P0119", {0x7ebc40, 0x7eced0}},
    {"libkernel", "sceKernelGetModuleList", "P0119", {0x2aee30, 0xbe7f0}},  // (the second through 000be840)
    {"libkernel", "sceKernelGetModuleInfo", "P0119", {0x2aee30, 0xbe7f0}},
    // also the file API's (P0079): 0x8ca70, 0x8cab0, 0x8caf0, 0x8cc40, 0x8cdd0
    {"libkernel", "__error", "P0119", {0xb5b60, 0xb69e0, 0xb6b70, 0x8cdf0, 0x8cea0, 0x8d140, 0xa0270}},
    {"libkernel", "sceKernelRead", "P0079, P0104, P0106", {0x8ca70, 0x8caf0, 0x8d140, 0xbb950, 0x294bb0}},  // (000bbd50 through 000bb950's job)
    {"libkernel", "sceKernelSleep", "P0108", {0xbe7f0}},
    {"libkernel", "scePthreadCancel", "P0119", {}},  // (0123f490, which only 01228ea0 calls, which nobody does)
    {"libkernel", "sceKernelWaitEqueue", "P0041", {0x7e5330, 0x7e5450, 0x8061a0}},  // (the watchdog's loop 008062a0: only 008061a0 starts it)
    {"libkernel", "sceKernelGetEventData", "P0041", {0x8061a0}},
    {"libSceNetCtl", "sceNetCtlGetInfo", "P0120", {0x9c3d0, 0x2eaae0, 0x2e82f0, 0x2e8390, 0x2e8400, 0xaeb850, 0x294bb0}},
    {"libSceNet", "sceNetInetPton", "P0120", {0x2eaae0, 0x2e46d0, 0x1240240, 0x1240270, 0x12402a0}},
    {"libSceNpManager", "sceNpCheckCallback", "P0119", {0x2c1010, 0x295460, 0x294bb0}},
    {"libSceNpManager", "sceNpSetContentRestriction", "P0119", {0x2962a0}},
    // Bungie's web API tests (002c2350..002c4ec0) call these three too; nothing runs them (docs/findings-log.md).
    {"libSceNpManager", "sceNpSetNpTitleId", "P0106", {0x294bb0}},
    {"libSceNpManager", "sceNpGetOnlineId", "P0101, P0106", {0x2467a0, 0x247470, 0x2a6a00, 0x294bb0}},
    {"libSceRtc", "sceRtcGetCurrentTick", "P0106", {0x294bb0}},
    // 002b5930 and 002bc390 are the run functions of the store's and the profiles' jobs, which only 0023afb0 queues: from
    // 002b5620, and from 002bb9b0 and 002bc0f0. Also 0x687d0, 0x8a040, 0xada40, 0x295f10, 0x2f1fe0, 0x79f850.
    {"libSceUserService", "sceUserServiceGetInitialUser", "P0101, P0106", {0x2b5620, 0x2bb9b0, 0x2bc0f0, 0x2b53d0, 0x2b5740, 0x2b8c40, 0x2467a0, 0x247470, 0xb407f0}},
    // Linker, import thunks, call tracing, TLS and crash reporting.
    {"libScePosix", "pthread_cond_broadcast", "P0113", {0x12757a0}},
    {"libScePosix", "pthread_setschedparam", "P0113", {0x1275da0}},
    {"libkernel", "sceKernelChmod", "P0113", {0x1275100, 0x1275250}},
    {"libkernel", "sceKernelClearEventFlag", "P0113", {0xf5c00, 0x12760a0}},
    {"libkernel", "sceKernelClose", "P0113", {0x870a0, 0x87230, 0x87380, 0x874e0, 0x87660, 0x8ca60, 0x8d140, 0x1274e70, 0x1275340}},
    {"libkernel", "sceKernelCreateSema", "P0113", {0xf51c0, 0xf7c90, 0x1275b00, 0x12aa440}},
    {"libkernel", "sceKernelDeleteSema", "P0113", {0xf5210, 0xf7dc0, 0x1275b00, 0x12aa4c0}},
    {"libkernel", "sceKernelFstat", "P0113", {0x870a0, 0x87230, 0x87380, 0x874e0, 0x87660, 0x1274f40, 0x1275340}},
    {"libkernel", "sceKernelFsync", "P0113", {0x8cdd0, 0x1274e70, 0x1274ef0}},
    {"libkernel", "sceKernelFtruncate", "P0113", {0x1274e70, 0x1274ef0}},
    {"libkernel", "sceKernelGetProcessTime", "P0113", {0x1275970}},
    {"libkernel", "sceKernelGetTscFrequency", "P0113", {0x68e50, 0x69790, 0x697a0, 0x1275930}},
    {"libkernel", "sceKernelGetdents", "P0113", {0x8d710, 0x1275340}},
    {"libkernel", "sceKernelMkdir", "P0113", {0x87230, 0x87380, 0x874e0, 0x8cf30, 0xbc4d0, 0x1275680}},
    {"libkernel", "sceKernelOpen", "P0113", {0x870a0, 0x87230, 0x87380, 0x874e0, 0x87660, 0x8c900, 0x8c9b0, 0x1274dd0, 0x1275340}},
    {"libkernel", "sceKernelPollEventFlag", "P0113", {0x1275ff0}},
    {"libkernel", "sceKernelPread", "P0113", {0x12751a0}},
    {"libkernel", "sceKernelPwrite", "P0113", {0x12751f0}},
    {"libkernel", "sceKernelRename", "P0113", {0x8cd50, 0x12752d0}},
    {"libkernel", "sceKernelSignalSema", "P0113", {0xf5220, 0xf7c90, 0xf7db0, 0x1275b00, 0x1275d80, 0x12aa4d0}},
    {"libkernel", "sceKernelStat", "P0113", {0x877d0, 0x8ced0, 0x8d000, 0x8d080, 0x8d140, 0x8d4b0, 0x1275020, 0x12754a0}},
    {"libkernel", "sceKernelUnlink", "P0113", {0x8cc90, 0x1275290, 0x12752d0}},
    {"libkernel", "sceKernelUtimes", "P0113", {0x1275100}},
    {"libkernel", "sceKernelWaitSema", "P0113", {0xf5240, 0xf5280, 0xf7c50, 0x1275d20, 0x12aa4e0}},
    {"libkernel", "scePthreadGetschedparam", "P0113", {0x1275b00, 0x1275da0}},
    {"libkernel", "scePthreadGetspecific", "P0113", {0x1275ad0}},
    {"libkernel", "scePthreadKeyCreate", "P0113", {0x1275aa0}},
    {"libkernel", "scePthreadSetschedparam", "P0113", {0x1275b00}},
    {"libkernel", "scePthreadSetspecific", "P0113", {0x1275d20}},
    {"libkernel", "scePthreadYield", "P0113", {0xf7680, 0x1275fa0}},
    {"libSceHttp", "sceHttpAbortRequest", "P0109", {0x122d140, 0x122d410}},
    {"libSceHttp", "sceHttpAddRequestHeader", "P0109", {0x122d8d0, 0x122df50}},
    {"libSceHttp", "sceHttpCreateConnection", "P0109", {0x122d6e0}},
    {"libSceHttp", "sceHttpCreateRequest2", "P0109", {0x122d6e0}},
    {"libSceHttp", "sceHttpCreateTemplate", "P0109", {0x122ce20, 0x294bb0}},
    {"libSceHttp", "sceHttpDeleteConnection", "P0109", {0x122e140, 0x294bb0}},
    {"libSceHttp", "sceHttpDeleteRequest", "P0109", {0x122e140, 0x294bb0}},
    {"libSceHttp", "sceHttpDeleteTemplate", "P0109", {0x122ce20, 0x122d140, 0x294bb0}},
    {"libSceHttp", "sceHttpGetResponseContentLength", "P0109", {0x122e140}},
    {"libSceHttp", "sceHttpGetStatusCode", "P0109", {0x122e140, 0x294bb0}},
    {"libSceHttp", "sceHttpInit", "P0109", {0x122ce20, 0x2c0b80, 0x294bb0}},
    {"libSceHttp", "sceHttpReadData", "P0109", {0x122e140}},
    {"libSceHttp", "sceHttpRemoveRequestHeader", "P0109", {0x122d8d0}},
    {"libSceHttp", "sceHttpSendRequest", "P0109", {0x122e140, 0x294bb0}},
    {"libSceHttp", "sceHttpSetChunkedTransferEnabled", "P0109", {0x122dcf0}},
    {"libSceHttp", "sceHttpSetConnectTimeOut", "P0109", {0x122ce20}},
    {"libSceHttp", "sceHttpSetRequestContentLength", "P0109", {0x122dcf0, 0x122df50}},
    {"libSceHttp", "sceHttpSetResolveRetry", "P0109", {0x122ce20}},
    {"libSceHttp", "sceHttpTerm", "P0109", {0x122ce20, 0x2c0ec0, 0x294bb0}},
    {"libSceHttp", "sceHttpUriParse", "P0109", {0x122d560}},
    {"libSceHttp", "sceHttpsLoadCert", "P0110", {0x9ea30}},
    {"libSceHttp", "sceHttpsSetSslCallback", "P0110", {0x9ea30, 0x122ce20}},
    {"libSceSsl", "sceSslInit", "P0109", {0x122ce20, 0x2c0b80, 0x294bb0}},
    {"libSceSsl", "sceSslTerm", "P0109", {0x122ce20, 0x2c0ec0, 0x294bb0}},
    {"libSceNet", "sceNetPoolCreate", "P0109", {0x122ce20, 0x123fdf0, 0x2c0b80, 0x294bb0}},
    {"libSceNet", "sceNetPoolDestroy", "P0109", {0x122ce20, 0x123ff10, 0x2c0ec0, 0x294bb0}},
    {"libkernel", "scePthreadExit", "P0117", {0xf7c50, 0x1228e30}},
    {"libScePosix", "pthread_cond_destroy", "P0118", {0xc40a20}},
    {"libScePosix", "pthread_cond_signal", "P0118", {0xc40bb0}},
    {"libScePosix", "pthread_cond_wait", "P0118", {0xc40ab0}},
    {"libScePosix", "pthread_condattr_init", "P0118", {0xc40900}},
    {"libScePosix", "pthread_mutexattr_init", "P0118", {0x10137b0}},
    {"libScePosix", "pthread_mutexattr_settype", "P0118", {0x10137b0}},
    {"libkernel", "scePthreadAttrGetschedparam", "P0118", {0x121db90}},
    {"libkernel", "scePthreadAttrSetaffinity", "P0118", {0xffe590, 0x121db90}},
    {"libkernel", "scePthreadAttrSetinheritsched", "P0118", {0xf7c90, 0xffe590, 0x121db90}},
    {"libkernel", "scePthreadAttrSetschedparam", "P0118", {0xf7c90, 0xffe590, 0x121db90}},
    {"libkernel", "scePthreadAttrSetschedpolicy", "P0118", {0x121db90}},
    {"libkernel", "scePthreadCondTimedwait", "P0118", {0xfd7ee0}},
    {"libkernel", "scePthreadGetprio", "P0118", {0xffe860}},
    {"libkernel", "scePthreadMutexTrylock", "P0118", {0xf30c0, 0xfd83b0}},
    {"libkernel", "scePthreadMutexattrSetprotocol", "P0118", {0xe59150}},
    {"libkernel", "scePthreadSetaffinity", "P0118", {0xf7e70, 0xffe8c0}},
    {"libkernel", "scePthreadSetprio", "P0118", {0xf7b90, 0xffe820}},
    // Wwise's I/O thread, clock and thread attributes (P0115, P0116)
    {"libScePosix", "usleep", "P0115", {0xf27f10}},
    {"libScePosix", "pthread_self", "P0115", {0xf27d30}},
    {"libScePosix", "clock_gettime", "P0116", {0xe9a3a0, 0xe9a570, 0xee0f90, 0xee11d0, 0xef8cd0, 0xf20f30, 0xf21280, 0xf221a0}},
    {"libkernel", "sceKernelDeleteEventFlag", "P0116", {0xe985d0, 0xf03350, 0xf5ad0}},
    // Free since the threads of the engine, Oodle, DemonWare, CRIWARE and Wwise are all the PC's
    {"libScePosix", "pthread_cond_init", "P0113, P0118", {0xc40900, 0x1275730}},
    {"libkernel", "sceKernelCreateEqueue", "P0006, P0041", {0x7e40a0, 0x8061a0}},
    {"libkernel", "sceKernelCreateEventFlag", "P0075, P0113, P0115, P0116", {0xf5a80, 0xe981a0, 0xf032e0, 0xf03350, 0x1275fc0}},
    {"libkernel", "sceKernelGettimeofday", "P0117, P0119, P0120", {0x696a0, 0x696e0, 0x69720, 0xc0820, 0x123f750, 0x123f7f0}},
    {"libkernel", "sceKernelSetEventFlag", "P0075, P0113, P0115, P0116", {0xf5be0, 0xe99100, 0xeba830, 0xf03350, 0x12760b0}},
    {"libkernel", "sceKernelUsleep", "P0023, P0040, P0075, P0117, P0118, P0119", {0xf7690, 0x7dd060, 0x7e5450, 0x7ef180, 0xfd8140, 0x123f7e0}},
    {"libkernel", "sceKernelWaitEventFlag", "P0075, P0113, P0116", {0xf5b00, 0xf5b60, 0xe985d0, 0x1275ff0}},
    {"libkernel", "scePthreadAttrDestroy", "P0075, P0113, P0115, P0118", {0xf7c90, 0xffe590, 0x121db90, 0x1275b00}},
    {"libkernel", "scePthreadAttrInit", "P0075, P0113, P0115, P0118", {0xf7c90, 0xffe590, 0x121db90, 0x1275b00}},
    {"libkernel", "scePthreadAttrSetdetachstate", "P0113, P0115, P0118", {0xffe590, 0x121db90, 0x1275b00}},
    {"libkernel", "scePthreadAttrSetstacksize", "P0075, P0113, P0115, P0118", {0xf7c90, 0xffe590, 0x121db90, 0x1275b00}},
    {"libkernel", "scePthreadCondSignal", "P0115, P0118", {0xf27fd0, 0xf28090, 0xf28100, 0xf28180, 0xf281e0, 0xfd7ec0}},
    {"libkernel", "scePthreadCondWait", "P0115, P0118", {0xebc3a0, 0xf27f10, 0xf28220, 0xfd7ee0, 0xffe480}},
    {"libkernel", "scePthreadCondattrDestroy", "P0115, P0118", {0xf27dc0, 0xfd7db0, 0xfd7e70}},
    {"libkernel", "scePthreadCondattrInit", "P0115, P0118", {0xf27dc0, 0xfd7db0}},
    {"libkernel", "scePthreadCreate", "P0075, P0113, P0115, P0117, P0118", {0xf7c90, 0xffe590, 0x121db90, 0x123f440, 0x1275b00}},
    {"libkernel", "scePthreadJoin", "P0075, P0115, P0117, P0118", {0xf7dc0, 0xf7df0, 0xf7e10, 0xf03350, 0xf27fd0, 0xffe7b0, 0x123f480}},
    {"libkernel", "scePthreadSelf", "P0075, P0113, P0115", {0xf7bd0, 0xf7c30, 0xf7e40, 0xf7e70, 0xf03290, 0x1275b00, 0x1275da0, 0x1275ef0}},
    {"libSceMsgDialog", "sceMsgDialogInitialize", "P0095", {0x79ef50, 0xb40660}},
    {"libSceMsgDialog", "sceMsgDialogOpen", "P0095", {0x79ef50, 0xb40660}},
    {"libSceMsgDialog", "sceMsgDialogTerminate", "P0095", {0x79eec0, 0x79ef50, 0xb40660}},
    {"libSceMsgDialog", "sceMsgDialogUpdateStatus", "P0095", {0x79eec0, 0xb40660, 0xb40770}},
    // NP Toolkit (00f8xxxx..00fdxxxx) and the libraries it alone uses, the store's, the profile's and the invitation's screens
    // (P0102, P0106). The toolkit runs only once 00294bb0 has started it, so that is a caller of each; the others are the
    // engine's own calls. Its functions are named only by tables of its own objects, which only its own code makes.
    {"libSceCommonDialog", "sceCommonDialogIsUsed", "P0106", {0x2b53d0, 0x294bb0}},
    {"libSceErrorDialog", "sceErrorDialogTerminate", "P0106", {0xb405c0, 0x294bb0}},
    {"libSceErrorDialog", "sceErrorDialogUpdateStatus", "P0106", {0xb405c0, 0x294bb0}},
    {"libSceGameCustomDataDialog", "sceGameCustomDataDialogGetResult", "P0106", {0x294bb0}},
    {"libSceGameCustomDataDialog", "sceGameCustomDataDialogInitialize", "P0106", {0x294bb0}},
    {"libSceGameCustomDataDialog", "sceGameCustomDataDialogOpen", "P0106", {0x294bb0}},
    {"libSceGameCustomDataDialog", "sceGameCustomDataDialogTerminate", "P0106", {0x294bb0}},
    {"libSceGameCustomDataDialog", "sceGameCustomDataDialogUpdateStatus", "P0106", {0x294bb0}},
    {"libSceHttp", "sceHttpCreateConnectionWithURL", "P0106", {0x294bb0}},
    {"libSceHttp", "sceHttpCreateRequestWithURL", "P0106", {0x294bb0}},
    {"libSceHttp", "sceHttpUriEscape", "P0106", {0x294bb0}},
    {"libSceInvitationDialog", "sceInvitationDialogGetResult", "P0102", {0x2b4420, 0x294bb0}},
    {"libSceInvitationDialog", "sceInvitationDialogGetStatus", "P0102", {0x2b4420, 0x2b49b0, 0x294bb0}},
    {"libSceInvitationDialog", "sceInvitationDialogInitialize", "P0102", {0x2b47a0, 0x294bb0}},
    {"libSceInvitationDialog", "sceInvitationDialogOpen", "P0102", {0x2b47a0, 0x294bb0}},
    {"libSceInvitationDialog", "sceInvitationDialogTerminate", "P0102", {0x2b4420, 0x2b47a0, 0x294bb0}},
    {"libSceInvitationDialog", "sceInvitationDialogUpdateStatus", "P0102", {0x2b4420, 0x294bb0}},
    {"libSceNet", "sceNetInit", "P0106", {0xc40810, 0x294bb0}},
    {"libSceNet", "sceNetTerm", "P0106", {0xc40830, 0x294bb0}},
    {"libSceNetCtl", "sceNetCtlCheckCallback", "P0106", {0x294bb0}},
    {"libSceNetCtl", "sceNetCtlGetNatInfo", "P0106", {0x294bb0}},
    {"libSceNetCtl", "sceNetCtlGetResult", "P0106", {0x294bb0}},
    {"libSceNetCtl", "sceNetCtlGetState", "P0106", {0x294bb0}},
    {"libSceNetCtl", "sceNetCtlInit", "P0106", {0x294bb0}},
    {"libSceNetCtl", "sceNetCtlRegisterCallback", "P0106", {0x294bb0}},
    {"libSceNetCtl", "sceNetCtlTerm", "P0106", {0x294bb0}},
    {"libSceNetCtl", "sceNetCtlUnregisterCallback", "P0106", {0x294bb0}},
    {"libSceNpCommerce", "sceNpCommerceDialogGetResult", "P0106", {0x2b53d0, 0x294bb0}},
    {"libSceNpCommerce", "sceNpCommerceDialogInitialize", "P0106", {0x2b53d0, 0x2b5740, 0x294bb0}},
    {"libSceNpCommerce", "sceNpCommerceDialogOpen", "P0106", {0x2b53d0, 0x2b5740, 0x294bb0}},
    {"libSceNpCommerce", "sceNpCommerceDialogTerminate", "P0106", {0x2b53d0, 0x294bb0}},
    {"libSceNpCommerce", "sceNpCommerceDialogUpdateStatus", "P0106", {0x2b53d0, 0x294bb0}},
    {"libSceNpCommon", "sceNpCmpNpId", "P0106", {0x294bb0}},
    {"libSceNpCommon", "sceNpCmpOnlineId", "P0106", {0x294bb0}},
    {"libSceNpManager", "sceNpGetNpId", "P0106", {0x2467a0, 0x247f60, 0x294bb0}},
    {"libSceNpManager", "sceNpInGameMessageCreateHandle", "P0106", {0x294bb0}},
    {"libSceNpManager", "sceNpInGameMessageDeleteHandle", "P0106", {0x294bb0}},
    {"libSceNpManager", "sceNpInGameMessageInitialize", "P0106", {0x294bb0}},
    {"libSceNpManager", "sceNpInGameMessagePrepare", "P0106", {0x294bb0}},
    {"libSceNpManager", "sceNpInGameMessageSendData", "P0106", {0x294bb0}},
    {"libSceNpManager", "sceNpInGameMessageTerminate", "P0106", {0x294bb0}},
    {"libSceNpManager", "sceNpRegisterGamePresenceCallback", "P0106", {0x294bb0}},
    {"libSceNpManager", "sceNpRegisterPlusEventCallback", "P0106", {0x294bb0}},
    {"libSceNpManager", "sceNpRegisterStateCallback", "P0106", {0x294bb0}},
    {"libSceNpManager", "sceNpUnregisterPlusEventCallback", "P0106", {0x295430, 0x294bb0}},
    {"libSceNpManager", "sceNpUnregisterStateCallback", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2ContextStart", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2ContextStop", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2CreateContext", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2CreateJoinRoom", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2DestroyContext", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2GetRoomDataExternalList", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2GetRoomDataInternal", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2GetRoomMemberDataInternal", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2GetServerId", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2GetUserInfoList", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2GetWorldInfoList", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2Initialize", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2JoinRoom", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2KickoutRoomMember", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2LeaveRoom", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2RegisterContextCallback", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2RegisterRoomEventCallback", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2RegisterRoomMessageCallback", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2RegisterSignalingCallback", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2SearchRoom", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2SendRoomChatMessage", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2SendRoomMessage", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2SetDefaultRequestOptParam", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2SetRoomDataExternal", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2SetRoomDataInternal", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2SetRoomMemberDataInternal", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2SetUserInfo", "P0106", {0x294bb0}},
    {"libSceNpMatching2", "sceNpMatching2Terminate", "P0106", {0x294bb0}},
    {"libSceNpProfileDialog", "sceNpProfileDialogInitialize", "P0106", {0xb407f0, 0x294bb0}},
    {"libSceNpProfileDialog", "sceNpProfileDialogOpen", "P0106", {0xb407f0, 0x294bb0}},
    {"libSceNpProfileDialog", "sceNpProfileDialogTerminate", "P0106", {0xb405a0, 0xb405c0, 0x294bb0}},
    {"libSceNpProfileDialog", "sceNpProfileDialogUpdateStatus", "P0106", {0xb405c0, 0x294bb0}},
    {"libSceNpScore", "sceNpScoreAbortRequest", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScoreCreateNpTitleCtx", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScoreCreateRequest", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScoreDeleteNpTitleCtx", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScoreDeleteRequest", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScoreGetBoardInfo", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScoreGetFriendsRanking", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScoreGetFriendsRankingAsync", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScoreGetRankingByNpId", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScoreGetRankingByNpIdAsync", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScoreGetRankingByRange", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScoreGetRankingByRangeAsync", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScorePollAsync", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScoreRecordScore", "P0106", {0x294bb0}},
    {"libSceNpScore", "sceNpScoreRecordScoreAsync", "P0106", {0x294bb0}},
    {"libSceNpSns", "sceNpSnsFacebookCreateRequest", "P0106", {0x294bb0}},
    {"libSceNpSns", "sceNpSnsFacebookDeleteRequest", "P0106", {0x294bb0}},
    {"libSceNpSns", "sceNpSnsFacebookGetAccessToken", "P0106", {0x294bb0}},
    {"libSceNpSnsFacebookDialog", "sceNpSnsFacebookDialogGetResult", "P0106", {0x294bb0}},
    {"libSceNpSnsFacebookDialog", "sceNpSnsFacebookDialogInitialize", "P0106", {0x294bb0}},
    {"libSceNpSnsFacebookDialog", "sceNpSnsFacebookDialogOpen", "P0106", {0x294bb0}},
    {"libSceNpSnsFacebookDialog", "sceNpSnsFacebookDialogTerminate", "P0106", {0x294bb0}},
    {"libSceNpSnsFacebookDialog", "sceNpSnsFacebookDialogUpdateStatus", "P0106", {0x294bb0}},
    {"libSceNpTrophy", "sceNpTrophyCreateContext", "P0106", {0x2f1fe0, 0x294bb0}},
    {"libSceNpTrophy", "sceNpTrophyCreateHandle", "P0106", {0x2f1fe0, 0x294bb0}},
    {"libSceNpTrophy", "sceNpTrophyDestroyContext", "P0106", {0x2f2160, 0x294bb0}},
    {"libSceNpTrophy", "sceNpTrophyDestroyHandle", "P0106", {0x2f2160, 0x294bb0}},
    {"libSceNpTrophy", "sceNpTrophyGetGameIcon", "P0106", {0x294bb0}},
    {"libSceNpTrophy", "sceNpTrophyGetGameInfo", "P0106", {0x2f2920, 0x294bb0}},
    {"libSceNpTrophy", "sceNpTrophyGetGroupIcon", "P0106", {0x294bb0}},
    {"libSceNpTrophy", "sceNpTrophyGetGroupInfo", "P0106", {0x294bb0}},
    {"libSceNpTrophy", "sceNpTrophyGetTrophyIcon", "P0106", {0x294bb0}},
    {"libSceNpTrophy", "sceNpTrophyGetTrophyInfo", "P0106", {0x294bb0}},
    {"libSceNpTrophy", "sceNpTrophyRegisterContext", "P0106", {0x2f2860, 0x294bb0}},
    {"libSceNpTrophy", "sceNpTrophyUnlockTrophy", "P0106", {0x2f29a0, 0x294bb0}},
    {"libSceNpTus", "sceNpTssGetData", "P0106", {0x294bb0}},
    {"libSceNpTus", "sceNpTusCreateNpTitleCtx", "P0106", {0x294bb0}},
    {"libSceNpTus", "sceNpTusCreateRequest", "P0106", {0x294bb0}},
    {"libSceNpTus", "sceNpTusDeleteNpTitleCtx", "P0106", {0x294bb0}},
    {"libSceNpTus", "sceNpTusDeleteRequest", "P0106", {0x294bb0}},
    {"libSceNpTus", "sceNpTusGetData", "P0106", {0x294bb0}},
    {"libSceNpTus", "sceNpTusGetDataVUser", "P0106", {0x294bb0}},
    {"libSceNpTus", "sceNpTusGetMultiSlotVariable", "P0106", {0x294bb0}},
    {"libSceNpTus", "sceNpTusGetMultiSlotVariableVUser", "P0106", {0x294bb0}},
    {"libSceNpTus", "sceNpTusSetData", "P0106", {0x294bb0}},
    {"libSceNpTus", "sceNpTusSetDataVUser", "P0106", {0x294bb0}},
    {"libSceNpTus", "sceNpTusSetMultiSlotVariable", "P0106", {0x294bb0}},
    {"libSceNpTus", "sceNpTusSetMultiSlotVariableVUser", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpBandwidthTestGetStatus", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpBandwidthTestInitStart", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpBandwidthTestShutdown", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpLookupCreateRequest", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpLookupCreateTitleCtx", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpLookupDeleteRequest", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpLookupDeleteTitleCtx", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpLookupNpId", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpWordFilterAbortRequest", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpWordFilterCensorComment", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpWordFilterCreateAsyncRequest", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpWordFilterCreateRequest", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpWordFilterCreateTitleCtx", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpWordFilterDeleteRequest", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpWordFilterDeleteTitleCtx", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpWordFilterPollAsync", "P0106", {0x294bb0}},
    {"libSceNpUtility", "sceNpWordFilterSanitizeComment", "P0106", {0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiAbortRequest", "P0106", {0x2c0b80, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiCreateContext", "P0106", {0x2c0b80, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiCreateHandle", "P0106", {0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiCreatePushEventFilter", "P0106", {0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiCreateRequest", "P0106", {0x2c0b80, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiCreateServicePushEventFilter", "P0106", {0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiDeleteContext", "P0106", {0x2c0b80, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiDeleteHandle", "P0106", {0x2c0ec0, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiDeletePushEventFilter", "P0106", {0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiDeleteRequest", "P0106", {0x2c0b80, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiDeleteServicePushEventFilter", "P0106", {0x2c0ec0, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiGetHttpResponseHeaderValue", "P0106", {0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiGetHttpResponseHeaderValueLength", "P0106", {0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiGetHttpStatusCode", "P0106", {0x2c0b80, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiInitialize", "P0106", {0x2c0b80, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiReadData", "P0106", {0x2c0b80, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiRegisterPushEventCallback", "P0106", {0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiRegisterServicePushEventCallback", "P0106", {0x2c0b80, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiSendRequest", "P0106", {0x2c0b80, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiTerminate", "P0106", {0x2c0ec0, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiUnregisterPushEventCallback", "P0106", {0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiUnregisterServicePushEventCallback", "P0106", {0x2c0b80, 0x294bb0}},
    {"libSceNpWebApi", "sceNpWebApiUtilityParseNpId", "P0106", {0x294bb0}},
    {"libSceRtc", "sceRtcParseDateTime", "P0106", {0x294bb0}},
    {"libSceRtc", "sceRtcParseRFC3339", "P0106", {0x294bb0}},
    {"libSceSysmodule", "sceSysmoduleIsLoaded", "P0106", {0x22c0, 0x294bb0}},
    {"libSceSysmodule", "sceSysmoduleLoadModule", "P0106", {0x2120, 0x8a040, 0x2a6a00, 0x294bb0}},
    {"libSceSysmodule", "sceSysmoduleUnloadModule", "P0106", {0x22c0, 0x294bb0}},
    // The locks middleware takes inline: no caller replaced, but every call of these is made the PC's when the game is loaded
    // (lock_sites.h).
    {"libScePosix", "pthread_mutex_destroy", "P0123", {}},
    {"libScePosix", "pthread_mutex_init", "P0123", {}},
    {"libScePosix", "pthread_mutex_lock", "P0123", {}},
    {"libScePosix", "pthread_mutex_trylock", "P0123", {}},
    {"libScePosix", "pthread_mutex_unlock", "P0123", {}},
    {"libkernel", "scePthreadCondBroadcast", "P0123", {}},
    {"libkernel", "scePthreadCondDestroy", "P0123", {}},
    {"libkernel", "scePthreadCondInit", "P0123", {}},
    {"libkernel", "scePthreadMutexDestroy", "P0123", {}},
    {"libkernel", "scePthreadMutexInit", "P0123", {}},
    {"libkernel", "scePthreadMutexLock", "P0123", {}},
    {"libkernel", "scePthreadMutexUnlock", "P0123", {}},
    {"libkernel", "scePthreadMutexattrDestroy", "P0123", {}},
    {"libkernel", "scePthreadMutexattrInit", "P0123", {}},
    {"libkernel", "scePthreadMutexattrSettype", "P0123", {}},
};
static bool overridden(uint64_t va) {
    for (auto* f = reconstructed_functions(); f; f = f->next)
        if (f->va == va && f->enhanced) return true;
    return false;
}
static bool retired_now(const RetiredImport& r) {
    for (uint32_t va : r.callers)
        if (va && !overridden(va)) return false;
    return true;
}
template <size_t I>
static D1_SYSV void retired_import() {
    log("retired import %s called: its callers are replaced (%s), nothing may reach it", kRetired[I].name, kRetired[I].patch);
    std::abort();
}
template <size_t... I>
static void* retired_entry(size_t i, std::index_sequence<I...>) {
    static void* const entries[] = {reinterpret_cast<void*>(&retired_import<I>)...};
    return entries[i];
}
static void* retired_import_entry(const std::string& lib, const std::string& nid) {
    constexpr size_t n = sizeof kRetired / sizeof *kRetired;
    for (size_t i = 0; i < n; ++i)
        if (lib == kRetired[i].lib && nid_of(kRetired[i].name) == nid && retired_now(kRetired[i]))
            return retired_entry(i, std::make_index_sequence<n>{});
    return nullptr;
}

void link_all() {
    auto& mods = rt().modules;
    if (mods.empty()) throw std::runtime_error("no executable for TLS layout");
    const auto& exe = mods.front();
    for (const auto& m : mods) tls_image(m).validate();
    const uint64_t tls_align = std::max<uint64_t>(exe.tls_align, 16);
    g_static_tls_size = pc_tls::round_up(exe.tls_memsz, tls_align);
    int next_modid = 1;
    for (auto& m : mods)
        if (m.tls_memsz) m.tls_modid = next_modid++;

    // Exports from game-shipped modules: (nid, library) -> address
    std::map<std::pair<std::string, std::string>, uint64_t> exports;
    for (auto& m : mods)
        for (auto& s : m.syms) {
            if (!s.value || !s.shndx) continue;
            auto h1 = s.name.find('#');
            if (h1 == std::string::npos) continue;
            auto h2 = s.name.find('#', h1 + 1);
            int lib = decode_sce_id(s.name.substr(h1 + 1, h2 - h1 - 1));
            auto it = m.export_libs.find(lib);
            if (it == m.export_libs.end()) continue;
            exports[{s.name.substr(0, h1), it->second}] = m.base + s.value;
        }

    std::unordered_map<std::string, const HleEntry*> hle;
    for (auto& e : hle_registry()) hle[nid_of(e.name)] = &e;
    std::unordered_map<std::string, const char*> names;
    for (auto& [nid, name] : kImportNames) names[nid] = name;

    std::map<std::string, void*> thunk_cache;  // key importer|nid|lib
    size_t n_game = 0, n_hle = 0, n_unimpl = 0, n_obj = 0, n_crt = 0, n_retired = 0;
    for (auto& m : mods) {
        for (auto& r : m.relas) {
            auto* where = reinterpret_cast<uint64_t*>(m.base + r.offset);
            switch (r.type) {
            case 8:  // R_X86_64_RELATIVE
                *where = m.base + r.addend;
                continue;
            case 16:  // R_X86_64_DTPMOD64
                *where = uint64_t(m.tls_modid);
                continue;
            case 17:  // R_X86_64_DTPOFF64
                *where = m.syms[r.sym].value + r.addend;
                continue;
            case 1: case 6: case 7: break;  // 64, GLOB_DAT, JUMP_SLOT
            default:
                log("%s: unsupported relocation type %u at +%#llx", m.name.c_str(), r.type, r.offset);
                continue;
            }
            const auto& s = m.syms[r.sym];
            uint64_t value = 0;
            if (s.value && s.shndx) {
                value = m.base + s.value;
            } else {
                auto h1 = s.name.find('#');
                std::string nid = s.name.substr(0, h1);
                std::string lib;
                if (h1 != std::string::npos) {
                    auto h2 = s.name.find('#', h1 + 1);
                    lib = m.import_libs[decode_sce_id(s.name.substr(h1 + 1, h2 - h1 - 1))];
                }
                const bool is_object = (s.info & 0xF) == 1;
                std::string key = m.name + "|" + nid + "|" + lib;
                // (the executable's own imports only: another module's callers are not the executable's)
                void* retired = &m == &mods.front() && !is_object ? retired_import_entry(lib, nid) : nullptr;
                void* crt = lib == "libc" && !retired ? native_c_runtime(nid, is_object) : nullptr;
                if (lib == "libc" && !retired && !crt) {
                    auto nm = names.find(nid);
                    throw std::runtime_error("C runtime import without a native function: " + (nm != names.end() ? std::string(nm->second) : nid));
                }
                if (crt && is_object) {
                    value = reinterpret_cast<uint64_t>(crt);
                    ++n_crt;
                } else if (crt || retired) {
                    void* target = crt ? crt : retired;
                    auto& t = thunk_cache[key];
                    if (!t) {
                        auto nm = names.find(nid);
                        auto* ii = new ImportInfo{nm != names.end() ? nm->second : nid, lib, m.name, target};
                        g_imports.push_back(ii);
                        t = make_thunk(g_imports.size() - 1, target);
                    }
                    value = reinterpret_cast<uint64_t>(t);
                    ++(crt ? n_crt : n_retired);
                } else if (auto ex = exports.find({nid, lib}); ex != exports.end()) {
                    value = ex->second;
                    ++n_game;
                } else if (auto h = hle.find(nid); h != hle.end()) {
                    if (h->second->object) {
                        value = reinterpret_cast<uint64_t>(h->second->addr);
                    } else {
                        auto& t = thunk_cache[key];
                        if (!t) {
                            auto* ii = new ImportInfo{h->second->name, lib, m.name, h->second->addr};
                            g_imports.push_back(ii);
                            t = make_thunk(g_imports.size() - 1, h->second->addr);
                        }
                        value = reinterpret_cast<uint64_t>(t);
                    }
                    ++n_hle;
                } else if (is_object) {
                    auto& t = thunk_cache[key];
                    if (!t) {
                        t = calloc(1, 0x1000);
                        auto nm = names.find(nid);
                        log("data import %s (%s) -> zeroed placeholder", nm != names.end() ? nm->second : nid.c_str(),
                            lib.c_str());
                    }
                    value = reinterpret_cast<uint64_t>(t);
                    ++n_obj;
                } else {
                    auto& t = thunk_cache[key];
                    if (!t) {
                        auto nm = names.find(nid);
                        auto* ii = new ImportInfo{nm != names.end() ? nm->second : nid, lib, m.name, nullptr};
                        g_imports.push_back(ii);
                        t = make_thunk(g_imports.size() - 1, nullptr);
                    }
                    value = reinterpret_cast<uint64_t>(t);
                    ++n_unimpl;
                }
            }
            *where = (r.type == 1) ? value + r.addend : value;
        }
    }
    for (auto& m : mods) {
        size_t p = patch_fs_tcb(m);
        log("%-18s base %#llx size %#llx entry %s init %s tls(mod %d, %#llx bytes) fs:[0] patched %zu",
            m.name.c_str(), m.base, m.size, m.entry ? describe_addr(m.entry).c_str() : "-",
            m.init ? describe_addr(m.init).c_str() : "-", m.tls_modid, m.tls_memsz, p);
    }
    log("imports: %zu native C and C++ runtime, %zu retired (callers replaced), %zu HLE, %zu unimplemented (logging stubs), "
        "%zu data placeholders, %zu game-module", n_crt, n_retired, n_hle, n_unimpl, n_obj, n_game);
}

// ------------------------------------------------------------------ crash reporting
static void dump_ring() {
    uint64_t s = g_seq.load();
    uint64_t from = s > 48 ? s - 48 : 0;
    log("last %llu import calls:", s - from);
    for (uint64_t i = from; i < s; ++i) {
        auto& r = g_ring[i % kRing];
        if (r.seq != i) continue;
        log("  #%llu [%u] %s%s(%#llx, %#llx, %#llx)", r.seq, r.tid, g_imports[r.idx]->target ? "" : "UNIMPL ",
            g_imports[r.idx]->name.c_str(), r.a0, r.a1, r.a2);
    }
}

#if D1_WINDOWS
// Windows: a vectored handler sees faults first. Write faults on pages the renderer
// tracks are resumed; anything else from the CPU (access violation, illegal instruction,
// ...) is a crash: report it like the Linux signal handler and exit. Software exceptions
// (C++ throw) pass through untouched.
static std::mutex g_threads_mutex;
struct GuestThread { uint32_t tid; HANDLE handle; std::string name; };
static std::vector<GuestThread> g_threads;

void register_guest_thread(const char* name) {
    HANDLE h = nullptr;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &h, 0, FALSE, DUPLICATE_SAME_ACCESS);
    std::lock_guard lk(g_threads_mutex);
    g_threads.push_back({gettid32(), h, name ? name : "?"});
}

// IsBadReadPtr would fault and be caught by our own vectored handler; ask the memory
// manager instead.
static bool readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    if (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    return static_cast<const uint8_t*>(p) + n <= static_cast<const uint8_t*>(mi.BaseAddress) + mi.RegionSize;
}

static void walk(uint64_t rip, uint64_t rbp) {
    log("  at %s", describe_addr(rip).c_str());
    for (int d = 0; d < 16 && rbp && !(rbp & 7); ++d) {
        uint64_t* f = reinterpret_cast<uint64_t*>(rbp);
        if (!readable(f, 16)) break;
        log("  <- %s", describe_addr(f[1]).c_str());
        if (f[0] <= rbp) break;
        rbp = f[0];
    }
}

static const char* exception_name(DWORD c) {
    switch (c) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_PRIV_INSTRUCTION: return "privileged instruction";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer divide by zero";
    case EXCEPTION_INT_OVERFLOW: return "integer overflow";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_BREAKPOINT: return "breakpoint";
    case EXCEPTION_IN_PAGE_ERROR: return "in-page error";
    case EXCEPTION_DATATYPE_MISALIGNMENT: return "misaligned access";
    default: return nullptr;
    }
}

static LONG CALLBACK on_exception(EXCEPTION_POINTERS* ep) {
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    void* addr = code == EXCEPTION_ACCESS_VIOLATION
                     ? reinterpret_cast<void*>(ep->ExceptionRecord->ExceptionInformation[1]) : nullptr;
    const char* what = exception_name(code);
    if (!what) return EXCEPTION_CONTINUE_SEARCH;
    const CONTEXT* c = ep->ContextRecord;
    if (const std::wstring module = foreign_module(reinterpret_cast<const void*>(c->Rip)); !module.empty()) {
        // (a driver's or an overlay's own: most catch them. If this one doesn't, on_unhandled has the rest, or Windows ends
        // the game and this is the log's last line.)
        static std::atomic<int> told{0};
        if (told.fetch_add(1) < 16) log("%s at %#llx in %ls (address %p), left to it", what, (unsigned long long)c->Rip, module.c_str(), addr);
        return EXCEPTION_CONTINUE_SEARCH;
    }
    log("\n=== %s at %s (fault address %p) thread %u ===", what, describe_addr(c->Rip).c_str(), addr, gettid32());
    const uint64_t regs[16] = {c->R8, c->R9, c->R10, c->R11, c->R12, c->R13, c->R14, c->R15,
                               c->Rdi, c->Rsi, c->Rbp, c->Rbx, c->Rdx, c->Rax, c->Rcx, c->Rsp};
    static const char* R[] = {"r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15", "rdi", "rsi", "rbp", "rbx",
                              "rdx", "rax", "rcx", "rsp"};
    for (int i = 0; i < 16; i += 4)
        log("%s=%#llx  %s=%#llx  %s=%#llx  %s=%#llx", R[i], (unsigned long long)regs[i], R[i + 1],
            (unsigned long long)regs[i + 1], R[i + 2], (unsigned long long)regs[i + 2], R[i + 3],
            (unsigned long long)regs[i + 3]);
    log("guest call stack (frame pointers):");
    walk(c->Rip, c->Rbp);
    dump_ring();
    std::fflush(nullptr);
    TerminateProcess(GetCurrentProcess(), 128 + 11);
    return EXCEPTION_CONTINUE_SEARCH;
}

void dump_all_threads() {
    std::vector<GuestThread> ts;
    { std::lock_guard lk(g_threads_mutex); ts = g_threads; }
    // Capture every thread's registers first, logging nothing while any thread is suspended
    // (a suspended thread may hold the C runtime's or the log's lock).
    std::vector<std::pair<uint64_t, uint64_t>> regs(ts.size());
    for (size_t i = 0; i < ts.size(); ++i) {
        if (ts[i].tid == gettid32() || SuspendThread(ts[i].handle) == DWORD(-1)) continue;
        CONTEXT c{};
        c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        if (GetThreadContext(ts[i].handle, &c)) regs[i] = {c.Rip, c.Rbp};
        ResumeThread(ts[i].handle);
    }
    for (size_t i = 0; i < ts.size(); ++i) {
        log("--- %s (%u)", ts[i].name.c_str(), ts[i].tid);
        if (regs[i].first) walk(regs[i].first, regs[i].second);
    }
    dump_ring();
}

// Last chance: an exception nothing handled, whatever its code (heap corruption, an unhandled
// C++ exception, ...), which the vectored handler above lets pass. Logged so a crash never
// leaves the log without a reason.
static LONG WINAPI on_unhandled(EXCEPTION_POINTERS* ep) {
    const CONTEXT* c = ep->ContextRecord;
    log("\n=== unhandled exception %#lx at %s thread %u ===", (unsigned long)ep->ExceptionRecord->ExceptionCode,
        describe_addr(c->Rip).c_str(), gettid32());
    walk(c->Rip, c->Rbp);
    dump_ring();
    std::fflush(nullptr);
    return EXCEPTION_CONTINUE_SEARCH;
}

static void on_terminate() {
    const char* what = "unknown";
    std::string text;
    if (auto e = std::current_exception()) {
        try {
            std::rethrow_exception(e);
        } catch (const std::exception& x) {
            text = x.what();
            what = text.c_str();
        } catch (...) {
        }
    } else {
        what = "no exception";
    }
    log("\n=== std::terminate (%s) thread %u ===", what, gettid32());
    dump_ring();
    std::fflush(nullptr);
    std::abort();
}

static void on_abort(int) {
    log("\n=== abort() thread %u ===", gettid32());
    dump_ring();
    std::fflush(nullptr);
}

void install_crash_handler() {
    AddVectoredExceptionHandler(1, on_exception);
    SetUnhandledExceptionFilter(on_unhandled);
    std::set_terminate(on_terminate);
    std::signal(SIGABRT, on_abort);
    g_trace_all = getenv("D1_TRACE") != nullptr;
    g_abort_on_unimpl = getenv("D1_ABORT_ON_UNIMPL") != nullptr;
}

#else
static void on_fault(int sig, siginfo_t* si, void* uc_) {
    auto* uc = static_cast<ucontext_t*>(uc_);
    uint64_t rip = uc->uc_mcontext.gregs[REG_RIP];
    uint64_t rbp = uc->uc_mcontext.gregs[REG_RBP];
    log("\n=== %s at %s (fault address %p) thread %u ===", strsignal(sig), describe_addr(rip).c_str(), si->si_addr,
        gettid32());
    static const char* R[] = {"r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15", "rdi", "rsi", "rbp", "rbx",
                              "rdx", "rax", "rcx", "rsp"};
    for (int i = 0; i < 16; ++i) std::fprintf(stderr, "%s=%#llx%s", R[i], uc->uc_mcontext.gregs[i], i % 4 == 3 ? "\n" : "  ");
    log("guest call stack (frame pointers):");
    for (int d = 0; d < 24 && rbp; ++d) {
        uint64_t* f = reinterpret_cast<uint64_t*>(rbp);
        if (rbp & 7) break;
        uint64_t ret = f[1];
        log("  %s", describe_addr(ret).c_str());
        if (f[0] <= rbp) break;
        rbp = f[0];
    }
    dump_ring();
    _exit(128 + sig);
}

// ------------------------------------------------------------------ hang diagnostics
static std::mutex g_threads_mutex;
static std::vector<std::pair<uint32_t, std::string>> g_threads;

void register_guest_thread(const char* name) {
    std::lock_guard lk(g_threads_mutex);
    g_threads.push_back({gettid32(), name ? name : "?"});
}

static void walk(uint64_t rip, uint64_t rbp) {
    log("  at %s", describe_addr(rip).c_str());
    for (int d = 0; d < 16 && rbp && !(rbp & 7); ++d) {
        uint64_t* f = reinterpret_cast<uint64_t*>(rbp);
        log("  <- %s", describe_addr(f[1]).c_str());
        if (f[0] <= rbp) break;
        rbp = f[0];
    }
}

static void on_dump(int, siginfo_t*, void* uc_) {
    auto* uc = static_cast<ucontext_t*>(uc_);
    log("thread %u:", gettid32());
    walk(uc->uc_mcontext.gregs[REG_RIP], uc->uc_mcontext.gregs[REG_RBP]);
}

void dump_all_threads() {
    std::vector<std::pair<uint32_t, std::string>> ts;
    { std::lock_guard lk(g_threads_mutex); ts = g_threads; }
    for (auto& [tid, name] : ts) {
        log("--- %s (%u)", name.c_str(), tid);
        syscall(SYS_tgkill, getpid(), tid, SIGUSR2);
        usleep(100000);
    }
    dump_ring();
}

void install_crash_handler() {
    {
        struct sigaction sd{};
        sd.sa_sigaction = on_dump;
        sd.sa_flags = SA_SIGINFO | SA_RESTART;
        sigaction(SIGUSR2, &sd, nullptr);
    }
    static uint8_t altstack[1 << 20];
    stack_t ss{};
    ss.ss_sp = altstack;
    ss.ss_size = sizeof altstack;
    sigaltstack(&ss, nullptr);
    struct sigaction sa{};
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (int s : {SIGSEGV, SIGILL, SIGBUS, SIGFPE, SIGTRAP}) sigaction(s, &sa, nullptr);
    g_trace_all = getenv("D1_TRACE") != nullptr;
    g_abort_on_unimpl = getenv("D1_ABORT_ON_UNIMPL") != nullptr;
}

#endif

void print_import_summary() {
    log("import call counts (top 40):");
    std::vector<ImportInfo*> v(g_imports.begin(), g_imports.end());
    std::sort(v.begin(), v.end(), [](auto* a, auto* b) { return a->calls > b->calls; });
    for (size_t i = 0; i < v.size() && i < 40 && v[i]->calls; ++i)
        log("  %8llu  %s%s", (unsigned long long)v[i]->calls.load(), v[i]->target ? "" : "UNIMPL ", v[i]->name.c_str());
}

}  // namespace d1
