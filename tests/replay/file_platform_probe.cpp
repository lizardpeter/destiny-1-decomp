// The probe for verify_file_platform.py: engine/io/file_platform.cpp and file_requests.cpp (the platform
// file layer 000802e0..00080a30, the generic layer's read / write / delete 0007ee40, 0007f280, 0007f3e0 and
// the temporary-storage mount 0008a1a0) and their enhanced overrides (P0077), against the original.
//
// The model: eight requests in a request pool (*01a23928), eight file objects behind the tag table
// (*01a238a0), four read buffers in the buffer pool (01a23b30) with their bytes, the block size, the
// operations counter, the temporary mount. Stand-ins for FIOS's and sceAppContent's calls (their answers
// from the case's seed) and for the engine helpers these functions call (0007e090 finish, 00077010 buffer
// allocation, 00084130, 00001f70, 000830c0 path, 0007cbf0, 000f2e30 / 000f2e70 lock, 000f57e0 wait,
// 00082a70 wake, 010080a0 sprintf, 000652b0 strlen, 0005c750 log) and for the PC file device
// (file_device.h). Faithful side: every argument of every call logged, and the model hashed whole. Enhanced
// side: what each call means (open options, handles, offsets, counts, the engine error a status means) and
// the model with statuses replaced by their engine error. Asynchronous reads and writes are completed by the
// probe: through FIOS's callback (the image's 000802e0) on the console side, through the device's callback
// on the PC side.
#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>

#include "engine/io/file_platform.h"
#include "file_device.h"
#include "fios_native_core.h"

using namespace d1::engine;
using d1::image_global;

namespace d1::engine {
D1_GAME_ABI uint64_t file_operation_done_enhanced(uint16_t, uint32_t, uint8_t, int32_t);
D1_GAME_ABI bool file_platform_init_enhanced();
D1_GAME_ABI bool file_platform_shutdown_enhanced();
D1_GAME_ABI void file_open_mode_enhanced(uint32_t, uint64_t, uint32_t*, uint32_t*, uint32_t*, uint32_t*);
D1_GAME_ABI bool file_read_short_enhanced(const FileRequest*, int32_t);
D1_GAME_ABI uint32_t file_open_enhanced(const char*, uint16_t, uint64_t, uint64_t, uint64_t, int32_t*);
D1_GAME_ABI bool file_close_enhanced(uint32_t, int32_t*);
D1_GAME_ABI bool file_delete_enhanced(const char*, int32_t*);
D1_GAME_ABI bool file_read_enhanced(int32_t, FileOperation*, uint32_t, void*, uint64_t, int32_t*);
D1_GAME_ABI bool file_write_enhanced(FileRequest*, int32_t*);
D1_GAME_ABI bool directory_delete_enhanced(const char*, int32_t*);
D1_GAME_ABI uint32_t file_error_enhanced(uint32_t);
D1_GAME_ABI int64_t file_size_enhanced(uint32_t, int32_t*);
D1_GAME_ABI void file_request_read_enhanced(uint64_t);
D1_GAME_ABI void file_request_write_enhanced(uint32_t);
D1_GAME_ABI void file_request_delete_enhanced(uint32_t);
D1_GAME_ABI uint64_t temp_storage_mount_enhanced(bool);
}  // namespace d1::engine

namespace {
constexpr int kRequests = 8, kFiles = 8, kBuffers = 4;
constexpr uint32_t kRequestStride = 0xa0, kFileStride = 0x200, kBufferStride = 0x20;
alignas(64) uint8_t g_requests[0x40 + kRequests * kRequestStride];
alignas(64) uint8_t g_files[kFiles * kFileStride];
alignas(64) uint8_t g_tags[0x40];
uint8_t* g_tag_table = g_tags;  // *01a238a0 points at the table's pointer
alignas(64) uint8_t g_buffers[kBuffers * kBufferStride];
alignas(64) uint8_t g_buffer_bytes[kBuffers][0x800];
alignas(64) uint8_t g_dest[kRequests][0x400];

uint64_t g_seed, g_log, g_sem;
bool g_semantic;          // the enhanced comparison: errors from g_errors, statuses by meaning
std::errc g_error;        // the condition of the call that fails next
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return n ? next() % n : 0; }
void L(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
void S(uint64_t v) { g_sem = (g_sem ^ v) * 0x100000001B3ull; }
uint64_t text(const char* s) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (; s && *s; ++s) h = (h ^ uint8_t(*s)) * 0x100000001B3ull;
    return h;
}
uint64_t bytes(const void* p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull;
    return h;
}

// The conditions a host call fails with, and the engine errors they mean (both chains end alike).
constexpr std::errc kErrors[] = {
    std::errc::operation_not_permitted, std::errc::no_such_file_or_directory, std::errc::bad_file_descriptor,
    std::errc::permission_denied, std::errc::device_or_resource_busy, std::errc::file_exists,
    std::errc::no_such_device, std::errc::not_a_directory, std::errc::is_a_directory,
    std::errc::invalid_argument, std::errc::too_many_files_open, std::errc::file_too_large,
    std::errc::no_space_on_device, std::errc::read_only_file_system, std::errc::operation_not_supported,
    std::errc::filename_too_long, std::errc::directory_not_empty, std::errc::io_error,
    std::errc::not_enough_memory, std::errc::timed_out};
