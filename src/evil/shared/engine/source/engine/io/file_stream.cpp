// The engine's descriptor file API (include/engine/io/file_stream.h) as the console build has it: the
// kernel's file calls through the executable's import stubs, its FreeBSD stat layout, and its status codes,
// which the engine also stores in errno (B0226). The file path is a proposal (docs/source-tree.md); the
// names are made up (records/names.tsv).
#include "engine/io/file_stream.h"

namespace d1::engine {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
int32_t k_open(const char* p, uint32_t flags, uint32_t mode) { return call<D1_GAME_ABI int32_t(const char*, uint32_t, uint32_t)>(0x012aad70)(p, flags, mode); }
int32_t k_close(int32_t fd) { return call<D1_GAME_ABI int32_t(int32_t)>(0x012aad90)(fd); }
int64_t k_read(int32_t fd, void* b, int64_t n) { return call<D1_GAME_ABI int64_t(int32_t, void*, int64_t)>(0x012aaea0)(fd, b, n); }
int64_t k_write(int32_t fd, const void* b, int64_t n) { return call<D1_GAME_ABI int64_t(int32_t, const void*, int64_t)>(0x012aaec0)(fd, b, n); }
int64_t k_lseek(int32_t fd, int64_t off, int32_t whence) { return call<D1_GAME_ABI int64_t(int32_t, int64_t, int32_t)>(0x012aaed0)(fd, off, whence); }
int32_t k_path(uint64_t stub, const char* p) { return call<D1_GAME_ABI int32_t(const char*)>(stub)(p); }
int32_t k_stat(const char* p, uint8_t* st) { return call<D1_GAME_ABI int32_t(const char*, uint8_t*)>(0x012aadb0)(p, st); }
void set_errno(int32_t v) { *call<D1_GAME_ABI int32_t*()>(0x012aaeb0)() = v; }  // (B0226: a kernel status)
// 000886e0: the engine's path as the platform's
void translate(const char* path, char* out) { call<D1_GAME_ABI void(const char*, char*, int32_t)>(0x000886e0)(path, out, 0x100); }
// The kernel's open flags for an engine mode: read 0, write 1, read and write 2; append 8, create 0x200,
// truncate 0x400.
uint32_t kernel_flags(uint32_t mode) {
    if (mode & 2) return 0;
    if (mode & 4) return mode & 8 ? 0x209 : 0x601;
    if (!(mode & 0x20)) return 0;
    if (mode & 8) return 0x20a;
    return mode & 0x10 ? 2 : 0x602;
}
template <class T>
T stat_field(const uint8_t* st, uint32_t off) {
    T v;
    __builtin_memcpy(&v, st + off, sizeof v);
    return v;
}
constexpr uint32_t kStatSize = 0x48, kStatModified = 0x28;  // FreeBSD stat: st_size, st_mtim
}  // namespace

D1_GAME_ABI int32_t fs_open(const char* path, uint32_t mode) {
    char p[0x100];
    translate(path, p);
    const int32_t fd = k_open(p, kernel_flags(mode), 0x1ff);
    return fd > -2 ? fd : -1;
}
D1_FAITHFUL(0008c900, fs_open);

D1_GAME_ABI int32_t fs_open_native(const char* path, uint32_t mode) {
    const int32_t fd = k_open(path, kernel_flags(mode), 0x1ff);
    if (fd >= 0) return fd;
    uint8_t text[0x108];
    call<D1_GAME_ABI void(void*)>(0x00087ad0)(text);
    call<D1_GAME_ABI void(void*, int32_t, const char*)>(0x00087d20)(text, 0, path);
    return -1;
}
D1_FAITHFUL(0008c9b0, fs_open_native);

D1_GAME_ABI int32_t fs_close(int32_t fd) { return k_close(fd); }
D1_FAITHFUL(0008ca60, fs_close);

D1_GAME_ABI int64_t fs_read(void* dst, int64_t size, int64_t count, int32_t fd) {
    const int64_t n = k_read(fd, dst, count * size);
    if (n < 0) { set_errno(int32_t(n)); return 0; }
    return n;
}
D1_FAITHFUL(0008ca70, fs_read);

