// The executable's C++ runtime: throwing and catching, unwinding its frames, and the RTTI objects its type_infos
// are built on, with libc.prx's behaviour and data layouts (libc.prx's are libcxxrt's: __cxa_throw 0x49710,
// __gxx_personality_v0 0x49c10, __cxa_begin_catch 0x494c0, __cxa_end_catch 0x4a360, ...).
//
// The unwinder is this file's own. The host's cannot do it: on Windows it reads SEH tables, never .eh_frame, and
// the executable's code is System V with .eh_frame on both systems. Only the executable's frames are walked, by its
// own table (.eh_frame_hdr, .eh_frame, .gcc_except_table), so the same code serves both. A host function between
// the throw and the catch has no entry in that table: the exception ends there as an uncaught one.
//
// What the executable has: 55 throws, all of an int (its JSON library, when an allocation fails), Dinkumware's
// helpers for length_error, out_of_range and bad_alloc, only catch (...) handlers, and throw (int) specifications.
// Its tables use no DWARF expression; an operation this file does not know stops the game with its number.
#include "pc_cxx_runtime.h"

#include <cxxabi.h>

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <unordered_map>

#include "port.h"
#include "nid.h"
#include "runtime.h"

namespace d1 {
namespace {

enum Reg { kRax = 0, kRdx = 1, kRsp = 7, kRip = 16, kRegs = 17 };  // DWARF numbers
// The callee-saved registers, stack pointer and instruction pointer of a stopped frame.
struct Frame {
    uint64_t r[kRegs];
};
static_assert(sizeof(Frame) == 136);  // (the entries below build one)

[[noreturn]] void stop(const char* why) {
    log("C++: %s", why);
    std::abort();
}

// ------------------------------------------------------------------ RTTI
struct TypeInfo;
using Destroy = D1_SYSV void (*)(void*);
struct ClassVtable {
    int64_t offset_to_top;
    const TypeInfo* type;
    Destroy destroy, destroy_and_free;
    D1_SYSV void* (*upcast)(const TypeInfo* self, void* object, const TypeInfo* target);
    D1_SYSV bool (*derives_from)(const TypeInfo* self, const TypeInfo* target);
};
struct TypeInfo {
    const void* vtable;  // (ClassVtable::destroy of its kind)
    const char* name;
    const TypeInfo* base;  // (single inheritance)

