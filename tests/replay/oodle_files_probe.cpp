// The probe for verify_oodle_files.py: Oodle's file functions (01274d20..012756d0), reconstructed and replaced, against the
// original. Stand-ins for the console's file calls (the executable's import stubs are patched to them), for the library's
// memory and for the PC file device (file_device.h). Each writes two logs: every argument (the reconstruction against the
// original, call for call) and what the call means (the override against the original). Which calls fail and at what is the
// case's choice, the same on both sides; an error is compared by the condition it stands for.
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "external_libraries/oodle/platform_files.h"
#include "file_device.h"

namespace o = d1::oodle;
namespace fd = d1::file_device;
using d1::image_global;
using Q = uint64_t;

namespace d1::oodle {
D1_GAME_ABI uint32_t file_error_kind_enhanced(void*, uint32_t);
D1_GAME_ABI void file_error_text_enhanced(void*, uint32_t, char*, int32_t);
D1_GAME_ABI File* file_open_enhanced(void*, const char*, int32_t, uint32_t, int64_t, int32_t*);
D1_GAME_ABI uint32_t file_close_enhanced(void*, File*, const char*, int64_t);
D1_GAME_ABI uint32_t file_resize_enhanced(void*, File*, int64_t);
D1_GAME_ABI uint32_t file_info_enhanced(void*, File*, FileInfo*);
D1_GAME_ABI uint32_t file_info_of_enhanced(void*, const char*, FileInfo*);
D1_GAME_ABI uint32_t file_set_info_enhanced(void*, const char*, uint32_t, int64_t);
D1_GAME_ABI uint32_t file_read_enhanced(void*, File*, int64_t, int32_t, void*, int32_t*);
D1_GAME_ABI uint32_t file_write_enhanced(void*, File*, int64_t, int32_t, const void*);
D1_GAME_ABI uint32_t file_make_writable_enhanced(void*, const char*);
D1_GAME_ABI uint32_t file_delete_enhanced(void*, const char*);
D1_GAME_ABI uint32_t file_rename_enhanced(void*, const char*, const char*, int32_t);
D1_GAME_ABI void* directory_open_enhanced(void*, const char*);
D1_GAME_ABI void directory_close_enhanced(void*, void*);
D1_GAME_ABI uint32_t directory_next_enhanced(void*, void*, const char*, char*, int32_t, FileInfo*);
D1_GAME_ABI uint32_t directory_make_enhanced(void*, const char*);
}  // namespace d1::oodle