D1_GAME_ABI int64_t fs_write(const void* src, int64_t size, int64_t count, int32_t fd) {
    const int64_t n = k_write(fd, src, count * size);
    if (n < 0) { set_errno(int32_t(n)); return 0; }
    return n;
}
D1_FAITHFUL(0008cab0, fs_write);

// Reads up to n - 1 bytes in 64-byte chunks until a newline (kept), then puts the cursor right after what it
// kept and ends the text. Null: nothing read (or n < 2); the buffer unterminated: the cursor unknown.
D1_GAME_ABI char* fs_gets(char* buf, int64_t n, int32_t fd) {
    const int64_t at = k_lseek(fd, 0, 1);
    if (at < 0) {
        set_errno(int32_t(at));
        return buf;
    }
    bool none = n < 2;
    int64_t kept = 0;
    if (n >= 2) {
        int64_t left = n - 1;
        int32_t chunk = 0x40, got_total = 0;
        bool stop = false;
        do {
            uint8_t* to = reinterpret_cast<uint8_t*>(buf) + got_total;
            bool last = true;
            if (!(int64_t(chunk) > left)) last = stop;
            if (int64_t(chunk) > left) chunk = int32_t(left);
            const int64_t r = k_read(fd, to, chunk);
            int32_t got = int32_t(r) < 0 ? 0 : int32_t(r);
            const bool failed = int32_t(r) < 0;
            bool fail = failed ? true : none;
            bool end = failed ? true : last;
            bool flag;
            if (got == chunk) {
                flag = fail;
            } else {
                end = true;
                flag = (got | got_total) == 0 ? true : fail;
            }
            int32_t used = 0;
            for (;;) {
                if (used >= got) { used = got; break; }
                if (to[used++] == '\n') { end = true; break; }
            }
            none = flag;
            left -= used;
            stop = left > 0 ? end : true;
            got_total += used;
        } while (!stop);
        kept = got_total;
    }
    if (!none) buf[kept] = 0;
    k_lseek(fd, kept + at, 0);
    return none ? nullptr : buf;
}
D1_FAITHFUL(0008caf0, fs_gets);

D1_GAME_ABI int64_t fs_puts(const char* s, int32_t fd) {
    const int64_t len = int64_t(call<D1_GAME_ABI uint64_t(const char*)>(0x000652b0)(s));
    int64_t n = k_write(fd, s, len);
    if (n < 0) set_errno(int32_t(n)), n = 0;
    return len == n ? n : -1;
}
D1_FAITHFUL(0008cc40, fs_puts);

D1_GAME_ABI bool fs_unlink(const char* path) {
    char p[0x100];
    translate(path, p);
    return k_path(0x012aaee0, p) == 0;
}
D1_FAITHFUL(0008cc90, fs_unlink);

D1_GAME_ABI bool fs_truncate(uint64_t, const char* path) {
    char p[0x100];
    translate(path, p);
    return call<D1_GAME_ABI int32_t(const char*, int64_t)>(0x012aaef0)(p, 0) == 0;
}
D1_FAITHFUL(0008ccf0, fs_truncate);

D1_GAME_ABI bool fs_rename(const char* from, const char* to) {
    char a[0x100], b[0x100];
    translate(from, a);
    translate(to, b);
    return call<D1_GAME_ABI int32_t(const char*, const char*)>(0x012aaf00)(a, b) == 0;
}
D1_FAITHFUL(0008cd50, fs_rename);

D1_GAME_ABI void fs_sync(int32_t fd) {
    const int32_t r = call<D1_GAME_ABI int32_t(int32_t)>(0x012aaf10)(fd);
    if (r != 0) set_errno(r);
}
D1_FAITHFUL(0008cdd0, fs_sync);

D1_GAME_ABI bool fs_at_end(int32_t fd) {
    int64_t end = 0;
    bool ok = true;
    const int64_t at = k_lseek(fd, 0, 1);
    if (at < 0) {
        set_errno(int32_t(at));
    } else {
        end = k_lseek(fd, 0, 2);
        if (end < 0) set_errno(int32_t(end));
        else ok = k_lseek(fd, at, 0) >= 0;
    }
    return (end | at) >= 0 && ok && at >= end;
}
D1_FAITHFUL(0008cdf0, fs_at_end);

