// Havok's files as the console build has them (external_libraries/havok/platform.h): FIOS calls through the executable's
// import stubs, FIOS handles, status codes and records. hkOrbisFileSystem, its directory listing, hkOrbisStreamReader and
// hkOrbisStreamWriter. Nothing in the executable opens a file through them: the file system object (*0291f100) is made
// and freed, and never asked for anything (records/names.tsv, 00c37690).
#include "external_libraries/havok/platform.h"

namespace d1::havok {
namespace {
template <class F>
F* stub(uint64_t va) { return game_function<F>(va); }
constexpr uint64_t kFileDelete = 0x012abda0, kDirectoryCreate = 0x012abdb0, kStat = 0x012abdc0, kDirectoryOpen = 0x012abdd0,
                   kDirectoryClose = 0x012abde0, kDirectoryRead = 0x012abdf0, kOpen = 0x012aad00, kClose = 0x012aad10,
                   kWrite = 0x012aae70, kSync = 0x012abe10, kSeek = 0x012abe20, kTell = 0x012abe30, kRead = 0x012abe40;

struct FiosStat {
    uint64_t size;
    int64_t accessed;
    int64_t modified;
    uint64_t unknown_18;
    uint32_t attributes;  // bit 0: a directory
    uint8_t unknown_24[0x2c];
};
static_assert(sizeof(FiosStat) == 0x50);
struct FiosEntry {
    uint64_t size;
    uint32_t attributes;
    uint16_t name_length, path_length;
    uint16_t name_at;  // where the name starts in the path
    uint8_t unknown_12[6];
    char path[0x400];
};
static_assert(sizeof(FiosEntry) == 0x418);
struct FiosOpenParameters {
    uint32_t flags;  // 1 read, 2 write, 4 append, 8 create, 0x10 truncate
    uint8_t unknown_04[0x14];
};
static_assert(sizeof(FiosOpenParameters) == 0x18);
constexpr int32_t kReadOnly = int32_t(0x80820015);

int32_t open_file(int32_t* handle, const char* path, uint32_t flags) {
    FiosOpenParameters p{};
    p.flags = flags;
    return stub<D1_GAME_ABI int32_t(void*, int32_t*, const char*, void*)>(kOpen)(nullptr, handle, path, &p);
}
void close_file(int32_t handle) { stub<D1_GAME_ABI int32_t(void*, int32_t)>(kClose)(nullptr, handle); }
void close_directory(uint32_t handle) { stub<D1_GAME_ABI int32_t(void*, uint32_t)>(kDirectoryClose)(nullptr, handle); }
int64_t seek_file(int32_t handle, int64_t offset, int32_t from) {
    return stub<D1_GAME_ABI int64_t(int32_t, int64_t, int32_t)>(kSeek)(handle, offset, from);
}
int64_t read_file(int32_t handle, void* to, int64_t count) {
    return stub<D1_GAME_ABI int64_t(void*, int32_t, void*, int64_t)>(kRead)(nullptr, handle, to, count);
}
int32_t stat_file(const char* path, FiosStat* s) {
    return stub<D1_GAME_ABI int32_t(void*, const char*, FiosStat*)>(kStat)(nullptr, path, s);
}
void entry_from(Entry* out, void* fs, const char* path, const FiosStat& s) {
    entry_set(out, fs, path, (s.attributes & 1) + 1, s.modified, s.size);
}

Stream* stream_make(uint64_t vtable, int32_t handle, bool good) {
    auto* s = static_cast<Stream*>(heap_take(sizeof(Stream)));
    s->size = 0xffff;
    s->references = 1;
    s->vtable = &image_global<uint8_t>(vtable);
    s->handle = handle;
    s->good = good;
    return s;
}
void stream_free(Stream* s) { heap_give(s, s->size == 0xffff ? 0x18 : s->size); }
}  // namespace

D1_GAME_ABI Stream* file_system_open_reader(void* fs, const char* path, uint32_t flags) {
    Stream* s = game_function<D1_GAME_ABI Stream*(const char*)>(0x00c3e990)(path);
    return game_function<D1_GAME_ABI Stream*(void*, Stream*, uint32_t)>(0x00c3a3a0)(fs, s, flags);  // (buffered)
}
D1_FAITHFUL(00c37560, file_system_open_reader);

D1_GAME_ABI Stream* file_system_open_writer(void* fs, const char* path, uint32_t flags) {
    Stream* s = game_function<D1_GAME_ABI Stream*(const char*, uint64_t, uint32_t)>(0x00c3e6b0)(
        path, flags, (flags & kTruncate) * 8 + 0xa);  // write, create (truncate)
    return game_function<D1_GAME_ABI Stream*(void*, Stream*, uint32_t)>(0x00c3a400)(fs, s, flags);
}
D1_FAITHFUL(00c37590, file_system_open_writer);

D1_GAME_ABI int32_t file_system_remove(void*, const char* path) {
    return stub<D1_GAME_ABI int32_t(void*, const char*)>(kFileDelete)(nullptr, path) != 0;
}
D1_FAITHFUL(00c375d0, file_system_remove);

// The asynchronous call, whose result is an operation's number (0: not taken): this says failure when it is under way.
D1_GAME_ABI int32_t file_system_make_directory(void*, const char* path) {
    return stub<D1_GAME_ABI int32_t(void*, const char*)>(kDirectoryCreate)(nullptr, path) != 0;
}
D1_FAITHFUL(00c375f0, file_system_make_directory);

D1_GAME_ABI int32_t file_system_stat(void* fs, const char* path, Entry* out) {
    FiosStat s;
    if (stat_file(path, &s)) return 1;
    entry_from(out, fs, path, s);
    return 0;
}
D1_FAITHFUL(00c37610, file_system_stat);

D1_GAME_ABI Listing* file_system_list(void* fs, const char* path, const char* ending) {
    const int32_t length = game_function<D1_GAME_ABI int32_t(const char*)>(0x000652b0)(path);
    auto* l = static_cast<Listing*>(heap_take(sizeof(Listing)));
    if (!length) path = &image_global<const char>(0x0160ffdf);  // "."
    l->size = 0xffff;
    l->references = 1;
    l->vtable = &image_global<uint8_t>(kListingVtable);
    l->file_system = fs;
    string_set(&l->directory, path);
    string_set(&l->ending, ending);
    l->buffer = game_function<D1_GAME_ABI void*(void*, int32_t)>(0x00c2e480)(heap(), kListingBuffer);
    l->open = stub<D1_GAME_ABI int32_t(void*, uint32_t*, const char*, void*, uint64_t)>(kDirectoryOpen)(
                  nullptr, &l->handle, path, l->buffer, kListingBuffer) == 0;
    if (l->open) return l;
    method<D1_GAME_ABI void(Listing*)>(l, 8)(l);
    return nullptr;
}
D1_FAITHFUL(00c37690, file_system_list);

D1_GAME_ABI void listing_destroy(Listing* l) {
    l->vtable = &image_global<uint8_t>(kListingVtable);
    if (l->handle) {
        close_directory(l->handle);
        l->handle = 0;
    }
    if (l->buffer) game_function<D1_GAME_ABI void(void*, void*)>(0x00c2e4d0)(heap(), l->buffer);
    string_clear(&l->ending);
    string_clear(&l->directory);
}
D1_FAITHFUL(00c379c0, listing_destroy);

D1_GAME_ABI void listing_delete(Listing* l) {
    listing_destroy(l);
    heap_give(l, l->size == 0xffff ? 0x38 : l->size);
}
D1_FAITHFUL(00c37790, listing_delete);

// The next name that fits, whose path can be asked about; the listing closes itself at the end or a failure.
D1_GAME_ABI bool listing_next(Listing* l, Entry* out) {
    while (l->handle) {
        FiosEntry e;
        if (stub<D1_GAME_ABI int32_t(void*, uint32_t, FiosEntry*)>(kDirectoryRead)(nullptr, l->handle, &e)) {
            close_directory(l->handle);
            l->handle = 0;
            break;
        }
        const char* name = e.path + e.name_at;
        if (!name_listed(name, l->ending)) continue;
        PathText text;
        const char* path = path_join(&text, &l->directory, name);
        void* fs = l->file_system;
        FiosStat s;
        const bool found = stat_file(path, &s) == 0;
        if (found) entry_from(out, fs, path, s);
        path_free(&text);
        if (found) return true;
    }
    return false;
}
D1_FAITHFUL(00c37830, listing_next);

D1_GAME_ABI Stream* writer_open(const char* path, uint64_t, uint16_t mode) {
    int32_t handle = -1;
    if (open_file(&handle, path, mode)) return nullptr;
    return stream_make(kWriterVtable, handle, true);
}
D1_FAITHFUL(00c3e6b0, writer_open);

D1_GAME_ABI void writer_destroy(Stream* s) {
    s->vtable = &image_global<uint8_t>(kWriterVtable);
    if (s->handle >= 0 && s->good) {
        close_file(s->handle);
        s->handle = -1;
    }
}
D1_FAITHFUL(00c3e800, writer_destroy);

D1_GAME_ABI void writer_delete(Stream* s) {
    writer_destroy(s);
    stream_free(s);
}
D1_FAITHFUL(00c3e790, writer_delete);

// What was written, or FIOS's status; anything but some bytes closes the file.
D1_GAME_ABI int32_t writer_write(Stream* s, const void* data, int32_t count) {
    if (s->handle < 0) return 0;
    const auto r = int32_t(stub<D1_GAME_ABI int64_t(void*, int32_t, const void*, int64_t)>(kWrite)(nullptr, s->handle, data, count));
    if (r < 1) {
        if (r == kReadOnly) warn_read_only();
        if (s->handle >= 0 && s->good) {
            close_file(s->handle);
            s->handle = -1;
        }
    }
    return r;
}
D1_FAITHFUL(00c3e840, writer_write);

D1_GAME_ABI void writer_flush(Stream* s) {
    if (s->handle >= 0) stub<D1_GAME_ABI int32_t(void*, int32_t)>(kSync)(nullptr, s->handle);
}
D1_FAITHFUL(00c3e930, writer_flush);

D1_GAME_ABI bool writer_good(const Stream* s) { return s->handle >= 0; }
D1_FAITHFUL(00c3e940, writer_good);

D1_GAME_ABI int32_t writer_seek(Stream* s, int32_t offset, int32_t from) { return seek_file(s->handle, offset, from) == -1; }
D1_FAITHFUL(00c3e960, writer_seek);

D1_GAME_ABI int64_t stream_tell(Stream* s) { return stub<D1_GAME_ABI int64_t(int32_t)>(kTell)(s->handle); }
D1_FAITHFUL(00c3e980, stream_tell);

D1_GAME_ABI Stream* reader_open(const char* path) {
    int32_t handle;
    if (open_file(&handle, path, 1)) return nullptr;
    return stream_make(kReaderVtable, handle, handle >= 0);
}
D1_FAITHFUL(00c3e990, reader_open);

D1_GAME_ABI void reader_destroy(Stream* s) {
    s->vtable = &image_global<uint8_t>(kReaderVtable);
    if (s->handle >= 0) {
        close_file(s->handle);
        s->handle = -1;
        s->good = 0;
    }
}
D1_FAITHFUL(00c3eae0, reader_destroy);

D1_GAME_ABI void reader_delete(Stream* s) {
    reader_destroy(s);
    stream_free(s);
}
D1_FAITHFUL(00c3ea70, reader_delete);

D1_GAME_ABI int32_t reader_read(Stream* s, void* to, int32_t count) {
    if (s->handle < 0 || !count) return 0;
    const auto r = int32_t(read_file(s->handle, to, count));
    if (r < 1) s->good = 0;
    return r;
}
D1_FAITHFUL(00c3eb20, reader_read);

D1_GAME_ABI int32_t reader_peek(Stream* s, void* to, int32_t count) {
    const auto r = int32_t(read_file(s->handle, to, count));
    if (r < 1 || seek_file(s->handle, -r, kFromHere) < 0) s->good = 0;
    return r;
}
D1_FAITHFUL(00c3eb60, reader_peek);

D1_GAME_ABI int32_t reader_seek(Stream* s, int32_t offset, int32_t from) {
    const bool failed = seek_file(s->handle, offset, from) < 0;
    s->good = !failed;
    return failed;
}
D1_FAITHFUL(00c3ebc0, reader_seek);

}  // namespace d1::havok