    const ClassVtable& kind() const {
        return *reinterpret_cast<const ClassVtable*>(static_cast<const char*>(vtable) - offsetof(ClassVtable, destroy));
    }
};
struct MultipleTypeInfo {
    const void* vtable;
    const char* name;
    uint32_t flags, base_count;
    struct Base {
        const TypeInfo* type;
        int64_t offset_flags;  // offset << 8 | 2 public | 1 virtual
    } bases[];
};

D1_SYSV void keep(void*) {}  // (type_info objects are static)
D1_SYSV void* class_upcast(const TypeInfo* self, void* object, const TypeInfo* target) {
    return self == target ? object : nullptr;
}
D1_SYSV bool class_derives(const TypeInfo* self, const TypeInfo* target) { return self == target; }
D1_SYSV void* single_upcast(const TypeInfo* self, void* object, const TypeInfo* target) {
    return self == target ? object : self->base->kind().upcast(self->base, object, target);
}
D1_SYSV bool single_derives(const TypeInfo* self, const TypeInfo* target) {
    return self == target || self->base->kind().derives_from(self->base, target);
}
// (libc.prx's, 0x491b0 / 0x49140: the first base that has the target gives the address, public or not)
D1_SYSV void* multiple_upcast(const TypeInfo* self, void* object, const TypeInfo* target) {
    if (self == target) return object;
    const auto* m = reinterpret_cast<const MultipleTypeInfo*>(self);
    for (uint32_t i = 0; i < m->base_count; ++i) {
        const auto& b = m->bases[i];
        int64_t offset = b.offset_flags >> 8;
        if (b.offset_flags & 1) std::memcpy(&offset, *static_cast<char**>(object) + offset, 8);
        void* at = static_cast<char*>(object) + offset;
        if (void* found = b.type == target ? at : b.type->kind().upcast(b.type, at, target)) return found;
    }
    return nullptr;
}
D1_SYSV bool multiple_derives(const TypeInfo* self, const TypeInfo* target) {
    if (self == target) return true;
    const auto* m = reinterpret_cast<const MultipleTypeInfo*>(self);
    for (uint32_t i = 0; i < m->base_count; ++i)
        if ((m->bases[i].offset_flags & 2) && m->bases[i].type->kind().derives_from(m->bases[i].type, target)) return true;
    return false;
}

extern const ClassVtable class_vtable, single_vtable, multiple_vtable, fundamental_vtable;
constexpr const char kFundamentalName[] = "N10__cxxabiv123__fundamental_type_infoE";
constinit const TypeInfo type_info_type{&class_vtable.destroy, "St9type_info", nullptr};
constinit const TypeInfo class_type{&single_vtable.destroy, "N10__cxxabiv117__class_type_infoE", &type_info_type};
constinit const TypeInfo single_type{&single_vtable.destroy, "N10__cxxabiv120__si_class_type_infoE", &class_type};
constinit const TypeInfo multiple_type{&single_vtable.destroy, "N10__cxxabiv121__vmi_class_type_infoE", &class_type};
constinit const TypeInfo fundamental_type{&single_vtable.destroy, kFundamentalName, &type_info_type};
constinit const ClassVtable class_vtable{0, &class_type, keep, keep, class_upcast, class_derives};
constinit const ClassVtable single_vtable{0, &single_type, keep, keep, single_upcast, single_derives};
constinit const ClassVtable multiple_vtable{0, &multiple_type, keep, keep, multiple_upcast, multiple_derives};
constinit const ClassVtable fundamental_vtable{0, &fundamental_type, keep, keep, nullptr, nullptr};
constinit const TypeInfo int_type{&fundamental_vtable.destroy, "i", nullptr};

bool is_class(const TypeInfo* t) {
    const TypeInfo* k = t->kind().type;
    return k == &class_type || k == &single_type || k == &multiple_type;
}
// Whether a handler or specification entry for `wanted` (nullptr: any type) takes a thrown object, and the address
// the handler gets. (libc.prx 0x4a800, without its pointer types: the executable has none)
bool takes(const TypeInfo* wanted, const TypeInfo* thrown, void* object, void*& adjusted) {
    if (wanted && wanted->name != thrown->name) {
        if (!is_class(wanted) || !is_class(thrown) || !thrown->kind().derives_from(thrown, wanted)) return false;
        object = thrown->kind().upcast(thrown, object, wanted);
    }
    adjusted = object;
    return true;
}

// ------------------------------------------------------------------ the exception object
constexpr uint64_t kClass = 0x474e5543432b2b00;  // "GNUCC++\0"
struct Exception {                               // in front of the thrown object, laid out as libc.prx's
    int64_t references;
    const TypeInfo* type;
    Destroy destroy;
    void* handlers[2];    // (unexpected, terminate: the executable sets none)
    Exception* next;      // caught before this one
    int32_t handler_count;  // handlers it is in; negative while it is thrown again
    int32_t selector;     // the handler the search found ...
    const void* action[2];
    uint64_t landing;     // ... its landing pad ...
    void* adjusted;       // ... and the object's address for it
    uint64_t reserved;
    struct Unwind {       // what the executable's code passes around (_Unwind_Exception)
        uint64_t exception_class;
        void* cleanup;
        uint64_t reserved;
        uint64_t handler_frame;  // CFA of the frame with the handler
    } unwind;

