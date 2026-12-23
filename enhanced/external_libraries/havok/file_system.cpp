// P0111: Havok's files on the PC file device (native/src/file_device.h): a stream holds the device's file, a listing the
// device's directory, and nothing knows FIOS's modes, records or status codes. What Havok sees is what it saw: null for a
// file or directory that cannot be opened, 1 for failure, a short count at the end of a file, 0 past it, a negative number
// (now the host's errno) for a transfer that failed, a 64-bit position. The base library's file system is the only user, and
// the game never asks it for a file: this is here so that FIOS is gone, not because a file goes through it.
#include "external_libraries/havok/platform.h"

#include <cerrno>
#include <string>

#include "file_device.h"

namespace d1::havok {
namespace {
int32_t failure(const std::error_code& ec) {
    const auto c = ec.default_error_condition();
    return c.category() == std::generic_category() && c.value() > 0 ? -c.value() : -EIO;
}
Stream* stream_make(uint64_t vtable, const char* path, const pc_io::OpenOptions& options) {
    std::error_code ec;
    const uint32_t file = file_device::open(path, options, ec);
    if (!file) return nullptr;
    auto* s = static_cast<Stream*>(heap_take(sizeof(Stream)));
    s->vtable = &image_global<uint8_t>(vtable);
    s->size = 0xffff;
    s->references = 1;
    s->handle = int32_t(file);
    s->good = 1;
    return s;
}
void stream_free(Stream* s) { heap_give(s, s->size == 0xffff ? 0x18 : s->size); }
void stream_close(Stream* s) {
    file_device::close(uint32_t(s->handle));
    s->handle = -1;
}
int32_t read(Stream* s, void* to, int32_t count) {
    std::error_code ec = count < 0 ? pc_io::error(std::errc::invalid_argument) : std::error_code();
    const uint64_t n = ec ? 0 : file_device::read(uint32_t(s->handle), to, uint64_t(count), ec);
    return ec ? failure(ec) : int32_t(n);
}
int64_t seek(Stream* s, int32_t offset, int32_t from) {
    std::error_code ec;
    return file_device::seek(uint32_t(s->handle), offset, from, ec);
}
bool entry_from(Entry* out, void* fs, const char* path) {
    std::error_code ec;
    const auto s = file_device::stat(path, ec);
    if (!s) return false;
    constexpr int64_t kSecond = 1000000000;  // (whole seconds, as the console's)
    const int64_t part = s->modified_ns % kSecond;
    entry_set(out, fs, path, s->directory ? 2 : 1, s->modified_ns - (part < 0 ? part + kSecond : part), s->size);
    return true;
}
}  // namespace

D1_GAME_ABI Stream* reader_open_enhanced(const char* path) { return stream_make(kReaderVtable, path, {}); }
D1_ENHANCED(00c3e990, reader_open_enhanced);

// A new file, or an old one written over from its start (kTruncate: emptied first). It makes the writer itself: 00c3e6b0,
// which took FIOS's mode and had no other caller, is no longer reached.
D1_GAME_ABI Stream* file_system_open_writer_enhanced(void* fs, const char* path, uint32_t flags) {
    pc_io::OpenOptions o;
    o.access = pc_io::Access::write;
    o.create = true;
    o.truncate = flags & kTruncate;
    o.permissions = 0777;  // (as every file of the game's: file_platform.cpp)
    return game_function<D1_GAME_ABI Stream*(void*, Stream*, uint32_t)>(0x00c3a400)(fs, stream_make(kWriterVtable, path, o), flags);
}
D1_ENHANCED(00c37590, file_system_open_writer_enhanced);

D1_GAME_ABI int32_t file_system_remove_enhanced(void*, const char* path) { return bool(file_device::unlink(path)); }
D1_ENHANCED(00c375d0, file_system_remove_enhanced);

// The console's was under way when it returned, and that was a failure to it (1); only a path nothing can be made at gave 0.
// The answers are kept, the directory is there on return.
D1_GAME_ABI int32_t file_system_make_directory_enhanced(void*, const char* path) {
    std::error_code ec;
    if (!file_device::resolve(path, true, ec)) return 0;
    file_device::mkdir(path);
    return 1;
}
D1_ENHANCED(00c375f0, file_system_make_directory_enhanced);

D1_GAME_ABI int32_t file_system_stat_enhanced(void* fs, const char* path, Entry* out) { return !entry_from(out, fs, path); }
D1_ENHANCED(00c37610, file_system_stat_enhanced);

D1_GAME_ABI Listing* file_system_list_enhanced(void* fs, const char* path, const char* ending) {
    if (!*path) path = ".";
    std::error_code ec;
    const uint32_t directory = file_device::open_directory(path, ec);
    if (!directory) return nullptr;
    auto* l = static_cast<Listing*>(heap_take(sizeof(Listing)));
    l->vtable = &image_global<uint8_t>(kListingVtable);
    l->size = 0xffff;
    l->references = 1;
    l->open = 1;
    l->file_system = fs;
    string_set(&l->directory, path);
    string_set(&l->ending, ending);
    l->handle = directory;
    l->buffer = nullptr;  // (FIOS's; the device needs none)
    return l;
}
D1_ENHANCED(00c37690, file_system_list_enhanced);

D1_GAME_ABI void listing_destroy_enhanced(Listing* l) {
    l->vtable = &image_global<uint8_t>(kListingVtable);
    if (l->handle) file_device::close_directory(l->handle);
    l->handle = 0;
    string_clear(&l->ending);
    string_clear(&l->directory);
}
D1_ENHANCED(00c379c0, listing_destroy_enhanced);

D1_GAME_ABI void listing_delete_enhanced(Listing* l) {
    listing_destroy_enhanced(l);
    heap_give(l, l->size == 0xffff ? 0x38 : l->size);
}
D1_ENHANCED(00c37790, listing_delete_enhanced);

D1_GAME_ABI bool listing_next_enhanced(Listing* l, Entry* out) {
    file_device::Entry e;
    while (l->handle) {
        if (!file_device::next_entry(l->handle, e)) {
            file_device::close_directory(l->handle);
            l->handle = 0;
            break;
        }
        if (!name_listed(e.name.c_str(), l->ending)) continue;
        PathText text;
        const bool found = entry_from(out, l->file_system, path_join(&text, &l->directory, e.name.c_str()));
        path_free(&text);
        if (found) return true;
    }
    return false;
}
D1_ENHANCED(00c37830, listing_next_enhanced);

D1_GAME_ABI void writer_destroy_enhanced(Stream* s) {
    s->vtable = &image_global<uint8_t>(kWriterVtable);
    if (s->handle >= 0 && s->good) stream_close(s);
}
D1_ENHANCED(00c3e800, writer_destroy_enhanced);

D1_GAME_ABI void writer_delete_enhanced(Stream* s) {
    writer_destroy_enhanced(s);
    stream_free(s);
}
D1_ENHANCED(00c3e790, writer_delete_enhanced);

D1_GAME_ABI int32_t writer_write_enhanced(Stream* s, const void* data, int32_t count) {
    if (s->handle < 0) return 0;
    std::error_code ec = count < 0 ? pc_io::error(std::errc::invalid_argument) : std::error_code();
    const uint64_t n = ec ? 0 : file_device::write(uint32_t(s->handle), data, uint64_t(count), ec);
    if (!ec && n) return int32_t(n);
    if (ec == std::errc::read_only_file_system) warn_read_only();
    if (s->good) stream_close(s);
    return ec ? failure(ec) : 0;
}
D1_ENHANCED(00c3e840, writer_write_enhanced);

D1_GAME_ABI void writer_flush_enhanced(Stream* s) {
    if (s->handle >= 0) file_device::sync(uint32_t(s->handle));
}
D1_ENHANCED(00c3e930, writer_flush_enhanced);

D1_GAME_ABI int32_t writer_seek_enhanced(Stream* s, int32_t offset, int32_t from) { return seek(s, offset, from) == -1; }
D1_ENHANCED(00c3e960, writer_seek_enhanced);

D1_GAME_ABI int64_t stream_tell_enhanced(Stream* s) { return seek(s, 0, kFromHere); }
D1_ENHANCED(00c3e980, stream_tell_enhanced);

D1_GAME_ABI void reader_destroy_enhanced(Stream* s) {
    s->vtable = &image_global<uint8_t>(kReaderVtable);
    if (s->handle < 0) return;
    stream_close(s);
    s->good = 0;
}
D1_ENHANCED(00c3eae0, reader_destroy_enhanced);

D1_GAME_ABI void reader_delete_enhanced(Stream* s) {
    reader_destroy_enhanced(s);
    stream_free(s);
}
D1_ENHANCED(00c3ea70, reader_delete_enhanced);

D1_GAME_ABI int32_t reader_read_enhanced(Stream* s, void* to, int32_t count) {
    if (s->handle < 0 || !count) return 0;
    const int32_t r = read(s, to, count);
    if (r < 1) s->good = 0;
    return r;
}
D1_ENHANCED(00c3eb20, reader_read_enhanced);

D1_GAME_ABI int32_t reader_peek_enhanced(Stream* s, void* to, int32_t count) {
    const int32_t r = read(s, to, count);
    if (r < 1 || seek(s, -r, kFromHere) < 0) s->good = 0;
    return r;
}
D1_ENHANCED(00c3eb60, reader_peek_enhanced);

D1_GAME_ABI int32_t reader_seek_enhanced(Stream* s, int32_t offset, int32_t from) {
    const bool failed = seek(s, offset, from) < 0;
    s->good = !failed;
    return failed;
}
D1_ENHANCED(00c3ebc0, reader_seek_enhanced);

}  // namespace d1::havok
