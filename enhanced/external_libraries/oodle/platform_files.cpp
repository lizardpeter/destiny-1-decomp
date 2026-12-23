// P0113: Oodle's files are the PC file device's (native/src/file_device.h). A file holds the device's id, a directory the
// device's listing (all of it, B0239), and the errors kept are the PC's own numbers (std::errc), an open's too (B0238).
#include "external_libraries/oodle/platform_files.h"

#include <string>
#include <system_error>

#include "file_device.h"

namespace d1::oodle {
namespace {
int32_t number(const std::error_code& ec) {
    const auto c = ec.default_error_condition();
    return c.category() == std::generic_category() ? c.value() : int32_t(std::errc::io_error);
}
// (the file queue has errors of its own, from 0x20000000)
bool ours(uint32_t error) { return error < 0x1000; }
uint32_t done(const std::error_code& ec) {
    if (!ec) return 1;
    last_error() = number(ec);
    return 0;
}
bool usable(const File* f) { return f && f->id != 0; }
void unknown(FileInfo* info) { info->flags = 0, info->size = -1, info->modified = 0; }
void tell(FileInfo* info, const file_device::Stat& s) {
    info->flags = (s.directory ? kDirectory : 0) | (s.read_only ? kReadOnly : 0);
    info->size = int64_t(s.size), info->modified = s.modified_ns / 1000000000 - (s.modified_ns % 1000000000 < 0);
}
struct Listing {
    uint32_t id;
};
std::error_code cut(uint32_t file, int64_t size) {
    file_device::sync(file);
    return file_device::resize(file, uint64_t(size));
}
}  // namespace

D1_GAME_ABI uint32_t file_error_kind_enhanced(void*, uint32_t error) {
    if (error == 0 || !ours(error)) return kNoError;
    switch (std::errc(error)) {
    case std::errc::operation_not_permitted:
    case std::errc::permission_denied:
    case std::errc::no_such_device:
    case std::errc::not_a_directory:
    case std::errc::is_a_directory:
    case std::errc::resource_unavailable_try_again: return kRefused;
    case std::errc::no_such_file_or_directory:
    case std::errc::no_such_device_or_address: return kNotFound;
    case std::errc::io_error: return kDeviceError;
    case std::errc::bad_address: return kBadMemory;
    default: return kOtherError;
    }
}
D1_ENHANCED(01274d20, file_error_kind_enhanced);
D1_GAME_ABI void file_error_text_enhanced(void*, uint32_t error, char* text, int32_t size) {
    copy_text(text, ours(error) ? std::generic_category().message(int(error)).c_str() : "Invalid error number!\n", size);
}
D1_ENHANCED(012756d0, file_error_text_enhanced);

D1_GAME_ABI File* file_open_enhanced(void*, const char* name, int32_t access, uint32_t flags, int64_t, int32_t* alignment) {
    *alignment = 1;
    std::error_code ec;
    pc_io::OpenOptions o;
    uint32_t id = 0;
    switch (access) {
    case kRead: id = file_device::open(name, o, ec); break;
    case kWriteNew:
        o.access = pc_io::Access::write, o.create = true;
        (flags & kMustNotExist ? o.exclusive : o.truncate) = true;
        id = file_device::open(name, o, ec);
        break;
    case kReadWrite:
        o.access = pc_io::Access::read_write;
        id = file_device::open(name, o, ec);
        if (ec == std::errc::no_such_file_or_directory) o.create = o.exclusive = true, id = file_device::open(name, o, ec);
        break;
    default: return nullptr;
    }
    if (!id) {
        done(ec);
        return nullptr;
    }
    auto* f = static_cast<File*>(allocate(sizeof(File)));
    f->error = 0, f->id = id;
    return f;
}
D1_ENHANCED(01274dd0, file_open_enhanced);
D1_GAME_ABI uint32_t file_close_enhanced(void*, File* f, const char*, int64_t size) {
    if (!f) return 1;
    if (size >= 0 && f->id != 0) done(cut(f->id, size));
    const bool closed = file_device::close(f->id);
    release_sized(f, sizeof(File));
    return closed;
}
D1_ENHANCED(01274e70, file_close_enhanced);
D1_GAME_ABI uint32_t file_resize_enhanced(void*, File* f, int64_t size) { return usable(f) ? done(cut(f->id, size)) : 0; }
D1_ENHANCED(01274ef0, file_resize_enhanced);
D1_GAME_ABI uint32_t file_info_enhanced(void*, File* f, FileInfo* info) {
    unknown(info);
    if (!usable(f)) return 0;
    std::error_code ec;
    const auto s = file_device::stat_file(f->id, ec);
    f->error = s ? 0 : number(ec);
    if (!s) return 0;
    tell(info, *s);
    return 1;
}
D1_ENHANCED(01274f40, file_info_enhanced);
D1_GAME_ABI uint32_t file_info_of_enhanced(void*, const char* name, FileInfo* info) {
    unknown(info);
    std::error_code ec;
    const auto s = file_device::stat(name, ec);
    if (!s) return done(ec);
    tell(info, *s);
    return 1;
}
D1_ENHANCED(01275020, file_info_of_enhanced);
D1_GAME_ABI uint32_t file_set_info_enhanced(void*, const char* name, uint32_t flags, int64_t modified) {
    if (flags != ~0u && !done(file_device::set_read_only(name, flags & kReadOnly))) return 0;
    return modified == -1 ? 1 : done(file_device::set_modified(name, modified));
}
D1_ENHANCED(01275100, file_set_info_enhanced);
D1_GAME_ABI uint32_t file_read_enhanced(void*, File* f, int64_t offset, int32_t count, void* to, int32_t* got) {
    if (!usable(f)) return 0;
    std::error_code ec;
    const uint64_t bytes = file_device::read_from(f->id, uint64_t(offset), to, uint64_t(int64_t(count)), ec);
    if (ec) f->error = number(ec);
    if (got) *got = int32_t(bytes);
    return f->error == 0;
}
D1_ENHANCED(012751a0, file_read_enhanced);
D1_GAME_ABI uint32_t file_write_enhanced(void*, File* f, int64_t offset, int32_t count, const void* from) {
    if (!usable(f)) return 0;
    std::error_code ec;
    const uint64_t bytes = file_device::write_to(f->id, uint64_t(offset), from, uint64_t(int64_t(count)), ec);
    if (ec) f->error = number(ec);
    return int32_t(bytes) == count && f->error == 0;
}
D1_ENHANCED(012751f0, file_write_enhanced);
D1_GAME_ABI uint32_t file_make_writable_enhanced(void*, const char* name) { return done(file_device::set_read_only(name, false)); }
D1_ENHANCED(01275250, file_make_writable_enhanced);
D1_GAME_ABI uint32_t file_delete_enhanced(void*, const char* name) {
    const std::error_code ec = file_device::unlink(name);
    return ec == std::errc::no_such_file_or_directory ? 1 : done(ec);
}
D1_ENHANCED(01275290, file_delete_enhanced);
D1_GAME_ABI uint32_t file_rename_enhanced(void*, const char* from, const char* to, int32_t replace) {
    std::error_code ec = file_device::rename(from, to);
    if (ec == std::errc::file_exists && replace) {
        file_device::unlink(to);
        ec = file_device::rename(from, to);
    }
    return done(ec);
}
D1_ENHANCED(012752d0, file_rename_enhanced);

D1_GAME_ABI void* directory_open_enhanced(void*, const char* name) {
    std::error_code ec;
    const uint32_t id = file_device::open_directory(name, ec);
    if (!id) {
        done(ec);
        return nullptr;
    }
    auto* l = static_cast<Listing*>(allocate(sizeof(Listing)));
    if (l) l->id = id;
    else file_device::close_directory(id);
    return l;
}
D1_ENHANCED(01275340, directory_open_enhanced);
D1_GAME_ABI void directory_close_enhanced(void*, void* directory) {
    if (!directory) return;
    file_device::close_directory(static_cast<Listing*>(directory)->id);
    release(directory);
}
D1_ENHANCED(01275490, directory_close_enhanced);
D1_GAME_ABI uint32_t directory_next_enhanced(void*, void* directory, const char* path, char* name, int32_t size, FileInfo* info) {
    file_device::Entry e;
    if (!directory || !file_device::next_entry(static_cast<Listing*>(directory)->id, e)) return 0;
    if (name) copy_text(name, e.name.c_str(), size);
    return info ? file_info_of_enhanced(nullptr, (path + e.name).c_str(), info) : 1;
}
D1_ENHANCED(012754a0, directory_next_enhanced);
D1_GAME_ABI uint32_t directory_make_enhanced(void*, const char* name) {
    const std::error_code ec = file_device::mkdir(name);
    return ec == std::errc::file_exists ? 1 : done(ec);
}
D1_ENHANCED(01275680, directory_make_enhanced);

}  // namespace d1::oodle
