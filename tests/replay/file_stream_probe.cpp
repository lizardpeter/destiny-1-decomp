// The probe for verify_file_stream.py: engine/io/file_stream.cpp (the engine's descriptor file API,
// 0008c900..0008d140) and its enhanced overrides (P0079), against the original.
//
// A small file system modelled in the probe (files with their bytes and times, directories, descriptors with
// their cursor and mode). The console's kernel calls (through their stubs) and the PC file device's calls
// (file_device.h) both act on it through the same model code, failing where the model says (no such file, a
// directory, ...) and, at random from the case's seed, with a host condition. The console side reports a
// condition as the kernel's status (0x80020000 | its FreeBSD number), the PC side as the condition. Engine
// helpers (000886e0 path translation, 00087ad0 / 00087d20 logging, 000652b0 strlen) and errno (the libc
// stub __error) are stand-ins too. Faithful side: every call and argument logged, the file system, the
// buffers, errno and the result compared. Enhanced side: the file system, buffers and results compared,
// errno by meaning (the kernel's status for a FreeBSD number), the calls by what they mean.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

#include "engine/io/file_stream.h"
#include "file_device.h"
#include "pc_errno.h"

using namespace d1::engine;

namespace d1::engine {
D1_GAME_ABI int32_t fs_open_enhanced(const char*, uint32_t);
D1_GAME_ABI int32_t fs_open_native_enhanced(const char*, uint32_t);
D1_GAME_ABI int32_t fs_close_enhanced(int32_t);
D1_GAME_ABI int64_t fs_read_enhanced(void*, int64_t, int64_t, int32_t);
D1_GAME_ABI int64_t fs_write_enhanced(const void*, int64_t, int64_t, int32_t);
D1_GAME_ABI char* fs_gets_enhanced(char*, int64_t, int32_t);
D1_GAME_ABI int64_t fs_puts_enhanced(const char*, int32_t);
D1_GAME_ABI bool fs_unlink_enhanced(const char*);
D1_GAME_ABI bool fs_truncate_enhanced(uint64_t, const char*);
D1_GAME_ABI bool fs_rename_enhanced(const char*, const char*);
D1_GAME_ABI void fs_sync_enhanced(int32_t);
D1_GAME_ABI bool fs_at_end_enhanced(int32_t);
D1_GAME_ABI bool fs_seek_enhanced(int32_t, int64_t, int32_t);
D1_GAME_ABI int64_t fs_tell_enhanced(int32_t);
D1_GAME_ABI bool fs_exists_enhanced(const char*);
D1_GAME_ABI bool fs_mkdir_enhanced(const char*);
D1_GAME_ABI bool fs_rmdir_enhanced(const char*);
D1_GAME_ABI bool fs_size_enhanced(const char*, int64_t*);
D1_GAME_ABI bool fs_modified_us_enhanced(const char*, int64_t*);
D1_GAME_ABI bool fs_copy_enhanced(const char*, const char*, int32_t);
}  // namespace d1::engine

namespace {
uint64_t g_seed, g_log, g_sem;
bool g_semantic;
int32_t g_errno;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return n ? next() % n : 0; }
void L(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
void S(uint64_t v) { g_sem = (g_sem ^ v) * 0x100000001B3ull; }
uint64_t text(const char* s) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (; s && *s; ++s) h = (h ^ uint8_t(*s)) * 0x100000001B3ull;
    return h;
}

// --- the model ---
struct Node {
    bool directory = false;
    std::string data;
    int64_t modified_ns = 0;
};
struct Open {
    std::string name;
    uint64_t at = 0;
    int access = 0;  // 0 read, 1 write, 2 both
    bool append = false;
};
alignas(16) char g_buf[0x400];
std::map<std::string, Node> g_fs;
std::map<int32_t, Open> g_fds;
int32_t g_next_fd;

constexpr std::errc kErrors[] = {std::errc::io_error, std::errc::permission_denied, std::errc::no_space_on_device,
                                 std::errc::read_only_file_system, std::errc::device_or_resource_busy,
                                 std::errc::too_many_files_open, std::errc::invalid_argument};