std::errc pick_error() { return kErrors[below(sizeof kErrors / sizeof kErrors[0])]; }
// A call's outcome: 0 success, else the FIOS status of a host condition (faithful: any 0x8082xxxx).
int32_t fios_failure() {
    if (!g_semantic) return int32_t(0x80820000u | uint32_t(below(0x30)));
    g_error = pick_error();
    return int32_t(d1::fios_native::status(std::make_error_code(g_error)));
}
bool fails() { return below(4) == 0; }

// What the original's FIOS stand-ins left for the probe to complete.
struct Pending {
    bool any;
    uint64_t callback, context;
    uint32_t operation;
    uint64_t count;
    bool read;
    d1::pc_io::Queue::Callback pc;
} g_pending;
uint64_t g_bytes_moved;  // what the next completed operation moved
uint32_t g_next_id;
uint32_t new_id() { return g_next_id = g_next_id + 1 + uint32_t(below(5)); }

// The semantic record of an open: access, create, truncate.
void S_options(int access, bool create, bool truncate) { S(uint64_t(access)), S(create), S(truncate); }
void S_fios_flags(uint32_t flags) {  // FIOS open flags as the console's kernel took them
    const uint32_t k = d1::fios_contract::to_kernel_open_flags(flags);
    S_options(int(k & 3), k & 0x200, k & 0x400);
}
}  // namespace

// --- FIOS and sceAppContent stand-ins (the console side) ---
D1_GAME_ABI int64_t k_actual(uint32_t op) { L(1), L(op), S(1), S(op); return int64_t(g_bytes_moved); }
D1_GAME_ABI void k_op_delete(uint32_t op) { L(2), L(op), S(2), S(op); }
D1_GAME_ABI int32_t k_init(const uint8_t* p) { L(3), L(bytes(p, 0x98)); return g_semantic ? 0 : (fails() ? fios_failure() : 0); }
D1_GAME_ABI int32_t k_term() { L(4), S(4); return 0; }
D1_GAME_ABI int32_t k_open(const void* attr, uint32_t* out, const char* name, const uint8_t* p) {
    L(5), L(uint64_t(attr)), L(text(name)), L(bytes(p, 0x18));
    S(5), S(text(name));
    uint32_t flags;
    std::memcpy(&flags, p, 4);
    S_fios_flags(flags);
    if (fails()) { const int32_t r = fios_failure(); S(r ? 0 : 1); return r; }
    *out = new_id();
    S(*out);
    return 0;
}
D1_GAME_ABI int32_t k_close(const void* attr, uint32_t h) {
    L(6), L(uint64_t(attr)), L(h), S(6), S(h);
    if (!fails()) return 0;
    if (g_semantic) { g_error = std::errc::bad_file_descriptor; return int32_t(0x8082000bu); }
    return fios_failure();
}
D1_GAME_ABI int32_t k_delete(const void* attr, const char* name) {
    L(7), L(uint64_t(attr)), L(text(name)), S(7), S(text(name)), S(0);
    return fails() ? fios_failure() : 0;
}
D1_GAME_ABI uint32_t k_pread(const uint64_t* attr, uint32_t h, void* dst, uint64_t n, int64_t off) {
    L(8), L(bytes(attr, 0x30)), L(h), L(uint64_t(dst)), L(n), L(uint64_t(off));
    S(8), S(h), S(uint64_t(dst)), S(n), S(uint64_t(off));
    if (fails()) { S(0); return 0; }
    const uint32_t op = new_id();
    g_pending = {true, attr[1], attr[2], op, n, true, {}};
    S(op);
    return op;
}
D1_GAME_ABI uint32_t k_pwrite(const uint64_t* attr, uint32_t h, const void* src, uint64_t n, int64_t off) {
    L(9), L(bytes(attr, 0x30)), L(h), L(uint64_t(src)), L(n), L(uint64_t(off));
    S(9), S(h), S(uint64_t(src)), S(n), S(uint64_t(off));
    if (fails()) { S(0); return 0; }
    const uint32_t op = new_id();
    g_pending = {true, attr[1], attr[2], op, n, false, {}};
    S(op);
    return op;
}
D1_GAME_ABI int32_t k_dir_delete(const void* attr, const char* name) {
    L(10), L(uint64_t(attr)), L(text(name)), S(7), S(text(name)), S(1);
    return fails() ? fios_failure() : 0;
}
D1_GAME_ABI int64_t k_size(uint32_t h) {
    L(11), L(h), S(11), S(h);
    if (fails()) { g_error = std::errc::bad_file_descriptor; return -1; }
    return int64_t(below(1ull << 40));
}
D1_GAME_ABI int64_t k_write_sync(const void* attr, uint32_t h, const char* s, uint64_t n) {
    L(12), L(uint64_t(attr)), L(h), L(text(s)), L(n), S(12), S(h), S(n);
    if (fails()) { const int32_t r = fios_failure(); S(0); return r; }
    const int64_t w = g_semantic ? int64_t(n) : int64_t(below(16)) - 4;
    S(uint64_t(w));
    return w;
}
D1_GAME_ABI int32_t k_temp_unmount(const char* point) { L(13), L(text(point)); return 0; }
D1_GAME_ABI int32_t k_temp_mount(uint32_t mode, char* point) {
    L(14), L(mode), S(14), S(mode == 1);
    if (fails()) { const int32_t r = fios_failure(); S(0); return r; }
    std::strcpy(point, "/temp0");
    S(1);
    return 0;
}
D1_GAME_ABI int32_t k_temp_free(const char* point, uint64_t* kb) {
    L(15), L(text(point)), S(15);
    if (!g_semantic && fails()) return fios_failure();
    *kb = below(4) ? 0x5000 + below(3) - 1 + (below(2) << 20) : below(0x10000);
    S(*kb);
    return 0;
}

