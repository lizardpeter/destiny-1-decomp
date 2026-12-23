// Havok's base library (hkBase 2012.2) on the platform: its files (hkOrbisFileSystem, hkOrbisStreamReader,
// hkOrbisStreamWriter), its clock, and the end of its objects that hold a critical section. On the PC they are the PC's:
// P0111 (files), P0112 (the rest). The class names are the executable's (RTTI, its own file
// names); the function and field names are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::havok {

// ---- memory: the thread's heap (hkMemoryRouter +0x58), whose virtual calls take the size on freeing, too
inline void** heap() {
    const auto slot = static_cast<uint8_t*>(guest_thread_pointer()) + image_global<int64_t>(0x01a1f268);
    return *reinterpret_cast<void***>(*reinterpret_cast<uint8_t**>(slot) + 0x58);
}
template <class F>
F* method(const void* object, size_t at) {
    return reinterpret_cast<F*>((*static_cast<const uint64_t* const*>(object))[at / 8]);
}
inline void* heap_take(int32_t size) {
    void** h = heap();
    return method<D1_GAME_ABI void*(void*, int32_t)>(h, 0x10)(h, size);
}
inline void heap_give(void* p, int32_t size) {
    void** h = heap();
    method<D1_GAME_ABI void(void*, void*, int32_t)>(h, 0x18)(h, p, size);
}

// ---- files
// (every object starts with its virtual table, its size and its number of references: hkReferencedObject)
enum OpenFlags : uint32_t { kBuffered = 1, kTruncate = 2 };
enum Seek : int32_t { kFromStart, kFromHere, kFromEnd };
// hkResult is an int: 0 success, 1 failure.

struct Stream {
    const void* vtable;
    uint16_t size;       // 0xffff: the class's own
    int16_t references;
    int32_t handle;  // +0x0c: -1 closed
    uint8_t good;    // +0x10: a reader's: the last call worked; a writer's: the handle is its own
    uint8_t pad_11[7];
};
static_assert(sizeof(Stream) == 0x18);
constexpr uint64_t kWriterVtable = 0x019efb10, kReaderVtable = 0x019efb90, kListingVtable = 0x019eee50;

struct Listing {  // the file system's Iterator::Impl
    const void* vtable;
    uint16_t size;
    int16_t references;
    uint8_t open;       // +0x0c
    uint8_t pad_0d[3];
    void* file_system;  // +0x10
    uint64_t directory;  // +0x18: hkStringPtr (bit 0: its own copy)
    uint64_t ending;     // +0x20: hkStringPtr: "*" and what names must end with, or none
    uint32_t handle;     // +0x28: 0 closed
    uint32_t pad_2c;
    void* buffer;  // +0x30: FIOS's, 64 KiB
};
static_assert(sizeof(Listing) == 0x38);
constexpr int32_t kListingBuffer = 0x10000;

struct Entry {  // hkFileSystem::Entry
    void* file_system;
    uint64_t path;         // hkStringPtr
    int64_t modified;      // nanoseconds since 1970
    uint64_t size;
    uint32_t kind;         // 1 file, 2 directory
};
struct PathText {  // hkStringBuf
    char* text;
    int32_t size;      // with the terminator
    uint32_t capacity;  // bit 31: the text is in place, not to be freed
    char in_place[0x80];
};
static_assert(sizeof(PathText) == 0x90);

// The library's own helpers.
inline void entry_set(Entry* e, void* fs, const char* path, uint32_t kind, int64_t modified, uint64_t size) {
    game_function<D1_GAME_ABI void(Entry*, void*, const char*, uint32_t, int64_t, uint64_t)>(0x00c3a2f0)(
        e, fs, path, kind, modified, size);
}
// Neither "", "." nor "..", and the ending (null: any) fits.
inline bool name_listed(const char* name, uint64_t ending) {
    return game_function<D1_GAME_ABI bool(const char*, uint64_t)>(0x00c3a360)(name, ending & ~1ull);
}
inline void string_set(uint64_t* s, const char* text) {
    game_function<D1_GAME_ABI void(uint64_t*, const char*)>(0x00c2e510)(s, text);
}
inline void string_clear(uint64_t* s) { game_function<D1_GAME_ABI void(uint64_t*)>(0x00c2e5d0)(s); }
// directory/name in t.
inline const char* path_join(PathText* t, const uint64_t* directory, const char* name) {
    game_function<D1_GAME_ABI void(PathText*, const uint64_t*)>(0x00c39b20)(t, directory);
    return *game_function<D1_GAME_ABI char**(PathText*, const char*, const char*, const char*)>(0x00c39e30)(
        t, name, nullptr, nullptr);
}
inline void path_free(PathText* t) {
    if (int32_t(t->capacity) < 0) return;
    void* a = &image_global<uint8_t>(0x0291f090);
    method<D1_GAME_ABI void(void*, char*, uint32_t)>(a, 0x28)(a, t->text, t->capacity & 0x3fffffff);
}
// A warning through the library's error handler (HK_WARN, 312376de at hkOrbisStreamWriter.cpp:58).
inline void warn_read_only() {
    uint8_t stream[0x18];
    char text[0x200];
    game_function<D1_GAME_ABI void(void*, char*, int32_t)>(0x00c30e00)(stream, text, sizeof text);
    game_function<D1_GAME_ABI void*(void*, const char*)>(0x00c3da70)(stream, &image_global<const char>(0x0169b7a6));
    game_function<D1_GAME_ABI void(uint32_t, const char*, const char*, int32_t)>(0x00c30fc0)(
        0x312376de, text, &image_global<const char>(0x0169b7d7), 0x3a);
    game_function<D1_GAME_ABI void(void*)>(0x00c3d9f0)(stream);
}

