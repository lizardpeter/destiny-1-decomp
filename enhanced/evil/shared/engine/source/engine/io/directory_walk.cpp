// P0080: the engine's directory walker and storage-root helpers on the PC's own. A walk's level is a PC file
// device directory (native/src/file_device.h): the level's descriptor slot holds its id, the entries come
// from the host one at a time (name and kind), and the dirent buffer the console sized by st_blksize and
// parsed is gone (its slots stay null). The walk's order, pattern, depth limit, flags and the path objects it
// builds are the engine's, as on the console. The storage root is temporary storage: on the PC the game
// folder is never written (the console used it when its mode was 0777, a development kit), and there is no
// development host share (/host/).
#include "engine/io/directory_walk.h"

#include <cstring>
#include <initializer_list>

#include "file_device.h"

namespace d1::engine {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
void translate(const void* path, char* out) { call<D1_GAME_ABI void(const void*, char*, int32_t)>(0x000886e0)(path, out, 0x100); }
void path_copy(void* to, const void* from) { call<D1_GAME_ABI void(void*, const void*)>(0x00087ed0)(to, from); }
bool path_push(void* path, const char* name) { return call<D1_GAME_ABI bool(void*, const char*)>(0x00087fb0)(path, name); }
void path_pop(void* path) { call<D1_GAME_ABI void(void*)>(0x00088120)(path); }
void str_copy(char* to, const char* from, int64_t n) { call<D1_GAME_ABI void(char*, const char*, int64_t)>(0x00065030)(to, from, n); }
void str_append(char* to, const char* from, int64_t n) { call<D1_GAME_ABI void(char*, const char*, int64_t)>(0x00065140)(to, from, n); }
const char* string_at(uint64_t va) { return image_global<const char*>(va); }
void temporary_storage(StorageLocation* l) { call<D1_GAME_ABI bool(int32_t, StorageLocation*)>(0x0008a3d0)(0, l); }
}  // namespace

D1_GAME_ABI void directory_walk_open_enhanced(uint32_t flags, const void* path, const char* pattern, DirectoryWalk* w) {
    std::memset(w, 0, sizeof *w);
    w->flags = flags;
    path_copy(w->path, path);
    if (call<D1_GAME_ABI bool(void*)>(0x00087e50)(w->path)) {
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
    str_copy(w->pattern, pattern ? pattern : &image_global<const char>(0x01610098), 0x100);
    // (no dirent buffers to size: block_size stays 0)
}
D1_ENHANCED(0008d4b0, directory_walk_open_enhanced);

D1_GAME_ABI void directory_walk_close_enhanced(DirectoryWalk* w) {
    for (int32_t d = w->depth; d >= 0; --d) {
        if (w->fd[d] == -1) continue;
        file_device::close_directory(uint32_t(w->fd[d]));
        w->fd[d] = -1;
        w->level[d] = {};
    }
    w->depth = 0;
}
D1_ENHANCED(0008d680, directory_walk_close_enhanced);

D1_GAME_ABI bool directory_walk_next_enhanced(DirectoryWalk* w, void* out, void* info) {
    using Kind = file_device::Entry::Kind;
    int32_t depth = w->depth;
    bool found = false;
    file_device::Entry e;
    while (depth >= 0 && !found) {
        const int32_t d = depth;
        bool match = false;
        if (w->fd[d] == -1) {
            char p[0x100];
            translate(w->path, p);
            std::error_code ec;
            const uint32_t dir = file_device::open_directory(p, ec);
            if (!dir) {
                --depth;
                if (d > 0) path_pop(w->path);
                continue;
            }
            w->fd[d] = int32_t(dir);
        }
        for (;;) {
            if (!file_device::next_entry(uint32_t(w->fd[d]), e)) {
                file_device::close_directory(uint32_t(w->fd[d]));
                w->fd[d] = -1;
                --depth;
                w->level[d] = {};
                if (d > 0) path_pop(w->path);
                break;
            }
            const char* name = e.name.c_str();
            if (!w->pattern[0] || call<D1_GAME_ABI bool(const char*, const char*)>(0x0008dce0)(w->pattern, name))
                match = true;
            if (d < 7 && (w->flags & 1) && e.kind == Kind::directory && path_push(w->path, name)) {
                ++depth;
                break;
            }
            if (match) break;
        }
        if (depth < 0 || !match) continue;
        const char* name = e.name.c_str();
        if (e.kind == Kind::file) {
            if ((w->flags & 6) == 2) continue;
            path_copy(out, w->path);
            call<D1_GAME_ABI void(void*, const char*)>(0x00088400)(out, name);
            found = true;
            if (!info) continue;
        } else {
            if (e.kind != Kind::directory || (w->flags & 6) == 0) continue;
            path_copy(out, w->path);
            found = true;
            if (!(w->flags & 1)) found = path_push(out, name);
            if (!info || !found) continue;
        }
        call<D1_GAME_ABI void(void*, void*)>(0x0008b7a0)(out, info);
    }
    w->depth = depth;
    return found;
}
D1_ENHANCED(0008d710, directory_walk_next_enhanced);

D1_GAME_ABI bool storage_root_enhanced(StorageLocation* out, bool* game_folder) {
    temporary_storage(out);
    *game_folder = false;
    return true;
}
D1_ENHANCED(000870a0, storage_root_enhanced);

namespace {
bool make(StorageLocation* out, std::initializer_list<uint64_t> parts) {
    StorageLocation l;
    temporary_storage(&l);
    out->kind = l.kind;
    str_copy(out->path, l.path, 0x100);
    for (uint64_t p : parts) str_append(out->path, string_at(p), 0x100);
    return !file_device::mkdir(out->path);
}
}  // namespace

D1_GAME_ABI bool storage_make_datamine_enhanced(StorageLocation* out) { return !make(out, {0x01904b58}); }
D1_ENHANCED(00087230, storage_make_datamine_enhanced);
D1_GAME_ABI bool storage_make_core_saves_enhanced(StorageLocation* out) { make(out, {0x01904b50, 0x01904b60}); return true; }
D1_ENHANCED(00087380, storage_make_core_saves_enhanced);
D1_GAME_ABI bool storage_make_temp_folder_enhanced(StorageLocation* out) { make(out, {0x01904b50, 0x01904b68}); return true; }
D1_ENHANCED(000874e0, storage_make_temp_folder_enhanced);

D1_GAME_ABI void storage_check_test_data_enhanced() {
    if (image_global<bool>(0x01ac6120)) return;
    uint8_t text[0x108], file[0x120];
    call<D1_GAME_ABI void(void*)>(0x00087ad0)(text);
    call<D1_GAME_ABI void(void*, int32_t, const char*)>(0x0008a8c0)(file, 2, "ithd.txt");
    StorageLocation l;
    temporary_storage(&l);  // (the test data is looked for only in a writable game folder)
    image_global<bool>(0x01ac6120) = true;
    call<D1_GAME_ABI void(void*)>(0x0008aa60)(file);
}
D1_ENHANCED(00087660, storage_check_test_data_enhanced);

D1_GAME_ABI bool host_share_present_enhanced() { return false; }
D1_ENHANCED(000877d0, host_share_present_enhanced);

}  // namespace d1::engine
