// The probe for verify_havok_file_system.py: external_libraries/havok/file_system.cpp and its overrides (P0111).
//
// probe_faithful: the original's code and the reconstruction on the same random objects, FIOS's stubs answered from the
// case's seed; every call, result and object must be the same. Havok's own helpers (its strings, paths, name filter,
// entries) run in the image, over a heap of the probe's; the buffered streams' makers and the warning's stream are
// stand-ins.
// probe_files: random sequences of calls on real files, the original over the recovered FIOS (native/src/
// fios_native_core.h) in one folder and the overrides over the real file device in another. Results, errors (by the status
// FIOS had for the host's), positions, what was read, entries and in the end the folders must be the same.
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "external_libraries/havok/platform.h"
#include "file_device.h"
#include "fios_native_core.h"

using namespace d1::havok;
using d1::image_global;
namespace fs = std::filesystem;

namespace d1 {
struct HostThread {};
HostThread* host_thread_self_named(const char*) { static HostThread t; return &t; }
void register_guest_thread(const char*) {}
void* tls_create_thread_block() { return nullptr; }
void tls_set_current(void*) {}
void* guest_thread_pointer() { void* p; __asm__("mov %%fs:0,%0" : "=r"(p)); return p; }
namespace os { void set_thread_name(const char*) {} }
}  // namespace d1

