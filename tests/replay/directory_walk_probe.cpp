// The probe for verify_directory_walk.py: engine/io/directory_walk.cpp (the directory walker 0008d4b0,
// 0008d680, 0008d710 and the storage-root helpers 000870a0..000877d0) and their enhanced overrides (P0080),
// against the original.
//
// A directory tree modelled in the probe. The console side reads it through stand-ins for the kernel's
// calls: directories as FreeBSD dirent records (".", "..", deleted records with inode 0, files, directories
// and other kinds) packed into the caller's buffer of st_blksize bytes; the game folder's mode from fstat.
// The PC side reads it through stand-ins for the PC file device (file_device.h): the same entries one at a
// time, as a host lists them (no ".", "..", or deleted records). The engine's path object is modelled as a
// string by stand-ins for its path functions; the engine's allocator, logging and info calls are stand-ins
// too; its string helpers and pattern match run as they are, with libc's memset, strncpy and strcmp from the
// probe. Each case walks a tree to the end (or a few entries, then closes): faithful side, every call,
// argument and the walk's whole state compared; enhanced side, the entries found and the walk's state by
// meaning (its path, pattern, depth, which levels are open), the folders made, the storage roots chosen.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "engine/io/directory_walk.h"
#include "file_device.h"

using namespace d1::engine;
using d1::image_global;

namespace d1::engine {
D1_GAME_ABI void directory_walk_open_enhanced(uint32_t, const void*, const char*, DirectoryWalk*);
D1_GAME_ABI void directory_walk_close_enhanced(DirectoryWalk*);
D1_GAME_ABI bool directory_walk_next_enhanced(DirectoryWalk*, void*, void*);
D1_GAME_ABI bool storage_root_enhanced(StorageLocation*, bool*);
D1_GAME_ABI bool storage_make_datamine_enhanced(StorageLocation*);
D1_GAME_ABI bool storage_make_core_saves_enhanced(StorageLocation*);
D1_GAME_ABI bool storage_make_temp_folder_enhanced(StorageLocation*);
D1_GAME_ABI void storage_check_test_data_enhanced();
D1_GAME_ABI bool host_share_present_enhanced();
}  // namespace d1::engine

namespace {
uint64_t g_seed, g_log, g_sem;
bool g_semantic;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return n ? next() % n : 0; }
void L(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
void S(uint64_t v) { g_sem = (g_sem ^ v) * 0x100000001B3ull; }
uint64_t text(const char* s) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (; s && *s; ++s) h = (h ^ uint8_t(*s)) * 0x100000001B3ull;
    return h;
}

// --- the tree ---
struct Child {
    std::string name;
    int kind;  // 8 file, 4 directory, 10 other (a link)
};
std::map<std::string, std::vector<Child>> g_dirs;  // directory path ("/x/r/a/") -> its entries, in order
std::vector<std::string> g_made;                     // folders made (mkdir)
void build_dir(const std::string& path, int depth) {
    auto& v = g_dirs[path];
    const uint64_t n = depth > 9 ? 0 : below(depth < 3 ? 6 : 4);
    static const char* const kNames[] = {"a", "b.txt", "cfg", "data.bin", "x", "a.txt", "zz", "Mixed"};
    for (uint64_t i = 0; i < n; ++i) {
        Child c{std::string(kNames[below(8)]) + char('0' + i), 0};
        const uint64_t k = below(10);
        c.kind = k < 5 ? 8 : k < 9 ? 4 : 10;
        if (depth >= 8 && c.kind == 4 && below(2)) c.kind = 8;
        v.push_back(c);
        if (c.kind == 4) build_dir(path + c.name + "/", depth + 1);
    }
}

// --- the console's kernel calls ---
struct OpenDir {
    std::string path;
    std::vector<std::pair<std::string, int>> records;  // name, d_type ("" inode 0: a deleted record)
    size_t at = 0;
};
std::map<int32_t, OpenDir> g_open;
int32_t g_next_fd;
uint32_t g_game_mode, g_block_size;
bool g_host;
constexpr int32_t kNoEntry = int32_t(0x80020002u), kInvalid = int32_t(0x80020016u), kIo = int32_t(0x80020005u);
bool inject() { return below(12) == 0; }  // (the console's random failures: faithful side only)

