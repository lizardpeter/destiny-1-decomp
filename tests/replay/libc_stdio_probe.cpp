// The probe for verify_libc_stdio.py: native/src/pc_libc_stdio.cpp beside libc.prx's own stdio. Both get the same
// random sequence of calls, through the entries the game would call: streams opened with every kind of mode and
// path, text and blocks from nothing to several buffers long, formats, seeks, the standard streams. Each has a
// folder and output files of its own. libc.prx's imports are answered as d1-native answers them (FIOS by
// fios_native_core.h, the console's write and read by the host's); the native streams run on the real
// file_device.cpp. After every call the result, errno and what was read must be identical; after every sequence the
// folders and the standard output and error must be.
#include <cerrno>
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>

#include "file_device.h"
#include "fios_native_core.h"
#include "nid.h"
#include "pc_libc_stdio.h"
#include "runtime.h"

namespace d1 {
Runtime& rt() { static Runtime r; return r; }
struct HostThread {};
HostThread* host_thread_self_named(const char*) { static HostThread t; return &t; }
void register_guest_thread(const char*) {}
void* tls_create_thread_block() { return nullptr; }
void tls_set_current(void*) {}
void log(const char*, ...) {}
namespace os { void set_thread_name(const char*) {} }
int to_ps4_errno(int e) { return pc_io::freebsd_errno({e, std::generic_category()}); }
}  // namespace d1