namespace {
uint64_t g_seed;
uint64_t rnd() {
    uint64_t z = g_seed += 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
uint64_t pick(uint64_t n) { return rnd() % n; }
std::string g_log;
__attribute__((format(printf, 1, 2))) void say(const char* f, ...) {
    char b[0x900];
    va_list ap;
    va_start(ap, f);
    vsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    g_log += b;
    g_log += '\n';
}
const char* shown(const char* s) { return s ? s : "(null)"; }

// ---- the thread's memory: taken in order from an arena that each run starts anew, filled with a pattern
alignas(16) uint8_t g_arena[0x100000];
size_t g_used;
std::map<void*, int32_t> g_taken;
bool g_quiet, g_real;  // g_real: real files, and memory
struct FakeHeap { const void* const* vtable; } g_heap;
uint8_t g_router[0x80];
void* g_router_slot = g_router;
D1_GAME_ABI void* heap_alloc(FakeHeap*, int32_t n) {
    void* p = g_arena + g_used;
    if (g_real) p = std::malloc(size_t(n));
    else g_used += (size_t(n) + 31) & ~size_t(15);
    std::memset(p, 0xa5, size_t(n));
    g_taken[p] = n;
    if (!g_quiet) say("take %d", n);
    return p;
}
D1_GAME_ABI void heap_free(FakeHeap*, void* p, int32_t n) {
    if (!g_quiet) say("give %td %d", static_cast<uint8_t*>(p) - g_arena, n);
    if (g_real) {
        if (g_taken[p] != n) say("OF ANOTHER SIZE");
        std::free(p);
    }
    if (!g_taken.erase(p) && p >= g_arena && p < g_arena + sizeof g_arena) say("GIVEN TWICE");
}
D1_GAME_ABI void* list_alloc(FakeHeap* h, int32_t* n) { return heap_alloc(h, *n); }
D1_GAME_ABI void* list_grow(FakeHeap* h, void* old, int32_t was, int32_t* n) {
    void* p = heap_alloc(h, *n);
    std::memcpy(p, old, size_t(was));
    heap_free(h, old, was);
    return p;
}
const void* const g_heap_calls[] = {nullptr, nullptr, (void*)&heap_alloc, (void*)&heap_free, nullptr};
const void* const g_list_calls[] = {nullptr, nullptr, nullptr, nullptr, (void*)&list_alloc, (void*)&heap_free, (void*)&list_grow};

// ---- FIOS
bool g_handle_set;  // the caller sets the handle before it opens (a writer does)
std::unique_ptr<d1::fios_native::Core> g_core;  // of the real files
uint32_t answer() { const auto k = pick(3); return k ? 0 : pick(2) ? 0x80820000u | uint32_t(pick(0x30)) : uint32_t(rnd()); }
int64_t count_answer(int64_t n) {
    const auto k = pick(8);
    return k == 0 ? int32_t(0x80820015) : k == 1 ? 0 : k == 2 ? int64_t(rnd()) : k == 3 ? -1 : n;
}
constexpr uint32_t kInvalid = 0x80820005;  // (what FIOS made of a negative count is not known: taken as the kernel's EINVAL)
uint32_t bits(const void* p) { uint32_t f; std::memcpy(&f, p, 4); return f; }
uint32_t bytes_of(const void* p, size_t n) {
    uint32_t h = 0x811c9dc5;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x1000193;
    return h;
}
D1_GAME_ABI uint32_t f_open(void* a, uint32_t* out, const char* name, const void* o) {
    if (g_real) return g_core->open(name, uint16_t(bits(o)), -1, *out);
    const uint32_t r = answer();
    if (g_handle_set) say("handle was %x", *out);
    if (!r || pick(2)) *out = uint32_t(pick(4) ? pick(100) : rnd());
    say("open %p '%s' %x %x: %x %x", a, shown(name), bits(o), bytes_of(o, 0x18), r, r ? 0 : *out);
    return r;
}
D1_GAME_ABI uint32_t f_close(void* a, uint32_t h) {
    if (g_real) return g_core->close(h);
    say("close %p %x", a, h);
    return answer();
}
D1_GAME_ABI int64_t f_write(void* a, uint32_t h, const void* p, int64_t n) {
    if (g_real) return n < 0 ? int32_t(kInvalid) : g_core->write(h, p, uint64_t(n));
    const int64_t r = count_answer(n);
    say("write %p %x %p %lld: %llx", a, h, p, (long long)n, (long long)r);
    return r;
}
D1_GAME_ABI int64_t f_read(void* a, uint32_t h, void* p, int64_t n) {
    if (g_real) return n < 0 ? int32_t(kInvalid) : g_core->read(h, p, uint64_t(n));
    const int64_t r = count_answer(n);
    say("read %p %x %p %lld: %llx", a, h, p, (long long)n, (long long)r);
    return r;
}
D1_GAME_ABI int64_t f_seek(uint32_t h, int64_t o, uint32_t from) {
    if (g_real) return g_core->seek(h, o, from);
    const auto k = pick(5);
    const int64_t r = k == 0 ? -1 : k == 1 ? int64_t(rnd()) : k == 2 ? 0xffffffff : k == 3 ? 0 : -2;
    say("seek %x %lld %u: %llx", h, (long long)o, from, (long long)r);
    return r;
}
D1_GAME_ABI int64_t f_tell(uint32_t h) {
    if (g_real) return g_core->tell(h);
    say("tell %x", h);
    return int64_t(rnd());
}
D1_GAME_ABI uint32_t f_sync(void* a, uint32_t h) {
    if (g_real) return g_core->sync(h);
    say("sync %p %x", a, h);
    return answer();
}
D1_GAME_ABI uint32_t f_stat(void* a, const char* name, d1::fios_contract::Stat* s) {
    if (g_real) return g_core->stat(name, *s);
    auto* w = reinterpret_cast<uint8_t*>(s);
    for (size_t i = 0; i < sizeof *s; ++i) w[i] = uint8_t(rnd());
    const uint32_t r = answer();
    say("stat %p '%s': %x", a, shown(name), r);
    return r;
}
D1_GAME_ABI uint32_t f_delete(void* a, const char* name) {
    if (g_real) return g_core->remove(name, d1::fios_native::Core::DeleteKind::file);
    say("delete %p '%s'", a, shown(name));
    return answer();
}
D1_GAME_ABI uint32_t f_mkdir(void* a, const char* name) {
    if (g_real) {
        std::error_code ec;
        const uint32_t r = g_core->create_directory(name, {}, ec);
        g_core->drain();
        return r;
    }
    say("mkdir %p '%s'", a, shown(name));
    return answer();
}
D1_GAME_ABI uint32_t f_list(void* a, uint32_t* out, const char* name, void* buffer, uint64_t size) {
    if (g_real) return g_core->open_directory(name, *out);
    const uint32_t r = answer();
    *out = r ? uint32_t(pick(2) * 77) : uint32_t(1 + pick(100));
    say("list %p '%s' %td %llx: %x %x", a, shown(name), static_cast<uint8_t*>(buffer) - g_arena, (unsigned long long)size, r, *out);
    return r;
}
const char* const kNames[] = {"", ".", "..", "...", ".a", "..b", "a.txt", "b.dat", ".txt", "txt", "x/y.txt", "readme", "a.txt.bak",
                              "a much longer name that does not fit in place beside its folder, and then some more of it, to be sure that it never does.txt"};
int g_left;  // of a listing's entries
D1_GAME_ABI uint32_t f_next(void* a, uint32_t h, d1::fios_contract::DirectoryEntry* e) {
    if (g_real) {  // (a link that leads nowhere, which a console has not: the shim ended the listing there)
        uint32_t r;
        do r = g_core->read_directory(h, *e);
        while (r == d1::fios_native::status(std::make_error_code(std::errc::no_such_file_or_directory)));
        return r;
    }
    auto* w = reinterpret_cast<uint8_t*>(e);
    for (size_t i = 0; i < sizeof *e; ++i) w[i] = uint8_t(rnd());
    const uint32_t r = g_left-- > 0 ? 0 : pick(2) ? 0x80820010 : answer() | 1;
    e->name_offset = uint16_t(pick(40));
    std::strcpy(e->path + e->name_offset, kNames[pick(std::size(kNames))]);
    say("next %p %x: %x '%s'", a, h, r, e->path + e->name_offset);
    return r;
}
D1_GAME_ABI uint32_t f_unlist(void* a, uint32_t h) {
    if (g_real) return g_core->close_directory(h);
    say("unlist %p %x", a, h);
    return answer();
}

// ---- the library around it
const char* object(const Stream* s) {
    static char b[2][0x80];
    static int n;
    char* t = b[n ^= 1];
    if (!s) return "none";
    std::snprintf(t, 0x80, "%llx %x %d %d %d", (unsigned long long)s->vtable, s->size, s->references, s->handle, s->good);
    return t;
}
D1_GAME_ABI Stream* h_buffered(void* f, Stream* s, uint32_t flags) {
    if (!g_real) say("buffered %p [%s] %x", f, object(s), flags);
    return s;
}
D1_GAME_ABI Stream* h_buffered_reader(void* f, Stream* s, uint32_t flags) {
    if (!g_real) say("reader's");
    return h_buffered(f, s, flags);
}
void* g_warning;
char* g_warning_text;
D1_GAME_ABI void h_text_open(void* s, char* text, int32_t n) { g_warning = s, g_warning_text = text; say("text %d", n); }
D1_GAME_ABI void* h_text_add(void* s, const char* t) { say("add %d '%s'", s == g_warning, t); return s; }
D1_GAME_ABI void h_warn(uint32_t id, const char* t, const char* file, int32_t line) {
    say("warn %x %d '%s' %d", id, t == g_warning_text, file, line);
}
D1_GAME_ABI void h_text_close(void* s) { say("text closed %d", s == g_warning); }
D1_GAME_ABI size_t c_strlen(const char* s) { return std::strlen(s); }
D1_GAME_ABI char* c_strcpy(char* d, const char* s) { return std::strcpy(d, s); }
D1_GAME_ABI void* c_memcpy(void* d, const void* s, size_t n) { return std::memcpy(d, s, n); }
const std::pair<uint32_t, void*> kPatched[] = {
    {0x012aad00, (void*)&f_open},   {0x012aad10, (void*)&f_close},  {0x012aae70, (void*)&f_write},  {0x012abe40, (void*)&f_read},
    {0x012abe20, (void*)&f_seek},   {0x012abe30, (void*)&f_tell},   {0x012abe10, (void*)&f_sync},   {0x012abdc0, (void*)&f_stat},
    {0x012abda0, (void*)&f_delete}, {0x012abdb0, (void*)&f_mkdir},  {0x012abdd0, (void*)&f_list},   {0x012abdf0, (void*)&f_next},
    {0x012abde0, (void*)&f_unlist}, {0x00c3a3a0, (void*)&h_buffered_reader}, {0x00c3a400, (void*)&h_buffered},
    {0x00c30e00, (void*)&h_text_open}, {0x00c3da70, (void*)&h_text_add}, {0x00c30fc0, (void*)&h_warn}, {0x00c3d9f0, (void*)&h_text_close},
    {0x012aa810, (void*)&c_strlen}, {0x012abd90, (void*)&c_strcpy}, {0x012aa7c0, (void*)&c_memcpy}};

// ---- the functions
struct Calls {
    decltype(&file_system_open_reader) open_reader;
    decltype(&file_system_open_writer) open_writer;
    decltype(&file_system_remove) remove;
    decltype(&file_system_make_directory) make_directory;
    decltype(&file_system_stat) stat;
    decltype(&file_system_list) list;
    decltype(&listing_delete) list_delete;
    decltype(&listing_next) next;
    decltype(&listing_destroy) list_destroy;
    decltype(&writer_open) writer;
    decltype(&writer_delete) w_delete;
    decltype(&writer_destroy) w_destroy;
    decltype(&writer_write) write;
    decltype(&writer_flush) flush;
    decltype(&writer_good) w_good;
    decltype(&writer_seek) w_seek;
    decltype(&stream_tell) tell;
    decltype(&reader_open) reader;
    decltype(&reader_delete) r_delete;
    decltype(&reader_destroy) r_destroy;
    decltype(&reader_read) read;
    decltype(&reader_peek) peek;
    decltype(&reader_seek) r_seek;
};
constexpr uint32_t kAddresses[] = {0x00c37560, 0x00c37590, 0x00c375d0, 0x00c375f0, 0x00c37610, 0x00c37690, 0x00c37790, 0x00c37830,
                                   0x00c379c0, 0x00c3e6b0, 0x00c3e790, 0x00c3e800, 0x00c3e840, 0x00c3e930, 0x00c3e940, 0x00c3e960,
                                   0x00c3e980, 0x00c3e990, 0x00c3ea70, 0x00c3eae0, 0x00c3eb20, 0x00c3eb60, 0x00c3ebc0};
static_assert(sizeof(Calls) == 8 * std::size(kAddresses));
Calls g_original;
const Calls kFaithful = {file_system_open_reader, file_system_open_writer, file_system_remove, file_system_make_directory,
                         file_system_stat, file_system_list, listing_delete, listing_next, listing_destroy, writer_open,
                         writer_delete, writer_destroy, writer_write, writer_flush, writer_good, writer_seek, stream_tell,
                         reader_open, reader_delete, reader_destroy, reader_read, reader_peek, reader_seek};
Calls g_enhanced;  // (the registry's: what the game runs)

const char* const kPaths[] = {"", ".", "/", "/data", "/data/sub", "/data/sub/", "/temp0/a.txt", "/app0/x", "relative/name"};
const char* const kEndings[] = {nullptr, "*", "*.txt", "*t", "*.dat", "*a.txt"};

std::string one_faithful(const Calls& c, int which, uint64_t seed) {
    g_seed = seed;
    g_log.clear();
    g_used = 0;
    g_taken.clear();
    std::memset(g_arena, 0, 0x2000);
    alignas(16) static uint8_t memory[0x100];
    for (auto& b : memory) b = uint8_t(rnd());
    void* f = reinterpret_cast<void*>(rnd());
    const char* path = kPaths[pick(std::size(kPaths))];
    auto* s = reinterpret_cast<Stream*>(memory);
    auto* l = reinterpret_cast<Listing*>(memory);
    auto* e = reinterpret_cast<Entry*>(memory + 0x40);
    static uint8_t data[0x40];
    const int32_t handles[] = {-1, 0, 1, 77, INT32_MIN, int32_t(rnd())};
    const int32_t n = pick(4) ? int32_t(pick(0x40)) : int32_t(rnd()), from = int32_t(pick(4));
    e->path = 0;
    g_quiet = true;
    if (pick(2)) string_set(&e->path, "an old path");
    if (which >= 6 && which <= 8) {
        l->handle = pick(5) ? uint32_t(1 + pick(9)) : 0;
        string_set(&l->directory, path);
        string_set(&l->ending, kEndings[pick(std::size(kEndings))]);
        l->buffer = pick(3) ? d1::game_function<D1_GAME_ABI void*(void*, int32_t)>(0x00c2e480)(heap(), 0x100) : nullptr;
        if (pick(2)) l->size = 0xffff;
    } else if (which >= 10) {
        s->handle = handles[pick(6)];
        if (pick(2)) s->good = uint8_t(pick(2));
        if (pick(2)) s->size = 0xffff;
    }
    g_quiet = false;
    g_left = int(pick(6));
    g_handle_set = which == 9;
    int64_t r = 0;
    const void* made = nullptr;
    size_t size = 0;
    switch (which) {
    case 0: made = c.open_reader(f, path, uint32_t(rnd())), size = 0x11; break;
    case 1: made = c.open_writer(f, path, uint32_t(rnd())), size = 0x11; break;
    case 2: r = c.remove(f, path); break;
    case 3: r = c.make_directory(f, path); break;
    case 4: r = c.stat(f, path, e); break;
    case 5: made = c.list(f, path, kEndings[pick(std::size(kEndings))]), size = 0x38; break;
    case 6: c.list_delete(l); break;
    case 7: r = c.next(l, e); break;
    case 8: c.list_destroy(l); break;
    case 9: made = c.writer(path, rnd(), uint16_t(rnd())), size = 0x11; break;
    case 10: c.w_delete(s); break;
    case 11: c.w_destroy(s); break;
    case 12: r = c.write(s, data, n); break;
    case 13: c.flush(s); break;
    case 14: r = c.w_good(s); break;
    case 15: r = c.w_seek(s, n, from); break;
    case 16: r = c.tell(s); break;
    case 17: made = c.reader(path), size = 0x11; break;
    case 18: c.r_delete(s); break;
    case 19: c.r_destroy(s); break;
    case 20: r = c.read(s, data, n); break;
    case 21: r = c.peek(s, data, n); break;
    case 22: r = c.r_seek(s, n, from); break;
    }
    say("= %lld %td %x", (long long)r, made ? static_cast<const uint8_t*>(made) - g_arena : -1, made ? bytes_of(made, size) : 0);
    if (made && which == 5) {
        auto* m = static_cast<const Listing*>(made);
        say("'%s' '%s'", reinterpret_cast<const char*>(m->directory & ~1ull), shown(reinterpret_cast<const char*>(m->ending & ~1ull)));
    }
    say("memory %x, entry '%s' %llx, taken %zu, next %llx", bytes_of(memory, sizeof memory), shown(reinterpret_cast<const char*>(e->path & ~1ull)),
        (unsigned long long)e->size, g_taken.size(), (unsigned long long)rnd());
    return g_log;
}

// ---- real files
fs::path g_root;
int g_fail;  // the next writes to a file fail with this errno
int g_syncs;
std::string file_text(const fs::path& p) {
    if (fs::file_size(p) > 50000000) return "too big";
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}
std::string tree(const fs::path& root) {
    std::set<std::string> all;
    for (const auto& e : fs::recursive_directory_iterator(root))
        if (!e.exists()) all.insert(fs::relative(e.path(), root).string() + " leads nowhere");
        else all.insert(fs::relative(e.path(), root).string() + (e.is_directory() ? "/" : " " + std::to_string(fs::file_size(e.path())) + " " +
                   std::to_string(std::hash<std::string>{}(file_text(e.path())))));
    std::string s;
    for (const auto& x : all) s += "  " + x + "\n";
    return s;
}
void fresh() {
    for (const char* side : {"console", "pc"}) {
        fs::remove_all(g_root / side);
        fs::create_directories(g_root / side / "data" / "sub" / "deep");
        fs::create_directories(g_root / side / "temp0");  // (which the FIOS shim made when a file was only read, too)
        std::ofstream(g_root / side / "data" / "a.txt", std::ios::binary) << "0123456789abcdef";
        std::ofstream(g_root / side / "data" / "sub" / "b.dat", std::ios::binary) << std::string(20000, 'b');
        std::ofstream(g_root / side / "data" / "sub" / "c.txt", std::ios::binary) << "c";
        std::ofstream(g_root / side / "data" / "empty", std::ios::binary);
        std::ofstream(g_root / side / "data" / "sub" / kNames[13], std::ios::binary) << "long";
        fs::create_symlink("nowhere", g_root / side / "data" / "sub" / "dangling.txt");
        const timespec old[2] = {{-5000000, 250000000}, {pick(2) ? -5000000 : 1400000000, 250000000}};
        utimensat(AT_FDCWD, (g_root / side / "data" / "a.txt").c_str(), old, 0);
        const timespec whole[2] = {{1400000000, 0}, {pick(2) ? 1400000000 : -1400000000, 0}};
        utimensat(AT_FDCWD, (g_root / side / "data" / "sub" / "c.txt").c_str(), whole, 0);
    }
}
const char* const kFiles[] = {"/data/a.txt", "/data/sub/b.dat", "/data/sub/c.txt", "/data/empty", "/data/new", "/data/sub/new.txt",
                              "/data/none/new", "/data/sub", "/data", "/app0/asset.bin", "/app0/new", "/app0", "", ".", "/", "/data/../x",
                              "c:\\x", "/data/sub/dangling.txt", "/data/made", "/data/made/file", "/temp0/t", "loose"};
struct Side {
    const Calls* calls;
    const char* folder;
    std::vector<Stream*> streams;  // (writers and readers, in the same order on both sides)
    bool enhanced;
};
std::string error_of(const Side& s, int64_t r) {  // FIOS's status for a failure
    if (r >= 0) return std::to_string(r);
    char b[16];
    std::snprintf(b, sizeof b, "%x", s.enhanced ? d1::fios_native::status({int(-r), std::generic_category()}) : uint32_t(r));
    return b;
}
std::string entry_of(const Side& s, const Entry& e) {
    const char* p = reinterpret_cast<const char*>(e.path & ~1ull);
    std::error_code ec;
    auto where = d1::pc_io::decode_retail_path(p, ec);
    struct stat st{};
    const auto host = (where->root == d1::pc_io::Root::assets ? g_root / "assets" : g_root / s.folder) / where->relative;
    ::stat(host.c_str(), &st);
    std::string t = p;
    // (a directory's size is the file system's own business: 0 on the PC)
    if (e.kind == 2) t += " folder" + std::string(s.enhanced && e.size ? " SIZE" : "");
    else t += " " + std::to_string(e.kind) + " " + std::to_string(e.size);
    return t + (e.modified == int64_t(st.st_mtime) * 1000000000 ? " its time " : " ANOTHER TIME ") + std::to_string(int64_t(e.file_system));
}
std::string state(const Stream* s) { return std::string(s->handle >= 0 ? " open" : s->handle == -1 ? " closed" : " ?") + (s->good == 1 ? " good" : s->good ? " odd" : " bad"); }

std::string step(Side& s, uint64_t seed) {
    g_seed = seed;
    g_log.clear();
    g_fail = 0;
    const Calls& c = *s.calls;
    static std::vector<uint8_t> data(0x30000);
    const auto kind = pick(12);
    const char* path = kFiles[pick(std::size(kFiles))];
    void* f = reinterpret_cast<void*>(0x1234);
    std::string r;
    Stream* t = s.streams.empty() ? nullptr : s.streams[pick(s.streams.size())];
    const bool writer = t && t->vtable == &image_global<uint8_t>(kWriterVtable);
    const int syncs = g_syncs;
    if (kind <= 1 || !t) {
        const uint32_t flags = uint32_t(pick(4));
        Stream* n = kind == 1 ? c.open_writer(f, path, flags) : c.open_reader(f, path, flags);
        r = std::string("open ") + path + (n ? state(n) + " " + std::to_string(n->size) + " " + std::to_string(n->references) : " none");
        if (n) s.streams.push_back(n);
    } else if (kind == 2) {
        r = std::string("remove ") + path + " " + std::to_string(c.remove(f, path));
    } else if (kind == 3) {
        r = std::string("make ") + path + " " + std::to_string(c.make_directory(f, path));
    } else if (kind == 4) {
        Entry e{};
        r = std::string("stat ") + path + " " + std::to_string(c.stat(f, path, &e));
        if (e.path) r += " " + entry_of(s, e);
        string_clear(&e.path);
    } else if (kind == 5) {
        Listing* l = c.list(f, path, kEndings[pick(std::size(kEndings))]);
        r = std::string("list ") + path + (l ? "" : " none");
        if (l) {
            r += " " + std::to_string(l->size) + " " + std::to_string(l->references) + (l->open == 1 ? "" : " SHUT") +
                 (l->vtable == &image_global<uint8_t>(kListingVtable) ? "" : " ANOTHER TABLE") + (s.enhanced && l->buffer ? " A BUFFER" : "");
            const uint32_t directory = l->handle;
            std::multiset<std::string> all;
            for (int stop = pick(4) ? 1000 : int(pick(2)); stop-- > 0;) {
                Entry e{};
                if (!c.next(l, &e)) { r += l->handle ? " LEFT OPEN" : " whole"; if (c.next(l, &e)) r += " AGAIN"; string_clear(&e.path); break; }
                all.insert(entry_of(s, e));
                string_clear(&e.path);
            }
            if (r.find("whole") != r.npos) for (const auto& x : all) r += "\n    " + x;  // (each folder has its own order)
            if (pick(2)) c.list_delete(l);
            else {
                l->vtable = nullptr;
                c.list_destroy(l);
                r += l->handle == 0 && l->vtable == &image_global<uint8_t>(kListingVtable) ? " ended" : " NOT ENDED";
                heap_give(l, 0x38);
            }
            if (s.enhanced ? d1::file_device::close_directory(directory) : g_core->close_directory(directory) == 0) r += " STILL THERE";
        }
    } else if (kind == 6) {
        const auto at = size_t(std::find(s.streams.begin(), s.streams.end(), t) - s.streams.begin());
        if (writer) pick(2) ? c.w_delete(t) : (t->vtable = nullptr, c.w_destroy(t), r = state(t) + (t->vtable == &image_global<uint8_t>(kWriterVtable) ? "" : " ANOTHER TABLE"), heap_give(t, 0x18));
        else pick(2) ? c.r_delete(t) : (t->vtable = nullptr, c.r_destroy(t), r = state(t) + (t->vtable == &image_global<uint8_t>(kReaderVtable) ? "" : " ANOTHER TABLE"), heap_give(t, 0x18));
        s.streams.erase(s.streams.begin() + long(at));
        r = "end " + std::to_string(at) + r;
    } else if (kind == 7) {
        const int32_t offsets[] = {0, 1, -1, 16, -7, 70000, 2000000000, -2000000000, int32_t(rnd())};
        int32_t o = offsets[pick(9)];
        const int32_t from = int32_t(pick(4));
        if (writer && o > 70000) o %= 70000;  // (no files of gigabytes; a reader goes past 4 GB)
        const int32_t x = writer ? c.w_seek(t, o, from) : c.r_seek(t, o, from);
        r = "seek " + std::to_string(o) + " from " + std::to_string(from) + " " + std::to_string(x) + state(t);
    } else {
        const int32_t counts[] = {0, 1, 5, 16, 1000, 0x18000, -1};
        const int32_t n = counts[pick(kind == 8 ? 6 : 7)];
        for (int i = 0; i < n; ++i) data[size_t(i)] = uint8_t(i * 7 + int(seed));
        if (writer) {
            if (!pick(6)) g_fail = pick(2) ? EROFS : ENOSPC;
            const bool lent = !pick(8);
            if (lent) t->good = 0;  // (a handle that is not its own)
            r = "write " + std::to_string(n) + " " + error_of(s, c.write(t, n || pick(2) ? data.data() : nullptr, n)) + state(t);
            if (lent) t->good = 1;
            if (t->handle >= 0) c.flush(t);
            r += std::to_string(g_syncs - syncs);
        } else {
            const bool peek = kind & 1;
            if (n < 0 || n > 0) std::memset(data.data(), 0x11, n < 0 ? 16 : size_t(n));
            const int32_t x = peek ? c.peek(t, data.data(), n) : c.read(t, data.data(), n);
            r = (peek ? "peek " : "read ") + std::to_string(n) + " " + error_of(s, x) + state(t) + " " + std::to_string(bytes_of(data.data(), n < 0 ? 16 : size_t(n)));
        }
    }
    g_fail = 0;
    for (Stream* x : s.streams) r += "\n  at " + std::to_string(c.tell(x)) + (c.w_good(x) ? "" : " closed");
    r += "\n" + g_log;
    return r;
}
std::string g_report;
}  // namespace

extern "C" {
// The host's calls under both sides (pc_file.h), so that a write can be made to fail and a sync be counted.
__attribute__((visibility("hidden"))) ssize_t pwrite(int fd, const void* p, size_t n, off_t at) {
    if (g_fail) { errno = g_fail; return -1; }
    return syscall(SYS_pwrite64, fd, p, n, at);
}
__attribute__((visibility("hidden"))) int fsync(int) { ++g_syncs; return 0; }

void probe_setup(const char* root) {
    for (const auto& [va, f] : kPatched) {
        uint8_t code[12] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
        std::memcpy(code + 2, &f, 8);
        std::memcpy(&image_global<uint8_t>(va), code, 12);
    }
    static uint64_t guard = 0x5151;
    image_global<uint64_t*>(0x01a1f100) = &guard;
    // the thread's memory router, where the thread's variables would be; the listing's virtual calls; the strings' memory
    image_global<int64_t>(0x01a1f268) = reinterpret_cast<uint8_t*>(&g_router_slot) - static_cast<uint8_t*>(d1::guest_thread_pointer());
    g_heap.vtable = g_heap_calls;
    *reinterpret_cast<void**>(g_router + 0x58) = &g_heap;
    image_global<const void*>(0x0291f090) = g_list_calls;
    image_global<uint64_t>(kListingVtable) = d1::kImageBase + 0x00c379c0;
    image_global<uint64_t>(kListingVtable + 8) = d1::kImageBase + 0x00c37790;
    auto* o = reinterpret_cast<uint64_t*>(&g_original);
    for (size_t i = 0; i < std::size(kAddresses); ++i) o[i] = d1::kImageBase + kAddresses[i];
    auto* e = reinterpret_cast<const void**>(&g_enhanced);
    std::memcpy(static_cast<void*>(&g_enhanced), &kFaithful, sizeof g_enhanced);
    for (bool enhanced : {false, true})
        for (auto* x = d1::reconstructed_functions(); x; x = x->next)
            for (size_t i = 0; i < std::size(kAddresses); ++i)
                if (x->va == kAddresses[i] && x->enhanced == enhanced) e[i] = x->fn;
    g_root = root;
    fs::create_directories(g_root / "assets" / "inner");
    std::ofstream(g_root / "assets" / "asset.bin", std::ios::binary) << std::string(70001, 'a') << "end";
    fresh();
    g_core = std::make_unique<d1::fios_native::Core>(g_root / "assets", g_root / "console");
    d1::file_device::prepare(g_root / "assets", g_root / "pc");
}
// 0, or the case's number + 1 with the report set.
uint64_t probe_faithful(int which, uint64_t cases) {
    g_real = false;
    for (uint64_t i = 0; i < cases; ++i) {
        const uint64_t seed = (uint64_t(which) << 32 | i) * 0x2545f4914f6cdd1dull;
        const std::string a = one_faithful(g_original, which, seed), b = one_faithful(kFaithful, which, seed);
        if (a == b && a.find("TWICE") == a.npos) continue;
        g_report = "original:\n" + a + "reconstruction:\n" + b;
        return i + 1;
    }
    return 0;
}
uint64_t probe_files(uint64_t sequences, uint64_t steps, uint64_t* checked) {
    g_real = g_quiet = true;
    auto patch_list = [](bool enhanced) {  // (the image's own calls of the listing's end reach the side that runs)
        image_global<uint64_t>(kListingVtable + 8) = enhanced ? uint64_t(g_enhanced.list_delete) : d1::kImageBase + 0x00c37790;
    };
    // The overrides reach the reader's maker through its address, as in the game: 00c37560 is not overridden.
    auto patch_reader = [](bool enhanced) {
        static uint8_t old[12];
        uint8_t* at = &image_global<uint8_t>(0x00c3e990);
        if (enhanced) {
            std::memcpy(old, at, 12);
            uint8_t code[12] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
            std::memcpy(code + 2, &g_enhanced.reader, 8);
            std::memcpy(at, code, 12);
        } else {
            std::memcpy(at, old, 12);
        }
    };
    for (uint64_t q = 0; q < sequences; ++q) {
        g_seed = q;
        fresh();
        g_taken.clear();
        Side side[2] = {{&g_original, "console", {}, false}, {&g_enhanced, "pc", {}, true}};
        std::string steps_so_far;
        for (uint64_t i = 0; i <= steps; ++i) {
            std::string r[2];
            for (int k = 0; k < 2; ++k) {
                patch_list(k);
                if (k) patch_reader(true);
                if (i < steps) r[k] = step(side[k], (q << 20 | i) * 0x9e3779b97f4a7c15ull + 1);
                else for (Stream* x : side[k].streams) x->vtable == &image_global<uint8_t>(kWriterVtable) ? side[k].calls->w_delete(x) : side[k].calls->r_delete(x);
                if (k) patch_reader(false);
            }
            if (i == steps || i % 16 == 0) for (int k = 0; k < 2; ++k) r[k] += tree(g_root / side[k].folder);
            ++*checked;
            if (r[0] != r[1]) {
                g_report = steps_so_far + "original:\n" + r[0] + "\noverrides:\n" + r[1];
                return q + 1;
            }
            if (i == steps && !g_taken.empty()) { g_report = steps_so_far + "memory not given back"; return q + 1; }
            steps_so_far += r[0].substr(0, r[0].find("\n  at")) + "\n";
        }
    }
    return 0;
}
const char* probe_report() { return g_report.c_str(); }
int probe_open_files() { return int(std::distance(fs::directory_iterator("/proc/self/fd"), fs::directory_iterator())); }
// What was seen: what a sequence's report would hold, to count.
const char* probe_example(int which, uint64_t n) { g_real = false; g_quiet = false; g_report = one_faithful(g_original, which, (uint64_t(which) << 32 | n) * 0x2545f4914f6cdd1dull); return g_report.c_str(); }
}