    void* object() { return this + 1; }
    static Exception* of_object(void* o) { return static_cast<Exception*>(o) - 1; }
    static Exception* of_unwind(Unwind* u) {
        return reinterpret_cast<Exception*>(reinterpret_cast<char*>(u) - offsetof(Exception, unwind));
    }
};
static_assert(sizeof(Exception) == 0x80 && offsetof(Exception, next) == 0x28 && offsetof(Exception, handler_count) == 0x30 &&
              offsetof(Exception, adjusted) == 0x50 && offsetof(Exception, unwind) == 0x60);

thread_local Exception* t_caught = nullptr;

// Exceptions are thrown when memory runs out: 16 buffers of 1 KB are kept for that, as libc.prx does. (Its fifth such
// exception on one thread and a wait for a free buffer are not kept: when none is free the game stops.)
constexpr size_t kReserveSize = 0x400;
alignas(16) char g_reserve[16][kReserveSize];
std::atomic_flag g_reserve_used[16];

D1_SYSV void* allocate_exception(size_t size) {
    size += sizeof(Exception);
    void* p = std::calloc(1, size);
    for (size_t i = 0; !p && size <= kReserveSize && i < 16; ++i)
        if (!g_reserve_used[i].test_and_set()) p = g_reserve[i];
    if (!p) stop("out of memory attempting to allocate an exception");
    return static_cast<Exception*>(p)->object();
}
void free_exception(Exception* e) {
    const auto at = reinterpret_cast<uintptr_t>(e) - reinterpret_cast<uintptr_t>(g_reserve);
    if (at >= sizeof g_reserve) return std::free(e);
    std::memset(static_cast<void*>(e), 0, kReserveSize);
    g_reserve_used[at / kReserveSize].clear();
}

// ------------------------------------------------------------------ the unwind table
struct {
    uint64_t base, size;
    const uint8_t* header;
    const uint8_t* table;  // (function, its entry) pairs of 32-bit offsets from the header, sorted
    uint32_t count;
} g_code;

template <class T> T take(const uint8_t*& p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    p += sizeof v;
    return v;
}
uint64_t take_uleb(const uint8_t*& p) {
    uint64_t v = 0;
    for (int shift = 0;; shift += 7) {
        const uint8_t b = *p++;
        v |= uint64_t(b & 0x7f) << shift;
        if (b < 0x80) return v;
    }
}
int64_t take_sleb(const uint8_t*& p) {
    uint64_t v = 0;
    for (int shift = 0;;) {
        const uint8_t b = *p++;
        v |= uint64_t(b & 0x7f) << shift;
        shift += 7;
        if (b < 0x80) return int64_t(b & 0x40 && shift < 64 ? v | ~uint64_t(0) << shift : v);
    }
}
// A pointer in one of the DW_EH_PE encodings.
uint64_t take_encoded(const uint8_t*& p, uint8_t encoding) {
    const auto at = reinterpret_cast<uint64_t>(p);
    uint64_t v = 0;
    switch (encoding & 0xf) {
    case 0x0: case 0x4: case 0xc: v = take<uint64_t>(p); break;
    case 0x1: v = take_uleb(p); break;
    case 0x3: v = take<uint32_t>(p); break;
    case 0xb: v = uint64_t(int64_t(take<int32_t>(p))); break;
    default: stop("unknown pointer encoding in the unwind table");
    }
    if (!v) return 0;
    if ((encoding & 0x70) == 0x10) v += at;
    else if (encoding & 0x70) stop("unknown pointer base in the unwind table");
    if (encoding & 0x80) std::memcpy(&v, reinterpret_cast<const void*>(v), 8);
    return v;
}
size_t encoded_size(uint8_t encoding) { return (encoding & 7) == 3 ? 4 : 8; }

struct Function {
    uint64_t start, size;
    const uint8_t *program[2], *program_end[2];  // call frame instructions: common, this function's
    uint64_t code_align;
    int64_t data_align;
    const uint8_t* except_table;  // (or nullptr)
};
bool find_function(uint64_t pc, Function& f) {
    if (pc - g_code.base >= g_code.size) return false;
    const auto header = reinterpret_cast<uint64_t>(g_code.header);
    auto entry = [&](uint32_t i) {
        const uint8_t* p = g_code.table + 8 * size_t(i);
        const uint64_t start = header + take<int32_t>(p);
        return std::pair{start, header + take<int32_t>(p)};
    };
    uint32_t low = 0, high = g_code.count;  // the last function that starts at or before pc
    while (low < high) {
        const uint32_t mid = low + (high - low) / 2;
        if (entry(mid).first <= pc) low = mid + 1;
        else high = mid;
    }
    if (!low) return false;

    const auto* p = reinterpret_cast<const uint8_t*>(entry(low - 1).second);
    const uint32_t length = take<uint32_t>(p);
    f.program_end[1] = p + length;
    const uint8_t* cie = p;
    cie -= take<uint32_t>(p);
    const uint32_t cie_length = take<uint32_t>(cie);
    f.program_end[0] = cie + cie_length;
    cie += 4;
    if (*cie++ != 1) stop("unknown version of the unwind table");
    const char* augmentation = reinterpret_cast<const char*>(cie);
    cie += std::strlen(augmentation) + 1;
    f.code_align = take_uleb(cie);
    f.data_align = take_sleb(cie);
    if (take_uleb(cie) != kRip || *augmentation != 'z') stop("unknown form of the unwind table");
    const uint64_t augmentation_size = take_uleb(cie);
    f.program[0] = cie + augmentation_size;
    uint8_t pointer = 0, table = 0xff;
    while (*++augmentation) {
        if (*augmentation == 'R') pointer = *cie++;
        else if (*augmentation == 'L') table = *cie++;
        else if (*augmentation == 'P') {  // (always __gxx_personality_v0, which is this file)
            const uint8_t encoding = *cie++;
            cie += encoded_size(encoding);
        } else stop("unknown augmentation in the unwind table");
    }

    f.start = take_encoded(p, pointer);
    f.size = take_encoded(p, pointer & 0xf);
    if (pc - f.start >= f.size) return false;
    const uint64_t function_size = take_uleb(p);
    f.program[1] = p + function_size;
    f.except_table = table == 0xff ? nullptr : reinterpret_cast<const uint8_t*>(take_encoded(p, table));
    return true;
}

// The table's row for pc: runs the call frame instructions up to it.
CxxFrameRow find_row(const Function& f, uint64_t pc) {
    CxxFrameRow row{}, common{}, remembered[8];
    size_t depth = 0;
    for (int part = 0; part < 2; ++part) {
        uint64_t at = f.start;
        const uint8_t* p = f.program[part];
        auto save = [&](uint64_t reg, int64_t offset) {
            if (reg >= kRegs) stop("unknown register in the unwind table");
            row.saved |= 1u << reg;
            row.offset[reg] = offset * f.data_align;
        };
        auto restore = [&](uint64_t reg) {
            if (reg >= kRegs) stop("unknown register in the unwind table");
            row.saved = (row.saved & ~(1u << reg)) | (common.saved & 1u << reg);
            row.offset[reg] = common.offset[reg];
        };
        while (p < f.program_end[part] && at <= pc) {
            const uint8_t op = *p++, low = op & 0x3f;
            switch (op >> 6) {
            case 1: at += low * f.code_align; continue;
            case 2: save(low, int64_t(take_uleb(p))); continue;
            case 3: restore(low); continue;
            }
            switch (op) {
            case 0x00: break;
            case 0x02: at += take<uint8_t>(p) * f.code_align; break;
            case 0x03: at += take<uint16_t>(p) * f.code_align; break;
            case 0x04: at += take<uint32_t>(p) * f.code_align; break;
            case 0x05: { const uint64_t reg = take_uleb(p); save(reg, int64_t(take_uleb(p))); break; }
            case 0x06: restore(take_uleb(p)); break;
            case 0x0a:
                if (depth == 8) stop("call frame states nested too deeply");
                remembered[depth++] = row;
                break;
            case 0x0b:
                if (!depth) stop("call frame state restored but not remembered");
                row = remembered[--depth];
                break;
            case 0x0c:
                row.cfa_reg = uint32_t(take_uleb(p));
                row.cfa_offset = int64_t(take_uleb(p));
                break;
            case 0x0d: row.cfa_reg = uint32_t(take_uleb(p)); break;
            case 0x0e: row.cfa_offset = int64_t(take_uleb(p)); break;
            default:
                log("C++: call frame instruction %#x at %s is not one the executable has", op, describe_addr(pc).c_str());
                std::abort();
            }
        }
        if (part == 0) common = row;
    }
    if (row.cfa_reg >= kRegs || !(row.saved >> kRip & 1)) stop("incomplete row in the unwind table");
    return row;
}

uint64_t cfa(const CxxFrameRow& row, const Frame& f) { return f.r[row.cfa_reg] + uint64_t(row.cfa_offset); }
// f becomes its caller's frame.
void leave(Frame& f, const CxxFrameRow& row) {
    const uint64_t at = cfa(row, f);
    if (at <= f.r[kRsp]) stop("the stack does not lead out of a frame (it is damaged)");
    for (int i = 0; i < kRegs; ++i)
        if (row.saved >> i & 1) std::memcpy(&f.r[i], reinterpret_cast<const void*>(at + uint64_t(row.offset[i])), 8);
    f.r[kRsp] = at;
}

// ------------------------------------------------------------------ handlers
struct Action {
    enum { kNone, kCleanup, kHandler, kForbidden } kind = kNone;
    uint64_t landing = 0;
    int32_t selector = 0;
    void* adjusted = nullptr;
};
// What the function's exception table has for e at pc (inside the call that throws).
Action find_action(const Function& f, uint64_t pc, Exception* e) {
    Action a;
    if (!f.except_table) return a;
    const uint8_t* p = f.except_table;
    const uint8_t base_encoding = *p++;
    const uint64_t landing_base = base_encoding == 0xff ? f.start : take_encoded(p, base_encoding);
    const uint8_t type_encoding = *p++;
    const uint8_t* types = nullptr;  // (entries count back from it, specifications forward)
    if (type_encoding != 0xff) {
        const uint64_t offset = take_uleb(p);
        types = p + offset;
    }
    const uint8_t site_encoding = *p++;
    const uint64_t sites_size = take_uleb(p);
    const uint8_t* const actions = p + sites_size;
    uint64_t action = 0;
    a.kind = Action::kForbidden;  // (no entry: nothing may be thrown there, the program terminates)
    while (p < actions) {
        const uint64_t start = take_encoded(p, site_encoding), size = take_encoded(p, site_encoding);
        const uint64_t landing = take_encoded(p, site_encoding);
        action = take_uleb(p);
        if (pc - f.start - start >= size) continue;
        a.kind = landing && !action ? Action::kCleanup : Action::kNone;
        a.landing = landing_base + landing;
        if (!landing) return a;
        break;
    }
    if (!action) return a;

    auto matches = [&](uint64_t index) {
        const uint8_t* entry = types - index * encoded_size(type_encoding);
        return takes(reinterpret_cast<const TypeInfo*>(take_encoded(entry, type_encoding)), e->type, e->object(), a.adjusted);
    };
    for (const uint8_t* record = actions + action - 1;;) {
        a.selector = int32_t(take_sleb(record));
        const uint8_t* const link = record;
        const int64_t next = take_sleb(record);
        bool handles = false;
        if (a.selector > 0) {
            handles = matches(uint64_t(a.selector));
        } else if (a.selector < 0) {  // a specification: violated when none of its types takes the object
            const uint8_t* list = types - a.selector - 1;
            handles = true;
            while (const uint64_t index = take_uleb(list))
                if (matches(index)) handles = false;
        } else {
            a.kind = Action::kCleanup;
        }
        if (handles) {
            a.kind = Action::kHandler;
            return a;
        }
        if (!next) break;
        record = link + next;
    }
    a.selector = 0;
    return a;
}

}  // namespace

// The entries hand the frame that called them, built on the stack, to their function as a fourth argument.
// d1_cxx_enter continues in a frame's landing pad. (The stack below the new stack pointer is not read after it is
// set: on Windows it may be overwritten at any time.)
asm(R"(
    .macro d1_cxx_entry name
    .globl \name\()_entry
\name\()_entry:
    sub $136, %rsp
    mov %rbx, 24(%rsp)
    mov %rbp, 48(%rsp)
    mov %r12, 96(%rsp)
    mov %r13, 104(%rsp)
    mov %r14, 112(%rsp)
    mov %r15, 120(%rsp)
    lea 144(%rsp), %rax
    mov %rax, 56(%rsp)
    mov 136(%rsp), %rax
    mov %rax, 128(%rsp)
    mov %rsp, %rcx
    call \name
    ud2
    .endm
    .text
    d1_cxx_entry d1_cxx_throw
    d1_cxx_entry d1_cxx_rethrow
    d1_cxx_entry d1_cxx_resume
    d1_cxx_entry d1_cxx_length_error
    d1_cxx_entry d1_cxx_out_of_range
    d1_cxx_entry d1_cxx_bad_alloc
    .globl d1_cxx_enter
d1_cxx_enter:
    mov 24(%rdi), %rbx
    mov 48(%rdi), %rbp
    mov 96(%rdi), %r12
    mov 104(%rdi), %r13
    mov 112(%rdi), %r14
    mov 120(%rdi), %r15
    mov 0(%rdi), %rax
    mov 8(%rdi), %rdx
    mov 128(%rdi), %rcx
    mov 56(%rdi), %rsp
    jmp *%rcx
)");
#define D1_CXX_ASM extern "C" __attribute__((visibility("hidden"))) D1_SYSV
#define D1_CXX_THROWS extern "C" [[noreturn]] __attribute__((visibility("hidden"), used)) D1_SYSV
D1_CXX_ASM void d1_cxx_throw_entry();
D1_CXX_ASM void d1_cxx_rethrow_entry();
D1_CXX_ASM void d1_cxx_resume_entry();
D1_CXX_ASM void d1_cxx_length_error_entry();
D1_CXX_ASM void d1_cxx_out_of_range_entry();
D1_CXX_ASM void d1_cxx_bad_alloc_entry();
extern "C" [[noreturn]] __attribute__((visibility("hidden"))) D1_SYSV void d1_cxx_enter(const Frame*);

namespace {
extern const TypeInfo exception_type;
struct ExceptionVtable {  // Dinkumware's std::exception
    int64_t offset_to_top;
    const TypeInfo* type;
    Destroy destroy, destroy_and_free;
    D1_SYSV const char* (*what)(const void*);
    Destroy raise;
};

// No handler: libc.prx prints the type and what() and raises a system exception; here the log also has the stack.
[[noreturn]] void uncaught(Exception* e, Frame f, const char* why) {
    char number[16];
    const char* what = "no text";
    void* base;
    if (e->type->name == int_type.name) {
        std::snprintf(number, sizeof number, "%d", *static_cast<int*>(e->object()));
        what = number;
    } else if (takes(&exception_type, e->type, e->object(), base))
        what = reinterpret_cast<const ExceptionVtable*>(*static_cast<char**>(base) - offsetof(ExceptionVtable, destroy))->what(base);
    char* name = abi::__cxa_demangle(e->type->name, nullptr, nullptr, nullptr);
    log("C++: terminating due to uncaught exception of type %s (%s): %s", name ? name : e->type->name, what, why);
    Function function;
    log("  thrown at %s", describe_addr(f.r[kRip]).c_str());
    for (int depth = 0; depth < 64 && find_function(f.r[kRip] - 1, function); ++depth) {
        leave(f, find_row(function, f.r[kRip] - 1));
        log("  <- %s", describe_addr(f.r[kRip]).c_str());
    }
    std::abort();
}

[[noreturn]] void enter(Frame& f, const Action& a, Exception* e) {
    f.r[kRax] = reinterpret_cast<uint64_t>(&e->unwind);
    f.r[kRdx] = uint64_t(int64_t(a.selector));
    f.r[kRip] = a.landing;
    d1_cxx_enter(&f);
}
// Second pass: run the cleanups of the frames up to the one with the handler, then the handler. f called
// __cxa_throw or, at the end of a cleanup, _Unwind_Resume.
[[noreturn]] void run_handlers(Exception* e, Frame f) {
    for (;;) {
        const uint64_t pc = f.r[kRip] - 1;  // (inside the call, which may be the function's last instruction)
        Function function;
        if (!find_function(pc, function)) stop("the frame with the exception's handler is gone");
        const CxxFrameRow row = find_row(function, pc);
        if (cfa(row, f) == e->unwind.handler_frame) {
            Action a{Action::kHandler, e->landing, e->selector, e->adjusted};
            enter(f, a, e);
        }
        const Action a = find_action(function, pc, e);
        if (a.kind == Action::kCleanup) enter(f, a, e);
        leave(f, row);
    }
}
// First pass: find the handler; nothing is run when there is none, so the stack is still there to report.
[[noreturn]] void raise(Exception* e, const Frame& thrower) {
    for (Frame f = thrower;;) {
        const uint64_t pc = f.r[kRip] - 1;
        Function function;
        if (!find_function(pc, function))
            uncaught(e, thrower, "no handler in the game's code up to the last frame below, which is not its (an exception cannot pass it)");
        const CxxFrameRow row = find_row(function, pc);
        const Action a = find_action(function, pc, e);
        if (a.kind == Action::kForbidden) uncaught(e, thrower, "it left a place that may not throw");
        if (a.kind == Action::kHandler) {
            e->selector = a.selector;
            e->landing = a.landing;
            e->adjusted = a.adjusted;
            e->unwind.handler_frame = cfa(row, f);
            run_handlers(e, thrower);
        }
        leave(f, row);
    }
}

// ------------------------------------------------------------------ __cxa_*
[[noreturn]] void throw_object(void* object, const TypeInfo* type, Destroy destroy, const Frame& thrower) {
    Exception* e = Exception::of_object(object);
    e->references = 1;
    e->type = type;
    e->destroy = destroy;
    e->unwind.exception_class = kClass;
    raise(e, thrower);
}
D1_SYSV void* begin_catch(Exception::Unwind* u) {
    Exception* e = Exception::of_unwind(u);
    if (!e->handler_count) {
        e->next = t_caught;
        t_caught = e;
    }
    e->handler_count = std::abs(e->handler_count) + 1;
    return e->adjusted;
}
D1_SYSV void end_catch() {
    Exception* e = t_caught;
    if (!e) stop("a handler ended with no exception caught");
    const bool thrown_again = e->handler_count < 0;
    if (e->handler_count += thrown_again ? 1 : -1) return;
    t_caught = e->next;
    if (thrown_again || --e->references) return;
    if (e->destroy) e->destroy(e->object());
    free_exception(e);
}
[[noreturn]] D1_SYSV void call_unexpected(Exception::Unwind* u) {
    char* name = abi::__cxa_demangle(Exception::of_unwind(u)->type->name, nullptr, nullptr, nullptr);
    log("C++: a function threw %s, which its exception specification excludes", name ? name : "an exception");
    std::abort();
}
[[noreturn]] D1_SYSV void personality() { stop("the game's personality routine called by another unwinder"); }

// ------------------------------------------------------------------ Dinkumware's exceptions
constinit const TypeInfo exception_type{&class_vtable.destroy, "St9exception", nullptr};
constinit const TypeInfo logic_error_type{&single_vtable.destroy, "St11logic_error", &exception_type};
constinit const TypeInfo length_error_type{&single_vtable.destroy, "St12length_error", &logic_error_type};
constinit const TypeInfo out_of_range_type{&single_vtable.destroy, "St12out_of_range", &logic_error_type};
constinit const TypeInfo bad_alloc_type{&single_vtable.destroy, "St9bad_alloc", &exception_type};

struct LogicError {  // and length_error, out_of_range
    const void* vtable;
    uint64_t allocator;  // Dinkumware's std::string
    union {
        char text[16];
        char* long_text;
    };
    uint64_t length, capacity;

