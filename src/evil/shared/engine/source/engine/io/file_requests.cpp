// The generic file layer's read, write and delete of a request (include/engine/io/file_platform.h), as the
// console build has them: they drive the platform layer and, where the request's file has no platform handle,
// make up FIOS's bad-handle status themselves. The file path is a proposal (docs/source-tree.md); the names
// are made up (records/names.tsv).
#include "engine/io/file_platform.h"

#include <cstring>

namespace d1::engine {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
bool handle_valid(uint32_t h) { return call<D1_GAME_ABI bool(int32_t)>(0x00080950)(int32_t(h)); }
uint32_t error_of(int32_t status) { return call<D1_GAME_ABI uint32_t(uint32_t)>(0x00080820)(uint32_t(status)); }
void prepare(uint64_t request, FileOperation* op, uint32_t count, uint32_t offset, uint32_t high) {
    call<D1_GAME_ABI void(uint16_t, FileOperation*, uint32_t, uint32_t, uint32_t)>(0x00080970)(
        uint16_t(request), op, count, offset, high);
}
// 0007e090: the request finished (kind 2), with its outcome and the engine's error.
void finish(uint64_t request, bool ok, uint32_t result, uint32_t error) {
    call<D1_GAME_ABI void(uint64_t, int32_t, uint64_t, int32_t, int32_t, uint32_t)>(0x0007e090)(
        request & 0xffff, 2, ok, 0, int32_t(result), error);
}
void set(int32_t* flag, int32_t v) { __atomic_exchange_n(flag, v, __ATOMIC_SEQ_CST); }
constexpr int32_t kBadHandle = int32_t(0x8082000bu);  // FIOS: bad handle
}  // namespace

D1_GAME_ABI void file_request_read(uint64_t request) {
    FileRequest* r = file_request(request);
    FileObject* file = file_object(r);
    if (r->buffer == 0xffff)
        r->buffer = call<D1_GAME_ABI uint16_t(void*, int32_t, void*)>(0x00077010)(
            &image_global<uint8_t>(kFileBufferPool), 1, &image_global<uint8_t>(0x01a23bd0));
    FileBuffer* b = file_buffer(r->buffer);
    int32_t status = 0;
    if (!handle_valid(file->handle)) {
        set(&r->busy, 0);
        status = kBadHandle;
    } else {
        if (b->handle == int32_t(file->handle)) {
            // The read buffer already holds this file's bytes: what it has of the request is copied.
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
        // Read the rest: from the block before it to the block after, at most 64 KiB, not past the file.
        b->handle = call<D1_GAME_ABI int32_t()>(0x00001df0)();
        b->count = 0;
        b->offset = 0;
        const uint32_t end = r->size + uint32_t(r->base), start = uint32_t(r->base) + r->done;
        const int32_t v = call<D1_GAME_ABI int32_t(uint32_t)>(0x00084130)(uint32_t(r->file));
        int32_t other = 0;
        if (!call<D1_GAME_ABI bool(int32_t, FileObject*, int32_t*)>(0x00001f70)(v, file, &other)) {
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
            const bool ok = call<D1_GAME_ABI bool(int32_t, FileOperation*, uint32_t, void*, uint64_t, int32_t*)>(
                0x00080670)(2, &r->operation, file->handle, b->data, stop - first, &status);
            if (ok) {
                ++image_global<int32_t>(kFileOperationsInFlight);
                set(&file->busy, 1);
                return;
            }
            set(&r->busy, 0);
            r->status = status;
        }
    }
    finish(request, false, 2, error_of(status));
}
D1_FAITHFUL(0007ee40, file_request_read);

D1_GAME_ABI void file_request_write(uint32_t request) {
    FileRequest* r = file_request(request);
    FileObject* file = file_object(r);
    int32_t status = 0;
    if (!handle_valid(file->handle)) {
        status = kBadHandle;
    } else {
        prepare(request, &r->operation, r->size, uint32_t(r->base), r->base == -1 ? 0xffffffffu : 0);
        if (call<D1_GAME_ABI bool(FileRequest*, int32_t*)>(0x00080740)(r, &status)) {
            set(&file->busy, 1);
            ++image_global<int32_t>(kFileOperationsInFlight);
            return;
        }
    }
    finish(request, false, 2, error_of(status));
}
D1_FAITHFUL(0007f280, file_request_write);

D1_GAME_ABI void file_request_delete(uint32_t request) {
    uint8_t lock[8];
    call<D1_GAME_ABI void(void*, int32_t)>(0x000f2e30)(lock, image_global<int32_t>(kFileDeviceLock));
    FileRequest* r = file_request(request);
    const uint32_t tag = uint32_t(r->file);
    FileObject* file = file_object(r);
    int32_t status = 0;
    bool ok = false;
    uint32_t result = 2;
    if (file->state == 0xf) {
        ok = true;
    } else if (file->state == 4) {
        call<D1_GAME_ABI void(void*, uint32_t)>(0x0007cbf0)(&image_global<uint8_t>(0x01a23a10), file->handle);
        if (call<D1_GAME_ABI bool(uint32_t, int32_t*)>(0x00080610)(file->handle, &status)) {
            file->state = 5;
            char path[0x100];
            path[0] = 0;
            call<D1_GAME_ABI void(uint32_t, char*)>(0x000830c0)(tag, path);
            result = call<D1_GAME_ABI bool(const char*, int32_t*)>(0x00080640)(path, &status) ? 1 : 2;
        }
    } else {
        status = kBadHandle;
    }
    finish(request, ok, result, error_of(status));
    call<D1_GAME_ABI void(void*)>(0x000f2e70)(lock);
}
D1_FAITHFUL(0007f3e0, file_request_delete);

}  // namespace d1::engine
