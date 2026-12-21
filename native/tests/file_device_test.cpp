// The PC file device's descriptor and path calls (file_device.h) on a real folder: what the engine's
// descriptor file API (P0079) relies on.
#include "file_device.h"
#include "runtime.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

namespace d1 {
Runtime& rt() { static Runtime r; return r; }
struct HostThread {};
HostThread* host_thread_self_named(const char*) { static HostThread t; return &t; }
void register_guest_thread(const char*) {}
void* tls_create_thread_block() { return nullptr; }
void tls_set_current(void*) {}
void log(const char*, ...) {}
namespace os { void set_thread_name(const char*) {} }
}  // namespace d1

namespace {
void check(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "file device: %s failed\n", what); std::exit(1); }
}
}  // namespace

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    namespace fd = d1::file_device;
    check(argc == 2, "usage");
    const fs::path root = argv[1];
    fs::remove_all(root);
    check(fs::create_directories(root / "assets") && fs::create_directories(root / "data"), "folders");
    fd::prepare(root / "assets", root / "data");
    std::error_code ec;
    d1::pc_io::OpenOptions w;
    w.access = d1::pc_io::Access::read_write, w.create = w.truncate = true, w.permissions = 0777;
    const uint32_t f = fd::open("/data/a.txt", w, ec);
    check(f && !ec, "open for writing");
    check(fd::write(f, "one\ntwo\n", 8, ec) == 8 && !ec, "write at the cursor");
    check(fd::seek(f, 0, 1, ec) == 8, "tell");
    check(fd::seek(f, 4, 0, ec) == 4, "seek from the start");
    char b[8] = {};
    check(fd::read(f, b, 8, ec) == 4 && !ec && std::string(b, 4) == "two\n", "read to the end");
    check(fd::read(f, b, 8, ec) == 0 && !ec, "read at the end");
    check(fd::seek(f, -1, 2, ec) == 7, "seek from the end");
    fd::seek(f, -100, 1, ec);
    check(ec == std::errc::invalid_argument, "seek before the start");
    check(!fd::sync(f), "sync");
    check(fd::close(f) && !fd::close(f), "close once");
    fd::read(f, b, 1, ec);
    check(ec == std::errc::bad_file_descriptor, "read a closed file");
    const auto st = fd::stat("/data/a.txt", ec);
    check(st && st->size == 8 && !st->directory && st->modified_ns > 0, "stat a file");
    check(!fd::stat("/data/none", ec) && ec == std::errc::no_such_file_or_directory, "stat a missing file");
    check(!fd::mkdir("/data/d") && fd::mkdir("/data/d") == std::errc::file_exists, "mkdir once");
    check(fd::stat("/data/d", ec)->directory, "stat a directory");
    check(!fd::rename("/data/a.txt", "/data/d/b.txt"), "rename into a directory");
    {
        // a directory's entries, one at a time: no "." or "..", files and directories told apart
        check(!fd::mkdir("/data/d/sub"), "mkdir a subdirectory");
        const uint32_t dir = fd::open_directory("/data/d", ec);
        check(dir && !ec, "open a directory");
        fd::Entry e;
        int files = 0, dirs = 0;
        while (fd::next_entry(dir, e)) {
            check(e.name != "." && e.name != "..", "no dot entries");
            if (e.name == "b.txt") files += e.kind == fd::Entry::Kind::file;
            if (e.name == "sub") dirs += e.kind == fd::Entry::Kind::directory;
        }
        check(files == 1 && dirs == 1 && !fd::next_entry(dir, e), "the listing, then its end");
        check(fd::close_directory(dir) && !fd::close_directory(dir) && !fd::next_entry(dir, e), "close once");
        check(!fd::open_directory("/data/none", ec) && ec, "open a missing directory");
        check(!fd::rmdir("/data/d/sub"), "rmdir the subdirectory");
    }
    check(fd::rmdir("/data/d") == std::errc::directory_not_empty, "rmdir a full directory");
    check(!fd::truncate("/data/d/b.txt") && fd::stat("/data/d/b.txt", ec)->size == 0, "truncate");
    check(!fd::unlink("/data/d/b.txt") && fd::unlink("/data/d/b.txt") == std::errc::no_such_file_or_directory, "unlink once");
    check(!fd::rmdir("/data/d") && fd::rmdir("/data/d") == std::errc::no_such_file_or_directory, "rmdir once");
    check(fd::game_errno(std::make_error_code(std::errc::directory_not_empty)) == 66 &&
              fd::game_errno(std::make_error_code(std::errc::no_such_file_or_directory)) == 2,
          "FreeBSD errno numbers");
    fd::drain();
    fs::remove_all(root);
    std::puts("file device: descriptors, cursor, seek, sync, stat, directory listing, mkdir / rmdir, rename, truncate, unlink passed");
}