// --- engine helper stand-ins ---
D1_GAME_ABI void h_wake() { L(20), S(20); }
D1_GAME_ABI void h_finish(uint64_t request, int32_t kind, uint64_t ok, int32_t zero, int32_t result, uint32_t error) {
    L(21), L(request), L(uint64_t(kind)), L(ok & 0xff), L(uint64_t(zero)), L(uint64_t(result) & 0xff), L(error);
    // (the engine error: a wrapped host code means "the platform's own code" on both sides)
    const uint32_t e = (error & 0xffff) == 0x10 && error > 0xffff ? 0x10 : error;
    S(21), S(request), S(uint64_t(kind)), S(ok & 0xff), S(uint64_t(result) & 0xff), S(e);
}
D1_GAME_ABI uint16_t h_alloc(void* pool, int32_t n, void* list) { L(22), L(uint64_t(pool)), L(uint64_t(n)), L(uint64_t(list)), S(22); const uint16_t b = uint16_t(below(kBuffers)); S(b); return b; }
D1_GAME_ABI int32_t h_84130(uint32_t tag) { L(23), L(tag), S(23), S(tag); const int32_t v = int32_t(next()); S(uint64_t(v)); return v; }
D1_GAME_ABI bool h_1f70(int32_t v, void* file, int32_t* other) {
    L(24), L(uint64_t(v)), L(uint64_t(file)), L(uint64_t(*other)), S(24);
    if (below(5) == 0) { *other = int32_t(next()); S(uint64_t(*other)); return false; }
    return true;
}
D1_GAME_ABI void h_wait(uint32_t event) { L(25), L(event), S(25); }
D1_GAME_ABI void h_cbf0(void* device, uint32_t handle) { L(26), L(uint64_t(device)), L(handle), S(26), S(handle); }
D1_GAME_ABI void h_path(uint32_t tag, char* path) { L(27), L(tag), L(uint8_t(path[0])), S(27); std::snprintf(path, 0x100, "/data/file%u", tag); }
D1_GAME_ABI void h_lock(void* g, int32_t idx) { L(28), L(uint64_t(idx)), S(28); std::memset(g, 0x5a, 8); }
D1_GAME_ABI void h_unlock(void* g) { L(29), L(bytes(g, 8)), S(29); }
D1_GAME_ABI int32_t h_sprintf(char* dst, const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    const int32_t n = std::vsnprintf(dst, 0x100, fmt, a);
    va_end(a);
    L(30), L(text(fmt)), L(text(dst));
    return n;
}
D1_GAME_ABI uint64_t h_strlen(const char* s) { L(31), L(text(s)); return std::strlen(s); }
D1_GAME_ABI void h_log(const char* fmt, ...) { L(32), L(text(fmt)); }
D1_GAME_ABI void* h_memcpy(void* d, const void* s, uint64_t n) { return std::memcpy(d, s, n); }
D1_GAME_ABI void h_hook(int32_t level, const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    const int32_t r = va_arg(a, int32_t);
    va_end(a);
    L(33), L(uint64_t(level)), L(text(fmt)), L(uint64_t(r)), S(33);
}