// A failure injected by the case (before the model's own), as a condition.
std::errc injected() {
    if (below(7)) return std::errc{};
    return kErrors[below(sizeof kErrors / sizeof kErrors[0])];
}
bool is_error(std::errc e) { return e != std::errc{}; }
std::string parent(const std::string& n) { const auto i = n.rfind('/'); return i == std::string::npos ? "" : n.substr(0, i); }
bool parent_ok(const std::string& n) {
    const std::string p = parent(n);
    return p.empty() || p == "/x" || (g_fs.count(p) && g_fs[p].directory);
}

int32_t m_open(const std::string& n, int access, bool create, bool truncate, bool append, std::errc& e) {
    S(1), S(text(n.c_str())), S(uint64_t(access)), S(create), S(truncate), S(append);
    if (is_error(e = injected())) return 0;
    auto it = g_fs.find(n);
    if (it == g_fs.end()) {
        if (!create) { e = std::errc::no_such_file_or_directory; return 0; }
        if (!parent_ok(n)) { e = std::errc::no_such_file_or_directory; return 0; }
        it = g_fs.emplace(n, Node{false, {}, int64_t(below(1ull << 50))}).first;
    } else if (it->second.directory) {
        e = std::errc::is_a_directory;
        return 0;
    }
    if (truncate && access) it->second.data.clear();
    const int32_t fd = g_next_fd += 1 + int32_t(below(3));
    g_fds[fd] = Open{n, 0, access, append};
    S(uint64_t(fd));
    return fd;
}
bool m_close(int32_t fd) { S(2), S(uint64_t(fd)); return g_fds.erase(fd) != 0; }
// read / write: what moved (a short count sometimes); an error as a condition
uint64_t m_read(int32_t fd, void* dst, uint64_t n, std::errc& e) {
    S(3), S(uint64_t(fd)), S(n);
    auto it = g_fds.find(fd);
    if (it == g_fds.end()) { e = std::errc::bad_file_descriptor; return 0; }
    if (is_error(e = injected())) return 0;
    Open& o = it->second;
    if (o.access == 1) { e = std::errc::bad_file_descriptor; return 0; }
    const std::string& d = g_fs[o.name].data;
    uint64_t k = o.at < d.size() ? std::min<uint64_t>(n, d.size() - o.at) : 0;
    if (k > 1 && below(8) == 0) k = 1 + below(k);  // (a short read)
    if (k) std::memcpy(dst, d.data() + o.at, k);
    o.at += k;
    S(k);
    return k;
}
uint64_t m_write(int32_t fd, const void* src, uint64_t n, std::errc& e) {
    S(4), S(uint64_t(fd)), S(n);
    auto it = g_fds.find(fd);
    if (it == g_fds.end()) { e = std::errc::bad_file_descriptor; return 0; }
    if (is_error(e = injected())) return 0;
    Open& o = it->second;
    if (o.access == 0) { e = std::errc::bad_file_descriptor; return 0; }
    std::string& d = g_fs[o.name].data;
    if (o.append) o.at = d.size();
    uint64_t k = n;
    if (k > 1 && below(10) == 0) k = 1 + below(k);  // (a short write)
    if (d.size() < o.at + k) d.resize(o.at + k);
    if (k) std::memcpy(d.data() + o.at, src, k);
    o.at += k;
    S(k);
    return k;
}
int64_t m_seek(int32_t fd, int64_t off, int32_t whence, std::errc& e) {
    S(5), S(uint64_t(fd)), S(uint64_t(off)), S(uint64_t(whence));
    auto it = g_fds.find(fd);
    if (it == g_fds.end()) { e = std::errc::bad_file_descriptor; return -1; }
    if (below(20) == 0) { e = std::errc::io_error; return -1; }
    const int64_t base = whence == 0 ? 0 : whence == 1 ? int64_t(it->second.at) : whence == 2 ? int64_t(g_fs[it->second.name].data.size()) : -1;
    if (base < 0 || base + off < 0) { e = std::errc::invalid_argument; return -1; }
    it->second.at = uint64_t(base + off);
    S(it->second.at);
    return base + off;
}
bool m_stat(const std::string& n, Node& out, std::errc& e) {
    S(6), S(text(n.c_str()));
    auto it = g_fs.find(n);
    if (it == g_fs.end()) { e = std::errc::no_such_file_or_directory; return false; }
    out = it->second;
    return true;
}
std::errc m_path(int op, const std::string& a, const std::string& b = {}) {
    S(7), S(uint64_t(op)), S(text(a.c_str())), S(text(b.c_str()));
    if (const std::errc e = injected(); is_error(e)) return e;
    auto it = g_fs.find(a);
    switch (op) {
    case 0:  // unlink
        if (it == g_fs.end()) return std::errc::no_such_file_or_directory;
        if (it->second.directory) return std::errc::operation_not_permitted;
        g_fs.erase(it);
        return {};
    case 1:  // truncate
        if (it == g_fs.end()) return std::errc::no_such_file_or_directory;
        if (it->second.directory) return std::errc::is_a_directory;
        it->second.data.clear();
        return {};
    case 2: {  // rename
        if (it == g_fs.end()) return std::errc::no_such_file_or_directory;
        if (!parent_ok(b)) return std::errc::no_such_file_or_directory;
        Node node = it->second;
        g_fs.erase(it);
        g_fs[b] = node;
        return {};
    }
    case 3:  // mkdir
        if (it != g_fs.end()) return std::errc::file_exists;
        if (!parent_ok(a)) return std::errc::no_such_file_or_directory;
        g_fs[a] = Node{true, {}, 0};
        return {};
    case 4:  // rmdir
        if (it == g_fs.end()) return std::errc::no_such_file_or_directory;
        if (!it->second.directory) return std::errc::not_a_directory;
        for (auto& [k, v] : g_fs)
            if (parent(k) == a) return std::errc::directory_not_empty;
        g_fs.erase(it);
        return {};
    }
    return std::errc::invalid_argument;
}
int32_t kstatus(std::errc e) { return int32_t(0x80020000u | uint32_t(d1::pc_io::freebsd_errno(std::make_error_code(e)))); }
}  // namespace

