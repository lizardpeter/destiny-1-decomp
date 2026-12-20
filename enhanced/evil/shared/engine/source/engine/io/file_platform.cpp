// P0077: the engine's platform file layer on the PC's own. Its calls are the PC file device's
// (native/src/file_device.h: host files behind a bounded worker queue): a file handle is the device's file id,
// an operation its operation id, an open mode the host's read / write / create / truncate, and the status the
// layer keeps in a request is the host's (0, a negated POSIX errno, kEndOfFile for a short read or
// kOperationFailed for an operation the device did not take) where the console kept FIOS's. The generic layer's read, write and delete (0007ee40, 0007f280, 0007f3e0) make up the
// bad-handle status themselves, so they are here too, with the host's; they and the platform functions call
// each other's PC versions directly. Reads go straight into the engine's read buffer, which the engine keeps
// until the completion (no staging copy). The error each status means to the engine (file_error) is the one
// the console's chain gave for the same host condition: errno -> FreeBSD kernel status -> FIOS status ->
// engine error (native/src/fios_native_core.h, fios_binary_contract.h, 00080820).
// The temporary storage is /temp0 in the data folder (formatting empties it).
#include "engine/io/file_platform.h"

#include <cerrno>
#include <cstdio>
#include <cstring>

#include "file_device.h"

