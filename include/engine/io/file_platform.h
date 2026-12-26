// The engine's platform file layer (000802e0..00080a30) and the requests of its generic file layer that drive
// it (0007ee40 read, 0007f280 write, 0007f3e0 delete), plus the temporary-storage mount check (0008a1a0).
//
// The generic layer (0007c4xx..0007f6xx, the "FILE ASYNC IO" device's requests, docs/file-async.md) keeps a
// pool of requests at *01a23928. Each names a file object by tag handle (engine/tag/tag_handle.h); the file
// object holds the platform's file handle at +0x124. A read goes through one of the read buffers of the
// buffer pool at 01a23b30, aligned to the block size at 018dab58. The platform layer stores an opaque status
// in the request (+0x94) and the count an operation moved (+0x18), then wakes the device; the generic layer
// gives the status back to the platform layer (00080570 short read, 00080820 to the engine's error enum).
// On the console these are FIOS calls, handles and status codes. On the PC (P0077) they are the PC file
// device's (native/src/file_device.h) and host error codes.
//
// Names and the file path are made up (records/names.tsv); fields not understood are padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "engine/tag/tag_handle.h"

namespace d1::engine {

constexpr uint64_t kFileRequestPool = 0x01a23928;      // the request pool (a pointer)
constexpr uint64_t kFileBufferPool = 0x01a23b30;       // the read buffer pool (in place)
constexpr uint64_t kFileBlockSize = 0x018dab58;        // reads are aligned to it
constexpr uint64_t kFileOperationsInFlight = 0x01ac4f34;
constexpr uint64_t kFileDeviceLock = 0x01ac4f1c;       // the device's lock (-1: none)
constexpr uint64_t kFileDeviceEvent = 0x01ac4f20;
constexpr uint64_t kTempMounted = 0x01ac6250;          // bool
constexpr uint64_t kTempMountPoint = 0x01ac6251;       // char[16]
constexpr uint64_t kFileLogHook = 0x01a231f0;          // the engine's log callback (null: its own log)
constexpr uint32_t kFileFieldHandle = 0x124;           // the file object's platform handle

#pragma pack(push, 4)
// The platform operation of a request (+0x74; 00080970 fills it).
struct FileOperation {
    int64_t offset;     // +0x00
    uint64_t count;     // +0x08
    uint8_t* buffer;    // +0x10 the request's destination (a write's source)
    uint32_t handle;    // +0x18 the platform file handle
    uint16_t request;   // +0x1c the request's index (the operation's completion context)
};
static_assert(sizeof(FileOperation) == 0x20);

// The generic file layer's queue fields. The block descriptor starts at request+0x34.
#pragma pack(push, 2)
struct FileRequestMetadata {
    uint8_t unknown_32[2];
    uint8_t block[0x20];
    int32_t priority;
    int32_t unknown_58;
    int32_t type;
    int32_t group;
    uint32_t retries;
};
#pragma pack(pop)
static_assert(sizeof(FileRequestMetadata) == 0x36 && offsetof(FileRequestMetadata, priority) == 0x22);
static_assert(offsetof(FileRequestMetadata, type) == 0x2a && offsetof(FileRequestMetadata, retries) == 0x32);

struct FileRequestFlags {
    int32_t cancelled;
    int32_t completed;
};
struct FileRequestIdentity {
    uint32_t unknown_00;
    int32_t unknown_04;
};

// The platform-facing prefix of the queue's 0xb8-byte element.
struct FileRequest {
    union {
        uint8_t unknown_00[8];
        FileRequestIdentity identity;
    };
    int32_t file;            // +0x08 the file object's tag handle (-1: none)
    int32_t base;            // +0x0c where the request's bytes start in the file
    uint32_t size;           // +0x10 bytes wanted
    uint32_t done;           // +0x14 bytes delivered
    int32_t actual;          // +0x18 what the last operation moved (-1 while one is in flight)
    uint32_t read_offset;    // +0x1c the read in flight: its aligned start
    uint32_t read_end;       // +0x20 and end
    uint8_t unknown_24[4];
    uint8_t* destination;    // +0x28
    uint16_t buffer;         // +0x30 its read buffer (0xffff: none)
    union {
        uint8_t unknown_32[0x36];
        FileRequestMetadata metadata;
    };
    int32_t busy;            // +0x68 an operation is in flight
    union {
        uint8_t unknown_6c[8];
        FileRequestFlags flags;
    };
    FileOperation operation; // +0x74
    int32_t status;          // +0x94 the platform's status of the last operation
};
#pragma pack(pop)
static_assert(offsetof(FileRequest, file) == 0x08 && offsetof(FileRequest, actual) == 0x18);
static_assert(offsetof(FileRequest, destination) == 0x28 && offsetof(FileRequest, buffer) == 0x30);
static_assert(offsetof(FileRequest, busy) == 0x68 && offsetof(FileRequest, operation) == 0x74);
static_assert(offsetof(FileRequest, status) == 0x94 && sizeof(FileRequest) == 0x98);
static_assert(offsetof(FileRequest, metadata) == 0x32 && offsetof(FileRequest, flags) == 0x6c);

// The request queue (0007bc20) uses this full stride. The platform layer needs only the prefix.
struct FileRequestEntry {
    FileRequest base;
    uint64_t timestamp;
    float delay;
    uint8_t unknown_a4[4];
    uint64_t callback;
    uint64_t context;
};
static_assert(offsetof(FileRequestEntry, timestamp) == 0x98 && offsetof(FileRequestEntry, delay) == 0xa0);
static_assert(offsetof(FileRequestEntry, callback) == 0xa8 && offsetof(FileRequestEntry, context) == 0xb0);
static_assert(sizeof(FileRequestEntry) == 0xb8);

// A read buffer of the buffer pool.
struct FileBuffer {
    uint8_t* data;      // +0x00
    union {
        uint8_t unknown_08[4];
        uint32_t capacity;
    };
    int32_t handle;     // +0x0c the platform file whose bytes it holds (0: none)
    uint32_t offset;    // +0x10 and where they start
    int32_t count;      // +0x14 and how many
};
static_assert(offsetof(FileBuffer, handle) == 0x0c && offsetof(FileBuffer, count) == 0x14);

// The file object a request names (tag data): the fields this layer uses.
struct FileObject {
    uint8_t unknown_00[4];
    int32_t state;            // +0x04 4 open, 5 deleted, 0xf nothing to do
    uint32_t size;            // +0x08
    uint8_t unknown_0c[0xc];
    int32_t busy;             // +0x18 an operation is in flight
    uint8_t unknown_1c[0x108];
    uint32_t handle;          // +0x124 the platform file handle (0: none)
};
static_assert(offsetof(FileObject, busy) == 0x18 && offsetof(FileObject, handle) == kFileFieldHandle);

// 0007c280: the request at an index.
inline FileRequest* file_request(uint64_t index) {
    uint8_t* pool = image_global<uint8_t*>(kFileRequestPool);
    const int64_t* header = reinterpret_cast<const int64_t*>(pool);
    return reinterpret_cast<FileRequest*>(pool + header[0] + index * uint64_t(header[2]));
}
// The buffer pool's element at an index (its header: +0 the elements' offset, +0x10 the stride).
inline FileBuffer* file_buffer(uint16_t index) {
    uint8_t* pool = &image_global<uint8_t>(kFileBufferPool);
    const int64_t* header = reinterpret_cast<const int64_t*>(pool);
    return reinterpret_cast<FileBuffer*>(pool + header[0] + uint64_t(index) * uint64_t(header[2]));
}
// A request's file object (null for none), as the generic layer resolves it inline.
inline FileObject* file_object(const FileRequest* r) {
    if (uint32_t(r->file) == 0xffffffffu) return nullptr;
    return reinterpret_cast<FileObject*>(const_cast<uint8_t*>(tag_data(r->file)));
}

// The platform layer.
D1_GAME_ABI uint64_t file_operation_done(uint16_t request, uint32_t operation, uint8_t event, int32_t status);  // 000802e0
D1_GAME_ABI bool file_platform_init();                                                                 // 000803a0
D1_GAME_ABI bool file_platform_shutdown();                                                             // 000804c0
D1_GAME_ABI void file_open_mode(uint32_t flags, uint64_t, uint32_t* mode, uint32_t* a, uint32_t* b, uint32_t* c);  // 000804e0
D1_GAME_ABI bool file_read_short(const FileRequest* r, int32_t status);                               // 00080570
D1_GAME_ABI uint32_t file_open(const char* name, uint16_t mode, uint64_t, uint64_t, uint64_t, int32_t* status);  // 000805a0
D1_GAME_ABI bool file_close(uint32_t handle, int32_t* status);                                         // 00080610
D1_GAME_ABI bool file_delete(const char* name, int32_t* status);                                       // 00080640
D1_GAME_ABI bool file_read(int32_t priority, FileOperation* op, uint32_t handle, void* dst, uint64_t count,
                           int32_t* status);                                                            // 00080670
D1_GAME_ABI bool file_write(FileRequest* r, int32_t* status);                                          // 00080740
D1_GAME_ABI bool directory_delete(const char* name, int32_t* status);                                  // 000807f0
D1_GAME_ABI uint32_t file_error(uint32_t status);                                                      // 00080820
D1_GAME_ABI bool file_handle_valid(int32_t handle);                                                    // 00080950
D1_GAME_ABI void file_device_wait();                                                                   // 00080960
D1_GAME_ABI void file_operation_prepare(uint16_t request, FileOperation* op, uint32_t count, uint32_t offset,
                                        uint32_t offset_high);                                          // 00080970
D1_GAME_ABI int64_t file_size(uint32_t handle, int32_t* status);                                       // 000809f0
D1_GAME_ABI void file_operation_result(const FileRequest* r, int32_t* count, int32_t* status);         // 00080a20
D1_GAME_ABI bool file_operation_ok(int32_t count, int32_t status);                                     // 00080a30

// The generic layer's requests.
D1_GAME_ABI void file_request_read(uint64_t request);    // 0007ee40
D1_GAME_ABI void file_request_write(uint32_t request);   // 0007f280
D1_GAME_ABI void file_request_delete(uint32_t request);  // 0007f3e0

// 0008a1a0: mounts temporary storage (mode 0 checked with a test write and the free space, else mode 1).
D1_GAME_ABI uint64_t temp_storage_mount(bool skip_check);

}  // namespace d1::engine