namespace {
Q g_seed, g_log, g_sem;
Q next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
Q below(Q n) { return next() % n; }
void L(Q v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
void S(Q v) { g_sem = (g_sem ^ v) * 0x100000001B3ull; }
Q text(const char* s) {
    Q h = s ? 1469598103934665603ull : 1;
    for (; s && *s; ++s) h = (h ^ uint8_t(*s)) * 1099511628211ull;
    return h;
}
// the PC's conditions and the console's numbers for them
struct Pair {
    int host, console;
};
constexpr Pair kErrors[] = {{EPERM, 1}, {ENOENT, 2}, {EIO, 5}, {ENXIO, 6}, {EBADF, 9}, {EACCES, 13}, {EFAULT, 14}, {EBUSY, 16},
                            {EEXIST, 17}, {ENODEV, 19}, {ENOTDIR, 20}, {EISDIR, 21}, {EINVAL, 22}, {ENOSPC, 28}, {EROFS, 30},
                            {EAGAIN, 35}, {ENOTEMPTY, 66}};
constexpr Q kPairs = sizeof kErrors / sizeof *kErrors;
int32_t console_number(int32_t host) {
    for (auto& p : kErrors)
        if (p.host == host) return int32_t(0x80020000 | p.console);
    return host;
}
enum Call { kOpen, kOpenAgain, kSync, kCut, kClose, kFileStat, kStat, kRead, kWrite, kMode, kTimes, kUnlink, kRename, kRenameAgain, kMake, kList, kCalls };
const Pair* g_fail[kCalls];
int g_side;
bool g_pc;
int g_opens, g_renames;
bool g_first_open_found_nothing;
bool g_odd;       // (the reconstruction only) codes the kernel does not give, above 0, and descriptor 0
int32_t result(Call c) { return g_fail[c] ? int32_t((g_odd && c != kOpen && c != kOpenAgain && c != kList ? 0x20000 : 0x80020000) | g_fail[c]->console) : 0; }
std::error_code host_result(Call c) { return g_fail[c] ? std::error_code(g_fail[c]->host, std::generic_category()) : std::error_code(); }

alignas(16) uint8_t g_tls[64];
alignas(16) uint8_t g_heap[0x8000];
size_t g_used;
bool g_no_memory;
uint8_t* fs0() {
    uint8_t* p;
    asm("mov %%fs:0, %0" : "=r"(p));
    return p;
}

// what a file is, for either side
struct Facts {
    bool directory;
    uint32_t others;  // the mode's other bits, for the console only
    bool read_only;
    int64_t size, modified, blocks;
    uint32_t block_size;
} g_facts;
struct ConsoleStat {
    uint32_t a, b;
    uint16_t mode, links;
    uint8_t c[0x1c];
    int64_t modified, d[3];
    int64_t size, blocks;
    uint32_t block_size, e[7];
};
static_assert(sizeof(ConsoleStat) == 0x78 && offsetof(ConsoleStat, modified) == 0x28 && offsetof(ConsoleStat, size) == 0x48);
void fill(ConsoleStat* s) {
    std::memset(s, 0x5A, sizeof *s);
    s->mode = uint16_t((g_facts.directory ? 0x4000 : 0x8000) | (g_facts.others & 0444) | (g_facts.read_only ? 0 : (g_facts.others >> 9 & 0333) ?: 0200));
    s->size = g_facts.size, s->modified = g_facts.modified, s->blocks = g_facts.blocks, s->block_size = g_facts.block_size;
}
fd::Stat host_stat(bool to_seconds) {
    const int64_t part = to_seconds ? 0 : int64_t(g_facts.others) * 1000;
    return {uint64_t(g_facts.size), g_facts.modified * 1000000000 + part, g_facts.directory, g_facts.read_only};
}
std::vector<std::string> g_names;  // of a directory's entries
bool g_cut_entry;                  // the last entry runs over the end (the reconstruction only)
size_t g_at;
int32_t g_moved;  // what a transfer moves when it works
}  // namespace
void* d1::guest_thread_pointer() { return fs0(); }

// ---- the console's
D1_GAME_ABI int32_t k_open(const char* name, int32_t flags, uint32_t mode) {
    L(1), L(text(name)), L(uint32_t(flags)), L(uint16_t(mode));
    const bool again = g_opens++;
    const int32_t r = result(again ? kOpenAgain : kOpen);
    // (making a file that is there after all: on the PC that is not tried)
    if (g_pc && again && !g_first_open_found_nothing) return int32_t(0x80020011);
    g_first_open_found_nothing = r == int32_t(0x80020002);
    if (flags == 0x20000) S(2), S(text(name));
    else S(1), S(text(name)), S(flags & 3), S(bool(flags & 0x200)), S(bool(flags & 0x400)), S(bool(flags & 0x800));
    return r ? r : g_odd ? 0 : 0x700 + again;
}
D1_GAME_ABI int32_t k_sync(uint32_t id) { L(3), L(id), S(3), S(id); return result(kSync); }
D1_GAME_ABI int32_t k_cut(uint32_t id, int64_t size) { L(4), L(id), L(Q(size)), S(4), S(id), S(Q(size)); return result(kCut); }
D1_GAME_ABI int32_t k_close(uint32_t id) { L(5), L(id), S(5), S(id); return result(kClose); }
D1_GAME_ABI int32_t k_file_stat(uint32_t id, ConsoleStat* s) {
    L(6), L(id);
    for (size_t i = 0; i < sizeof *s; ++i) L(reinterpret_cast<uint8_t*>(s)[i]);
    if (g_names.empty()) S(6), S(id);
    if (const int32_t r = result(kFileStat)) return r;
    return fill(s), 0;
}
D1_GAME_ABI int32_t k_stat(const char* name, ConsoleStat* s) {
    L(7), L(text(name)), S(7), S(text(name));
    for (size_t i = 0; i < sizeof *s; ++i) L(reinterpret_cast<uint8_t*>(s)[i]);
    if (const int32_t r = result(kStat)) return r;
    return fill(s), 0;
}
D1_GAME_ABI int64_t k_read(uint32_t id, void* to, Q count, int64_t offset) {
    L(8), L(id), L(Q(to)), L(count), L(Q(offset)), S(8), S(id), S(Q(to)), S(count), S(Q(offset));
    return g_fail[kRead] ? result(kRead) : g_moved;
}
D1_GAME_ABI int64_t k_write(uint32_t id, const void* from, Q count, int64_t offset) {
    L(9), L(id), L(Q(from)), L(count), L(Q(offset)), S(9), S(id), S(Q(from)), S(count), S(Q(offset));
    return g_fail[kWrite] ? result(kWrite) : g_moved;
}
D1_GAME_ABI int32_t k_mode(const char* name, uint32_t mode) {
    L(10), L(text(name)), L(uint16_t(mode)), S(10), S(text(name)), S(!(mode & 0222));
    return result(kMode);
}
D1_GAME_ABI int32_t k_times(const char* name, const int64_t* t) {
    L(11), L(text(name)), L(Q(t[0])), L(Q(t[1])), L(Q(t[2])), L(Q(t[3])), S(11), S(text(name)), S(Q(t[2]));
    return result(kTimes);
}
D1_GAME_ABI int32_t k_unlink(const char* name) { L(12), L(text(name)), S(12), S(text(name)); return result(kUnlink); }
D1_GAME_ABI int32_t k_rename(const char* a, const char* b) {
    L(13), L(text(a)), L(text(b)), S(13), S(text(a)), S(text(b));
    return result(g_renames++ ? kRenameAgain : kRename);
}
D1_GAME_ABI int32_t k_make(const char* name, uint32_t mode) { L(14), L(text(name)), L(uint16_t(mode)), S(14), S(text(name)); return result(kMake); }
D1_GAME_ABI int32_t k_list(uint32_t id, uint8_t* to, Q size) {
    L(15), L(id), L(Q(to)), L(size);
    if (g_fail[kList]) return g_fail[kList]->console % 2 ? result(kList) : 0;
    Q at = 0;
    auto add = [&](const std::string& name) {
        const Q length = (8 + name.size() + 1 + 3) & ~Q(3);
        if (at + length > size) return;
        const uint32_t number = 0x01020304;
        const uint16_t whole = uint16_t(length);
        std::memcpy(to + at, &number, 4), std::memcpy(to + at + 4, &whole, 2), to[at + 6] = 8, to[at + 7] = uint8_t(name.size());
        std::memcpy(to + at + 8, name.c_str(), name.size() + 1);
        at += length;
    };
    add("."), add("..");
    for (auto& n : g_names) add(n);
    return int32_t(at) - (g_cut_entry ? 1 : 0);
}
D1_GAME_ABI void* k_allocate(Q n) {
    L(16), L(n);
    if (n == 8 && g_names.empty()) S(16), S(n);
    if (g_no_memory) return nullptr;
    void* p = g_heap + g_used;
    g_used += (n + 15) & ~Q(15);
    return p;
}
D1_GAME_ABI void k_release(void* p) { L(17), L(Q(p)), S(17); }
D1_GAME_ABI void k_release_sized(void* p, Q n) { L(18), L(Q(p)), L(n), S(18), S(Q(p)), S(n); }
D1_GAME_ABI int32_t k_strcmp(const char* a, const char* b) { return std::strcmp(a, b); }
D1_GAME_ABI char* k_strcpy(char* a, const char* b) { return std::strcpy(a, b); }
D1_GAME_ABI char* k_strcat(char* a, const char* b) { return std::strcat(a, b); }

// ---- the PC's
namespace d1::file_device {
uint32_t open(const char* name, pc_io::OpenOptions x, std::error_code& ec) {
    const bool again = g_opens++;
    S(1), S(text(name)), S(Q(x.access)), S(x.create), S(x.truncate), S(x.exclusive);
    if (x.append) S(~0ull);
    ec = host_result(again ? kOpenAgain : kOpen);
    return ec ? 0 : 0x700 + again;
}
std::error_code sync(uint32_t id) { S(3), S(id); return host_result(kSync); }
std::error_code resize(uint32_t id, uint64_t size) { S(4), S(id), S(size); return host_result(kCut); }
bool close(uint32_t id) { S(5), S(id); return !g_fail[kClose]; }
std::optional<Stat> stat_file(uint32_t id, std::error_code& ec) {
    S(6), S(id);
    if ((ec = host_result(kFileStat))) return {};
    return host_stat(true);
}
std::optional<Stat> stat(const char* name, std::error_code& ec) {
    S(7), S(text(name));
    if ((ec = host_result(kStat))) return {};
    return host_stat(false);
}
uint64_t read_from(uint32_t id, uint64_t offset, void* to, uint64_t count, std::error_code& ec) {
    S(8), S(id), S(Q(to)), S(count), S(offset);
    return (ec = host_result(kRead)) ? 0 : g_moved;
}
uint64_t write_to(uint32_t id, uint64_t offset, const void* from, uint64_t count, std::error_code& ec) {
    S(9), S(id), S(Q(from)), S(count), S(offset);
    return (ec = host_result(kWrite)) ? 0 : g_moved;
}
std::error_code set_read_only(const char* name, bool read_only) { S(10), S(text(name)), S(read_only); return host_result(kMode); }
std::error_code set_modified(const char* name, int64_t seconds) { S(11), S(text(name)), S(Q(seconds)); return host_result(kTimes); }
std::error_code unlink(const char* name) { S(12), S(text(name)); return host_result(kUnlink); }
std::error_code rename(const char* a, const char* b) {
    S(13), S(text(a)), S(text(b));
    return host_result(g_renames++ ? kRenameAgain : kRename);
}
std::error_code mkdir(const char* name) { S(14), S(text(name)); return host_result(kMake); }
uint32_t open_directory(const char* name, std::error_code& ec) {
    S(2), S(text(name));
    g_at = 0;
    return (ec = host_result(kOpen)) ? 0 : 0x700;
}
bool next_entry(uint32_t id, Entry& e) {
    if (id != 0x700) S(~0ull);
    if (g_at == g_names.size()) return false;
    e.name = g_names[g_at++];
    return true;
}
bool close_directory(uint32_t id) { S(5), S(id); return true; }
}  // namespace d1::file_device

namespace {
struct Outcome {
    Q log, sem, ret;
    int32_t last, alignment, got;
    o::File file;
    o::FileInfo info;
    char text[96];
    uint8_t heap[0x600];
};
Q g_orig[17];
std::string g_report;
char g_texts[45][24];

Outcome run(int which, int side, Q seed, bool pc) {
    g_seed = seed, g_side = side, g_pc = pc, g_log = g_sem = 0, g_used = 0, g_opens = g_renames = 0, g_first_open_found_nothing = false, g_at = 0;
    Outcome out;
    std::memset(static_cast<void*>(&out), 0xC3, sizeof out);
    out.text[sizeof out.text - 1] = 0;
    std::memset(g_heap, 0xA5, sizeof g_heap);
    std::memset(g_tls, 0x3C, sizeof g_tls);
    image_global<int64_t>(o::kLastErrorTls) = int64_t(Q(g_tls + 32) - Q(fs0()));
    const bool any = below(3);
    g_odd = below(4) == 0 && !pc;
    for (auto& f : g_fail) f = any && below(3) == 0 ? &kErrors[below(3) ? below(kPairs) : below(2) ? 1 : 8] : nullptr;
    const bool directories = which >= 13 && which <= 15;
    if (directories && pc) {
        // (what only the console's way has: a listing's own stat, read and close)
        g_fail[kFileStat] = g_fail[kList] = g_fail[kClose] = nullptr;
    }
    g_facts = {below(3) == 0, uint32_t(next() & 0x3ffff), below(2) == 0, int64_t(next() >> below(50)), int64_t(below(1ull << 33)) - (1ll << 32), int64_t(below(6)) - 2, uint32_t(512 + below(1024))};
    if (directories && pc) g_facts.block_size = 4096;
    g_no_memory = directories && below(12) == 0;
    g_moved = int32_t(next() >> 24 >> below(31));
    g_names.clear();
    auto word = [&](Q most) {
        std::string s;
        for (Q n = 1 + below(most); n--;) s += "ab.c_/"[below(5)];
        return s;
    };
    if (directories)
        for (Q n = 1 + below(6); n--;) {
            auto s = word(24);
            if (s != "." && s != "..") g_names.push_back(s);
        }
    if (directories && g_names.empty()) g_names.push_back("one");
    g_cut_entry = !pc && below(4) == 0;
    const std::string name = "/data/" + word(40), other = "/data/" + word(40);
    void* table = reinterpret_cast<void*>(next());
    o::File file{below(4) ? 0 : int32_t(0x80020000 | kErrors[below(kPairs)].console), below(6) ? 0x700 + uint32_t(below(9)) : 0};
    // (the same earlier error in the PC's number)
    if (side == 2 && file.error)
        for (auto& p : kErrors)
            if ((file.error & 0xffff) == p.console) { file.error = p.host; break; }
    o::File* f = below(12) ? &file : nullptr;
    const auto size = below(3) ? int64_t(next() >> below(50)) : below(2) ? -1 - int64_t(below(9)) : 0;
    const auto offset = int64_t(next() >> below(50));
    int32_t count = int32_t(next());
    if (below(2)) count = g_moved;
    const auto access = int32_t(below(4) ? 1 + below(3) : next());
    const auto flags = uint32_t(below(4) ? next() : 0xffffffff);
    const auto modified = below(4) ? int64_t(next() >> below(50)) : -1 - int64_t(below(3));
    const auto limit = int32_t(below(5) ? 1 + below(60) : -int64_t(below(3)));
    const auto replace = int32_t(below(2) ? next() : 0);
    void* memory = reinterpret_cast<void*>(next());
    int32_t* got = below(4) ? &out.got : nullptr;
    out.got = 0x1234;
    const Pair& pair = kErrors[below(kPairs)];
    const Q kind = below(4);  // of an error: the platform's, none, the queue's own, or any number
    uint32_t error = kind == 0 || pc ? 0x80020000 | pair.console : kind == 1 ? 0x80020000 + uint32_t(below(100)) : kind == 2 ? 0x20000000 + uint32_t(below(9)) : below(2) ? 0 : uint32_t(next() << 11 ^ next());
    if (pc && kind == 1) error = 0;
    if (pc && kind == 2) error = 0x20000000 + uint32_t(below(9));
    const uint32_t host_error = error >> 31 ? uint32_t(pair.host) : error;

    Q r = 0;
    using Fn = D1_GAME_ABI Q (*)(Q, Q, Q, Q, Q, Q);
    auto call = [&](int n, Q x1 = 0, Q x2 = 0, Q x3 = 0, Q x4 = 0, Q x5 = 0) { return reinterpret_cast<Fn>(g_orig[n])(Q(table), x1, x2, x3, x4, x5); };
    auto orig = [&](Q x1 = 0, Q x2 = 0, Q x3 = 0, Q x4 = 0, Q x5 = 0) { return call(which, x1, x2, x3, x4, x5); };
    const Q junk = 0xdead00000000ull;  // (above a 32-bit argument)
#define CALL(original, faithful, enhanced) r = side == 0 ? uint32_t(original) : side == 1 ? uint32_t(faithful) : uint32_t(enhanced)
#define RUN(original, faithful, enhanced) side == 0 ? void(original) : side == 1 ? void(faithful) : void(enhanced)
    switch (which) {
    case 0: CALL(orig(junk | error), o::file_error_kind(table, error), o::file_error_kind_enhanced(table, host_error)); break;
    case 1: {
        const int32_t room = pc ? int32_t(24 + below(60)) : limit;
        RUN(orig(junk | error, Q(out.text), junk | uint32_t(room)), o::file_error_text(table, error, out.text, room), o::file_error_text_enhanced(table, host_error, out.text, room));
        if (pc && (error >> 31 || !error)) {
            // (each has words of its own)
            const std::string want = side == 2 ? std::string(std::strerror(int(host_error))).substr(0, size_t(room) - 1) : out.text;
            r = out.text == want;
            std::memset(out.text, 0, sizeof out.text);
        }
        break;
    }
    case 2: {
        auto* made = reinterpret_cast<o::File*>(side == 0 ? orig(Q(name.c_str()), junk | uint32_t(access), junk | flags, Q(size), Q(&out.alignment))
                                                : side == 1 ? Q(o::file_open(table, name.c_str(), access, flags, size, &out.alignment))
                                                            : Q(o::file_open_enhanced(table, name.c_str(), access, flags, size, &out.alignment)));
        r = Q(made);
        break;
    }
    case 3: CALL(orig(Q(f), Q(name.c_str()), Q(size)), o::file_close(table, f, name.c_str(), size), o::file_close_enhanced(table, f, name.c_str(), size)); break;
    case 4: CALL(orig(Q(f), Q(size)), o::file_resize(table, f, size), o::file_resize_enhanced(table, f, size)); break;
    case 5: CALL(orig(Q(f), Q(&out.info)), o::file_info(table, f, &out.info), o::file_info_enhanced(table, f, &out.info)); break;
    case 6: CALL(orig(Q(name.c_str()), Q(&out.info)), o::file_info_of(table, name.c_str(), &out.info), o::file_info_of_enhanced(table, name.c_str(), &out.info)); break;
    case 7: CALL(orig(Q(name.c_str()), junk | flags, Q(modified)), o::file_set_info(table, name.c_str(), flags, modified), o::file_set_info_enhanced(table, name.c_str(), flags, modified)); break;
    case 8:
        CALL(orig(Q(f), Q(offset), junk | uint32_t(count), Q(memory), Q(got)), o::file_read(table, f, offset, count, memory, got), o::file_read_enhanced(table, f, offset, count, memory, got));
        if (pc && side == 0 && g_fail[kRead] && out.got < 0) out.got = 0;  // (the console's code, in place of a count)
        break;
    case 9: CALL(orig(Q(f), Q(offset), junk | uint32_t(count), Q(memory)), o::file_write(table, f, offset, count, memory), o::file_write_enhanced(table, f, offset, count, memory)); break;
    case 10: CALL(orig(Q(name.c_str())), o::file_make_writable(table, name.c_str()), o::file_make_writable_enhanced(table, name.c_str())); break;
    case 11: CALL(orig(Q(name.c_str())), o::file_delete(table, name.c_str()), o::file_delete_enhanced(table, name.c_str())); break;
    case 12: CALL(orig(Q(name.c_str()), Q(other.c_str()), junk | uint32_t(replace)), o::file_rename(table, name.c_str(), other.c_str(), replace), o::file_rename_enhanced(table, name.c_str(), other.c_str(), replace)); break;
    case 13: case 14: case 15: {  // a directory from its opening to its closing
        Q d = 0;
        d = side == 0 ? call(13, Q(name.c_str())) : side == 1 ? Q(o::directory_open(table, name.c_str())) : Q(o::directory_open_enhanced(table, name.c_str()));
        if (side == 2 && d) S(5), S(0x700);  // (the console is done with it here, the PC at the end: both count as both)
        r = d != 0;
        if (!pc) L(d);
        for (int i = 0; i < 9; ++i) {
            char* to = below(4) ? out.text : nullptr;
            o::FileInfo* info = below(3) ? &out.info : nullptr;
            const std::string path = below(5) ? "/data/x/" + word(20) : "";
            const auto room = int32_t(1 + below(30));
            const Q n = side == 0 ? call(14, d, Q(path.c_str()), Q(to), junk | uint32_t(room), Q(info))
                        : side == 1 ? o::directory_next(table, reinterpret_cast<void*>(d), path.c_str(), to, room, info)
                                    : o::directory_next_enhanced(table, reinterpret_cast<void*>(d), path.c_str(), to, room, info);
            L(uint32_t(n)), S(uint32_t(n)), L(text(out.text)), S(text(out.text));
            for (size_t k = 0; k < sizeof out.info; ++k) L(reinterpret_cast<uint8_t*>(&out.info)[k]), S(reinterpret_cast<uint8_t*>(&out.info)[k]);
        }
        if (side != 2 && d) S(5), S(0x700);
        side == 0 ? void(call(15, d)) : side == 1 ? o::directory_close(table, reinterpret_cast<void*>(d)) : o::directory_close_enhanced(table, reinterpret_cast<void*>(d));
        break;
    }
    case 16: CALL(orig(Q(name.c_str())), o::directory_make(table, name.c_str()), o::directory_make_enhanced(table, name.c_str())); break;
    }
    std::memcpy(&out.last, g_tls + 32, 4);
    out.file = file;
    if (side == 2) out.last = console_number(out.last), out.file.error = console_number(out.file.error);
    if (pc && which == 2 && side == 0 && !r && access >= 1 && access <= 3) {
        // (the reason an open failed is kept on the PC only, B0238)
        const Pair* why = g_fail[access == 3 && g_fail[kOpen]->host == ENOENT ? kOpenAgain : kOpen];
        out.last = int32_t(0x80020000 | why->console);
    }
    out.log = g_log, out.sem = g_sem, out.ret = r;
    std::memcpy(out.heap, g_heap, sizeof out.heap);
    if (pc && directories) std::memset(out.heap, 0, sizeof out.heap);
    if (std::memcmp(g_tls, g_tls + 36, 28)) out.log = ~0ull;  // (written past the error)
    return out;
}
std::string differences(const Outcome& a, const Outcome& b, bool pc) {
    std::string s;
    if (!pc && a.log != b.log) s += " calls";
    if (pc && a.sem != b.sem) s += " meaning";
    if (a.ret != b.ret) s += " result";
    if (a.last != b.last) s += " last error";
    if (a.alignment != b.alignment) s += " alignment";
    if (a.got != b.got) s += " got";
    if (std::memcmp(&a.file, &b.file, sizeof a.file)) s += " file";
    if (std::memcmp(&a.info, &b.info, sizeof a.info)) s += " info";
    if (std::memcmp(a.text, b.text, sizeof a.text)) s += " text";
    if (std::memcmp(a.heap, b.heap, sizeof a.heap)) s += " memory";
    return s;
}
}  // namespace

extern "C" {
const char* probe_report() { return g_report.c_str(); }
Q probe_fn(int i) {
    const void* f[] = {(void*)&k_open, (void*)&k_sync, (void*)&k_cut, (void*)&k_close, (void*)&k_file_stat, (void*)&k_stat, (void*)&k_read,
                       (void*)&k_write, (void*)&k_mode, (void*)&k_times, (void*)&k_unlink, (void*)&k_rename, (void*)&k_make, (void*)&k_list,
                       (void*)&k_allocate, (void*)&k_release, (void*)&k_release_sized, (void*)&k_strcmp, (void*)&k_strcpy, (void*)&k_strcat};
    return Q(f[i]);
}
void probe_start() {  // the texts of the console's errors (the image is not relocated)
    for (int i = 0; i < 45; ++i) {
        std::snprintf(g_texts[i], sizeof g_texts[i], "error text %d", i);
        image_global<const char*>(0x01a119d0 + 16 * Q(i) + 8) = g_texts[i];
    }
}
void probe_set_original(int which, Q addr) { g_orig[which] = addr; }
// 0 when every case agrees, else the failing case + 1
Q probe_run(int which, Q seed, Q count, Q* checked) {
    for (Q c = 0; c < count; ++c) {
        const Q s = seed * 0x9E3779B97F4A7C15ull + c * 0x2545F4914F6CDD1Dull;
        for (int side = 1; side < 3; ++side) {
            const Outcome a = run(which, 0, s, side == 2), b = run(which, side, s, side == 2);
            const std::string d = differences(a, b, side == 2);
            if (!d.empty()) return g_report = (side == 1 ? "faithful:" : "enhanced:") + d, c + 1;
            ++checked[side - 1];
        }
    }
    return 0;
}
}
