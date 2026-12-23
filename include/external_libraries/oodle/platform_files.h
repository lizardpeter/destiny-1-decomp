// Oodle's platform files (radrtl): the table of file functions at 01a11840 that its file queue calls (copied to 02f68d48 at
// the start, 01270620), and that its log opens its file with. The game hands Oodle no file to read and starts it without a
// log, so none of these was seen to run in it. On the PC (P0113) they are the PC file device's. All names are made up
// (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::oodle {

struct File {
    int32_t error;  // 0, or the first failed transfer's (later ones overwrite it; it is never cleared)
    uint32_t id;    // the platform's: 0 is taken for none
};
static_assert(sizeof(File) == 8);

enum FileFlags : uint32_t { kDirectory = 1, kReadOnly = 2 };
struct FileInfo {
    uint32_t flags;
    uint32_t pad_04;
    int64_t size;      // -1: not known
    int64_t modified;  // seconds since 1970
};
static_assert(sizeof(FileInfo) == 0x18);

enum FileAccess : int32_t { kRead = 1, kWriteNew = 2, kReadWrite = 3 };
constexpr uint32_t kMustNotExist = 4;  // of file_open's flags, with kWriteNew

// What an error means (its text is at 01a11920 + 8 * this).
enum FileErrorKind : uint32_t { kNoError = 0, kNotFound = 2, kRefused = 3, kBadMemory = 4, kDeviceError = 5, kOtherError = 12 };

// The console's list of a directory: its entries as the kernel gave them.
struct Directory {
    int32_t bytes;
    uint32_t pad_04;
    uint8_t* next;
    uint8_t entries[8];
};
static_assert(offsetof(Directory, entries) == 0x10);

constexpr uint64_t kLastErrorTls = 0x01a200b0;  // int64: where the thread's last error is, from its thread pointer
inline int32_t& last_error() {
    return *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(guest_thread_pointer()) + image_global<int64_t>(kLastErrorTls));
}
// the library's memory, and its string copy (cut to `size`, always ended)
inline void* allocate(uint64_t n) { return game_function<D1_GAME_ABI void*(uint64_t)>(0x01278690)(n); }
inline void release(void* p) { game_function<D1_GAME_ABI void(void*)>(0x012787b0)(p); }
inline void release_sized(void* p, uint64_t n) { game_function<D1_GAME_ABI void(void*, uint64_t)>(0x012787f0)(p, n); }
inline void copy_text(char* to, const char* from, int32_t size) {
    game_function<D1_GAME_ABI int32_t(char*, const char*, int32_t)>(0x012781b0)(to, from, size);
}

// The first argument is the table itself; none of them reads it. Those that give a uint32_t give 1 when it worked.
D1_GAME_ABI uint32_t file_error_kind(void* table, uint32_t error);                               // 01274d20
D1_GAME_ABI void file_error_text(void* table, uint32_t error, char* text, int32_t size);         // 012756d0
// 01274dd0: *alignment is what the offsets and counts of its transfers must be multiples of (1)
D1_GAME_ABI File* file_open(void* table, const char* name, int32_t access, uint32_t flags, int64_t size, int32_t* alignment);
D1_GAME_ABI uint32_t file_close(void* table, File* f, const char* name, int64_t size);           // 01274e70: cut to size unless < 0
D1_GAME_ABI uint32_t file_resize(void* table, File* f, int64_t size);                            // 01274ef0
D1_GAME_ABI uint32_t file_info(void* table, File* f, FileInfo* info);                            // 01274f40
D1_GAME_ABI uint32_t file_info_of(void* table, const char* name, FileInfo* info);                // 01275020
D1_GAME_ABI uint32_t file_set_info(void* table, const char* name, uint32_t flags, int64_t modified);  // 01275100: -1: left as it is
D1_GAME_ABI uint32_t file_read(void* table, File* f, int64_t offset, int32_t count, void* to, int32_t* got);  // 012751a0
D1_GAME_ABI uint32_t file_write(void* table, File* f, int64_t offset, int32_t count, const void* from);       // 012751f0
D1_GAME_ABI uint32_t file_make_writable(void* table, const char* name);                          // 01275250
D1_GAME_ABI uint32_t file_delete(void* table, const char* name);                                 // 01275290: also when there is none
D1_GAME_ABI uint32_t file_rename(void* table, const char* from, const char* to, int32_t replace);  // 012752d0
D1_GAME_ABI void* directory_open(void* table, const char* name);                                 // 01275340
D1_GAME_ABI void directory_close(void* table, void* directory);                                  // 01275490
// 012754a0: the next entry's name (unless null) and what it is (unless null); `path` goes in front of the name for that
D1_GAME_ABI uint32_t directory_next(void* table, void* directory, const char* path, char* name, int32_t size, FileInfo* info);
D1_GAME_ABI uint32_t directory_make(void* table, const char* name);                              // 01275680: also when it is there

}  // namespace d1::oodle