// --- the PC file device's stand-ins (the PC side) ---
namespace d1::file_device {
namespace {
int access_of(pc_io::Access a) { return a == pc_io::Access::read ? 0 : a == pc_io::Access::write ? 1 : 2; }
}  // namespace
uint32_t open(const char* name, pc_io::OpenOptions o, std::error_code& ec) {
    S(5), S(text(name));
    S_options(access_of(o.access), o.create, o.truncate);
    ec.clear();
    if (o.append || o.permissions != 0777) S(0xbad);
    if (fails()) { (void)fios_failure(); ec = std::make_error_code(g_error); S(0); return 0; }
    const uint32_t id = new_id();
    S(id);
    return id;
}
bool close(uint32_t file) {
    S(6), S(file);
    return !fails();
}
int64_t size(uint32_t file, std::error_code& ec) {
    S(11), S(file);
    ec.clear();
    if (fails()) { ec = std::make_error_code(std::errc::bad_file_descriptor); return -1; }
    return int64_t(below(1ull << 40));
}
std::error_code remove(const char* name, bool directory_only) {
    S(7), S(text(name)), S(directory_only);
    if (!fails()) return {};
    (void)fios_failure();
    return std::make_error_code(g_error);
}
uint64_t write(uint32_t file, const void*, uint64_t count, std::error_code& ec) {
    S(12), S(file), S(count);
    ec.clear();
    if (fails()) { (void)fios_failure(); ec = std::make_error_code(g_error); S(0); return 0; }
    S(count);
    return count;
}
uint32_t read_at(uint32_t file, uint64_t offset, void* dst, uint64_t count, pc_io::Queue::Callback done,
                 std::error_code& ec) {
    S(8), S(file), S(uint64_t(dst)), S(count), S(offset);
    ec.clear();
    if (fails()) { ec = std::make_error_code(std::errc::resource_unavailable_try_again); S(0); return 0; }
    const uint32_t op = new_id();
    g_pending = {true, 0, 0, op, count, true, std::move(done)};
    S(op);
    return op;
}
uint32_t write_at(uint32_t file, uint64_t offset, const void* src, uint64_t count, pc_io::Queue::Callback done,
                  std::error_code& ec) {
    S(9), S(file), S(uint64_t(src)), S(count), S(offset);
    ec.clear();
    if (fails()) { ec = std::make_error_code(std::errc::resource_unavailable_try_again); S(0); return 0; }
    const uint32_t op = new_id();
    g_pending = {true, 0, 0, op, count, false, std::move(done)};
    S(op);
    return op;
}
uint64_t operation_bytes(uint32_t operation) { S(1), S(operation); return g_bytes_moved; }
bool retire(uint32_t operation) { S(2), S(operation); return true; }
void drain() { S(4); }
std::error_code make_directory(const char* name, bool empty) {
    S(14), S(empty);
    if (std::strcmp(name, "/temp0")) S(0xbad);
    if (fails()) { (void)fios_failure(); S(0); return std::make_error_code(g_error); }
    S(1);
    return {};
}
uint64_t free_kib() {
    S(15);
    const uint64_t kb = below(4) ? 0x5000 + below(3) - 1 + (below(2) << 20) : below(0x10000);
    S(kb);
    return kb;
}
void enter_engine_thread(const char*) {}
void prepare(const std::filesystem::path&, const std::filesystem::path&) {}
}  // namespace d1::file_device