// --- the console's kernel calls (stubs) ---
D1_GAME_ABI int32_t k_open(const char* p, uint32_t flags, uint32_t mode) {
    L(10), L(text(p)), L(flags), L(mode);
    std::errc e{};
    const int32_t fd = m_open(p, int(flags & 3), flags & 0x200, flags & 0x400, flags & 8, e);
    if (mode != 0x1ff || (flags & ~0x60bu)) S(0xbad);
    return fd ? fd : kstatus(e);
}
D1_GAME_ABI int32_t k_close(int32_t fd) { L(11), L(uint64_t(fd)); return m_close(fd) ? 0 : kstatus(std::errc::bad_file_descriptor); }
D1_GAME_ABI int64_t k_read(int32_t fd, void* b, int64_t n) {
    L(12), L(uint64_t(fd)), L(b == g_buf), L(uint64_t(n));  // (a stack buffer's address differs)
    std::errc e{};
    const uint64_t k = m_read(fd, b, uint64_t(n), e);
    return is_error(e) ? int64_t(kstatus(e)) : int64_t(k);
}
D1_GAME_ABI int64_t k_write(int32_t fd, const void* b, int64_t n) {
    L(13), L(uint64_t(fd)), L(b == g_buf), L(uint64_t(n));
    std::errc e{};
    const uint64_t k = m_write(fd, b, uint64_t(n), e);
    return is_error(e) ? int64_t(kstatus(e)) : int64_t(k);
}
D1_GAME_ABI int64_t k_lseek(int32_t fd, int64_t off, int32_t whence) {
    L(14), L(uint64_t(fd)), L(uint64_t(off)), L(uint64_t(whence));
    std::errc e{};
    const int64_t r = m_seek(fd, off, whence, e);
    return is_error(e) ? int64_t(kstatus(e)) : r;
}
D1_GAME_ABI int32_t k_stat(const char* p, uint8_t* st) {
    L(15), L(text(p));
    Node n;
    std::errc e{};
    if (!m_stat(p, n, e)) return kstatus(e);
    std::memset(st, 0xcd, 0x78);
    const int64_t size = int64_t(n.data.size()), sec = n.modified_ns / 1000000000, nsec = n.modified_ns % 1000000000;
    std::memcpy(st + 0x48, &size, 8), std::memcpy(st + 0x28, &sec, 8), std::memcpy(st + 0x30, &nsec, 8);
    return 0;
}
D1_GAME_ABI int32_t k_unlink(const char* p) { L(16), L(text(p)); const std::errc e = m_path(0, p); return is_error(e) ? kstatus(e) : 0; }
D1_GAME_ABI int32_t k_truncate(const char* p, int64_t len) { L(17), L(text(p)), L(uint64_t(len)); const std::errc e = m_path(1, p); return is_error(e) ? kstatus(e) : 0; }
D1_GAME_ABI int32_t k_rename(const char* a, const char* b) { L(18), L(text(a)), L(text(b)); const std::errc e = m_path(2, a, b); return is_error(e) ? kstatus(e) : 0; }
D1_GAME_ABI int32_t k_fsync(int32_t fd) {
    L(19), L(uint64_t(fd)), S(8), S(uint32_t(fd));
    if (!g_fds.count(fd)) return kstatus(std::errc::bad_file_descriptor);
    const std::errc e = injected();
    return is_error(e) ? kstatus(e) : 0;
}
D1_GAME_ABI int32_t k_mkdir(const char* p, uint32_t mode) { L(20), L(text(p)), L(mode); const std::errc e = m_path(3, p); return is_error(e) ? kstatus(e) : 0; }
D1_GAME_ABI int32_t k_rmdir(const char* p) { L(21), L(text(p)); const std::errc e = m_path(4, p); return is_error(e) ? kstatus(e) : 0; }
D1_GAME_ABI int32_t* k_errno() { L(22); return &g_errno; }
// engine helpers
D1_GAME_ABI void h_translate(const char* path, char* out, int32_t n) { L(30), L(text(path)), L(uint64_t(n)); std::snprintf(out, size_t(n), "/x/%s", path); }
D1_GAME_ABI void h_text(void* t) { L(31); std::memset(t, 0x3c, 0x108); }
D1_GAME_ABI void h_log(void* t, int32_t level, const char* path) { L(32), L(*static_cast<uint8_t*>(t)), L(uint64_t(level)), L(text(path)), S(32), S(text(path)); }
D1_GAME_ABI uint64_t h_strlen(const char* s) { L(33), L(text(s)); return std::strlen(s); }

