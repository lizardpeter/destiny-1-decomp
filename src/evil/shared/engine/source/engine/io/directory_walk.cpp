// The engine's directory walker and storage-root helpers (include/engine/io/directory_walk.h) as the console
// build has them: kernel descriptors, FreeBSD dirents read with sceKernelGetdents into a buffer sized by the
// directory's st_blksize, and the game folder's mode from sceKernelFstat. The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/io/directory_walk.h"

#include <cstring>
#include <initializer_list>

namespace d1::engine {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
int32_t k_open(const char* p, uint32_t flags, uint32_t mode) { return call<D1_GAME_ABI int32_t(const char*, uint32_t, uint32_t)>(0x012aad70)(p, flags, mode); }
int32_t k_close(int32_t fd) { return call<D1_GAME_ABI int32_t(int32_t)>(0x012aad90)(fd); }
int32_t k_getdents(int32_t fd, uint8_t* b, uint32_t n) { return call<D1_GAME_ABI int32_t(int32_t, uint8_t*, uint32_t)>(0x012aaf30)(fd, b, n); }
int32_t k_stat(const char* p, uint8_t* st) { return call<D1_GAME_ABI int32_t(const char*, uint8_t*)>(0x012aadb0)(p, st); }
int32_t k_fstat(int32_t fd, uint8_t* st) { return call<D1_GAME_ABI int32_t(int32_t, uint8_t*)>(0x012aad80)(fd, st); }
int32_t k_mkdir(const char* p, uint32_t mode) { return call<D1_GAME_ABI int32_t(const char*, uint32_t)>(0x012aada0)(p, mode); }
void translate(const void* path, char* out) { call<D1_GAME_ABI void(const void*, char*, int32_t)>(0x000886e0)(path, out, 0x100); }
void path_copy(void* to, const void* from) { call<D1_GAME_ABI void(void*, const void*)>(0x00087ed0)(to, from); }
bool path_push(void* path, const char* name) { return call<D1_GAME_ABI bool(void*, const char*)>(0x00087fb0)(path, name); }
void path_pop(void* path) { call<D1_GAME_ABI void(void*)>(0x00088120)(path); }
void str_copy(char* to, const char* from, int64_t n) { call<D1_GAME_ABI void(char*, const char*, int64_t)>(0x00065030)(to, from, n); }
void str_append(char* to, const char* from, int64_t n) { call<D1_GAME_ABI void(char*, const char*, int64_t)>(0x00065140)(to, from, n); }
const char* string_at(uint64_t va) { return image_global<const char*>(va); }  // a pointer the loader relocates
constexpr uint64_t kGameFolder = 0x01904b70, kDot = 0x01904b88, kDotDot = 0x01904b90;  // "/app0/", ".", ".."
constexpr uint32_t kDirectory = 4, kFile = 8;  // FreeBSD d_type

// The game folder, as kernel mode bits: writable by everyone (0777) on a development kit.
bool game_folder_writable() {
    const int32_t fd = k_open(string_at(kGameFolder), 0x20000, 0x1ff);
    uint8_t st[0x78] = {};
    k_fstat(fd, st);
    k_close(fd);
    uint16_t mode;
    std::memcpy(&mode, st + 8, 2);
    return (mode & 0x1ff) == 0x1ff;
}
// The storage root into a location: the game folder, or temporary storage.
void root(StorageLocation* l) {
    if (game_folder_writable()) {
        str_copy(l->path, string_at(kGameFolder), 0x100);
        l->kind = 3;
    } else {
        call<D1_GAME_ABI bool(int32_t, StorageLocation*)>(0x0008a3d0)(0, l);
    }
}
}  // namespace

