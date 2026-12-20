// The engine's platform file layer (include/engine/io/file_platform.h) as the console build has it: FIOS
// calls through the executable's import stubs, FIOS file handles, operations and status codes; and the
// temporary-storage mount (sceAppContent). The file path is a proposal (docs/source-tree.md); the names are
// made up (records/names.tsv).
#include "engine/io/file_platform.h"

#include <cstring>

namespace d1::engine {
namespace {
template <class F>
F* stub(uint64_t va) { return game_function<F>(va); }
constexpr uint64_t kOpGetActualCount = 0x012aacc0, kOpDelete = 0x012aacd0, kInitialize = 0x012aace0,
                   kTerminate = 0x012aacf0, kOpenSync = 0x012aad00, kCloseSync = 0x012aad10,
                   kDeleteSync = 0x012aad20, kPread = 0x012aad30, kPwrite = 0x012aad40,
                   kDirectoryDeleteSync = 0x012aad50, kGetSize = 0x012aad60, kWriteSync = 0x012aae70,
                   kTempUnmount = 0x012aae50, kTempMount2 = 0x012aae60, kTempFreeKb = 0x012aae80;

// FIOS's operation attributes (0x30 bytes) and open parameters (0x18).
struct FiosOperationAttributes {
    uint64_t unknown_00;
    uint64_t callback;
    uint64_t context;
    uint8_t unknown_18[0x18];
};
static_assert(sizeof(FiosOperationAttributes) == 0x30);
struct FiosOpenParameters {
    uint32_t flags;
    uint8_t unknown_04[0x14];
};
static_assert(sizeof(FiosOpenParameters) == 0x18);

// The completion, as FIOS calls it (the attributes carry its address in the image).
uint64_t completion() { return reinterpret_cast<uint64_t>(&image_global<uint8_t>(0x000802e0)); }
// 0005a960 / 0005a970: the device's scoped lock (empty in this build).
void scope_enter(void* g) { game_function<D1_GAME_ABI void(void*)>(0x0005a960)(g); }
void scope_leave(void* g) { game_function<D1_GAME_ABI void(void*)>(0x0005a970)(g); }
FileRequest* request_at(uint64_t i) { return game_function<D1_GAME_ABI FileRequest*(uint64_t)>(0x0007c280)(i); }
void clear(int32_t* flag) { __atomic_exchange_n(flag, 0, __ATOMIC_SEQ_CST); }
}  // namespace

D1_GAME_ABI uint64_t file_operation_done(uint16_t request, uint32_t operation, uint8_t event, int32_t status) {
    uint8_t scope[8];
    scope_enter(scope);
    if (event == 1) {  // the operation has finished
        --image_global<int32_t>(kFileOperationsInFlight);
        FileRequest* r = request_at(request);
        r->status = status;
        r->actual = int32_t(stub<D1_GAME_ABI int64_t(uint32_t)>(kOpGetActualCount)(operation));
        stub<D1_GAME_ABI void(uint32_t)>(kOpDelete)(operation);
        clear(&r->busy);
        game_function<D1_GAME_ABI void()>(0x00082a70)();
    }
    scope_leave(scope);
    return 0;
}
D1_FAITHFUL(000802e0, file_operation_done);

D1_GAME_ABI bool file_platform_init() {
    uint8_t p[0x98];
    std::memcpy(p, &image_global<uint8_t>(0x015b4dd0), sizeof p);  // FIOS's default parameters
    const auto at = [&](size_t off, auto v) { std::memcpy(p + off, &v, sizeof v); };
    at(0x00, uint32_t(0x1000130));  // the structure's version and size
    at(0x0c, uint32_t(1));
    at(0x18, uint8_t(1));
    at(0x30, reinterpret_cast<uint64_t>(&image_global<uint8_t>(0x01a23be0))), at(0x38, uint64_t(0x40000));
    at(0x40, reinterpret_cast<uint64_t>(&image_global<uint8_t>(0x01aa3be0))), at(0x48, uint64_t(0x20000));
    at(0x50, reinterpret_cast<uint64_t>(&image_global<uint8_t>(0x01ac3be0))), at(0x58, uint64_t(0x1000));
    at(0x60, reinterpret_cast<uint64_t>(&image_global<uint8_t>(0x01a63be0))), at(0x68, uint64_t(0x40000));
    at(0x70, image_global<uint64_t>(0x01a1f198));  // two libc functions, from the executable's import slots
    at(0x78, image_global<uint64_t>(0x01a1f190));
    at(0x90, uint32_t(0x20));
    at(0x94, uint32_t(0x20));
    return stub<D1_GAME_ABI int32_t(void*)>(kInitialize)(p) == 0;
}
D1_FAITHFUL(000803a0, file_platform_init);

D1_GAME_ABI bool file_platform_shutdown() {
    stub<D1_GAME_ABI int32_t()>(kTerminate)();
    return true;
}
D1_FAITHFUL(000804c0, file_platform_shutdown);

D1_GAME_ABI void file_open_mode(uint32_t flags, uint64_t, uint32_t* mode, uint32_t* a, uint32_t* b, uint32_t* c) {
    uint32_t v = (flags & 0xc) == 0xc ? 3 : (flags & 8) ? 2 : (flags >> 2) & 1;  // read 1, write 2
    if (flags & 1) v |= 8;                                                     // create
    else if (flags & 2) v |= 0x18;                                             // create, truncate
    if (mode) *mode = v | ((v >> 2) & 2);                                      // creating writes
    if (a) *a = 0;
    if (b) *b = 0;
    if (c) *c = 0;
}
D1_FAITHFUL(000804e0, file_open_mode);

D1_GAME_ABI bool file_read_short(const FileRequest* r, int32_t status) {
    if (uint32_t(status) == 0x80820010u) return true;  // FIOS: end of file
    if (r->read_end < uint32_t(r->base) + r->size) return false;
    return r->done < r->size;
}
D1_FAITHFUL(00080570, file_read_short);

D1_GAME_ABI uint32_t file_open(const char* name, uint16_t mode, uint64_t, uint64_t, uint64_t, int32_t* status) {
    uint32_t handle = 0;
    FiosOpenParameters p{};
    p.flags = mode;
    *status = stub<D1_GAME_ABI int32_t(void*, uint32_t*, const char*, void*)>(kOpenSync)(nullptr, &handle, name, &p);
    return handle;
}
D1_FAITHFUL(000805a0, file_open);

D1_GAME_ABI bool file_close(uint32_t handle, int32_t* status) {
    *status = stub<D1_GAME_ABI int32_t(void*, uint32_t)>(kCloseSync)(nullptr, handle);
    return *status == 0;
}
D1_FAITHFUL(00080610, file_close);

D1_GAME_ABI bool file_delete(const char* name, int32_t* status) {
    *status = stub<D1_GAME_ABI int32_t(void*, const char*)>(kDeleteSync)(nullptr, name);
    return *status == 0;
}
D1_FAITHFUL(00080640, file_delete);

D1_GAME_ABI bool file_read(int32_t, FileOperation* op, uint32_t handle, void* dst, uint64_t count, int32_t* status) {
    const FileRequest* r = request_at(op->request);
    alignas(32) FiosOperationAttributes attr{};
    attr.callback = completion();
    attr.context = op->request;
    const uint32_t operation = stub<D1_GAME_ABI uint32_t(void*, uint32_t, void*, uint64_t, int64_t)>(kPread)(
        &attr, handle, dst, count, int64_t(r->read_offset));
    *status = operation ? 0 : int32_t(0x80820001u);  // FIOS: failure
    return operation != 0;
}
D1_FAITHFUL(00080670, file_read);

D1_GAME_ABI bool file_write(FileRequest* r, int32_t* status) {
    alignas(32) FiosOperationAttributes attr{};
    attr.callback = completion();
    attr.context = r->operation.request;
    const uint32_t operation = stub<D1_GAME_ABI uint32_t(void*, uint32_t, const void*, uint64_t, int64_t)>(kPwrite)(
        &attr, r->operation.handle, r->operation.buffer, r->operation.count, r->operation.offset);
    *status = operation ? 0 : int32_t(0x80820001u);
    return operation != 0;
}
D1_FAITHFUL(00080740, file_write);

D1_GAME_ABI bool directory_delete(const char* name, int32_t* status) {
    *status = stub<D1_GAME_ABI int32_t(void*, const char*)>(kDirectoryDeleteSync)(nullptr, name);
    return *status == 0;
}
D1_FAITHFUL(000807f0, directory_delete);

D1_GAME_ABI uint32_t file_error(uint32_t status) {
    switch (status) {
    case 0: return 2;
    case 1: return 1;
    case 0x80020002: return 7;   // (the kernel's codes: no such file,
    case 0x80020018: return 0x12;  // too many open files)
    case 0x80820001: case 0x80820002: case 0x80820003: case 0x80820004: return 0xb;
    case 0x80820005: return 7;
    case 0x80820006: case 0x80820007: case 0x80820008: case 0x80820009: case 0x8082000a: case 0x8082000d:
    case 0x80820021: return 0xe;
    case 0x8082000b: case 0x8082000c: return 0x11;
    case 0x8082000e: case 0x8082000f: case 0x80820018: return 8;
    case 0x80820010: return 0xd;
    case 0x80820012: return 3;
    case 0x80820013: return 0xc;
    case 0x80820015: case 0x80820016: case 0x80820017: return 9;
    case 0x8082001e: return 10;
    }
    return game_function<D1_GAME_ABI uint32_t(uint32_t)>(0x0007ba40)(status);  // the code, wrapped
}
D1_FAITHFUL(00080820, file_error);

D1_GAME_ABI bool file_handle_valid(int32_t handle) { return handle != 0; }
D1_FAITHFUL(00080950, file_handle_valid);

D1_GAME_ABI void file_device_wait() {
    game_function<D1_GAME_ABI void(uint32_t)>(0x000f57e0)(image_global<uint32_t>(kFileDeviceEvent));
}
D1_FAITHFUL(00080960, file_device_wait);

D1_GAME_ABI void file_operation_prepare(uint16_t request, FileOperation* op, uint32_t count, uint32_t offset,
                                        uint32_t offset_high) {
    FileRequest* r = request_at(request);
    const auto* file = reinterpret_cast<const FileObject*>(
        game_function<D1_GAME_ABI const uint8_t*(uint32_t)>(0x0007d7a0)(uint32_t(r->file)));
    op->buffer = r->destination;
    op->handle = file->handle;
    op->offset = int64_t(uint64_t(offset_high) << 32 | offset);
    op->count = count;
    op->request = request;
    r->status = 0;
    r->actual = -1;
}
D1_FAITHFUL(00080970, file_operation_prepare);

D1_GAME_ABI int64_t file_size(uint32_t handle, int32_t* status) {
    const int64_t size = stub<D1_GAME_ABI int64_t(uint32_t)>(kGetSize)(handle);
    *status = size == -1 ? int32_t(0x8082000bu) : 0;  // FIOS: bad handle
    return size;
}
D1_FAITHFUL(000809f0, file_size);

D1_GAME_ABI void file_operation_result(const FileRequest* r, int32_t* count, int32_t* status) {
    *count = r->actual;
    *status = r->status;
}
D1_FAITHFUL(00080a20, file_operation_result);

D1_GAME_ABI bool file_operation_ok(int32_t count, int32_t status) { return status == 0 && count != -1; }
D1_FAITHFUL(00080a30, file_operation_ok);

// 0008a1a0. Temporary storage: unmounted if mounted, then mounted keeping its contents (mode 0) if a test
// file can be written and deleted there and more than 20 MiB are free, else formatted (mode 1); with
// skip_check, formatted at once. A mount that fails goes to the engine's log hook, or without one to its own
// log and a deliberate crash.
D1_GAME_ABI uint64_t temp_storage_mount(bool skip_check) {
    char* point = &image_global<char>(kTempMountPoint);
    bool& mounted = image_global<bool>(kTempMounted);
    if (mounted) {
        stub<D1_GAME_ABI int32_t(const char*)>(kTempUnmount)(point);
        mounted = false;
    }
    const auto mount = [&](uint32_t mode) { return stub<D1_GAME_ABI int32_t(uint32_t, char*)>(kTempMount2)(mode, point); };
    int32_t r;
    if (skip_check) {
        r = mount(1);
        if (r == 0) { mounted = true; return 0; }
    } else {
        r = mount(0);
        if (r == 0) {
            mounted = true;
            bool usable = false;
            char path[0x100];
            game_function<D1_GAME_ABI int32_t(char*, const char*, ...)>(0x010080a0)(
                path, &image_global<const char>(0x01610074), point);  // "%s/test.dat"
            uint32_t handle;
            FiosOpenParameters p{};
            p.flags = 0x1a;  // write, create, truncate
            bool written = false;
            if (stub<D1_GAME_ABI int32_t(void*, uint32_t*, const char*, void*)>(kOpenSync)(nullptr, &handle, path, &p) == 0) {
                const char* text = &image_global<const char>(0x01610080);  // "testing"
                const uint64_t n = game_function<D1_GAME_ABI uint64_t(const char*)>(0x000652b0)(text);
                const int64_t w = stub<D1_GAME_ABI int64_t(void*, uint32_t, const void*, uint64_t)>(kWriteSync)(
                    nullptr, handle, text, n);
                stub<D1_GAME_ABI int32_t(void*, uint32_t)>(kCloseSync)(nullptr, handle);
                written = int32_t(w) > 0;
            }
            if (written && stub<D1_GAME_ABI int32_t(void*, const char*)>(kDeleteSync)(nullptr, path) == 0) {
                uint64_t kb;
                if (stub<D1_GAME_ABI int32_t(const char*, uint64_t*)>(kTempFreeKb)(point, &kb) == 0)
                    usable = (kb & 0x3fffffffffffffull) > 0x5000;
            }
            if (usable) return 0;
        }
        if (mounted) {
            stub<D1_GAME_ABI int32_t(const char*)>(kTempUnmount)(point);
            mounted = false;
        }
        r = mount(1);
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
D1_FAITHFUL(0008a1a0, temp_storage_mount);

}  // namespace d1::engine