D1_GAME_ABI Stream* file_system_open_reader(void* fs, const char* path, uint32_t flags);   // 00c37560
D1_GAME_ABI Stream* file_system_open_writer(void* fs, const char* path, uint32_t flags);   // 00c37590
D1_GAME_ABI int32_t file_system_remove(void* fs, const char* path);                        // 00c375d0
D1_GAME_ABI int32_t file_system_make_directory(void* fs, const char* path);                // 00c375f0
D1_GAME_ABI int32_t file_system_stat(void* fs, const char* path, Entry* out);              // 00c37610
D1_GAME_ABI Listing* file_system_list(void* fs, const char* path, const char* ending);     // 00c37690
D1_GAME_ABI void listing_delete(Listing* l);                                               // 00c37790
D1_GAME_ABI bool listing_next(Listing* l, Entry* out);                                     // 00c37830
D1_GAME_ABI void listing_destroy(Listing* l);                                              // 00c379c0
D1_GAME_ABI Stream* writer_open(const char* path, uint64_t, uint16_t mode);                // 00c3e6b0
D1_GAME_ABI void writer_delete(Stream* s);                                                 // 00c3e790
D1_GAME_ABI void writer_destroy(Stream* s);                                                // 00c3e800
D1_GAME_ABI int32_t writer_write(Stream* s, const void* data, int32_t count);              // 00c3e840
D1_GAME_ABI void writer_flush(Stream* s);                                                  // 00c3e930
D1_GAME_ABI bool writer_good(const Stream* s);                                             // 00c3e940
D1_GAME_ABI int32_t writer_seek(Stream* s, int32_t offset, int32_t from);                  // 00c3e960
D1_GAME_ABI int64_t stream_tell(Stream* s);                                                // 00c3e980
D1_GAME_ABI Stream* reader_open(const char* path);                                         // 00c3e990
D1_GAME_ABI void reader_delete(Stream* s);                                                 // 00c3ea70
D1_GAME_ABI void reader_destroy(Stream* s);                                                // 00c3eae0
D1_GAME_ABI int32_t reader_read(Stream* s, void* to, int32_t count);                       // 00c3eb20
D1_GAME_ABI int32_t reader_peek(Stream* s, void* to, int32_t count);                       // 00c3eb60
D1_GAME_ABI int32_t reader_seek(Stream* s, int32_t offset, int32_t from);                  // 00c3ebc0

// ---- the rest. The semaphore (00c40900..00c40bb0) and the critical section's start (010137b0) are P0118's
// (external_libraries/havok/platform_thread.h): a critical section's first eight bytes are its mutex.
// The objects whose end destroys a critical section of theirs.
D1_GAME_ABI void free_list_allocator_destroy(uint8_t* a);  // 00c35430: hkFreeListAllocator
D1_GAME_ABI void solver_allocator_destroy(uint8_t* a);     // 00c388e0, 00c38950: hkSolverAllocator, compiled twice
D1_GAME_ABI void solver_allocator_destroy_2(uint8_t* a);
D1_GAME_ABI void job_queue_destroy(uint8_t* q);            // 00c3bd20: hkJobQueue

// ---- the clock: hkSystemClock's ticks and how many there are in a second
D1_GAME_ABI uint64_t clock_ticks();      // 00c390c0
D1_GAME_ABI uint64_t clock_frequency();  // 00c390d0

}  // namespace d1::havok