D1_GAME_ABI int32_t k_open(const char* p, uint32_t flags, uint32_t mode) {
    L(1), L(text(p)), L(flags), L(mode);
    if (std::strcmp(p, "/app0/") == 0) {  // the game folder (its mode asked)
        const int32_t fd = g_next_fd += 1;
        g_open[fd] = OpenDir{p, {}, 0};
        return fd;
    }
    S(1), S(text(p));
    auto it = g_dirs.find(p);
    const bool fail = !g_semantic && inject();
    if (it == g_dirs.end() || fail || flags != 0x20000 || mode != 0x16d) { S(0); return kNoEntry; }
    const int32_t fd = g_next_fd += 1 + int32_t(below(3));
    OpenDir o{p, {}, 0};
    o.records.push_back({".", 4}), o.records.push_back({"..", 4});
    for (const Child& c : it->second) {
        if (text(c.name.c_str()) % 5 == 0) o.records.push_back({"", 8});  // (a deleted record)
        o.records.push_back({c.name, c.kind});
    }
    g_open[fd] = o;
    S(1);
    return fd;
}
D1_GAME_ABI int32_t k_close(int32_t fd) { L(2), L(uint64_t(fd)); if (!g_open.count(fd) || g_open[fd].path != "/app0/") S(2); return g_open.erase(fd) ? 0 : kInvalid; }
D1_GAME_ABI int32_t k_getdents(int32_t fd, uint8_t* buf, uint32_t n) {
    L(3), L(uint64_t(fd)), L(n);
    auto it = g_open.find(fd);
    if (it == g_open.end()) return kInvalid;
    if (!g_semantic && inject()) return kIo;
    OpenDir& o = it->second;
    uint32_t used = 0;
    while (o.at < o.records.size()) {
        const auto& [name, type] = o.records[o.at];
        const uint32_t reclen = (8 + uint32_t(name.size()) + 1 + 3) & ~3u;
        if (used + reclen > n) {
            if (used == 0) return kInvalid;  // (the buffer can't hold a record)
            break;
        }
        uint8_t* r = buf + used;
        std::memset(r, 0, reclen);
        const uint32_t inode = name.empty() ? 0 : 1000 + uint32_t(o.at);
        const uint16_t rl = uint16_t(reclen);
        std::memcpy(r, &inode, 4), std::memcpy(r + 4, &rl, 2);
        r[6] = uint8_t(type), r[7] = uint8_t(name.size());
        std::memcpy(r + 8, name.c_str(), name.size());
        used += reclen;
        ++o.at;
    }
    return int32_t(used);
}
D1_GAME_ABI int32_t k_stat(const char* p, uint8_t* st) {
    L(4), L(text(p));
    if (std::strcmp(p, "/host/") == 0) return g_host ? 0 : kNoEntry;
    if (!g_dirs.count(p) || (!g_semantic && inject())) return kNoEntry;
    std::memset(st, 0, 0x78);
    std::memcpy(st + 0x58, &g_block_size, 4);
    return 0;
}
D1_GAME_ABI int32_t k_fstat(int32_t fd, uint8_t* st) {
    L(5), L(uint64_t(fd));
    if (!g_open.count(fd)) return kInvalid;
    const uint16_t mode = uint16_t(0x4000 | g_game_mode);
    std::memcpy(st + 8, &mode, 2);
    return 0;
}
std::errc model_mkdir(const char* p) {
    S(6), S(text(p));
    for (const auto& m : g_made)
        if (m == p) return std::errc::file_exists;
    if (below(6) == 0) return std::errc::permission_denied;
    g_made.push_back(p);
    return {};
}
D1_GAME_ABI int32_t k_mkdir(const char* p, uint32_t mode) {
    L(6), L(text(p)), L(mode);
    const std::errc e = model_mkdir(p);
    return e == std::errc{} ? 0 : int32_t(0x80020000u | (e == std::errc::file_exists ? 17u : 13u));
}

