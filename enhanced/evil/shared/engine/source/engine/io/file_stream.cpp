// P0078: the engine's descriptor file API on the PC's own. Its calls are the PC file device's
// (native/src/file_device.h): a descriptor is the device's file id (the descriptors stay inside this API: its
// callers only pass them back), an open mode the host's options, a stat the device's (size, modification
// time). errno gets the number the game's C library uses for the host condition (FreeBSD's), where the
// console stored a kernel status (B0226 fixed). A copy whose source can't be stat'ed fails (B0227 fixed: the
// console used a stale register as its size).
#include "engine/io/file_stream.h"

#include <cstring>

#include "file_device.h"

namespace d1::engine {
namespace {
void set_errno(const std::error_code& ec) {
    *game_function<D1_GAME_ABI int32_t*()>(0x012aaeb0)() = file_device::game_errno(ec);
}
void translate(const char* path, char* out) {
    game_function<D1_GAME_ABI void(const char*, char*, int32_t)>(0x000886e0)(path, out, 0x100);
}
// The engine's modes: 2 read; 4 write, truncated (with 8: appended); 0x20 read and write, truncated (with
// 0x10: kept; with 8: appended); else read. Writing creates.
pc_io::OpenOptions options(uint32_t mode) {
    pc_io::OpenOptions o;
    o.permissions = 0777;
    if (mode & 2) return o;
    if (mode & 4) {
        o.access = pc_io::Access::write, o.create = true;
        (mode & 8 ? o.append : o.truncate) = true;
        return o;
    }
    if (!(mode & 0x20)) return o;
    o.access = pc_io::Access::read_write;
    if (mode & 8) o.create = o.append = true;
    else if (!(mode & 0x10)) o.create = o.truncate = true;
    return o;
}
int32_t open(const char* path, uint32_t mode) {
    std::error_code ec;
    const uint32_t f = file_device::open(path, options(mode), ec);
    return f ? int32_t(f) : -1;
}
}  // namespace

D1_GAME_ABI int32_t fs_open_enhanced(const char* path, uint32_t mode) {
    char p[0x100];
    translate(path, p);
    return open(p, mode);
}
D1_ENHANCED(0008c900, fs_open_enhanced);

D1_GAME_ABI int32_t fs_open_native_enhanced(const char* path, uint32_t mode) {
    const int32_t fd = open(path, mode);
    if (fd >= 0) return fd;
    uint8_t text[0x108];
    game_function<D1_GAME_ABI void(void*)>(0x00087ad0)(text);
    game_function<D1_GAME_ABI void(void*, int32_t, const char*)>(0x00087d20)(text, 0, path);
    return -1;
}
D1_ENHANCED(0008c9b0, fs_open_native_enhanced);

D1_GAME_ABI int32_t fs_close_enhanced(int32_t fd) { return file_device::close(uint32_t(fd)) ? 0 : -1; }
D1_ENHANCED(0008ca60, fs_close_enhanced);

D1_GAME_ABI int64_t fs_read_enhanced(void* dst, int64_t size, int64_t count, int32_t fd) {
    std::error_code ec;
    const uint64_t n = file_device::read(uint32_t(fd), dst, uint64_t(count * size), ec);
    if (ec) { set_errno(ec); return 0; }
    return int64_t(n);
}
D1_ENHANCED(0008ca70, fs_read_enhanced);

D1_GAME_ABI int64_t fs_write_enhanced(const void* src, int64_t size, int64_t count, int32_t fd) {
    std::error_code ec;
    const uint64_t n = file_device::write(uint32_t(fd), src, uint64_t(count * size), ec);
    if (ec) { set_errno(ec); return 0; }
    return int64_t(n);
}
D1_ENHANCED(0008cab0, fs_write_enhanced);

// As the console's: up to n - 1 bytes in 64-byte chunks until a newline (kept); the cursor right after what
// it kept; null when nothing was read (or n < 2). A failed tell leaves the buffer as it was.
D1_GAME_ABI char* fs_gets_enhanced(char* buf, int64_t n, int32_t fd) {
    std::error_code ec;
    const int64_t at = file_device::seek(uint32_t(fd), 0, 1, ec);
    if (ec) {
        set_errno(ec);
        return buf;
    }
    bool none = n < 2;
    int64_t kept = 0;
    if (n >= 2) {
        int64_t left = n - 1;
        int32_t chunk = 0x40, total = 0;
        bool stop = false;
        do {
            uint8_t* to = reinterpret_cast<uint8_t*>(buf) + total;
            const bool last = int64_t(chunk) > left ? true : stop;
            if (int64_t(chunk) > left) chunk = int32_t(left);
            const uint64_t r = file_device::read(uint32_t(fd), to, uint64_t(chunk), ec);
            const bool failed = bool(ec);
            const int32_t got = failed ? 0 : int32_t(r);
            const bool fail = failed || none;
            bool end = failed || last;
            bool flag;
            if (got == chunk) {
                flag = fail;
            } else {
                end = true;
                flag = (got | total) == 0 || fail;
            }
            int32_t used = 0;
            for (;;) {
                if (used >= got) { used = got; break; }
                if (to[used++] == '\n') { end = true; break; }
            }
            none = flag;
            left -= used;
            stop = left > 0 ? end : true;
            total += used;
        } while (!stop);
        kept = total;
    }
    if (!none) buf[kept] = 0;
    file_device::seek(uint32_t(fd), kept + at, 0, ec);
    return none ? nullptr : buf;
}
D1_ENHANCED(0008caf0, fs_gets_enhanced);

D1_GAME_ABI int64_t fs_puts_enhanced(const char* s, int32_t fd) {
    const int64_t len = int64_t(std::strlen(s));
    std::error_code ec;
    int64_t n = int64_t(file_device::write(uint32_t(fd), s, uint64_t(len), ec));
    if (ec) set_errno(ec), n = 0;
    return len == n ? n : -1;
}
D1_ENHANCED(0008cc40, fs_puts_enhanced);

D1_GAME_ABI bool fs_unlink_enhanced(const char* path) {
    char p[0x100];
    translate(path, p);
    return !file_device::unlink(p);
}
D1_ENHANCED(0008cc90, fs_unlink_enhanced);

D1_GAME_ABI bool fs_truncate_enhanced(uint64_t, const char* path) {
    char p[0x100];
    translate(path, p);
    return !file_device::truncate(p);
}
D1_ENHANCED(0008ccf0, fs_truncate_enhanced);

D1_GAME_ABI bool fs_rename_enhanced(const char* from, const char* to) {
    char a[0x100], b[0x100];
    translate(from, a);
    translate(to, b);
    return !file_device::rename(a, b);
}
D1_ENHANCED(0008cd50, fs_rename_enhanced);

D1_GAME_ABI void fs_sync_enhanced(int32_t fd) {
    if (const auto ec = file_device::sync(uint32_t(fd))) set_errno(ec);
}
D1_ENHANCED(0008cdd0, fs_sync_enhanced);

D1_GAME_ABI bool fs_at_end_enhanced(int32_t fd) {
    std::error_code ec;
    const int64_t at = file_device::seek(uint32_t(fd), 0, 1, ec);
    if (ec) { set_errno(ec); return false; }
    const int64_t end = file_device::seek(uint32_t(fd), 0, 2, ec);
    if (ec) { set_errno(ec); return false; }
    file_device::seek(uint32_t(fd), at, 0, ec);
    return !ec && at >= end;
}
D1_ENHANCED(0008cdf0, fs_at_end_enhanced);

D1_GAME_ABI bool fs_seek_enhanced(int32_t fd, int64_t offset, int32_t whence) {
    std::error_code ec;
    file_device::seek(uint32_t(fd), offset, whence, ec);
    return !ec;
}
D1_ENHANCED(0008ce80, fs_seek_enhanced);

D1_GAME_ABI int64_t fs_tell_enhanced(int32_t fd) {
    std::error_code ec;
    const int64_t at = file_device::seek(uint32_t(fd), 0, 1, ec);
    if (ec) { set_errno(ec); return -1; }
    return at;
}
D1_ENHANCED(0008cea0, fs_tell_enhanced);

D1_GAME_ABI bool fs_exists_enhanced(const char* path) {
    char p[0x100];
    translate(path, p);
    std::error_code ec;
    return bool(file_device::stat(p, ec));
}
D1_ENHANCED(0008ced0, fs_exists_enhanced);

D1_GAME_ABI bool fs_mkdir_enhanced(const char* path) {
    char p[0x100];
    translate(path, p);
    return !file_device::mkdir(p);
}
D1_ENHANCED(0008cf30, fs_mkdir_enhanced);

D1_GAME_ABI bool fs_rmdir_enhanced(const char* path) {
    char p[0x100];
    translate(path, p);
    const auto ec = file_device::rmdir(p);
    return !ec || ec == std::errc::no_such_file_or_directory;  // (gone already)
}
D1_ENHANCED(0008cf90, fs_rmdir_enhanced);

D1_GAME_ABI bool fs_size_enhanced(const char* path, int64_t* out) {
    char p[0x100];
    translate(path, p);
    std::error_code ec;
    const auto s = file_device::stat(p, ec);
    if (!s) return false;
    *out = int64_t(s->size);
    return true;
}
D1_ENHANCED(0008d000, fs_size_enhanced);

D1_GAME_ABI bool fs_modified_us_enhanced(const char* path, int64_t* out) {
    *out = 0;
    char p[0x100];
    translate(path, p);
    std::error_code ec;
    const auto s = file_device::stat(p, ec);
    if (!s) return false;
    *out = s->modified_ns / 1000;
    return true;
}
D1_ENHANCED(0008d080, fs_modified_us_enhanced);

D1_GAME_ABI bool fs_copy_enhanced(const char* from, const char* to, int32_t overwrite) {
    static thread_local uint8_t buffer[0x10000];
    char p[0x100];
    std::error_code ec;
    if (!overwrite) {
        translate(to, p);
        if (file_device::stat(p, ec)) return false;
    }
    translate(from, p);
    const auto s = file_device::stat(p, ec);
    const int32_t src = open(p, 2);
    if (src == -1) return false;
    if (!s) {  // (B0227 fixed: a source opened but not stat'ed has no size to copy)
        file_device::close(uint32_t(src));
        return false;
    }
    int64_t left = int64_t(s->size);
    translate(to, p);
    const int32_t dst = open(p, 4);
    bool ok = false;
    if (dst != -1) {
        for (;;) {
            ok = true;
            if (left <= 0) break;
            int64_t n = int64_t(file_device::read(uint32_t(src), buffer, 0x10000, ec));
            if (ec) set_errno(ec), n = 0;
            ok = false;
            if (n != 0x10000 && n != left) break;
            int64_t w = int64_t(file_device::write(uint32_t(dst), buffer, uint64_t(n), ec));
            if (ec) set_errno(ec), w = 0;
            left -= w;
            if (n != w) break;
        }
        file_device::close(uint32_t(dst));
    }
    file_device::close(uint32_t(src));
    return ok;
}
D1_ENHANCED(0008d140, fs_copy_enhanced);

}  // namespace d1::engine
