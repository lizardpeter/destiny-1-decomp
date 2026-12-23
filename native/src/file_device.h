#pragma once
// The PC file device: the one host file service under the engine's platform file layer (P0077, enhanced/.../
// engine/io/file_platform.cpp).
// Files are host files (pc_file.h) behind the bounded worker queue (pc_file_queue.h); paths are the engine's
// own vocabulary ("/app0/...", "/temp0/...", "/data/..."), resolved under the game folder (read only) and the
// data folder by pc_mount_adapter.h with containment checks (pc_paths.h).
#include "pc_file_service.h"
#include "pc_mount_adapter.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

namespace d1::file_device {

// Created once at startup, before game code runs.
void prepare(const std::filesystem::path& assets, const std::filesystem::path& data);
pc_io::Service& service();

// The engine path's root and relative path. For writing, the mount's directory (temp0, data, ...) is created.
std::optional<pc_io::RetailPath> resolve(const char* name, bool writing, std::error_code& ec);

// The engine's file calls, on the service. Ids are the service's (nonzero, never reused); 0 is failure, with
// ec set.
uint32_t open(const char* name, pc_io::OpenOptions options, std::error_code& ec);
bool close(uint32_t file);
int64_t size(uint32_t file, std::error_code& ec);
// Removes a file or an empty directory (any), or only a directory.
std::error_code remove(const char* name, bool directory_only);
uint64_t write(uint32_t file, const void* data, uint64_t count, std::error_code& ec);  // at the file's cursor
// Positional, asynchronous: the callback runs on the device's callback thread once the transfer is done.
// The caller keeps the buffer alive until then.
uint32_t read_at(uint32_t file, uint64_t offset, void* dst, uint64_t count, pc_io::Queue::Callback done,
                 std::error_code& ec);
uint32_t write_at(uint32_t file, uint64_t offset, const void* src, uint64_t count, pc_io::Queue::Callback done,
                  std::error_code& ec);
// The bytes an operation moved, and its retirement (its id is not reused).
uint64_t operation_bytes(uint32_t operation);
bool retire(uint32_t operation);
// Outstanding work finished, callbacks included.
void drain();
// At the file's cursor: what was read (0 at the end), and the cursor moved (origin 0 set, 1 current, 2 end).
uint64_t read(uint32_t file, void* dst, uint64_t count, std::error_code& ec);
int64_t seek(uint32_t file, int64_t offset, int origin, std::error_code& ec);
std::error_code sync(uint32_t file);
std::error_code resize(uint32_t file, uint64_t bytes);  // cut off there, or filled up to there with zeros
// At an offset, on the calling thread; the cursor stays where it is. The bytes moved (fewer than asked: the end).
uint64_t read_from(uint32_t file, uint64_t offset, void* dst, uint64_t count, std::error_code& ec);
uint64_t write_to(uint32_t file, uint64_t offset, const void* src, uint64_t count, std::error_code& ec);

// Paths. A stat: the size, the modification time in nanoseconds since 1970, whether it is a directory, and whether it
// can't be written (all of the game folder can't).
struct Stat {
    uint64_t size = 0;
    int64_t modified_ns = 0;
    bool directory = false;
    bool read_only = false;
};
std::optional<Stat> stat(const char* name, std::error_code& ec);
std::optional<Stat> stat_file(uint32_t file, std::error_code& ec);  // an open one's (its time in whole seconds)
std::error_code unlink(const char* name);              // a file
std::error_code truncate(const char* name);            // an existing file to 0 bytes
std::error_code rename(const char* from, const char* to);
std::error_code set_read_only(const char* name, bool read_only);
std::error_code set_modified(const char* name, int64_t seconds);  // since 1970
std::error_code mkdir(const char* name);               // one directory; one that exists: file_exists
std::error_code rmdir(const char* name);               // an empty directory

// Directories: an open one's entries one at a time (never "." or ".."), in the host's order. Ids are
// nonzero, never reused, and their own (not file ids).
struct Entry {
    enum class Kind { file, directory, other };
    std::string name;
    Kind kind = Kind::other;
};
uint32_t open_directory(const char* name, std::error_code& ec);
bool next_entry(uint32_t directory, Entry& e);  // false at the end, or when the listing fails
bool close_directory(uint32_t directory);

// The game's C library numbers errno as FreeBSD does: a host condition's number there (EIO for one it has no
// number for).
int32_t game_errno(const std::error_code& ec);

// A directory made if missing; with empty, everything in it removed first.
std::error_code make_directory(const char* name, bool empty);
// The free space under the data folder, in KiB.
uint64_t free_kib();

// Called first on a host thread that runs engine code from a device callback: its engine thread block.
void enter_engine_thread(const char* name);

}  // namespace d1::file_device