namespace {
namespace fs = std::filesystem;
uint64_t g_seed;
uint64_t rnd() {
    g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull;
    uint64_t z = g_seed;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
uint64_t pick(uint64_t n) { return rnd() % n; }

// ---- libc.prx's imports
int g_errno;
std::unique_ptr<d1::fios_native::Core> g_core;
int g_console[3] = {-1, -1, -1};  // its descriptors 0, 1, 2
int* imp_error() { return &g_errno; }
int imp_ok() { return 0; }
void* imp_tls(const void*) { static char text[64]; return text; }  // (strerror's buffer for an unknown number)
int64_t console_result(ssize_t r) { return r < 0 ? int64_t(int32_t(0x80020000u | uint32_t(d1::to_ps4_errno(errno)))) : r; }
int64_t imp_read(int fd, void* b, uint64_t n) { return console_result(read(g_console[fd], b, n)); }
int64_t imp_write(int fd, const void* b, uint64_t n) { return console_result(write(g_console[fd], b, n)); }
struct FiosOpen { uint32_t flags, rest[7]; };
uint32_t fios_open(const void*, uint32_t* out, const char* name, const FiosOpen* o, int32_t mode) {
    return g_core->open(name, uint16_t(o->flags), mode, *out);
}
uint32_t fios_close(const void*, uint32_t h) { return g_core->close(h); }
int64_t fios_read(const void*, uint32_t h, void* b, int64_t n) { return g_core->read(h, b, uint64_t(n)); }
int64_t fios_write(const void*, uint32_t h, const void* b, int64_t n) { return g_core->write(h, b, uint64_t(n)); }
int64_t fios_seek(uint32_t h, int64_t off, uint32_t origin) { return g_core->seek(h, off, origin); }
bool fios_valid(uint32_t h) { return g_core->valid(h); }
void imp_trap() { __builtin_trap(); }
const std::map<std::string, void*>& imports() {
    static const std::map<std::string, void*> all = [] {
        const std::pair<const char*, void*> named[] = {
            {"__error", (void*)&imp_error}, {"__tls_get_addr", (void*)&imp_tls}, {"malloc", (void*)&std::malloc}, {"free", (void*)&std::free},
            {"sceKernelRead", (void*)&imp_read}, {"sceKernelWrite", (void*)&imp_write},
            {"sceFiosFHOpenWithModeSync", (void*)&fios_open}, {"sceFiosFHCloseSync", (void*)&fios_close},
            {"sceFiosFHReadSync", (void*)&fios_read}, {"sceFiosFHWriteSync", (void*)&fios_write},
            {"sceFiosFHSeek", (void*)&fios_seek}, {"sceFiosIsValidHandle", (void*)&fios_valid},
            {"scePthreadMutexattrInit", (void*)&imp_ok}, {"scePthreadMutexattrSettype", (void*)&imp_ok},
            {"scePthreadMutexattrDestroy", (void*)&imp_ok}, {"scePthreadMutexInit", (void*)&imp_ok},
            {"scePthreadMutexDestroy", (void*)&imp_ok}, {"scePthreadMutexLock", (void*)&imp_ok},
            {"scePthreadMutexUnlock", (void*)&imp_ok}};
        std::map<std::string, void*> m;
        for (const auto& [name, f] : named) m[d1::nid_of(name)] = f;
        return m;
    }();
    return all;
}

// ---- the two sides
struct Side {
    void* (*fopen)(const char*, const char*);
    int (*fclose)(void*);
    int (*fflush)(void*);
    size_t (*fread)(void*, size_t, size_t, void*);
    size_t (*fwrite)(const void*, size_t, size_t, void*);
    int (*fseek)(void*, long, int);
    int (*fseeko)(void*, long, int);
    long (*ftell)(void*);
    long (*ftello)(void*);
    int (*ferror)(void*);
    int (*fgetc)(void*);
    int (*getchar)();
    int (*puts)(const char*);
    int (*fputs)(const char*, void*);
    void (*perror)(const char*);
    int (*printf)(const char*, ...);
    int (*fprintf)(void*, const char*, ...);
    int (*vprintf)(const char*, va_list);
    int (*vfprintf)(void*, const char*, va_list);
    void* standard[3];
    std::vector<void*> open;  // by the test's own number; the same on both sides
    int* error;
};
Side g_side[2];  // libc.prx, native
constexpr const char* kFunctions[] = {"fopen", "fclose", "fflush", "fread", "fwrite", "fseek", "fseeko", "ftell", "ftello",
                                      "ferror", "fgetc", "getchar", "puts", "fputs", "perror", "printf", "fprintf",
                                      "vprintf", "vfprintf"};
int call_v(Side& s, void* f, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    const int r = f ? s.vfprintf(f, fmt, ap) : s.vprintf(fmt, ap);
    va_end(ap);
    return r;
}

std::string g_report;
std::vector<std::string> g_calls;
fs::path g_root;

std::string file_text(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream o;
    o << f.rdbuf();
    return o.str();
}
// Both folders empty but for the mounts (the FIOS layer makes a mount's folder for a file opened to read too, the
// device only for writing: neither is libc.prx's doing).
void fresh_folders() {
    for (const char* side : {"console", "native"}) {
        fs::remove_all(g_root / side);
        for (const char* mount : {"data", "temp0", "hostapp"}) fs::create_directories(g_root / side / mount);
    }
}
bool same_folders(std::string& why) {
    std::map<std::string, std::string> all[2];
    for (int i = 0; i < 2; ++i) {
        const fs::path root = g_root / (i ? "native" : "console");
        for (const auto& e : fs::recursive_directory_iterator(root))
            if (!e.is_directory()) all[i][fs::relative(e.path(), root).string()] = file_text(e.path());
    }
    for (const auto& [name, text] : all[0]) {
        const auto n = all[1].find(name);
        if (n == all[1].end() || n->second != text) { why = name + " differs"; return false; }
    }
    if (all[0].size() != all[1].size()) { why = "the native side has files of its own"; return false; }
    return true;
}

struct Outcome {
    int64_t result = 0;
    int error = 0;
    std::vector<uint8_t> data;
};
std::string describe(const Outcome& o) {
    return "result " + std::to_string(o.result) + ", errno " + std::to_string(o.error) + ", " + std::to_string(o.data.size()) +
           " bytes read";
}
// runs a call on both sides with the same errno before it
template <class F> bool both(const std::string& what, F&& f) {
    g_calls.push_back(what);
    const int before = pick(4) ? int(pick(100)) : int(rnd());
    Outcome o[2];
    for (int i = 0; i < 2; ++i) {
        *g_side[i].error = before;
        o[i].result = f(g_side[i], o[i]);
        o[i].error = *g_side[i].error;
    }
    if (o[0].result == o[1].result && o[0].error == o[1].error && o[0].data == o[1].data) return true;
    g_report = what + "\nerrno " + std::to_string(before) + " before\nlibc.prx: " + describe(o[0]) + "\nnative:   " + describe(o[1]);
    return false;
}

const char* const kPaths[] = {"/data/a.bin", "/data/b.txt", "/data/c", "/temp0/t.txt", "/hostapp/log.txt", "/app0/read.txt",
                              "/app0/big.bin", "/app0/none", "/data/none", "/data/no/such/folder", "/data", "/app0", "relative.txt",
                              "", "/data/../x", "c:\\x", "/data/caf\xc3\xa9.txt", "/app0/new.txt"};
const char* const kModes[] = {"rb", "r+b", "wb", "ab", "r", "w", "a", "r+", "w+", "a+", "w+b", "a+b", "rb+", "rbb", "r++", "rb,x", "", "x", "+r", "b"};
const char* const kTexts[] = {"", "x", "\n", "one line\n", "no newline", "two\nlines\n", "two\nand a rest", "\n\n\n", "%d %s\n"};

std::string random_text(uint64_t max) {
    if (pick(2)) return kTexts[pick(std::size(kTexts))];
    std::string s(size_t(pick(max)), 0);
    for (auto& c : s) c = pick(40) ? char(' ' + pick(95)) : pick(3) ? '\n' : char(1 + pick(255));
    return s;
}
uint64_t random_size() {
    switch (pick(8)) {
    case 0: return pick(3);
    case 1: return pick(200000);
    case 2: return 0xfffe + pick(5);
    case 3: return 0xfe + pick(5);
    case 4: return pick(5000);
    default: return pick(64);
    }
}

int64_t open_streams() {
    int64_t n = 0;
    for (void* s : g_side[0].open) n += s != nullptr;
    return n;
}
// a stream for a call: one of the open ones, sometimes a standard one. The number is the same on both sides.
int pick_stream(int standard_odds) {
    if (!open_streams() || pick(100) < uint64_t(standard_odds)) return -1 - int(pick(3));
    for (;;) {
        const int i = int(pick(g_side[0].open.size()));
        if (g_side[0].open[size_t(i)]) return i;
    }
}
void* stream(Side& s, int i) { return i < 0 ? s.standard[-1 - i] : s.open[size_t(i)]; }

enum Options { kCloseStandard = 1 };
bool step(int options) {
    const int f = pick_stream(25);
    const std::string on = f < 0 ? std::string("std") + char('0' + (-1 - f)) : "stream " + std::to_string(f);
    switch (pick(24)) {
    case 0: case 1: case 2: {
        if (open_streams() >= 8) return true;
        const char* path = kPaths[pick(std::size(kPaths))];
        const char* mode = kModes[pick(pick(3) ? 4 : std::size(kModes))];
        const bool ok = both(std::string("fopen ") + path + " " + mode, [&](Side& s, Outcome&) {
            void* r = s.fopen(path, mode);
            int kind = r ? 1 : 0;
            for (int i = 0; i < 3; ++i) if (r == s.standard[i]) kind = 2 + i;
            s.open.push_back(kind == 1 ? r : nullptr);
            return kind;
        });
        return ok;
    }
    case 3: {
        if (f < 0 && !(options & kCloseStandard)) return true;
        const bool ok = both("fclose " + on, [&](Side& s, Outcome&) { return s.fclose(stream(s, f)); });
        if (f >= 0) for (auto& s : g_side) s.open[size_t(f)] = nullptr;
        return ok;
    }
    case 4: case 5: {
        const uint64_t size = pick(3) ? 1 : pick(9), count = pick(40) ? random_size() : UINT64_MAX / (1 + pick(3));
        if (size * count > 2000000 && !(size && count > UINT64_MAX / size)) return true;
        return both("fread " + on + " " + std::to_string(size) + " x " + std::to_string(count), [&](Side& s, Outcome& o) {
            std::vector<uint8_t> b(size && count > UINT64_MAX / size ? 1 : size_t(size * count) + 1, 0xcd);
            const size_t n = s.fread(b.data(), size, count, stream(s, f));
            o.data = b;
            return int64_t(n);
        });
    }
    case 6: case 7: case 8: {
        const uint64_t size = pick(3) ? 1 : pick(9), count = random_size() / (size ? size : 1);
        std::string text(size_t(size * count), 0);
        const bool lines = pick(2);
        const uint64_t base = rnd();
        for (size_t i = 0; i < text.size(); ++i) text[i] = char((base >> (i % 57)) * 31 + i);
        if (lines) for (auto& c : text) if (c == '\n') c = ' ';
        return both("fwrite " + on + " " + std::to_string(size) + " x " + std::to_string(count), [&](Side& s, Outcome&) {
            return int64_t(s.fwrite(text.data(), size, count, stream(s, f)));
        });
    }
    case 9: case 10: {
        const std::string text = random_text(pick(8) ? 700 : 150000);
        return both("fputs " + on + " " + std::to_string(text.size()), [&](Side& s, Outcome&) {
            return s.fputs(text.c_str(), stream(s, f));
        });
    }
    case 11: case 12: case 13: {
        long off = long(random_size()) * (pick(2) ? 1 : -1);
        if (!pick(6)) off = 0;
        if (!pick(9)) off = -1;
        if (!pick(60)) off = 0x180000000 + long(pick(100));  // (past 4 GiB: nothing is written there, see below)
        const int whence = pick(20) ? int(pick(3)) : int(pick(9)) - 4;
        const bool o64 = pick(2);
        return both((o64 ? "fseeko " : "fseek ") + on + " " + std::to_string(off) + " " + std::to_string(whence), [&](Side& s, Outcome&) {
            const int r = (o64 ? s.fseeko : s.fseek)(stream(s, f), off, whence);
            // a position far away is read back and left again
            if (r == 0 && s.ftell(stream(s, f)) > 0x1000000) return 1000 + int(s.ftell(stream(s, f)) % 1000000) + s.fseek(stream(s, f), 0, 0);
            return r;
        });
    }
    case 14: case 15: {
        const bool o64 = pick(2);
        return both((o64 ? "ftello " : "ftell ") + on, [&](Side& s, Outcome&) { return (o64 ? s.ftello : s.ftell)(stream(s, f)); });
    }
    case 16: return both("ferror " + on, [&](Side& s, Outcome&) { return s.ferror(stream(s, f)); });
    case 17: {
        const uint64_t n = 1 + pick(20);
        return both("fgetc " + on + " x " + std::to_string(n), [&](Side& s, Outcome& o) {
            for (uint64_t i = 0; i < n; ++i) {
                const int c = s.fgetc(stream(s, f));
                for (int k = 0; k < 4; ++k) o.data.push_back(uint8_t(c >> (8 * k)));
            }
            return 0;
        });
    }
    case 18: {
        const bool every = !pick(4);
        return both(every ? "fflush all" : "fflush " + on, [&](Side& s, Outcome&) { return s.fflush(every ? nullptr : stream(s, f)); });
    }
    case 19: {
        const std::string text = random_text(300);
        const char* fmt = pick(2) ? "%s:%d:%s\n" : "'%s' %08x %s|%5.2f %d %d %d %d %g %g %g %g %g %g %g %g";
        const int n = int(rnd());
        const double x = double(pick(100000)) / 7;
        const uint64_t how = pick(4);
        return both("formatted output " + std::to_string(how) + " on " + on + " " + fmt, [&](Side& s, Outcome&) {
            const char* t = text.c_str();
            if (how == 0) return s.printf(fmt, t, n, "end", x, 1, 2, 3, 4, 1., 2., 3., 4., 5., 6., 7., 8.);
            if (how == 1) return s.fprintf(stream(s, f), fmt, t, n, "end", x, 1, 2, 3, 4, 1., 2., 3., 4., 5., 6., 7., 8.);
            return call_v(s, how == 2 ? stream(s, f) : nullptr, fmt, t, n, "end", x, 1, 2, 3, 4, 1., 2., 3., 4., 5., 6., 7., 8.);
        });
    }
    case 20: {
        const std::string text = random_text(600);
        return both("puts " + std::to_string(text.size()), [&](Side& s, Outcome&) { return s.puts(text.c_str()); });
    }
    case 21: {
        const std::string text = random_text(300);
        const bool none = !pick(5);
        const int special[] = {0, 1, 94, 95, 0x97, 0x98, 0x99, 0x40f, 0x410, 0x411, 0x419, 0x41a, 0x41b, 0x41c, 0x41f, 0x420,
                               0x421, 0x426, 0x427, 0x428, 0x431, 0x432, 0x433, -1, INT32_MIN, INT32_MAX};
        const int e = pick(2) ? int(pick(100)) : pick(3) ? special[pick(std::size(special))] : int(rnd());
        return both("perror, errno " + std::to_string(e), [&](Side& s, Outcome&) {
            *s.error = e;
            s.perror(none ? nullptr : text.c_str());
            return 0;
        });
    }
    case 22: return both("getchar", [&](Side& s, Outcome&) { return s.getchar(); });
    default: return both("ferror null, fclose null", [&](Side& s, Outcome&) { return s.ferror(nullptr) * 10 + s.fclose(nullptr); });
    }
}
}  // namespace

extern "C" {
void* probe_import(const char* nid) {
    const auto it = imports().find(nid);
    return it == imports().end() ? nullptr : it->second;
}
const char* probe_nid(const char* name) {
    static std::string nid;
    nid = d1::nid_of(name);
    return nid.c_str();
}
void* probe_trap() { return (void*)&imp_trap; }
const char* probe_function(int i) { return i < int(std::size(kFunctions)) ? kFunctions[i] : nullptr; }
const char* probe_report() { return g_report.c_str(); }

// `functions`: libc.prx's own, in probe_function's order, then its _Stdin, _Stdout, _Stderr
void probe_setup(void* const* functions, const char* root) {
    static_assert(offsetof(Side, standard) == sizeof(void*) * std::size(kFunctions));
    std::signal(SIGXFSZ, SIG_IGN);
    std::memcpy(static_cast<void*>(&g_side[0]), functions, offsetof(Side, standard) + sizeof g_side[0].standard);
    auto* own = reinterpret_cast<void**>(&g_side[1]);
    for (size_t i = 0; i < std::size(kFunctions); ++i) own[i] = d1::native_stdio_import(d1::nid_of(kFunctions[i]), false);
    const char* const objects[] = {"_Stdin", "_Stdout", "_Stderr"};
    for (int i = 0; i < 3; ++i) g_side[1].standard[i] = d1::native_stdio_import(d1::nid_of(objects[i]), true);
    g_side[0].error = &g_errno;
    g_side[1].error = &errno;
    g_root = root;
    fs::create_directories(g_root / "assets");
    fresh_folders();
    std::ofstream(g_root / "assets" / "read.txt", std::ios::binary) << "first\nsecond\r\nthird, no newline";
    std::string big(200001, 0);
    for (size_t i = 0; i < big.size(); ++i) big[i] = char(i * 7 + i / 251);
    std::ofstream(g_root / "assets" / "big.bin", std::ios::binary) << big;
    std::ofstream(g_root / "stdin", std::ios::binary) << big.substr(0, 70000);
    g_core = std::make_unique<d1::fios_native::Core>(g_root / "assets", g_root / "console");
    d1::file_device::prepare(g_root / "assets", g_root / "native");
}

// `count` sequences of `steps` calls. full: standard output and error are a device that is full; limit: the size no
// file may pass (0: none). 0 when all were identical, else the failing sequence's number + 1 (report set).
uint64_t probe_run(uint64_t seed, uint64_t count, uint64_t steps, int full, uint64_t limit, int options) {
    std::fflush(nullptr);
    int saved[3];
    for (int i = 0; i < 3; ++i) saved[i] = dup(i);
    const auto route = [&](int i, const std::string& name) {
        const int flags = i ? O_WRONLY | O_CREAT | O_TRUNC | O_APPEND : O_RDONLY;
        const std::string base = (g_root / name).string();
        g_console[i] = open(i && full ? "/dev/full" : i ? (base + ".console").c_str() : base.c_str(), flags, 0600);
        const int own = open(i && full ? "/dev/full" : i ? (base + ".native").c_str() : base.c_str(), flags, 0600);
        dup2(own, i);
        close(own);
    };
    route(0, "stdin"), route(1, "stdout"), route(2, "stderr");
    rlimit before{};
    getrlimit(RLIMIT_FSIZE, &before);
    if (limit) {
        const rlimit now{limit, before.rlim_max};
        setrlimit(RLIMIT_FSIZE, &now);
    }
    uint64_t failed = 0;
    for (uint64_t n = 0; n < count && !failed; ++n) {
        g_seed = seed * 0x9e3779b97f4a7c15ull + n;
        g_calls.clear();
        bool ok = true;
        for (uint64_t i = 0; i < steps && ok; ++i) ok = step(options);
        for (size_t f = 0; f < g_side[0].open.size() && ok; ++f)
            if (g_side[0].open[f]) ok = both("closing " + std::to_string(f), [&](Side& s, Outcome&) { return s.fclose(s.open[f]); });
        for (auto& s : g_side) s.open.clear();
        if (ok) ok = both("fflush all, at the end", [&](Side& s, Outcome&) { return s.fflush(nullptr); });
        if (ok && !full) {
            for (const char* name : {"stdout", "stderr"}) {
                const std::string base = (g_root / name).string();
                if (file_text(base + ".console") == file_text(base + ".native")) continue;
                ok = false;
                g_report = std::string(name) + " differs";
            }
            for (int i = 1; i < 3; ++i) if (ftruncate(g_console[i], 0) || ftruncate(i, 0)) ok = false;
        }
        if (ok) ok = same_folders(g_report);
        if (!ok) {
            failed = n + 1;
            for (size_t i = g_calls.size() > 40 ? g_calls.size() - 40 : 0; i < g_calls.size(); ++i) g_report += "\n  " + g_calls[i];
        }
        if (n % 16 == 15) fresh_folders();  // (the files are carried from one sequence to the next, then start anew)
        for (int i : {g_console[0], 0}) lseek(i, 0, SEEK_SET);
    }
    if (limit) setrlimit(RLIMIT_FSIZE, &before);
    for (int i = 0; i < 3; ++i) dup2(saved[i], i), close(saved[i]), close(g_console[i]);
    return failed;
}

// Every place of the stream table taken, one freed and taken again. 0 when both sides agree.
int probe_many() {
    g_calls.clear();
    int opened = 0;
    for (;;) {
        bool more = false;
        const bool ok = both("fopen number " + std::to_string(opened), [&](Side& s, Outcome&) {
            void* r = s.fopen("/app0/read.txt", "rb");
            if (r) s.open.push_back(r);
            more = r != nullptr;
            return more;
        });
        if (!ok) return -1;
        if (!more) break;
        ++opened;
    }
    if (!both("one closed, one opened", [&](Side& s, Outcome&) {
            const int r = s.fclose(s.open[7]);
            s.open[7] = s.fopen("/app0/read.txt", "rb");
            return r * 10 + (s.open[7] != nullptr) + s.fgetc(s.open[7]) * 100;
        })) return -1;
    for (size_t i = 0; i < g_side[0].open.size(); ++i)
        if (!both("fclose", [&](Side& s, Outcome&) { return s.fclose(s.open[i]); })) return -1;
    for (auto& s : g_side) s.open.clear();
    return opened;
}
}