// --- the model ---
namespace {
FileRequest* req(int i) { return reinterpret_cast<FileRequest*>(g_requests + 0x40 + i * kRequestStride); }
FileObject* fobj(int i) { return reinterpret_cast<FileObject*>(g_files + i * kFileStride); }
FileBuffer* fbuf(int i) { return reinterpret_cast<FileBuffer*>(g_buffers + i * kBufferStride); }
constexpr uint64_t kGlobals[] = {kFileOperationsInFlight, kFileBlockSize, kTempMounted, kFileDeviceLock};

void build() {
    std::memset(g_requests, 0, sizeof g_requests);
    reinterpret_cast<int64_t*>(g_requests)[0] = 0x40;
    reinterpret_cast<int64_t*>(g_requests)[2] = kRequestStride;
    image_global<uint8_t*>(kFileRequestPool) = g_requests;
    std::memset(g_tags, 0, sizeof g_tags);
    *reinterpret_cast<uint8_t**>(g_tags + 0x10) = g_files;
    *reinterpret_cast<uint32_t*>(g_tags + 0x30) = kFileStride;
    image_global<uint8_t**>(0x01a238a0) = &g_tag_table;
    uint8_t* pool = &image_global<uint8_t>(kFileBufferPool);
    reinterpret_cast<int64_t*>(pool)[0] = g_buffers - pool;
    reinterpret_cast<int64_t*>(pool)[2] = kBufferStride;
    image_global<int32_t>(kFileDeviceLock) = -1;
    image_global<uint64_t>(kFileLogHook) = reinterpret_cast<uint64_t>(&h_hook);
}
uint32_t some_handle() { return below(6) == 0 ? 0 : uint32_t(1 + below(12)); }
void randomize() {
    static constexpr uint32_t kBlocks[] = {0x80, 0x100, 0x800, 0x1000, 0x10000, 0x20000};
    image_global<uint32_t>(kFileBlockSize) = kBlocks[below(6)];
    image_global<int32_t>(kFileOperationsInFlight) = int32_t(below(5));
    image_global<uint8_t>(kTempMounted) = uint8_t(below(2));
    std::memset(&image_global<char>(kTempMountPoint), 0, 16);
    for (int i = 0; i < kFiles; ++i) {
        FileObject* f = fobj(i);
        for (uint32_t k = 0; k < kFileStride; k += 8) *reinterpret_cast<uint64_t*>(g_files + i * kFileStride + k) = next();
        static constexpr int32_t kStates[] = {4, 4, 5, 0xf, 2};
        f->state = kStates[below(5)];
        f->size = uint32_t(below(4) ? below(0x9000) : next());
        f->busy = int32_t(below(2));
        f->handle = some_handle();
    }
    for (int i = 0; i < kRequests; ++i) {
        FileRequest* r = req(i);
        for (uint32_t k = 0; k < kRequestStride; k += 8) *reinterpret_cast<uint64_t*>(g_requests + 0x40 + i * kRequestStride + k) = next();
        r->file = int32_t(below(kFiles));
        r->base = below(5) ? int32_t(below(0x8000)) : (below(2) ? -1 : int32_t(next()));
        r->size = uint32_t(1 + below(0x400));
        r->done = below(4) ? uint32_t(below(r->size + 1)) : r->size;  // (often complete: an empty copy)
        r->destination = g_dest[i];
        r->buffer = below(4) ? uint16_t(below(kBuffers)) : 0xffff;
        r->busy = int32_t(below(2));
        r->operation.request = uint16_t(i);
        if (g_semantic) r->status = 0;  // (a raw status means different things to the two sides)
        std::memset(g_dest[i], int(i * 17), sizeof g_dest[i]);
    }
    for (int i = 0; i < kBuffers; ++i) {
        FileBuffer* b = fbuf(i);
        for (uint32_t k = 0; k < kBufferStride; k += 8) *reinterpret_cast<uint64_t*>(g_buffers + i * kBufferStride + k) = next();
        b->data = g_buffer_bytes[i];
        const FileRequest* r = req(int(below(kRequests)));
        b->handle = below(3) ? int32_t(fobj(r->file)->handle) : int32_t(some_handle());
        b->offset = uint32_t(r->base) + r->done - uint32_t(below(0x500)) + uint32_t(below(0x100));
        b->count = int32_t(below(0x800));
        if (below(4) == 0) b->count = int32_t(uint32_t(r->base) + r->done - b->offset) & 0x7ff;  // ends at the request's start
        for (int k = 0; k < 0x800; ++k) g_buffer_bytes[i][k] = uint8_t(next());
    }
    g_pending = {};
    g_bytes_moved = 0;
    g_next_id = uint32_t(below(1000));
}

// The model saved and restored around each run.
struct Saved {
    uint8_t requests[sizeof g_requests], files[sizeof g_files], buffers[sizeof g_buffers], dest[sizeof g_dest];
    uint8_t point[16];
    uint64_t globals[4];
    uint64_t seed;
    uint32_t next_id;
} g_saved;
void save() {
    std::memcpy(g_saved.requests, g_requests, sizeof g_requests), std::memcpy(g_saved.files, g_files, sizeof g_files);
    std::memcpy(g_saved.buffers, g_buffers, sizeof g_buffers), std::memcpy(g_saved.dest, g_dest, sizeof g_dest);
    std::memcpy(g_saved.point, &image_global<char>(kTempMountPoint), 16);
    for (int i = 0; i < 4; ++i) g_saved.globals[i] = image_global<uint64_t>(kGlobals[i]);
    g_saved.seed = g_seed, g_saved.next_id = g_next_id;
}
void restore() {
    std::memcpy(g_requests, g_saved.requests, sizeof g_requests), std::memcpy(g_files, g_saved.files, sizeof g_files);
    std::memcpy(g_buffers, g_saved.buffers, sizeof g_buffers), std::memcpy(g_dest, g_saved.dest, sizeof g_dest);
    std::memcpy(&image_global<char>(kTempMountPoint), g_saved.point, 16);
    for (int i = 0; i < 4; ++i) image_global<uint64_t>(kGlobals[i]) = g_saved.globals[i];
    g_seed = g_saved.seed, g_next_id = g_saved.next_id;
    g_pending = {};
}

// The engine error a status means, per side (wrapped codes as one class).
using ErrorFn = D1_GAME_ABI uint32_t (*)(uint32_t);
ErrorFn g_error_of;
uint64_t meaning(int32_t status) {
    if (!status) return 0;
    const uint32_t e = g_error_of(uint32_t(status));
    return (e & 0xffff) == 0x10 && e > 0xffff ? 0x10 : e;
}
uint64_t model(bool semantic) {
    uint64_t h = 0;
    const auto mix = [&](uint64_t v) { h = (h ^ v) * 0x100000001B3ull; };
    for (int i = 0; i < kRequests; ++i) {
        uint8_t r[kRequestStride];
        std::memcpy(r, req(i), sizeof r);
        if (semantic) {
            int32_t st;
            std::memcpy(&st, r + offsetof(FileRequest, status), 4);
            mix(meaning(st));
            std::memset(r + offsetof(FileRequest, status), 0, 4);
        }
        mix(bytes(r, sizeof r));
    }
    mix(bytes(g_files, sizeof g_files)), mix(bytes(g_buffers, sizeof g_buffers)), mix(bytes(g_dest, sizeof g_dest));
    mix(bytes(&image_global<char>(kTempMountPoint), 16));
    for (uint64_t g : kGlobals) mix(image_global<uint64_t>(g));
    return h;
}

// The completion of a pending operation: what it moved and how it ended, through the side's callback.
void complete(bool enhanced) {
    if (!g_pending.any) return;
    const uint64_t k = below(6);
    g_bytes_moved = k == 0 ? below(g_pending.count + 1) : g_pending.count;
    std::error_code ec;
    if (k == 1) ec = std::make_error_code(g_semantic ? pick_error() : std::errc::io_error), g_bytes_moved = 0;
    const bool short_read = !ec && g_pending.read && g_bytes_moved < g_pending.count;
    if (enhanced) {
        g_pending.pc(g_pending.operation, d1::pc_io::Result{g_bytes_moved, ec});
    } else {
        // FIOS's terminal callback event, its status (a short read: FIOS's end of file, as the native shim)
        int32_t status = ec ? int32_t(d1::fios_native::status(ec)) : short_read ? int32_t(0x80820010u) : 0;
        if (!g_semantic && below(3) == 0) status = int32_t(next());
        const uint8_t event = g_semantic || below(5) ? 1 : uint8_t(below(4));
        reinterpret_cast<D1_GAME_ABI uint64_t (*)(uint64_t, uint32_t, uint8_t, int32_t)>(g_pending.callback)(
            g_pending.context, g_pending.operation, event, status);
    }
    g_pending = {};
}

uint64_t g_original[22];
template <class F>
F* original(int which) { return reinterpret_cast<F*>(g_original[which]); }

// One run of function `which`: on the original (side 0), the faithful reconstruction (1) or the enhanced (2).
uint64_t run(int which, int side, uint64_t a0, uint64_t a1, uint64_t a2) {
    const bool o = side == 0, f = side == 1;
    uint64_t ret = 0;
    int32_t st = 0x7777;
    const auto status = [&]() -> uint64_t { return g_semantic ? meaning(st) : uint64_t(uint32_t(st)); };
    char name[32];
    std::snprintf(name, sizeof name, "/app0/f%llu", (unsigned long long)(a1 % 100));
    FileRequest* r = req(int(a0 % kRequests));
    if (a0 % 5 == 0) r->read_end = uint32_t(r->base) + r->size;  // (the read ends where the request does)
    switch (which) {
    case 0: {
        // (the statuses' meaning on the PC side: as the device's callback reports them)
        const uint32_t op = uint32_t(a1);
        int32_t s = int32_t(a2);
        const uint8_t event = g_semantic ? 1 : uint8_t(next() % 3);
        if (g_semantic) {
            const uint64_t k = a2 % 4;
            const std::errc e = pick_error();
            if (side == 2) s = k == 0 ? 0 : k == 1 ? -0x10000 : -int32_t(e);
            else s = k == 0 ? 0 : k == 1 ? int32_t(0x80820010u) : int32_t(d1::fios_native::status(std::make_error_code(e)));
            g_bytes_moved = next() % 0x1000;
        }
        ret = o ? original<D1_GAME_ABI uint64_t(uint16_t, uint32_t, uint8_t, int32_t)>(0)(uint16_t(a0 % kRequests), op, event, s)
            : f ? file_operation_done(uint16_t(a0 % kRequests), op, event, s)
                : file_operation_done_enhanced(uint16_t(a0 % kRequests), op, event, s);
        break;
    }
    case 1: ret = o ? original<D1_GAME_ABI bool()>(1)() : f ? file_platform_init() : file_platform_init_enhanced(); break;
    case 2: ret = o ? original<D1_GAME_ABI bool()>(2)() : f ? file_platform_shutdown() : file_platform_shutdown_enhanced(); break;
    case 3: {
        uint32_t out[4] = {0x11, 0x22, 0x33, 0x44};
        uint32_t* p[4];
        for (int i = 0; i < 4; ++i) p[i] = (a1 >> i) & 1 ? &out[i] : nullptr;
        const uint32_t flags = uint32_t(a0);
        if (o) original<D1_GAME_ABI void(uint32_t, uint64_t, uint32_t*, uint32_t*, uint32_t*, uint32_t*)>(3)(flags, a2, p[0], p[1], p[2], p[3]);
        else if (f) file_open_mode(flags, a2, p[0], p[1], p[2], p[3]);
        else file_open_mode_enhanced(flags, a2, p[0], p[1], p[2], p[3]);
        if (!g_semantic) { ret = bytes(out, sizeof out); break; }
        // The mode slot by what it opens: FIOS's flags as the console's kernel took them, or the PC bits.
        const uint32_t m = out[0];
        uint64_t h = bytes(out + 1, 12);
        if (!p[0]) h ^= 1;
        else if (side == 2) h ^= uint64_t((m & 1) && (m & 2) ? 2 : (m & 2) ? 1 : 0) << 8 ^ uint64_t(bool(m & 4)) << 12 ^ uint64_t(bool(m & 8)) << 16;
        else { const uint32_t k = d1::fios_contract::to_kernel_open_flags(m); h ^= uint64_t(k & 3) << 8 ^ uint64_t(bool(k & 0x200)) << 12 ^ uint64_t(bool(k & 0x400)) << 16; }
        ret = h;
        break;
    }
    case 4: {
        int32_t s = int32_t(a1);
        if (g_semantic) s = a1 % 3 == 0 ? (side == 2 ? -0x10000 : int32_t(0x80820010u)) : a1 % 3 == 1 ? 0 : (side == 2 ? -EIO : int32_t(0x80020005u));
        else if (a1 % 3 == 0) s = int32_t(0x80820010u);
        ret = o ? original<D1_GAME_ABI bool(const FileRequest*, int32_t)>(4)(r, s) : f ? file_read_short(r, s) : file_read_short_enhanced(r, s);
        break;
    }
    case 5: {
        // the mode: from the engine's flags through the side's own 000804e0
        uint32_t mode = 0;
        if (o) original<D1_GAME_ABI void(uint32_t, uint64_t, uint32_t*, uint32_t*, uint32_t*, uint32_t*)>(3)(uint32_t(a2), 0, &mode, nullptr, nullptr, nullptr);
        else if (f) file_open_mode(uint32_t(a2), 0, &mode, nullptr, nullptr, nullptr);
        else file_open_mode_enhanced(uint32_t(a2), 0, &mode, nullptr, nullptr, nullptr);
        if (!g_semantic && side != 2) mode = uint32_t(a2);
        ret = o ? original<D1_GAME_ABI uint32_t(const char*, uint16_t, uint64_t, uint64_t, uint64_t, int32_t*)>(5)(name, uint16_t(mode), next(), next(), next(), &st)
            : f ? file_open(name, uint16_t(mode), next(), next(), next(), &st)
                : file_open_enhanced(name, uint16_t(mode), next(), next(), next(), &st);
        ret ^= status() << 32;
        break;
    }
    case 6: ret = o ? original<D1_GAME_ABI bool(uint32_t, int32_t*)>(6)(uint32_t(a1), &st) : f ? file_close(uint32_t(a1), &st) : file_close_enhanced(uint32_t(a1), &st); ret ^= status() << 8; break;
    case 7: ret = o ? original<D1_GAME_ABI bool(const char*, int32_t*)>(7)(name, &st) : f ? file_delete(name, &st) : file_delete_enhanced(name, &st); ret ^= status() << 8; break;
    case 8: {
        FileOperation* op = &r->operation;
        uint8_t* dst = g_buffer_bytes[a1 % kBuffers];
        const uint64_t n = a2 % 0x20000;
        ret = o ? original<D1_GAME_ABI bool(int32_t, FileOperation*, uint32_t, void*, uint64_t, int32_t*)>(8)(int32_t(a1), op, uint32_t(a1 >> 8) % 13, dst, n, &st)
            : f ? file_read(int32_t(a1), op, uint32_t(a1 >> 8) % 13, dst, n, &st)
                : file_read_enhanced(int32_t(a1), op, uint32_t(a1 >> 8) % 13, dst, n, &st);
        ret ^= status() << 8;
        complete(side == 2);
        break;
    }
    case 9:
        r->operation.count %= 0x20000;
        ret = o ? original<D1_GAME_ABI bool(FileRequest*, int32_t*)>(9)(r, &st) : f ? file_write(r, &st) : file_write_enhanced(r, &st);
        ret ^= status() << 8;
        complete(side == 2);
        break;
    case 10: ret = o ? original<D1_GAME_ABI bool(const char*, int32_t*)>(10)(name, &st) : f ? directory_delete(name, &st) : directory_delete_enhanced(name, &st); ret ^= status() << 8; break;
    case 11: {
        uint32_t s = uint32_t(a1);
        static constexpr uint32_t kSome[] = {0, 1, 0x80020002, 0x80020018, 0x80820010, 0x8082000b, 0x8082001e, 0x80820013};
        if (g_semantic) {
            // a condition, as each side's status says it: success, end of file, an operation not taken, a host error
            const std::errc e = kErrors[a2 % (sizeof kErrors / sizeof kErrors[0])];
            const uint64_t k = a1 % 4;
            if (side == 2) s = k == 0 ? 0 : k == 1 ? uint32_t(-0x10000) : k == 2 ? uint32_t(-0x10001) : uint32_t(-int32_t(e));
            else s = k == 0 ? 0 : k == 1 ? 0x80820010u : k == 2 ? 0x80820001u : d1::fios_native::status(std::make_error_code(e));
        } else if (a1 % 3 == 0) s = 0x80820000u | uint32_t(a2 % 0x30);
        else if (a1 % 3 == 1) s = kSome[a2 % 8];
        ret = o ? original<D1_GAME_ABI uint32_t(uint32_t)>(11)(s) : f ? file_error(s) : file_error_enhanced(s);
        if (g_semantic && (ret & 0xffff) == 0x10 && ret > 0xffff) ret = 0x10;  // the platform's own code, wrapped
        break;
    }
    case 12: ret = o ? original<D1_GAME_ABI bool(int32_t)>(12)(int32_t(a1 % 3 ? a1 : 0)) : file_handle_valid(int32_t(a1 % 3 ? a1 : 0)); break;
    case 13: if (o) original<D1_GAME_ABI void()>(13)(); else file_device_wait(); break;
    case 14: {
        FileOperation* op = &r->operation;
        if (o) original<D1_GAME_ABI void(uint16_t, FileOperation*, uint32_t, uint32_t, uint32_t)>(14)(uint16_t(a0 % kRequests), op, uint32_t(a1), uint32_t(a2), uint32_t(a2 >> 32));
        else file_operation_prepare(uint16_t(a0 % kRequests), op, uint32_t(a1), uint32_t(a2), uint32_t(a2 >> 32));
        break;
    }
    case 15: ret = uint64_t(o ? original<D1_GAME_ABI int64_t(uint32_t, int32_t*)>(15)(uint32_t(a1), &st) : f ? file_size(uint32_t(a1), &st) : file_size_enhanced(uint32_t(a1), &st)); ret ^= status() << 48; break;
    case 16: {
        int32_t c = 1, s = 2;
        if (o) original<D1_GAME_ABI void(const FileRequest*, int32_t*, int32_t*)>(16)(r, &c, &s);
        else file_operation_result(r, &c, &s);
        ret = uint64_t(uint32_t(c)) | uint64_t(uint32_t(s)) << 32;
        break;
    }
    case 17: {
        const int32_t c = a1 % 3 ? int32_t(a1) : -1, s = a2 % 2 ? int32_t(a2) : 0;
        ret = o ? original<D1_GAME_ABI bool(int32_t, int32_t)>(17)(c, s) : file_operation_ok(c, s);
        break;
    }
    case 18:
        if (o) original<D1_GAME_ABI void(uint64_t)>(18)(a0 % kRequests); else if (f) file_request_read(a0 % kRequests); else file_request_read_enhanced(a0 % kRequests);
        complete(side == 2);
        break;
    case 19:
        if (o) original<D1_GAME_ABI void(uint32_t)>(19)(uint32_t(a0 % kRequests)); else if (f) file_request_write(uint32_t(a0 % kRequests)); else file_request_write_enhanced(uint32_t(a0 % kRequests));
        complete(side == 2);
        break;
    case 20: if (o) original<D1_GAME_ABI void(uint32_t)>(20)(uint32_t(a0 % kRequests)); else if (f) file_request_delete(uint32_t(a0 % kRequests)); else file_request_delete_enhanced(uint32_t(a0 % kRequests)); break;
    case 21: ret = o ? original<D1_GAME_ABI uint64_t(bool)>(21)(a1 & 1) : f ? temp_storage_mount(a1 & 1) : temp_storage_mount_enhanced(a1 & 1); break;
    }
    return ret;
}

// The functions with no PC version: their enhanced check is the faithful one.
bool has_enhanced(int which) { return !(which >= 12 && which <= 14) && which != 16 && which != 17; }
std::string g_report;
}  // namespace