D1_GAME_ABI void directory_walk_open(uint32_t flags, const void* path, const char* pattern, DirectoryWalk* w) {
    std::memset(w, 0, sizeof *w);
    w->flags = flags;
    path_copy(w->path, path);
    if (call<D1_GAME_ABI bool(void*)>(0x00087e50)(w->path)) {
        // one component (0x1d) of the path lowercased
        char part[0x100], copy[0x100];
        call<D1_GAME_ABI void(void*, int32_t, char*, int32_t)>(0x00088af0)(w->path, 0x1d, part, 0x100);
        int32_t n = call<D1_GAME_ABI int32_t(const char*, int32_t)>(0x00065290)(part, 0x100);
        str_copy(copy, part, n > 0xff ? 0x100 : int64_t(n + 1));
        for (int32_t i = 0; i < n; ++i) part[i] = char(call<D1_GAME_ABI int32_t(int32_t)>(0x00064e20)(copy[i]));
        call<D1_GAME_ABI void(void*, const char*)>(0x00087b10)(w->path, part);
        call<D1_GAME_ABI void(void*, int32_t)>(0x00087e30)(w->path, 0);
    }
    w->depth = 0;
    for (int32_t& fd : w->fd) fd = -1;
    str_copy(w->pattern, pattern ? pattern : &image_global<const char>(0x01610098), 0x100);  // ("*")
    char p[0x100];
    translate(path, p);
    uint8_t st[0x100];
    if (k_stat(p, st) == 0) std::memcpy(&w->block_size, st + 0x58, 4);  // st_blksize
    else w->block_size = 0x10;
}
D1_FAITHFUL(0008d4b0, directory_walk_open);

D1_GAME_ABI void directory_walk_close(DirectoryWalk* w) {
    for (int32_t d = w->depth; d >= 0; --d) {
        if (w->fd[d] == -1) continue;
        k_close(w->fd[d]);
        w->fd[d] = -1;
        call<D1_GAME_ABI void(void*)>(0x000b4d40)(w->level[d].buffer);
        w->level[d] = {};
    }
    w->depth = 0;
}
D1_FAITHFUL(0008d680, directory_walk_close);

// The next entry: a file (into out, the path object, as the level's path plus its name) or, when the flags
// ask, a directory (its path); with info, its details (0008b7a0). Depth first into subdirectories (flag 1)
// up to depth 7. Records with inode 0 are skipped, and "." and "..".
D1_GAME_ABI bool directory_walk_next(DirectoryWalk* w, void* out, void* info) {
    int32_t depth = w->depth;
    bool found = false;
    while (depth >= 0 && !found) {
        const int32_t d = depth;
        DirectoryLevel& lv = w->level[d];
        bool match = false;
        uint8_t* cur = nullptr;
        if (w->fd[d] == -1) {
            char p[0x100];
            translate(w->path, p);
            const int32_t fd = k_open(p, 0x20000, 0x16d);
            if (fd < 0) {
                --depth;
                if (d > 0) path_pop(w->path);
                continue;
            }
            lv.buffer = call<D1_GAME_ABI uint8_t*(int64_t, int32_t)>(0x000b4d00)(int64_t(int32_t(w->block_size)), 3);
            w->fd[d] = fd;
            lv.pos = lv.len = 0;
        }
        {
            uint8_t* const buf = lv.buffer;
            uint8_t* end = buf + lv.len;
            cur = buf + lv.pos;
            for (;;) {
                if (end <= cur) {
                    const int32_t n = k_getdents(w->fd[d], buf, w->block_size);
                    if (n < 1) goto exhausted;
                    lv.pos = 0;
                    lv.len = uint32_t(n);
                    end = buf + n;
                    cur = buf;
                }
                uint16_t reclen;  // (the buffer is the allocator's: never null)
                std::memcpy(&reclen, cur + 4, 2);
                if (reclen == 0) goto exhausted;
                lv.pos += reclen;
                uint32_t inode;
                std::memcpy(&inode, cur, 4);
                if (inode != 0) {
                    const char* name = reinterpret_cast<const char*>(cur + 8);
                    if (!w->pattern[0] || call<D1_GAME_ABI bool(const char*, const char*)>(0x0008dce0)(w->pattern, name))
                        match = true;
                    if (d < 7 && (w->flags & 1) && cur[6] == kDirectory && std::strcmp(name, string_at(kDot)) &&
                        std::strcmp(name, string_at(kDotDot)) && path_push(w->path, name)) {
                        ++depth;
                        goto entry;
                    }
                }
                if (match) goto entry;
                cur += reclen;
            }
        }
    exhausted:
        k_close(w->fd[d]);
        w->fd[d] = -1;
        call<D1_GAME_ABI void(void*)>(0x000b4d40)(lv.buffer);
        --depth;
        lv = {};
        if (d > 0) path_pop(w->path);
    entry:
        if (depth < 0 || !match) continue;
        {
            const char* name = reinterpret_cast<const char*>(cur + 8);
            if (cur[6] == kFile) {
                if ((w->flags & 6) == 2) continue;
                path_copy(out, w->path);
                call<D1_GAME_ABI void(void*, const char*)>(0x00088400)(out, name);
                found = true;
                if (!info) continue;
            } else {
                if (cur[6] != kDirectory || (w->flags & 6) == 0) continue;
                if (!std::strcmp(name, string_at(kDot)) || !std::strcmp(name, string_at(kDotDot))) continue;
                path_copy(out, w->path);
                found = true;
                if (!(w->flags & 1)) found = path_push(out, name);
                if (!info || !found) continue;
            }
            call<D1_GAME_ABI void(void*, void*)>(0x0008b7a0)(out, info);
        }
    }
    w->depth = depth;
    return found;
}
D1_FAITHFUL(0008d710, directory_walk_next);