namespace d1::engine {
namespace {
constexpr int32_t kEndOfFile = -0x10000;        // a read that moved fewer bytes than asked
constexpr int32_t kOperationFailed = -0x10001;  // the device did not take the operation (the console's FIOS
                                                // reported its generic failure, whatever the reason)
// PC open mode bits (the engine keeps them in its 32-bit mode slot)
constexpr uint32_t kRead = 1, kWrite = 2, kCreate = 4, kTruncate = 8;

int32_t host_status(const std::error_code& ec) {
    if (!ec) return 0;
    const auto c = ec.default_error_condition();
    return c.category() == std::generic_category() && c.value() > 0 ? -c.value() : -EIO;
}
int32_t errc(std::errc e) { return -int32_t(e); }
FileRequest* request_at(uint64_t i) { return game_function<D1_GAME_ABI FileRequest*(uint64_t)>(0x0007c280)(i); }
void set(int32_t* flag, int32_t v) { __atomic_exchange_n(flag, v, __ATOMIC_SEQ_CST); }
void finish(uint64_t request, bool ok, uint32_t result, uint32_t error) {
    game_function<D1_GAME_ABI void(uint64_t, int32_t, uint64_t, int32_t, int32_t, uint32_t)>(0x0007e090)(
        request & 0xffff, 2, ok, 0, int32_t(result), error);
}
bool handle_valid(uint32_t h) { return game_function<D1_GAME_ABI bool(int32_t)>(0x00080950)(int32_t(h)); }
void prepare(uint64_t request, FileOperation* op, uint32_t count, uint32_t offset, uint32_t high) {
    game_function<D1_GAME_ABI void(uint16_t, FileOperation*, uint32_t, uint32_t, uint32_t)>(0x00080970)(
        uint16_t(request), op, count, offset, high);
}
}  // namespace

D1_GAME_ABI uint64_t file_operation_done_enhanced(uint16_t request, uint32_t operation, uint8_t event, int32_t status);

namespace {
// The device's completion of an operation, on its callback thread: the engine's completion with the host status.
pc_io::Queue::Callback completion(uint16_t request, uint64_t asked, bool read) {
    return [request, asked, read](uint32_t operation, pc_io::Result r) {
        file_device::enter_engine_thread("FileDeviceCallback");
        int32_t status = host_status(r.error);
        if (!status && read && r.bytes < asked) status = kEndOfFile;
        file_operation_done_enhanced(request, operation, 1, status);
    };
}
}  // namespace

D1_GAME_ABI uint64_t file_operation_done_enhanced(uint16_t request, uint32_t operation, uint8_t event, int32_t status) {
    if (event == 1) {
        --image_global<int32_t>(kFileOperationsInFlight);
        FileRequest* r = request_at(request);
        r->status = status;
        r->actual = int32_t(file_device::operation_bytes(operation));
        file_device::retire(operation);
        set(&r->busy, 0);
        game_function<D1_GAME_ABI void()>(0x00082a70)();
    }
    return 0;
}
D1_ENHANCED(000802e0, file_operation_done_enhanced);

// The device is made at startup (main.cpp, before game code); nothing to set up here.
D1_GAME_ABI bool file_platform_init_enhanced() { return true; }
D1_ENHANCED(000803a0, file_platform_init_enhanced);
D1_GAME_ABI bool file_platform_shutdown_enhanced() {
    file_device::drain();
    return true;
}
D1_ENHANCED(000804c0, file_platform_shutdown_enhanced);

// The engine's flags: 4 read, 8 write (both: read and write), 1 create, 2 (without 1) create and truncate;
// creating writes. As the console's: FIOS's access with neither read nor write opened for reading.
D1_GAME_ABI void file_open_mode_enhanced(uint32_t flags, uint64_t, uint32_t* mode, uint32_t* a, uint32_t* b,
                                         uint32_t* c) {
    uint32_t access = (flags & 0xc) == 0xc ? 3 : (flags & 8) ? 2 : (flags >> 2) & 1;  // 1 read, 2 write
    const bool create = flags & 3, truncate = !(flags & 1) && (flags & 2);
    if (create) access |= 2;
    if (mode) *mode = (access & 1 || !access ? kRead : 0) | (access & 2 ? kWrite : 0) | (create ? kCreate : 0) |
                      (truncate ? kTruncate : 0);
    if (a) *a = 0;
    if (b) *b = 0;
    if (c) *c = 0;
}
D1_ENHANCED(000804e0, file_open_mode_enhanced);

D1_GAME_ABI bool file_read_short_enhanced(const FileRequest* r, int32_t status) {
    if (status == kEndOfFile) return true;
    if (r->read_end < uint32_t(r->base) + r->size) return false;
    return r->done < r->size;
}
D1_ENHANCED(00080570, file_read_short_enhanced);

D1_GAME_ABI uint32_t file_open_enhanced(const char* name, uint16_t mode, uint64_t, uint64_t, uint64_t, int32_t* status) {
    pc_io::OpenOptions o;
    o.access = (mode & kRead) && (mode & kWrite) ? pc_io::Access::read_write
               : (mode & kWrite)                 ? pc_io::Access::write
                                                 : pc_io::Access::read;
    o.create = mode & kCreate;
    o.truncate = mode & kTruncate;
    o.permissions = 0777;
    std::error_code ec;
    const uint32_t file = file_device::open(name, o, ec);
    *status = file ? 0 : host_status(ec ? ec : pc_io::error(std::errc::io_error));
    return file;
}
D1_ENHANCED(000805a0, file_open_enhanced);

D1_GAME_ABI bool file_close_enhanced(uint32_t handle, int32_t* status) {
    *status = file_device::close(handle) ? 0 : errc(std::errc::bad_file_descriptor);
    return *status == 0;
}
D1_ENHANCED(00080610, file_close_enhanced);

D1_GAME_ABI bool file_delete_enhanced(const char* name, int32_t* status) {
    *status = host_status(file_device::remove(name, false));
    return *status == 0;
}
D1_ENHANCED(00080640, file_delete_enhanced);

D1_GAME_ABI bool file_read_enhanced(int32_t, FileOperation* op, uint32_t handle, void* dst, uint64_t count,
                                    int32_t* status) {
    const FileRequest* r = request_at(op->request);
    std::error_code ec;
    const uint32_t operation =
        file_device::read_at(handle, r->read_offset, dst, count, completion(op->request, count, true), ec);
    *status = operation ? 0 : kOperationFailed;
    return operation != 0;
}
D1_ENHANCED(00080670, file_read_enhanced);

D1_GAME_ABI bool file_write_enhanced(FileRequest* r, int32_t* status) {
    const FileOperation& op = r->operation;
    std::error_code ec;
    const uint32_t operation = file_device::write_at(op.handle, uint64_t(op.offset), op.buffer, op.count,
                                                     completion(op.request, op.count, false), ec);
    *status = operation ? 0 : kOperationFailed;
    return operation != 0;
}
D1_ENHANCED(00080740, file_write_enhanced);

D1_GAME_ABI bool directory_delete_enhanced(const char* name, int32_t* status) {
    *status = host_status(file_device::remove(name, true));
    return *status == 0;
}
D1_ENHANCED(000807f0, directory_delete_enhanced);

D1_GAME_ABI uint32_t file_error_enhanced(uint32_t status) {
    const int32_t s = int32_t(status);
    if (s == 0) return 2;
    if (s == kEndOfFile) return 0xd;
    if (s == kOperationFailed) return 0xb;
    using E = std::errc;
    const auto is = [&](std::initializer_list<E> l) {
        for (E e : l)
            if (s == errc(e)) return true;
        return false;
    };
    if (is({E::operation_not_permitted, E::permission_denied, E::directory_not_empty})) return 0xc;
    if (is({E::no_such_file_or_directory, E::invalid_argument, E::operation_not_supported, E::filename_too_long}))
        return 7;
    if (is({E::bad_file_descriptor})) return 0x11;
    if (is({E::device_or_resource_busy})) return 10;
    if (is({E::no_such_device, E::read_only_file_system})) return 9;
    if (is({E::not_a_directory, E::is_a_directory})) return 8;
    if (is({E::too_many_files_open})) return 0x12;
    if (is({E::file_too_large})) return 0xe;
    if (is({E::result_out_of_range})) return 0xd;
    return game_function<D1_GAME_ABI uint32_t(uint32_t)>(0x0007ba40)(status);  // the code, wrapped
}
D1_ENHANCED(00080820, file_error_enhanced);

D1_GAME_ABI int64_t file_size_enhanced(uint32_t handle, int32_t* status) {
    std::error_code ec;
    const int64_t size = file_device::size(handle, ec);
    *status = host_status(ec);
    return size;
}
D1_ENHANCED(000809f0, file_size_enhanced);

D1_GAME_ABI void file_request_read_enhanced(uint64_t request) {
    FileRequest* r = file_request(request);
    FileObject* file = file_object(r);
    if (r->buffer == 0xffff)
        r->buffer = game_function<D1_GAME_ABI uint16_t(void*, int32_t, void*)>(0x00077010)(
            &image_global<uint8_t>(kFileBufferPool), 1, &image_global<uint8_t>(0x01a23bd0));
    FileBuffer* b = file_buffer(r->buffer);
    int32_t status = 0;
    if (!handle_valid(file->handle)) {
        set(&r->busy, 0);
        status = errc(std::errc::bad_file_descriptor);
    } else {
        if (b->handle == int32_t(file->handle)) {
            const uint32_t start = r->done + uint32_t(r->base), end = uint32_t(r->base) + r->size;
            const uint32_t bstart = b->offset, bend = uint32_t(b->count) + bstart;
            bool whole = false, copy = false;
            uint32_t off = 0, n = 0;
            if (end < bstart || bend < end || bend <= start || start < bstart) {
                if (bstart <= start && start < bend) off = start - bstart, n = uint32_t(b->count) - off, copy = true;
            } else {
                whole = true, copy = true, n = end - start, off = start - bstart;
            }
            if (copy) {
                uint8_t* src = b->data + off;
                if (src && n) {
                    std::memcpy(r->destination + r->done, src, n);
                    r->done += n;
                }
                if (whole) {
                    set(&r->busy, 0);
                    finish(request, true, 2, 2);
                    return;
                }
            }
        }
        b->handle = game_function<D1_GAME_ABI int32_t()>(0x00001df0)();
        b->count = 0;
        b->offset = 0;
        const uint32_t end = r->size + uint32_t(r->base), start = uint32_t(r->base) + r->done;
        const int32_t v = game_function<D1_GAME_ABI int32_t(uint32_t)>(0x00084130)(uint32_t(r->file));
        int32_t other = 0;
        if (!game_function<D1_GAME_ABI bool(int32_t, FileObject*, int32_t*)>(0x00001f70)(v, file, &other)) {
            set(&r->busy, 0);
            r->status = other;
        } else {
            const uint32_t block = image_global<uint32_t>(kFileBlockSize);
            uint32_t last = end - 1 + block;
            last -= last % block;
            const uint32_t first = start - start % block;
            r->read_offset = first;
            if (end <= file->size && file->size < last) last = file->size;
            const uint32_t stop = last - first < 0x10001 ? last : first + 0x10000;
            r->read_end = stop;
            set(&r->busy, 1);
            r->status = 0;
            prepare(request, &r->operation, stop - first, r->read_offset, 0);
            if (file_read_enhanced(2, &r->operation, file->handle, b->data, stop - first, &status)) {
                ++image_global<int32_t>(kFileOperationsInFlight);
                set(&file->busy, 1);
                return;
            }
            set(&r->busy, 0);
            r->status = status;
        }
    }
    finish(request, false, 2, file_error_enhanced(uint32_t(status)));
}
D1_ENHANCED(0007ee40, file_request_read_enhanced);

D1_GAME_ABI void file_request_write_enhanced(uint32_t request) {
    FileRequest* r = file_request(request);
    FileObject* file = file_object(r);
    int32_t status = 0;
    if (!handle_valid(file->handle)) {
        status = errc(std::errc::bad_file_descriptor);
    } else {
        prepare(request, &r->operation, r->size, uint32_t(r->base), r->base == -1 ? 0xffffffffu : 0);
        if (file_write_enhanced(r, &status)) {
            set(&file->busy, 1);
            ++image_global<int32_t>(kFileOperationsInFlight);
            return;
        }
    }
    finish(request, false, 2, file_error_enhanced(uint32_t(status)));
}
D1_ENHANCED(0007f280, file_request_write_enhanced);

D1_GAME_ABI void file_request_delete_enhanced(uint32_t request) {
    uint8_t lock[8];
    game_function<D1_GAME_ABI void(void*, int32_t)>(0x000f2e30)(lock, image_global<int32_t>(kFileDeviceLock));
    FileRequest* r = file_request(request);
    const uint32_t tag = uint32_t(r->file);
    FileObject* file = file_object(r);
    int32_t status = 0;
    bool ok = false;
    uint32_t result = 2;
    if (file->state == 0xf) {
        ok = true;
    } else if (file->state == 4) {
        game_function<D1_GAME_ABI void(void*, uint32_t)>(0x0007cbf0)(&image_global<uint8_t>(0x01a23a10), file->handle);
        if (file_close_enhanced(file->handle, &status)) {
            file->state = 5;
            char path[0x100];
            path[0] = 0;
            game_function<D1_GAME_ABI void(uint32_t, char*)>(0x000830c0)(tag, path);
            result = file_delete_enhanced(path, &status) ? 1 : 2;
        }
    } else {
        status = errc(std::errc::bad_file_descriptor);
    }
    finish(request, ok, result, file_error_enhanced(uint32_t(status)));
    game_function<D1_GAME_ABI void(void*)>(0x000f2e70)(lock);
}
D1_ENHANCED(0007f3e0, file_request_delete_enhanced);

// Temporary storage: /temp0 in the data folder, kept (mode 0) if a test file can be written and deleted there
// and more than 20 MiB are free, else emptied (mode 1, the console's format); with skip_check, emptied at
// once. A failure goes to the engine's log hook, or its own log and deliberate crash, as on the console.
D1_GAME_ABI uint64_t temp_storage_mount_enhanced(bool skip_check) {
    char* point = &image_global<char>(kTempMountPoint);
    bool& mounted = image_global<bool>(kTempMounted);
    mounted = false;
    const auto mount = [&](bool format) {
        const int32_t r = host_status(file_device::make_directory("/temp0", format));
        if (!r) std::strcpy(point, "/temp0");
        return r;
    };
    int32_t r;
    if (skip_check) {
        r = mount(true);
        if (r == 0) { mounted = true; return 0; }
    } else {
        r = mount(false);
        if (r == 0) {
            mounted = true;
            char path[0x100];
            std::snprintf(path, sizeof path, "%s/test.dat", point);
            pc_io::OpenOptions o;
            o.access = pc_io::Access::write;
            o.create = o.truncate = true;
            o.permissions = 0777;  // (as every engine open: FIOS's default mode)
            std::error_code ec;
            bool written = false;
            if (const uint32_t f = file_device::open(path, o, ec)) {
                written = file_device::write(f, "testing", 7, ec) > 0 && !ec;
                file_device::close(f);
            }
            if (written && !file_device::remove(path, false) && file_device::free_kib() > 0x5000) return 0;
            mounted = false;
        }
        r = mount(true);
        if (r == 0) { mounted = true; return 0; }
    }
    const char* fmt = &image_global<const char>(0x01610051);  // "sceAppContentTemporaryDataMount %d"
    if (auto hook = image_global<D1_GAME_ABI void (*)(int32_t, const char*, ...)>(kFileLogHook)) {
        hook(0, fmt, r);
    } else {
        game_function<D1_GAME_ABI void(const char*, ...)>(0x0005c750)(fmt, r);
        *reinterpret_cast<volatile int32_t*>(1) = 0x2a;  // the engine's deliberate crash
    }
    return 0;
}
D1_ENHANCED(0008a1a0, temp_storage_mount_enhanced);

}  // namespace d1::engine
