// The engine's directory walker (0008d4b0 open, 0008d710 next, 0008d680 close) and its storage-root helpers
// (000870a0..000877d0). A walk lists a directory's entries matching a pattern, depth first into
// subdirectories (up to eight levels) when asked; each level holds an open directory. On the console a level
// is a kernel descriptor with its FreeBSD dirent buffer (sized by the directory's st_blksize), parsed here;
// on the PC (P0080) the PC file device's directory (native/src/file_device.h), no buffer.
// The storage root is where the engine keeps its own files: on the console the game folder when it is
// writable by everyone (mode 0777: a development kit), else temporary storage (0008a3d0); on the PC
// temporary storage (the game folder is never written).
// Names and the file path are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

struct DirectoryLevel {
    uint8_t* buffer;  // the console's dirent buffer (null on the PC)
    uint32_t pos;     // the next record in it
    uint32_t len;     // the bytes the last read put there
};
// Flags: 1 into subdirectories; 2 or 4 lists directories too (2 alone: only directories).
struct DirectoryWalk {
    uint32_t flags;           // +0x000
    int32_t depth;            // +0x004 the level in hand (-1: done)
    uint32_t block_size;      // +0x008 the console's dirent buffer size (st_blksize; unused on the PC)
    uint8_t path[0x108];      // +0x00c the engine path object of the level in hand
    char pattern[0x100];      // +0x114 ("*": everything)
    int32_t fd[8];            // +0x214 each level's directory (-1: none)
    uint8_t unknown_234[4];
    DirectoryLevel level[8];  // +0x238
};
static_assert(offsetof(DirectoryWalk, path) == 0x0c && offsetof(DirectoryWalk, pattern) == 0x114);
static_assert(offsetof(DirectoryWalk, fd) == 0x214 && offsetof(DirectoryWalk, level) == 0x238);
static_assert(sizeof(DirectoryWalk) == 0x2b8);

// A place the engine keeps files: kind 3, a path.
struct StorageLocation {
    int32_t kind;
    char path[0x100];
};

D1_GAME_ABI void directory_walk_open(uint32_t flags, const void* path, const char* pattern, DirectoryWalk* w);  // 0008d4b0
D1_GAME_ABI void directory_walk_close(DirectoryWalk* w);                                                         // 0008d680
D1_GAME_ABI bool directory_walk_next(DirectoryWalk* w, void* out, void* info);                                   // 0008d710

D1_GAME_ABI bool storage_root(StorageLocation* out, bool* game_folder);  // 000870a0
D1_GAME_ABI bool storage_make_datamine(StorageLocation* out);           // 00087230 (true: mkdir failed)
D1_GAME_ABI bool storage_make_core_saves(StorageLocation* out);         // 00087380
D1_GAME_ABI bool storage_make_temp_folder(StorageLocation* out);        // 000874e0
D1_GAME_ABI void storage_check_test_data();                             // 00087660
D1_GAME_ABI bool host_share_present();                                  // 000877d0

}  // namespace d1::engine