// --- the PC file device's calls ---
namespace d1::file_device {
namespace {
int access_of(pc_io::Access a) { return a == pc_io::Access::read ? 0 : a == pc_io::Access::write ? 1 : 2; }
std::error_code code(std::errc e) { return is_error(e) ? std::make_error_code(e) : std::error_code{}; }
}  // namespace
uint32_t open(const char* name, pc_io::OpenOptions o, std::error_code& ec) {
    std::errc e{};
    const int32_t fd = m_open(name, access_of(o.access), o.create, o.truncate, o.append, e);
    if (o.permissions != 0777 || o.exclusive) S(0xbad);
    ec = code(e);
    return uint32_t(fd);
}
bool close(uint32_t file) { return m_close(int32_t(file)); }
uint64_t read(uint32_t file, void* dst, uint64_t count, std::error_code& ec) {
    std::errc e{};
    const uint64_t k = m_read(int32_t(file), dst, count, e);
    ec = code(e);
    return k;
}
uint64_t write(uint32_t file, const void* data, uint64_t count, std::error_code& ec) {
    std::errc e{};
    const uint64_t k = m_write(int32_t(file), data, count, e);
    ec = code(e);
    return k;
}
int64_t seek(uint32_t file, int64_t offset, int origin, std::error_code& ec) {
    std::errc e{};
    const int64_t r = m_seek(int32_t(file), offset, origin, e);
    ec = code(e);
    return is_error(e) ? -1 : r;
}
std::error_code sync(uint32_t file) {
    S(8), S(file);
    if (!g_fds.count(int32_t(file))) return code(std::errc::bad_file_descriptor);
    return code(injected());
}
std::optional<Stat> stat(const char* name, std::error_code& ec) {
    Node n;
    std::errc e{};
    if (!m_stat(name, n, e)) { ec = code(e); return {}; }
    ec.clear();
    return Stat{n.data.size(), n.modified_ns, n.directory};
}
std::error_code unlink(const char* name) { return code(m_path(0, name)); }
std::error_code truncate(const char* name) { return code(m_path(1, name)); }
std::error_code rename(const char* from, const char* to) { return code(m_path(2, from, to)); }
std::error_code mkdir(const char* name) { return code(m_path(3, name)); }
std::error_code rmdir(const char* name) { return code(m_path(4, name)); }
int32_t game_errno(const std::error_code& ec) { return pc_io::freebsd_errno(ec); }
}  // namespace d1::file_device