// --- the engine helpers ---
struct PathObject { char s[0x108]; };
D1_GAME_ABI void h_path_copy(PathObject* to, const PathObject* from) { L(10), L(text(from->s)); std::memcpy(to->s, from->s, sizeof to->s); }
D1_GAME_ABI bool h_path_push(PathObject* p, const char* name) {
    L(11), L(text(p->s)), L(text(name)), S(11), S(text(name));
    const size_t n = std::strlen(p->s), k = std::strlen(name);
    if (n + k + 2 >= 0x100 || text(name) % 11 == 0) { S(0); return false; }
    std::memcpy(p->s + n, name, k), p->s[n + k] = '/', p->s[n + k + 1] = 0;
    return true;
}
D1_GAME_ABI void h_path_pop(PathObject* p) {
    L(12), L(text(p->s)), S(12);
    size_t n = std::strlen(p->s);
    if (n && p->s[n - 1] == '/') --n;
    while (n && p->s[n - 1] != '/') --n;
    p->s[n] = 0;
}
D1_GAME_ABI void h_path_append(PathObject* p, const char* name) { L(13), L(text(name)); std::strncat(p->s, name, 0xff - std::strlen(p->s)); }
D1_GAME_ABI void h_translate(const PathObject* p, char* out, int32_t n) { L(14), L(text(p->s)), L(uint64_t(n)); std::snprintf(out, size_t(n), "%s", p->s); }
D1_GAME_ABI bool h_has_part(const PathObject* p) { L(15), L(text(p->s)); return text(p->s) % 3 == 0; }
D1_GAME_ABI void h_part(const PathObject* p, int32_t which, char* out, int32_t n) { L(16), L(uint64_t(which)), L(uint64_t(n)); std::snprintf(out, size_t(n), "MiXeD%02x", unsigned(text(p->s) & 0xff)); }
D1_GAME_ABI void h_set_part(PathObject*, const char* s) { L(17), L(text(s)), S(17), S(text(s)); }
D1_GAME_ABI void h_part_done(PathObject* p, int32_t v) { L(18), L(text(p->s)), L(uint64_t(v)), S(18); }
D1_GAME_ABI void h_info(const PathObject* p, void* info) { L(19), L(text(p->s)), L(uint64_t(info)), S(19), S(text(p->s)); }
uint8_t g_heap[24][0x10000];
bool g_heap_used[24];
D1_GAME_ABI void* h_alloc(int64_t n, int32_t align) {
    L(20), L(uint64_t(n)), L(uint64_t(align));
    for (int i = 0; i < 24; ++i)
        if (!g_heap_used[i]) { g_heap_used[i] = true; return g_heap[i]; }
    return nullptr;
}
D1_GAME_ABI void h_free(void* p) {
    L(21), L(uint64_t(p));
    for (int i = 0; i < 24; ++i)
        if (p == g_heap[i]) g_heap_used[i] = false;
}
D1_GAME_ABI void h_text(void* t) { L(22); std::memset(t, 0x3c, 0x108); }
D1_GAME_ABI void h_file(void* f, int32_t kind, const char* name) { L(23), L(uint64_t(kind)), L(text(name)), S(23), S(text(name)); std::memset(f, 0x2b, 0x120); }
D1_GAME_ABI void h_file_done(void* f) { L(24), L(*static_cast<uint8_t*>(f)), S(24); }
D1_GAME_ABI bool h_file_exists(void*) { L(25); return below(2); }
D1_GAME_ABI void* h_memset(void* d, int v, uint64_t n) { return std::memset(d, v, n); }
D1_GAME_ABI char* h_strncpy(char* d, const char* s, uint64_t n) { return std::strncpy(d, s, n); }
D1_GAME_ABI int h_strcmp(const char* a, const char* b) { return std::strcmp(a, b); }

}  // namespace

// --- the PC file device ---
namespace d1::file_device {
struct Listing {
    std::string path;
    size_t at = 0;
};
std::map<uint32_t, Listing> g_listings;
uint32_t open_directory(const char* name, std::error_code& ec) {
    S(1), S(text(name));
    auto it = g_dirs.find(name);
    if (it == g_dirs.end()) { S(0); ec = std::make_error_code(std::errc::no_such_file_or_directory); return 0; }
    const uint32_t id = uint32_t(g_next_fd += 1 + int32_t(below(3)));
    g_listings[id] = Listing{name, 0};
    S(1);
    ec.clear();
    return id;
}
bool next_entry(uint32_t directory, Entry& e) {
    auto it = g_listings.find(directory);
    if (it == g_listings.end()) return false;
    const auto& v = g_dirs[it->second.path];
    if (it->second.at >= v.size()) return false;
    const Child& c = v[it->second.at++];
    e.name = c.name;
    e.kind = c.kind == 8 ? Entry::Kind::file : c.kind == 4 ? Entry::Kind::directory : Entry::Kind::other;
    return true;
}
bool close_directory(uint32_t directory) { S(2); return g_listings.erase(directory) != 0; }
std::error_code mkdir(const char* name) {
    const std::errc e = model_mkdir(name);
    return e == std::errc{} ? std::error_code{} : std::make_error_code(e);
}
}  // namespace d1::file_device

