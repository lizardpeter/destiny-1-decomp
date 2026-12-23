// Oodle's files on the console's kernel (include/external_libraries/oodle/platform_files.h). Verified by
// tests/replay/verify_oodle_files.py. Names: records/names.tsv.
#include "external_libraries/oodle/platform_files.h"

namespace d1::oodle {
namespace {
template <uint64_t kVa, class R = int32_t, class... A>
R console(A... a) { return game_function<D1_GAME_ABI R(A...)>(kVa)(a...); }
constexpr uint32_t kError = 0x80020000;  // SCE_KERNEL_ERROR_*: and FreeBSD's errno
constexpr int32_t kNone = int32_t(kError | 2), kExists = int32_t(kError | 17);

struct Stat {  // SceKernelStat
    uint8_t unknown_00[8];
    uint16_t mode;
    uint8_t unknown_0a[0x1e];
    int64_t modified;
    uint8_t unknown_30[0x18];
    int64_t size;
    int64_t blocks;
    uint32_t block_size;
    uint8_t unknown_5c[0x1c];
};
static_assert(sizeof(Stat) == 0x78 && offsetof(Stat, modified) == 0x28 && offsetof(Stat, size) == 0x48);
struct Entry {  // SceKernelDirent
    uint32_t number;
    uint16_t length;
    uint8_t type, name_length;
    char name[1];
};
static_assert(offsetof(Entry, name) == 8);

int32_t open(const char* name, int32_t flags, uint16_t mode) { return console<0x012aad70>(name, flags, mode); }  // sceKernelOpen
int32_t close(uint32_t id) { return console<0x012aad90>(id); }                                                   // sceKernelClose
int32_t stat_of(const char* name, Stat* s) { return console<0x012aadb0>(name, s); }                              // sceKernelStat
int32_t stat_of(uint32_t id, Stat* s) { return console<0x012aad80>(id, s); }                                     // sceKernelFstat
int32_t unlink(const char* name) { return console<0x012aaee0>(name); }                                           // sceKernelUnlink
int32_t rename(const char* from, const char* to) { return console<0x012aaf00>(from, to); }                       // sceKernelRename
int32_t change_mode(const char* name, uint16_t mode) { return console<0x012ac460>(name, mode); }                 // sceKernelChmod
int32_t cut(uint32_t id, int64_t size) {
    console<0x012aaf10>(id);               // sceKernelFsync
    return console<0x012ac450>(id, size);  // sceKernelFtruncate
}
uint32_t done(int32_t r) {
    if (r == 0) return 1;
    last_error() = r;
    return 0;
}
void unknown(FileInfo* info) { info->flags = 0, info->size = -1, info->modified = 0; }
void tell(FileInfo* info, const Stat& s) {
    info->flags = (s.mode & 0040000 ? kDirectory : 0) | (s.mode & 0333 ? 0 : kReadOnly);
    info->size = s.size, info->modified = s.modified;
}
}  // namespace

D1_GAME_ABI uint32_t file_error_kind(void*, uint32_t error) {
    if (int32_t(error) >= 0) return kNoError;
    switch (error & ~kError) {
    case 1: case 13: case 19: case 20: case 21: case 35: return kRefused;
    case 2: case 6: return kNotFound;
    case 5: return kDeviceError;
    case 14: return kBadMemory;
    default: return kOtherError;
    }
}
D1_FAITHFUL(01274d20, file_error_kind);
D1_GAME_ABI void file_error_text(void*, uint32_t error, char* text, int32_t size) {
    struct Text {
        uint32_t error, pad;
        const char* text;
    };
    const Text* texts = &image_global<const Text>(0x01a119d0);
    for (int i = 0; i < 45; ++i)
        if (texts[i].error == error) return copy_text(text, texts[i].text, size);
    __builtin_memcpy(text, "Invalid error number!\n", 23);  // (whatever the size)
}
D1_FAITHFUL(012756d0, file_error_text);

D1_GAME_ABI File* file_open(void*, const char* name, int32_t access, uint32_t flags, int64_t, int32_t* alignment) {
    *alignment = 1;
    int32_t id = -1;
    switch (access) {
    case kRead: id = open(name, 0, 0777); break;
    case kWriteNew: id = open(name, flags & kMustNotExist ? 0xa01 : 0x601, 0777); break;  // write, create, then exclusive or truncate
    case kReadWrite:
        id = open(name, 2, 0777);
        if (id < 0) id = open(name, 0xa02, 0777);  // made if there is none
        break;
    }
    if (id < 0) return nullptr;  // (the error is not kept, B0238)
    auto* f = static_cast<File*>(allocate(sizeof(File)));
    f->error = 0, f->id = uint32_t(id);
    return f;
}
D1_FAITHFUL(01274dd0, file_open);
D1_GAME_ABI uint32_t file_close(void*, File* f, const char*, int64_t size) {
    if (!f) return 1;
    if (size >= 0 && f->id != 0) done(cut(f->id, size));
    const int32_t r = close(f->id);
    release_sized(f, sizeof(File));
    return r == 0;
}
D1_FAITHFUL(01274e70, file_close);
D1_GAME_ABI uint32_t file_resize(void*, File* f, int64_t size) {
    if (!f || f->id == 0) return 0;
    return done(cut(f->id, size));
}
D1_FAITHFUL(01274ef0, file_resize);
D1_GAME_ABI uint32_t file_info(void*, File* f, FileInfo* info) {
    unknown(info);
    if (!f || f->id == 0) return 0;
    Stat s{};
    f->error = stat_of(f->id, &s);
    if (f->error != 0) return 0;
    tell(info, s);
    return 1;
}
D1_FAITHFUL(01274f40, file_info);
D1_GAME_ABI uint32_t file_info_of(void*, const char* name, FileInfo* info) {
    unknown(info);
    Stat s{};
    if (!done(stat_of(name, &s))) return 0;
    tell(info, s);
    return 1;
}
D1_FAITHFUL(01275020, file_info_of);
D1_GAME_ABI uint32_t file_set_info(void*, const char* name, uint32_t flags, int64_t modified) {
    if (flags != ~0u && !done(change_mode(name, flags & kReadOnly ? 0555 : 0777))) return 0;
    if (modified == -1) return 1;
    const int64_t times[4] = {modified, 0, modified, 0};  // read and changed: seconds, microseconds
    return done(console<0x012ac470>(name, &times[0]));    // sceKernelUtimes
}
D1_FAITHFUL(01275100, file_set_info);
D1_GAME_ABI uint32_t file_read(void*, File* f, int64_t offset, int32_t count, void* to, int32_t* got) {
    if (!f || f->id == 0) return 0;
    const auto r = console<0x012ac480, int64_t>(f->id, to, int64_t(count), offset);  // sceKernelPread
    if (r < 0) f->error = int32_t(r);
    if (got) *got = int32_t(r);
    return f->error == 0;
}
D1_FAITHFUL(012751a0, file_read);
D1_GAME_ABI uint32_t file_write(void*, File* f, int64_t offset, int32_t count, const void* from) {
    if (!f || f->id == 0) return 0;
    const auto r = console<0x012ac490, int64_t>(f->id, from, int64_t(count), offset);  // sceKernelPwrite
    if (r < 0) f->error = int32_t(r);
    return int32_t(r) == count && f->error == 0;
}
D1_FAITHFUL(012751f0, file_write);
D1_GAME_ABI uint32_t file_make_writable(void*, const char* name) { return done(change_mode(name, 0777)); }
D1_FAITHFUL(01275250, file_make_writable);
D1_GAME_ABI uint32_t file_delete(void*, const char* name) {
    const int32_t r = unlink(name);
    return r == kNone ? 1 : done(r);
}
D1_FAITHFUL(01275290, file_delete);
D1_GAME_ABI uint32_t file_rename(void*, const char* from, const char* to, int32_t replace) {
    int32_t r = rename(from, to);
    if (r == kExists && replace) {
        unlink(to);
        r = rename(from, to);
    }
    return done(r);
}
D1_FAITHFUL(012752d0, file_rename);

D1_GAME_ABI void* directory_open(void*, const char* name) {
    const int32_t id = open(name, 0x20000, 0);  // a directory
    if (id < 0) {
        last_error() = id;
        return nullptr;
    }
    Stat s{};
    if (const int32_t r = stat_of(uint32_t(id), &s)) {
        close(uint32_t(id));
        last_error() = r;
        return nullptr;
    }
    auto* d = static_cast<Directory*>(allocate(uint64_t(s.block_size) * uint64_t(s.blocks > 0 ? s.blocks : 1) + 0x18));
    if (!d) {
        close(uint32_t(id));
        return nullptr;
    }
    // (one block of entries, however many there are: B0239)
    const int32_t bytes = console<0x012aaf30>(id, d->entries, uint64_t(s.block_size));  // sceKernelGetdents
    if (bytes < 1) {
        release(d);
        close(uint32_t(id));
        last_error() = bytes;
        return nullptr;
    }
    close(uint32_t(id));
    d->bytes = bytes, d->next = d->entries;
    return d;
}
D1_FAITHFUL(01275340, directory_open);
D1_GAME_ABI void directory_close(void*, void* directory) {
    if (directory) release(directory);
}
D1_FAITHFUL(01275490, directory_close);
D1_GAME_ABI uint32_t directory_next(void*, void* directory, const char* path, char* name, int32_t size, FileInfo* info) {
    auto* d = static_cast<Directory*>(directory);
    if (!d) return 0;
    const uint8_t* end = d->entries + int64_t(d->bytes);
    auto differ = [](const char* a, uint64_t b) { return console<0x012aa800>(a, &image_global<const char>(b)); };  // strcmp
    while (d->next < end) {
        auto* e = reinterpret_cast<const Entry*>(d->next);
        uint8_t* after = d->next + e->length;
        if (after > end) return 0;
        d->next = after;
        if (differ(e->name, 0x0160ffdf) == 0 || differ(e->name, 0x0160ffe3) == 0) continue;  // "." and ".."
        if (name) copy_text(name, e->name, size);
        if (!info) return 1;
        char full[256];  // (not checked against, B0240)
        console<0x012abd90, char*>(&full[0], path);                              // strcpy
        console<0x012abef0, char*>(&full[0], static_cast<const char*>(e->name));  // strcat
        return file_info_of(nullptr, full, info);
    }
    return 0;
}
D1_FAITHFUL(012754a0, directory_next);
D1_GAME_ABI uint32_t directory_make(void*, const char* name) {
    const int32_t r = console<0x012aada0>(name, uint16_t(0777));  // sceKernelMkdir
    return r == kExists ? 1 : done(r);
}
D1_FAITHFUL(01275680, directory_make);

}  // namespace d1::oodle