D1_GAME_ABI bool storage_root(StorageLocation* out, bool* game_folder) {
    const bool writable = game_folder_writable();
    if (writable) {
        str_copy(out->path, string_at(kGameFolder), 0x100);
        out->kind = 3;
    } else {
        call<D1_GAME_ABI bool(int32_t, StorageLocation*)>(0x0008a3d0)(0, out);
    }
    *game_folder = writable;
    return true;
}
D1_FAITHFUL(000870a0, storage_root);

namespace {
// The storage root with folders appended, then made.
int32_t make(StorageLocation* out, std::initializer_list<uint64_t> parts) {
    StorageLocation l;
    root(&l);
    out->kind = l.kind;
    str_copy(out->path, l.path, 0x100);
    for (uint64_t p : parts) str_append(out->path, string_at(p), 0x100);
    return k_mkdir(out->path, 0x1ff);
}
}  // namespace

D1_GAME_ABI bool storage_make_datamine(StorageLocation* out) { return make(out, {0x01904b58}) != 0; }  // "datamine/"
D1_FAITHFUL(00087230, storage_make_datamine);
D1_GAME_ABI bool storage_make_core_saves(StorageLocation* out) { make(out, {0x01904b50, 0x01904b60}); return true; }  // "temp/core_saves/"
D1_FAITHFUL(00087380, storage_make_core_saves);
D1_GAME_ABI bool storage_make_temp_folder(StorageLocation* out) { make(out, {0x01904b50, 0x01904b68}); return true; }  // "temp/stress_cores/"
D1_FAITHFUL(000874e0, storage_make_temp_folder);

// Once: on a writable game folder, the in-house test-data file ithd.txt looked for (01ac6121 set when absent).
D1_GAME_ABI void storage_check_test_data() {
    if (image_global<bool>(0x01ac6120)) return;
    uint8_t text[0x108], file[0x120];
    call<D1_GAME_ABI void(void*)>(0x00087ad0)(text);
    call<D1_GAME_ABI void(void*, int32_t, const char*)>(0x0008a8c0)(file, 2, "ithd.txt");
    StorageLocation l;
    if (game_folder_writable()) {
        str_copy(l.path, string_at(kGameFolder), 0x100);
        l.kind = 3;
        if (!call<D1_GAME_ABI bool(void*)>(0x0008ab90)(file)) image_global<bool>(0x01ac6121) = true;
    } else {
        call<D1_GAME_ABI bool(int32_t, StorageLocation*)>(0x0008a3d0)(0, &l);
    }
    image_global<bool>(0x01ac6120) = true;
    call<D1_GAME_ABI void(void*)>(0x0008aa60)(file);
}
D1_FAITHFUL(00087660, storage_check_test_data);

D1_GAME_ABI bool host_share_present() {
    uint8_t st[0x78];
    return k_stat("/host/", st) == 0;
}
D1_FAITHFUL(000877d0, host_share_present);

}  // namespace d1::engine