namespace {
uint64_t g_original[9];
template <class F>
F* original(int which) { return reinterpret_cast<F*>(g_original[which]); }
DirectoryWalk g_walk;
PathObject g_root, g_out;
uint8_t g_info[64];

// The walk by meaning: flags, depth, path, pattern, which levels are open.
uint64_t walk_state(bool semantic) {
    if (!semantic) return text(reinterpret_cast<const char*>(&g_walk)) ^ [] {
        uint64_t h = 0;
        const uint8_t* b = reinterpret_cast<const uint8_t*>(&g_walk);
        for (size_t i = 0; i < sizeof g_walk; ++i) h = (h ^ b[i]) * 0x100000001B3ull;
        return h;
    }();
    uint64_t h = 0;
    const auto mix = [&](uint64_t v) { h = (h ^ v) * 0x100000001B3ull; };
    mix(g_walk.flags), mix(uint64_t(g_walk.depth)), mix(text(reinterpret_cast<const char*>(g_walk.path)));
    mix(text(g_walk.pattern));
    for (int i = 0; i < 8; ++i) mix(g_walk.fd[i] != -1);
    return h;
}

uint64_t run(int which, int side, uint64_t a0, uint64_t a1) {
    const bool o = side == 0, f = side == 1;
    uint64_t r = 0;
    const auto mix = [&](uint64_t v) { r = (r ^ v) * 0x100000001B3ull; };
    if (which <= 2) {
        static const char* const kPatterns[] = {"*", "", "a*", "*.txt", "*0", nullptr};
        const uint32_t flags = uint32_t(a1 % 8);
        const char* pattern = kPatterns[a1 / 8 % 6];
        void* info = (a1 >> 8) & 1 ? g_info : nullptr;
        std::memset(&g_walk, 0xee, sizeof g_walk);
        if (o) original<D1_GAME_ABI void(uint32_t, const void*, const char*, DirectoryWalk*)>(0)(flags, &g_root, pattern, &g_walk);
        else if (f) directory_walk_open(flags, &g_root, pattern, &g_walk);
        else directory_walk_open_enhanced(flags, &g_root, pattern, &g_walk);
        mix(walk_state(g_semantic));
        if (which == 0) return r;
        // walk to the end (next), or a few entries and close
        const int stop = which == 1 ? int(1 + a0 % 4) : 1000;
        for (int i = 0; i < stop; ++i) {
            std::memset(&g_out, 0, sizeof g_out);
            const bool found = o ? original<D1_GAME_ABI bool(DirectoryWalk*, void*, void*)>(2)(&g_walk, &g_out, info)
                             : f ? directory_walk_next(&g_walk, &g_out, info)
                                 : directory_walk_next_enhanced(&g_walk, &g_out, info);
            mix(found), mix(text(g_out.s)), mix(walk_state(g_semantic));
            if (!found) break;
        }
        if (which == 1) {
            if (o) original<D1_GAME_ABI void(DirectoryWalk*)>(1)(&g_walk);
            else if (f) directory_walk_close(&g_walk);
            else directory_walk_close_enhanced(&g_walk);
            mix(walk_state(g_semantic));
        }
        return r;
    }
    StorageLocation l;
    std::memset(&l, 0x11, sizeof l);
    bool game = true;
    switch (which) {
    case 3: r = o ? original<D1_GAME_ABI bool(StorageLocation*, bool*)>(3)(&l, &game) : f ? storage_root(&l, &game) : storage_root_enhanced(&l, &game); break;
    case 4: r = o ? original<D1_GAME_ABI bool(StorageLocation*)>(4)(&l) : f ? storage_make_datamine(&l) : storage_make_datamine_enhanced(&l); break;
    case 5: r = o ? original<D1_GAME_ABI bool(StorageLocation*)>(5)(&l) : f ? storage_make_core_saves(&l) : storage_make_core_saves_enhanced(&l); break;
    case 6: r = o ? original<D1_GAME_ABI bool(StorageLocation*)>(6)(&l) : f ? storage_make_temp_folder(&l) : storage_make_temp_folder_enhanced(&l); break;
    case 7:
        image_global<uint8_t>(0x01ac6120) = uint8_t(a1 % 4 == 0);
        image_global<uint8_t>(0x01ac6121) = 0;
        if (o) original<D1_GAME_ABI void()>(7)(); else if (f) storage_check_test_data(); else storage_check_test_data_enhanced();
        mix(image_global<uint8_t>(0x01ac6120)), mix(image_global<uint8_t>(0x01ac6121));
        break;
    case 8: r = o ? original<D1_GAME_ABI bool()>(8)() : f ? host_share_present() : host_share_present_enhanced(); break;
    }
    r &= 0xff;
    mix(uint64_t(l.kind)), mix(text(l.path)), mix(game);
    for (const auto& m : g_made) mix(text(m.c_str()));
    return r;
}
std::string g_report;
}  // namespace