extern "C" {
uint64_t probe_fn(int i) {
    static const void* const kFns[] = {
        reinterpret_cast<const void*>(&k_actual), reinterpret_cast<const void*>(&k_op_delete),
        reinterpret_cast<const void*>(&k_init), reinterpret_cast<const void*>(&k_term),
        reinterpret_cast<const void*>(&k_open), reinterpret_cast<const void*>(&k_close),
        reinterpret_cast<const void*>(&k_delete), reinterpret_cast<const void*>(&k_pread),
        reinterpret_cast<const void*>(&k_pwrite), reinterpret_cast<const void*>(&k_dir_delete),
        reinterpret_cast<const void*>(&k_size), reinterpret_cast<const void*>(&k_write_sync),
        reinterpret_cast<const void*>(&k_temp_unmount), reinterpret_cast<const void*>(&k_temp_mount),
        reinterpret_cast<const void*>(&k_temp_free),
        // engine helpers
        reinterpret_cast<const void*>(&h_wake), reinterpret_cast<const void*>(&h_finish),
        reinterpret_cast<const void*>(&h_alloc), reinterpret_cast<const void*>(&h_84130),
        reinterpret_cast<const void*>(&h_1f70), reinterpret_cast<const void*>(&h_wait),
        reinterpret_cast<const void*>(&h_cbf0), reinterpret_cast<const void*>(&h_path),
        reinterpret_cast<const void*>(&h_lock), reinterpret_cast<const void*>(&h_unlock),
        reinterpret_cast<const void*>(&h_sprintf), reinterpret_cast<const void*>(&h_strlen),
        reinterpret_cast<const void*>(&h_log), reinterpret_cast<const void*>(&h_memcpy)};
    return reinterpret_cast<uint64_t>(kFns[i]);
}
void probe_set_original(int which, uint64_t addr) { g_original[which] = addr; }
const char* probe_report() { return g_report.c_str(); }

// Runs `cases` cases of function `which`: original against faithful (every call, the whole model), then
// original against enhanced (meaning). Returns 0, or the failing case + 1. checked[0..1] count the cases.
uint64_t probe_run(int which, uint64_t seed, uint64_t cases, uint64_t* checked) {
    build();
    for (uint64_t c = 0; c < cases; ++c) {
        for (int pass = 0; pass < 2; ++pass) {
            g_semantic = pass == 1;
            if (g_semantic && !has_enhanced(which)) continue;
            g_seed = seed * 0x9E3779B97F4A7C15ull + c * 2 + uint64_t(pass) + 1;
            randomize();
            const uint64_t a0 = next(), a1 = next(), a2 = next();
            save();
            uint64_t out[2], logs[2], models[2];
            char detail[2][96];
            for (int s = 0; s < 2; ++s) {
                restore();
                g_log = g_sem = 0;
                const int side = g_semantic ? (s ? 2 : 0) : s;
                g_error_of = side == 2 ? &file_error_enhanced : original<D1_GAME_ABI uint32_t(uint32_t)>(11);
                out[s] = run(which, side, a0, a1, a2);
                logs[s] = g_semantic ? g_sem : g_log;
                models[s] = model(g_semantic);
                const FileRequest* q = req(int(a0 % kRequests));
                std::snprintf(detail[s], sizeof detail[s], "[status %x means %llx, actual %x, busy %x, done %x]",
                              uint32_t(q->status), (unsigned long long)meaning(q->status), uint32_t(q->actual),
                              uint32_t(q->busy), q->done);
            }
            if (out[0] != out[1] || logs[0] != logs[1] || models[0] != models[1]) {
                char b[512];
                std::snprintf(b, sizeof b, "%s: result %llx/%llx, calls %s, model %s %s %s",
                              g_semantic ? "enhanced" : "faithful", (unsigned long long)out[0],
                              (unsigned long long)out[1], logs[0] == logs[1] ? "same" : "differ",
                              models[0] == models[1] ? "same" : "differ", detail[0], detail[1]);
                g_report = b;
                return c + 1;
            }
            ++checked[pass];
        }
    }
    return 0;
}
}