namespace {
const char* const kNames[] = {"a", "b", "d", "d/c", "d/e", "q/z"};
std::string path_of(uint64_t i) { return std::string("/x/") + kNames[i % 6]; }
void randomize() {
    g_fs.clear(), g_fds.clear();
    g_next_fd = 2 + int32_t(below(5));
    for (int i = 0; i < 6; ++i) {
        if (below(3) == 0) continue;
        Node n;
        n.directory = i == 2 ? below(4) != 0 : below(8) == 0;
        n.modified_ns = int64_t(below(1ull << 60));
        if (!n.directory) {
            uint64_t size = below(4) ? below(300) : below(0x24000);
            const bool lines = below(3) != 0;  // (else one long line)
            if (!lines && below(2)) size = 0x40 * (1 + below(4));  // (ending at a chunk's end)
            for (uint64_t k = 0; k < size; ++k) n.data.push_back(lines && below(9) == 0 ? '\n' : char('a' + below(26)));
        }
        g_fs[path_of(i)] = n;
    }
    if (g_fs.count("/x/d/c") && !(g_fs.count("/x/d") && g_fs["/x/d"].directory)) g_fs.erase("/x/d/c");
    // descriptors open on two of the files
    for (int k = 0; k < 2; ++k) {
        const std::string n = path_of(below(6));
        if (!g_fs.count(n) || g_fs[n].directory) continue;
        g_fds[g_next_fd += 1] = Open{n, below(2) ? 0 : below(g_fs[n].data.size() + 2), int(below(3)), below(4) == 0};
    }
    g_errno = 0x1234;
}
uint64_t model_hash() {
    uint64_t h = 0;
    const auto mix = [&](uint64_t v) { h = (h ^ v) * 0x100000001B3ull; };
    for (auto& [k, v] : g_fs) mix(text(k.c_str())), mix(v.directory), mix(text(v.data.c_str())), mix(v.data.size()), mix(uint64_t(v.modified_ns));
    for (auto& [k, v] : g_fds) mix(uint64_t(k)), mix(text(v.name.c_str())), mix(v.at), mix(uint64_t(v.access)), mix(v.append);
    return h;
}
// errno by meaning: the kernel's status for a FreeBSD number, or the number
uint64_t errno_meaning(int32_t v) { return (uint32_t(v) & 0xffff0000u) == 0x80020000u ? (uint32_t(v) & 0xffff) : uint32_t(v); }
// a descriptor for the case: open ones often, else something else
int32_t some_fd() {
    if (!g_fds.empty() && below(5)) {
        auto it = g_fds.begin();
        std::advance(it, below(g_fds.size()));
        return it->first;
    }
    return int32_t(below(40)) - 2;
}

uint64_t g_original[20];
template <class F>
F* original(int which) { return reinterpret_cast<F*>(g_original[which]); }

uint64_t run(int which, int side, uint64_t a0, uint64_t a1) {
    const bool o = side == 0, f = side == 1;
    const std::string pa = std::string(kNames[a0 % 6]), pb = std::string(kNames[a1 % 6]);
    const char* A = pa.c_str();
    const char* B = pb.c_str();
    const int32_t fd = some_fd();
    std::memset(g_buf, 0x5a, sizeof g_buf);
    uint64_t r = 0;
    int64_t out = 0x7777;
    switch (which) {
    case 0: {  // (the path translated: as the engine gives it)
        const uint32_t mode = uint32_t(a1 % 64);
        r = uint32_t(o ? original<D1_GAME_ABI int32_t(const char*, uint32_t)>(0)(A, mode) : f ? fs_open(A, mode) : fs_open_enhanced(A, mode));
        break;
    }
    case 1: {
        const std::string full = "/x/" + pa;
        const uint32_t mode = uint32_t(a1 % 64);
        r = uint32_t(o ? original<D1_GAME_ABI int32_t(const char*, uint32_t)>(1)(full.c_str(), mode) : f ? fs_open_native(full.c_str(), mode) : fs_open_native_enhanced(full.c_str(), mode));
        break;
    }
    case 2:
        r = uint32_t(o ? original<D1_GAME_ABI int32_t(int32_t)>(2)(fd) : f ? fs_close(fd) : fs_close_enhanced(fd));
        if (g_semantic) r = r != 0;
        break;
    case 3: {
        const int64_t size = int64_t(1 + a1 % 8), count = int64_t((a1 >> 8) % (sizeof g_buf / size + 1));
        r = uint64_t(o ? original<D1_GAME_ABI int64_t(void*, int64_t, int64_t, int32_t)>(3)(g_buf, size, count, fd) : f ? fs_read(g_buf, size, count, fd) : fs_read_enhanced(g_buf, size, count, fd));
        break;
    }
    case 4: {
        for (size_t i = 0; i < sizeof g_buf; ++i) g_buf[i] = char('A' + i % 26);
        const int64_t size = int64_t(1 + a1 % 8), count = int64_t((a1 >> 8) % (sizeof g_buf / size + 1));
        r = uint64_t(o ? original<D1_GAME_ABI int64_t(const void*, int64_t, int64_t, int32_t)>(4)(g_buf, size, count, fd) : f ? fs_write(g_buf, size, count, fd) : fs_write_enhanced(g_buf, size, count, fd));
        break;
    }
    case 5: {
        const int64_t n = a1 % 5 == 0 ? int64_t(a1 % 3) : int64_t(a1 % 300);
        char* p = o ? original<D1_GAME_ABI char*(char*, int64_t, int32_t)>(5)(g_buf, n, fd) : f ? fs_gets(g_buf, n, fd) : fs_gets_enhanced(g_buf, n, fd);
        r = p == g_buf ? 1 : p ? 2 : 0;
        break;
    }
    case 6: {
        char s[80];
        const size_t n = a1 % 70;
        for (size_t i = 0; i < n; ++i) s[i] = char('0' + i % 10);
        s[n] = 0;
        r = uint64_t(o ? original<D1_GAME_ABI int64_t(const char*, int32_t)>(6)(s, fd) : f ? fs_puts(s, fd) : fs_puts_enhanced(s, fd));
        break;
    }
    case 7: r = o ? original<D1_GAME_ABI bool(const char*)>(7)(A) : f ? fs_unlink(A) : fs_unlink_enhanced(A); break;
    case 8: r = o ? original<D1_GAME_ABI bool(uint64_t, const char*)>(8)(a1, A) : f ? fs_truncate(a1, A) : fs_truncate_enhanced(a1, A); break;
    case 9: r = o ? original<D1_GAME_ABI bool(const char*, const char*)>(9)(A, B) : f ? fs_rename(A, B) : fs_rename_enhanced(A, B); break;
    case 10: if (o) original<D1_GAME_ABI void(int32_t)>(10)(fd); else if (f) fs_sync(fd); else fs_sync_enhanced(fd); break;
    case 11: r = o ? original<D1_GAME_ABI bool(int32_t)>(11)(fd) : f ? fs_at_end(fd) : fs_at_end_enhanced(fd); break;
    case 12: {
        const int64_t off = int64_t(a1 % 400) - 100;
        const int32_t whence = int32_t((a1 >> 16) % 4);
        r = o ? original<D1_GAME_ABI bool(int32_t, int64_t, int32_t)>(12)(fd, off, whence) : f ? fs_seek(fd, off, whence) : fs_seek_enhanced(fd, off, whence);
        break;
    }
    case 13:
        r = uint64_t(o ? original<D1_GAME_ABI int64_t(int32_t)>(13)(fd) : f ? fs_tell(fd) : fs_tell_enhanced(fd));
        if (g_semantic && int64_t(r) < 0) r = ~0ull;
        break;
    case 14: r = o ? original<D1_GAME_ABI bool(const char*)>(14)(A) : f ? fs_exists(A) : fs_exists_enhanced(A); break;
    case 15: r = o ? original<D1_GAME_ABI bool(const char*)>(15)(A) : f ? fs_mkdir(A) : fs_mkdir_enhanced(A); break;
    case 16: r = o ? original<D1_GAME_ABI bool(const char*)>(16)(A) : f ? fs_rmdir(A) : fs_rmdir_enhanced(A); break;
    case 17: r = o ? original<D1_GAME_ABI bool(const char*, int64_t*)>(17)(A, &out) : f ? fs_size(A, &out) : fs_size_enhanced(A, &out); break;
    case 18: r = o ? original<D1_GAME_ABI bool(const char*, int64_t*)>(18)(A, &out) : f ? fs_modified_us(A, &out) : fs_modified_us_enhanced(A, &out); break;
    case 19: {
        const int32_t over = int32_t(a1 & 1);
        r = o ? original<D1_GAME_ABI bool(const char*, const char*, int32_t)>(19)(A, B, over) : f ? fs_copy(A, B, over) : fs_copy_enhanced(A, B, over);
        break;
    }
    }
    uint64_t h = r;
    const auto mix = [&](uint64_t v) { h = (h ^ v) * 0x100000001B3ull; };
    mix(uint64_t(out));
    for (char c : g_buf) mix(uint8_t(c));
    mix(g_semantic ? errno_meaning(g_errno) : uint32_t(g_errno));
    return h;
}
std::string g_report;
}  // namespace