extern "C" {
uint64_t probe_fn(int i) {
    static const void* const kFns[] = {
        reinterpret_cast<const void*>(&k_open), reinterpret_cast<const void*>(&k_close),
        reinterpret_cast<const void*>(&k_getdents), reinterpret_cast<const void*>(&k_stat),
        reinterpret_cast<const void*>(&k_fstat), reinterpret_cast<const void*>(&k_mkdir),
        reinterpret_cast<const void*>(&h_path_copy), reinterpret_cast<const void*>(&h_path_push),
        reinterpret_cast<const void*>(&h_path_pop), reinterpret_cast<const void*>(&h_path_append),
        reinterpret_cast<const void*>(&h_translate), reinterpret_cast<const void*>(&h_has_part),
        reinterpret_cast<const void*>(&h_part), reinterpret_cast<const void*>(&h_set_part),
        reinterpret_cast<const void*>(&h_part_done), reinterpret_cast<const void*>(&h_info),
        reinterpret_cast<const void*>(&h_alloc), reinterpret_cast<const void*>(&h_free),
        reinterpret_cast<const void*>(&h_text), reinterpret_cast<const void*>(&h_file),
        reinterpret_cast<const void*>(&h_file_done), reinterpret_cast<const void*>(&h_file_exists),
        reinterpret_cast<const void*>(&h_memset), reinterpret_cast<const void*>(&h_strncpy),
        reinterpret_cast<const void*>(&h_strcmp)};
    return reinterpret_cast<uint64_t>(kFns[i]);
}
void probe_set_original(int which, uint64_t addr) { g_original[which] = addr; }
const char* probe_report() { return g_report.c_str(); }

uint64_t probe_run(int which, uint64_t seed, uint64_t cases, uint64_t* checked) {
    // the loader's relocated string pointers, and the temporary storage's mount point
    static const char* const kStrings[][2] = {{"temp/", nullptr}, {"datamine/", nullptr}, {"core_saves/", nullptr},
                                              {"stress_cores/", nullptr}, {"/app0/", nullptr}, {"/download0/", nullptr},
                                              {".", nullptr}, {"..", nullptr}};
    static const uint64_t kSlots[] = {0x01904b50, 0x01904b58, 0x01904b60, 0x01904b68, 0x01904b70, 0x01904b78, 0x01904b88, 0x01904b90};
    for (int i = 0; i < 8; ++i) image_global<const char*>(kSlots[i]) = kStrings[i][0];
    std::strcpy(&image_global<char>(0x01ac6251), "/temp0");
    for (uint64_t c = 0; c < cases; ++c) {
        for (int pass = 0; pass < 2; ++pass) {
            g_semantic = pass == 1;
            uint64_t out[2], logs[2];
            for (int s = 0; s < 2; ++s) {
                g_seed = seed * 0x9E3779B97F4A7C15ull + c * 2 + uint64_t(pass) + 1;
                g_dirs.clear(), g_open.clear(), g_made.clear(), d1::file_device::g_listings.clear();
                g_next_fd = 2 + int32_t(below(4));
                std::memset(g_heap_used, 0, sizeof g_heap_used);
                build_dir("/x/r/", 0);
                static const uint32_t kBlocks[] = {0x10, 0x20, 0x40, 0x200, 0x4000};
                g_block_size = kBlocks[below(5)];
                if (g_semantic && g_block_size < 0x40) g_block_size = 0x40;  // (a record always fits)
                g_game_mode = g_semantic ? 0755 : (below(2) ? 0777 : 0755);  // (the console's retail answer)
                g_host = !g_semantic && below(2);
                std::snprintf(g_root.s, sizeof g_root.s, "/x/r/");
                const uint64_t a0 = next(), a1 = next();
                g_log = g_sem = 0;
                out[s] = run(which, g_semantic ? (s ? 2 : 0) : s, a0, a1);
                logs[s] = g_semantic ? g_sem : g_log;
            }
            if (out[0] != out[1] || logs[0] != logs[1]) {
                char b[160];
                std::snprintf(b, sizeof b, "%s: result %llx/%llx, calls %s", g_semantic ? "enhanced" : "faithful",
                              (unsigned long long)out[0], (unsigned long long)out[1], logs[0] == logs[1] ? "same" : "differ");
                g_report = b;
                return c + 1;
            }
            ++checked[pass];
        }
    }
    return 0;
}
}