D1_GAME_ABI bool fs_seek(int32_t fd, int64_t offset, int32_t whence) { return k_lseek(fd, offset, whence) >= 0; }
D1_FAITHFUL(0008ce80, fs_seek);

D1_GAME_ABI int64_t fs_tell(int32_t fd) {
    const int64_t at = k_lseek(fd, 0, 1);
    if (at < 0) set_errno(int32_t(at));
    return at;
}
D1_FAITHFUL(0008cea0, fs_tell);

D1_GAME_ABI bool fs_exists(const char* path) {
    char p[0x100];
    translate(path, p);
    uint8_t st[0x78];
    return k_stat(p, st) == 0;
}
D1_FAITHFUL(0008ced0, fs_exists);

D1_GAME_ABI bool fs_mkdir(const char* path) {
    char p[0x100];
    translate(path, p);
    return call<D1_GAME_ABI int32_t(const char*, uint32_t)>(0x012aada0)(p, 0x1ff) == 0;
}
D1_FAITHFUL(0008cf30, fs_mkdir);

D1_GAME_ABI bool fs_rmdir(const char* path) {
    char p[0x100];
    translate(path, p);
    const int32_t r = k_path(0x012aaf20, p);
    return r == 0 || uint32_t(r) == 0x80020002u;  // (gone already: the kernel's no such file)
}
D1_FAITHFUL(0008cf90, fs_rmdir);

D1_GAME_ABI bool fs_size(const char* path, int64_t* out) {
    char p[0x100];
    translate(path, p);
    uint8_t st[0x78];
    if (k_stat(p, st) != 0) return false;
    *out = stat_field<int64_t>(st, kStatSize);
    return true;
}
D1_FAITHFUL(0008d000, fs_size);

D1_GAME_ABI bool fs_modified_us(const char* path, int64_t* out) {
    *out = 0;
    char p[0x100];
    translate(path, p);
    uint8_t st[0x78];
    if (k_stat(p, st) != 0) return false;
    *out = stat_field<int64_t>(st, kStatModified) * 1000000 + stat_field<int64_t>(st, kStatModified + 8) / 1000;
    return true;
}
D1_FAITHFUL(0008d080, fs_modified_us);

// Copies in 64 KiB pieces; without overwrite, not onto a path that exists. B0227: when the source can't be
// stat'ed its size is a stale register; here it is taken as 0 (nothing to copy).
D1_GAME_ABI bool fs_copy(const char* from, const char* to, int32_t overwrite) {
    static thread_local uint8_t buffer[0x10000];
    char p[0x100];
    uint8_t st[0x78];
    if (!overwrite) {
        translate(to, p);
        if (k_stat(p, st) == 0) return false;
    }
    translate(from, p);
    int64_t left = 0;
    if (k_stat(p, st) == 0) left = stat_field<int64_t>(st, kStatSize);
    translate(from, p);
    int32_t src = k_open(p, 0, 0x1ff);
    if (src <= -2) src = -1;
    if (src == -1) return false;
    translate(to, p);
    int32_t dst = k_open(p, 0x601, 0x1ff);
    if (dst <= -2) dst = -1;
    bool ok = false;
    if (dst != -1) {
        for (;;) {
            ok = true;
            if (left <= 0) break;
            int64_t n = k_read(src, buffer, 0x10000);
            if (n < 0) set_errno(int32_t(n)), n = 0;
            ok = false;
            const int64_t got = int64_t(int32_t(n));
            if (got != 0x10000 && got != left) break;
            int64_t w = k_write(dst, buffer, got);
            if (w < 0) set_errno(int32_t(w)), w = 0;
            left -= int64_t(int32_t(w));
            if (int32_t(n) != int32_t(w)) break;
        }
        k_close(dst);
    }
    k_close(src);
    return ok;
}
D1_FAITHFUL(0008d140, fs_copy);

}  // namespace d1::engine