    char* c_str() { return capacity < 16 ? text : long_text; }
};
static_assert(sizeof(LogicError) == 0x30);
D1_SYSV void logic_error_destroy(void* p) {
    auto* e = static_cast<LogicError*>(p);
    if (e->capacity >= 16) std::free(e->long_text);
    e->capacity = 15;
    e->length = 0;
    e->text[0] = 0;
}
D1_SYSV const char* logic_error_what(const void* p) { return const_cast<LogicError*>(static_cast<const LogicError*>(p))->c_str(); }
D1_SYSV const char* bad_alloc_what(const void*) { return "bad allocation"; }
// (delete of a standard exception and _Doraise: the executable has no code that reaches them)
D1_SYSV void no_delete(void*) { stop("a standard exception was deleted"); }
D1_SYSV void no_raise(void*) { stop("_Doraise of a standard exception called"); }
constinit const ExceptionVtable length_error_vtable{0, &length_error_type, logic_error_destroy, no_delete, logic_error_what, no_raise};
constinit const ExceptionVtable out_of_range_vtable{0, &out_of_range_type, logic_error_destroy, no_delete, logic_error_what, no_raise};
constinit const ExceptionVtable bad_alloc_vtable{0, &bad_alloc_type, keep, no_delete, bad_alloc_what, no_raise};

[[noreturn]] void throw_logic_error(const ExceptionVtable& vtable, const char* text, const Frame& thrower) {
    auto* e = static_cast<LogicError*>(allocate_exception(sizeof(LogicError)));
    e->vtable = &vtable.destroy;
    e->length = std::strlen(text);
    e->capacity = e->length | 15;
    if (e->capacity >= 16 && !(e->long_text = static_cast<char*>(std::malloc(e->capacity + 1))))
        stop("out of memory for the text of an exception");
    std::memcpy(e->c_str(), text, e->length + 1);
    throw_object(e, vtable.type, logic_error_destroy, thrower);
}
}  // namespace

D1_CXX_THROWS void d1_cxx_throw(void* object, const TypeInfo* type, Destroy destroy, const Frame* thrower) {
    throw_object(object, type, destroy, *thrower);
}
D1_CXX_THROWS void d1_cxx_rethrow(void*, void*, void*, const Frame* thrower) {
    Exception* e = t_caught;
    if (!e) stop("throw; with no exception caught");
    e->handler_count = -e->handler_count;
    raise(e, *thrower);
}
D1_CXX_THROWS void d1_cxx_resume(Exception::Unwind* u, void*, void*, const Frame* frame) {
    run_handlers(Exception::of_unwind(u), *frame);
}
D1_CXX_THROWS void d1_cxx_length_error(const char* text, void*, void*, const Frame* thrower) {
    throw_logic_error(length_error_vtable, text, *thrower);
}
D1_CXX_THROWS void d1_cxx_out_of_range(const char* text, void*, void*, const Frame* thrower) {
    throw_logic_error(out_of_range_vtable, text, *thrower);
}
D1_CXX_THROWS void d1_cxx_bad_alloc(void*, void*, void*, const Frame* thrower) {
    auto* e = static_cast<const void**>(allocate_exception(8));
    *e = &bad_alloc_vtable.destroy;
    throw_object(e, &bad_alloc_type, keep, *thrower);
}

void cxx_runtime_init(uint64_t base, uint64_t size, uint64_t eh_frame_hdr) {
    const auto* header = reinterpret_cast<const uint8_t*>(eh_frame_hdr);
    // version 1; the table's address relative, its size absolute, its entries relative to the header, 32 bits each
    static constexpr uint8_t kForm[4] = {1, 0x1b, 0x03, 0x3b};
    if (!header || eh_frame_hdr - base >= size || std::memcmp(header, kForm, 4))
        throw std::runtime_error("C++ runtime: the executable has no unwind table in the expected form");
    const uint8_t* p = header + 8;
    const uint32_t count = take<uint32_t>(p);
    g_code = {base, size, header, p, count};
}
bool cxx_runtime_frame_row(uint64_t pc, CxxFrameRow& row) {
    Function f;
    if (!find_function(pc, f)) return false;
    row = find_row(f, pc);
    return true;
}

void* native_cxx_runtime_import(const std::string& nid, bool is_object) {
    static const std::unordered_map<std::string, const void*> objects{
        {nid_of("_ZTVN10__cxxabiv117__class_type_infoE"), &class_vtable},
        {nid_of("_ZTVN10__cxxabiv120__si_class_type_infoE"), &single_vtable},
        {nid_of("_ZTVN10__cxxabiv121__vmi_class_type_infoE"), &multiple_vtable},
        {nid_of("_ZTIi"), &int_type},
    };
    static const std::unordered_map<std::string, const void*> functions{
        {nid_of("__cxa_allocate_exception"), reinterpret_cast<const void*>(&allocate_exception)},
        {nid_of("__cxa_throw"), reinterpret_cast<const void*>(&d1_cxx_throw_entry)},
        {nid_of("__cxa_rethrow"), reinterpret_cast<const void*>(&d1_cxx_rethrow_entry)},
        {nid_of("__cxa_begin_catch"), reinterpret_cast<const void*>(&begin_catch)},
        {nid_of("__cxa_end_catch"), reinterpret_cast<const void*>(&end_catch)},
        {nid_of("__cxa_call_unexpected"), reinterpret_cast<const void*>(&call_unexpected)},
        {nid_of("__gxx_personality_v0"), reinterpret_cast<const void*>(&personality)},
        {nid_of("_Unwind_Resume"), reinterpret_cast<const void*>(&d1_cxx_resume_entry)},
        {nid_of("_ZSt14_Xlength_errorPKc"), reinterpret_cast<const void*>(&d1_cxx_length_error_entry)},
        {nid_of("_ZSt14_Xout_of_rangePKc"), reinterpret_cast<const void*>(&d1_cxx_out_of_range_entry)},
        {nid_of("_ZSt11_Xbad_allocv"), reinterpret_cast<const void*>(&d1_cxx_bad_alloc_entry)},
    };
    const auto& entries = is_object ? objects : functions;
    const auto it = entries.find(nid);
    return it == entries.end() ? nullptr : const_cast<void*>(it->second);
}

}  // namespace d1
