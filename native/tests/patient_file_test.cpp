// Files another program holds for a moment (patient_file.h), as a virus scanner does with one just written: the game's file
// device and the trophies' store wait for it instead of failing. (Only Windows refuses; elsewhere the same calls just pass.)
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#include "pc_paths.h"
#include "trophy_store.h"

#if defined(_WIN32)
#include <windows.h>
#endif

namespace fs = std::filesystem;
static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what), ++failures;
}
// The file open without sharing anything, for ms after this returns.
class Held {
public:
    Held(const fs::path& p, int ms) {
#if defined(_WIN32)
        const HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        check(h != INVALID_HANDLE_VALUE, "the test holds the file");
        let_go_ = std::thread([h, ms] { Sleep(DWORD(ms)), CloseHandle(h); });
#endif
    }
    ~Held() {
        if (let_go_.joinable()) let_go_.join();
    }
private:
    std::thread let_go_;
};
static void put(const fs::path& p, const char* text) { std::ofstream(p, std::ios::binary) << text; }
static std::string all(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const fs::path root = argv[1];
    fs::remove_all(root);
    fs::create_directories(root / "assets"), fs::create_directories(root / "data");
    using namespace d1;
    const pc_io::Paths paths(root / "assets", root / "data");
    const fs::path file = root / "data" / "test.dat";
    std::error_code ec;
    {  // (temp_storage_mount, 0008a1a0: written, closed and deleted at once; were it refused, the storage would be emptied)
        put(file, "testing");
        Held held(file, 60);
        check(paths.remove_file("test.dat", ec) && !ec && !fs::exists(file), "a held file is deleted");
    }
    {
        put(file, "before");
        Held held(file, 60);
        pc_io::OpenOptions o;
        o.access = pc_io::Access::write, o.create = o.truncate = true;
        const auto f = paths.open(pc_io::Root::user_data, "test.dat", o, ec);
        check(f && !ec && f->write("after", 5).bytes == 5, "a held file is opened");
    }
    check(all(file) == "after", "and written");
    {
        const fs::path trophies = root / "data" / "trophies.txt";
        TrophyStore s;
        bool platinum;
        check(s.load(trophies), "no trophies yet");
        s.earn(1, 100, platinum);
        check(s.save(), "saved");
        {
            Held held(trophies, 60);
            s.earn(2, 200, platinum);
            check(s.save(), "saved over a held file");
        }
        Held held(trophies, 60);
        TrophyStore again;
        check(again.load(trophies) && again.count() == 2, "read from a held file");
    }
#if defined(_WIN32)
    {  // held for good: a failure, after a while
        put(file, "x");
        Held held(file, 1500);
        const ULONGLONG from = GetTickCount64();
        check(!paths.remove_file("test.dat", ec) && ec, "a file never let go is not deleted");
        const ULONGLONG took = GetTickCount64() - from;
        check(took >= 200 && took < 1200, "it is given up in good time");
    }
#endif
    const auto missing = std::chrono::steady_clock::now();
    check(!paths.open(pc_io::Root::user_data, "none", {}, ec) && ec == std::errc::no_such_file_or_directory, "a missing file");
    check(std::chrono::steady_clock::now() - missing < std::chrono::milliseconds(100), "is not waited for");
    fs::remove_all(root);
    std::printf("patient file: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
