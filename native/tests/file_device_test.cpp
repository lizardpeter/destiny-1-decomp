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
    {
        // at an offset, on this thread, with the cursor left alone; cut and filled up; what is known of an open file
        d1::pc_io::OpenOptions x;
        x.access = d1::pc_io::Access::read_write, x.create = x.exclusive = true;
        const uint32_t g = fd::open("/data/d/c.bin", x, ec);
        check(g && !fd::open("/data/d/c.bin", x, ec) && ec == std::errc::file_exists, "make a file once");
        check(fd::write_to(g, 3, "xyz", 3, ec) == 3 && !ec, "write at an offset");
        char c[8] = "1234567";
        check(fd::read_from(g, 2, c, 7, ec) == 4 && !ec && !std::memcmp(c, "\0xyz", 4) && c[4] == '5', "read at an offset, to the end");
        check(fd::read_from(g, 99, c, 1, ec) == 0 && !ec && fd::seek(g, 0, 1, ec) == 0, "past the end; the cursor stays");
        check(!fd::resize(g, 4) && fd::size(g, ec) == 4 && !fd::resize(g, 9) && fd::size(g, ec) == 9, "cut and fill up");
        check(fd::read_from(g, 3, c, 6, ec) == 6 && !std::memcmp(c, "x\0\0\0\0\0", 6), "what is filled up is zeros");
        check(fd::resize(g, ~0ull) == std::errc::invalid_argument, "a size below nothing");
        const auto open_one = fd::stat_file(g, ec);
        check(open_one && open_one->size == 9 && !open_one->read_only && !open_one->directory, "stat an open file");
        check(fd::close(g) && !fd::stat_file(g, ec) && ec == std::errc::bad_file_descriptor, "stat a closed file");
        check(fd::resize(g, 0) == std::errc::bad_file_descriptor && !fd::write_to(g, 0, "x", 1, ec) && ec, "use a closed file");
        const uint32_t r = fd::open("/data/d/c.bin", {}, ec);
        check(r && fd::resize(r, 0) == std::errc::bad_file_descriptor && fd::close(r), "cut a file open for reading");
        check(!fd::set_modified("/data/d/c.bin", 1000000000) && fd::stat("/data/d/c.bin", ec)->modified_ns == 1000000000000000000, "set the time");
        check(!fd::set_read_only("/data/d/c.bin", true) && fd::stat("/data/d/c.bin", ec)->read_only, "make it read only");
        check(!fd::set_read_only("/data/d/c.bin", false) && !fd::stat("/data/d/c.bin", ec)->read_only, "and writable");
        check(fd::set_read_only("/app0", false) == std::errc::read_only_file_system && fd::stat("/app0", ec)->read_only, "the game folder stays");
        check(fd::set_modified("/data/none", 1) == std::errc::no_such_file_or_directory, "set a missing file's time");
        check(!fd::unlink("/data/d/c.bin"), "unlink it");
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