extern "C" {
uint64_t probe_fn(int i) {
    static const void* const kFns[] = {
        reinterpret_cast<const void*>(&k_open), reinterpret_cast<const void*>(&k_close),
        reinterpret_cast<const void*>(&k_read), reinterpret_cast<const void*>(&k_write),
        reinterpret_cast<const void*>(&k_lseek), reinterpret_cast<const void*>(&k_stat),
        reinterpret_cast<const void*>(&k_unlink), reinterpret_cast<const void*>(&k_truncate),
        reinterpret_cast<const void*>(&k_rename), reinterpret_cast<const void*>(&k_fsync),
        reinterpret_cast<const void*>(&k_mkdir), reinterpret_cast<const void*>(&k_rmdir),
        reinterpret_cast<const void*>(&k_errno), reinterpret_cast<const void*>(&h_translate),
        reinterpret_cast<const void*>(&h_text), reinterpret_cast<const void*>(&h_log),
        reinterpret_cast<const void*>(&h_strlen)};
    return reinterpret_cast<uint64_t>(kFns[i]);
}
void probe_set_original(int which, uint64_t addr) { g_original[which] = addr; }
const char* probe_report() { return g_report.c_str(); }

uint64_t probe_run(int which, uint64_t seed, uint64_t cases, uint64_t* checked) {
    for (uint64_t c = 0; c < cases; ++c) {
        for (int pass = 0; pass < 2; ++pass) {
            g_semantic = pass == 1;
            uint64_t out[2], logs[2], models[2];
            for (int s = 0; s < 2; ++s) {
                g_seed = seed * 0x9E3779B97F4A7C15ull + c * 2 + uint64_t(pass) + 1;
                randomize();
                const uint64_t a0 = next(), a1 = next();
                g_log = g_sem = 0;
                out[s] = run(which, g_semantic ? (s ? 2 : 0) : s, a0, a1);
                logs[s] = g_semantic ? g_sem : g_log;
                models[s] = model_hash();
            }
            if (out[0] != out[1] || logs[0] != logs[1] || models[0] != models[1]) {
                char b[256];
                std::snprintf(b, sizeof b, "%s: result %llx/%llx, calls %s, file system %s",
                              g_semantic ? "enhanced" : "faithful", (unsigned long long)out[0],
                              (unsigned long long)out[1], logs[0] == logs[1] ? "same" : "differ",
                              models[0] == models[1] ? "same" : "differ");
                g_report = b;
                return c + 1;
            }
            ++checked[pass];
        }
    }
    return 0;
}
}
