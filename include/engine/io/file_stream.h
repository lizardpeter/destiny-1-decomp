// The engine's descriptor file API (0008c900..0008d140): stdio-like calls on descriptors and paths, used by
// its storage layer (0008a..0008b: save data, config, caches) and a few others (000ac8xx). A path goes
// through the engine's path translation (000886e0) first, except for fs_open_native. On the console these
// are the kernel's file calls (descriptors, FreeBSD stat, Sony status codes, which the engine also stores
// in errno, B0226); on the PC (P0078) the PC file device's (native/src/file_device.h).
// Names and the file path are made up (records/names.tsv).
#pragma once
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// Open modes: 2 read; 4 write (with 8: append); 0x20 read and write (with 0x10: keep the contents; with 8:
// append); else read.
D1_GAME_ABI int32_t fs_open(const char* path, uint32_t mode);                                // 0008c900
D1_GAME_ABI int32_t fs_open_native(const char* path, uint32_t mode);                         // 0008c9b0
D1_GAME_ABI int32_t fs_close(int32_t fd);                                                    // 0008ca60
D1_GAME_ABI int64_t fs_read(void* dst, int64_t size, int64_t count, int32_t fd);            // 0008ca70 (bytes)
D1_GAME_ABI int64_t fs_write(const void* src, int64_t size, int64_t count, int32_t fd);     // 0008cab0 (bytes)
D1_GAME_ABI char* fs_gets(char* buf, int64_t n, int32_t fd);                                 // 0008caf0
D1_GAME_ABI int64_t fs_puts(const char* s, int32_t fd);                                      // 0008cc40
D1_GAME_ABI bool fs_unlink(const char* path);                                                // 0008cc90
D1_GAME_ABI bool fs_truncate(uint64_t, const char* path);                                    // 0008ccf0
D1_GAME_ABI bool fs_rename(const char* from, const char* to);                                // 0008cd50
D1_GAME_ABI void fs_sync(int32_t fd);                                                        // 0008cdd0
D1_GAME_ABI bool fs_at_end(int32_t fd);                                                      // 0008cdf0
D1_GAME_ABI bool fs_seek(int32_t fd, int64_t offset, int32_t whence);                       // 0008ce80
D1_GAME_ABI int64_t fs_tell(int32_t fd);                                                     // 0008cea0
D1_GAME_ABI bool fs_exists(const char* path);                                                // 0008ced0
D1_GAME_ABI bool fs_mkdir(const char* path);                                                 // 0008cf30
D1_GAME_ABI bool fs_rmdir(const char* path);                                                 // 0008cf90
D1_GAME_ABI bool fs_size(const char* path, int64_t* out);                                    // 0008d000
D1_GAME_ABI bool fs_modified_us(const char* path, int64_t* out);                             // 0008d080
D1_GAME_ABI bool fs_copy(const char* from, const char* to, int32_t overwrite);              // 0008d140

}  // namespace d1::engine
