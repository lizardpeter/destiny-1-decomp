// The executable's stdio and iostream imports (pc_libc_stdio.h), called through the entries the game gets (System V
// calls), on a real folder and with standard output and error sent to files. That they behave as libc.prx's do is
// tests/replay/verify_libc_stdio.py; this runs on Windows too.
#include "pc_libc_stdio.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include "file_device.h"
#include "nid.h"
#include "os.h"
#include "runtime.h"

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
namespace fs = std::filesystem;
int g_report = 2;  // the real standard error, kept while descriptor 2 is a file
void check(bool ok, const char* what) {
    if (ok) return;
    const std::string text = std::string("stdio: ") + what + " failed\n";
    if (write(g_report, text.data(), unsigned(text.size())) < 0) std::abort();
    std::_Exit(1);
}
template <class F> F entry(const char* name) {
    void* p = d1::native_stdio_import(d1::nid_of(name), false);
    check(p, name);
    return reinterpret_cast<F>(p);
}
void* object(const char* name) {
    void* p = d1::native_stdio_import(d1::nid_of(name), true);
    check(p, name);
    return p;
}
std::string text_of(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
using Open = void* (D1_SYSV*)(const char*, const char*);
using OnStream = int32_t (D1_SYSV*)(void*);
using Fread = uint64_t (D1_SYSV*)(void*, uint64_t, uint64_t, void*);
using Fwrite = uint64_t (D1_SYSV*)(const void*, uint64_t, uint64_t, void*);
using Seek = int32_t (D1_SYSV*)(void*, int64_t, int32_t);
using Tell = int64_t (D1_SYSV*)(void*);
using Puts = int32_t (D1_SYSV*)(const char*);
using Fputs = int32_t (D1_SYSV*)(const char*, void*);
using Perror = void (D1_SYSV*)(const char*);
using Printf = int32_t (D1_SYSV*)(const char*, ...);
using Fprintf = int32_t (D1_SYSV*)(void*, const char*, ...);
using List = int32_t (D1_SYSV*)(const char*, const void*);
using ListOn = int32_t (D1_SYSV*)(void*, const char*, const void*);
using Get = int32_t (D1_SYSV*)();
using User = void (D1_SYSV*)(void*);
}  // namespace

int main(int argc, char** argv) {
    check(argc == 2, "usage");
    const fs::path root = argv[1];
    fs::remove_all(root);
    check(fs::create_directories(root / "assets") && fs::create_directories(root / "data"), "folders");
    std::ofstream(root / "assets" / "read.txt", std::ios::binary) << "first\r\nsecond\n\x1a" "end";
    d1::file_device::prepare(root / "assets", root / "data");

    const auto fopen = entry<Open>("fopen");
    const auto fclose = entry<OnStream>("fclose"), fflush = entry<OnStream>("fflush"), ferror = entry<OnStream>("ferror"),
               fgetc = entry<OnStream>("fgetc");
    const auto fread = entry<Fread>("fread");
    const auto fwrite = entry<Fwrite>("fwrite");
    const auto fseek = entry<Seek>("fseek"), fseeko = entry<Seek>("fseeko");
    const auto ftell = entry<Tell>("ftell"), ftello = entry<Tell>("ftello");
    const auto fputs = entry<Fputs>("fputs");
    const auto fprintf = entry<Fprintf>("fprintf");

    // reading, as the executable does it: the size by a seek to the end, then the whole file
    errno = 0;
    check(!fopen("/app0/none", "rb") && errno == 2, "a missing file");
    check(!fopen("/app0/read.txt", "r+b") && errno == 30, "writing in the game folder");
    check(!fopen("/app0/read.txt", "") && errno == 22, "an empty mode");
    errno = 77;
    void* f = fopen("/app0/read.txt", "rb");
    check(f && errno == 77, "opening a file");
    check(fseek(f, 0, 2) == 0 && ftell(f) == 18 && fseek(f, 0, 0) == 0, "a file's size");
    char b[64] = {};
    check(fread(b, 1, 64, f) == 18 && !std::memcmp(b, "first\r\nsecond\n\x1a" "end", 18), "every byte of a file");
    check(fread(b, 1, 64, f) == 0 && fgetc(f) == -1 && !ferror(f), "the end of a file");
    check(fseeko(f, -3, 1) == 0 && ftello(f) == 15 && fgetc(f) == 'e' && ftello(f) == 16, "a seek back from the end");
    check(fwrite(b, 1, 1, f) == 0 && ferror(f) == 0x200, "a write to a file opened to read");
    check(fseek(f, 0, 3) == -1 && errno == 22 && fseek(f, -100, 0) == -1, "a seek nowhere");
    check(fclose(f) == 0, "closing a file");

    // writing: whole buffers, no translation of line ends, appending, updating in place
    std::string big(150000, 0);
    for (size_t i = 0; i < big.size(); ++i) big[i] = char(i % 251);
    f = fopen("/data/big.bin", "wb");
    check(f && fwrite(big.data(), 1, big.size(), f) == big.size() && ftello(f) == 150000 && fclose(f) == 0, "writing a file");
    check(text_of(root / "data" / "data" / "big.bin") == big, "what was written");
    f = fopen("/data/big.bin", "ab");
    check(f && ftell(f) == 0 && fputs("a\r\nb\n", f) == 0 && fprintf(f, "%d %s %.2f %d %d %d %d\n", 1, "two", 3.5, 4, 5, 6, 7) == 19,
          "appending");
    check(text_of(root / "data" / "data" / "big.bin") == big, "an append held in the buffer");
    check(fflush(f) == 0 && text_of(root / "data" / "data" / "big.bin") == big + "a\r\nb\n1 two 3.50 4 5 6 7\n", "a flush");
    fclose(f);
    f = fopen("/data/big.bin", "r+b");
    check(f && fgetc(f) == 0 && fwrite("x", 1, 1, f) == 0, "a write straight after a read");
    check(fseek(f, 0, 1) == 0 && fwrite("xyz", 1, 3, f) == 3 && fseek(f, 0, 0) == 0 && fread(b, 1, 5, f) == 5 &&
              !std::memcmp(b, "\0xyz\4", 5) && fclose(f) == 0, "an update in place");

    // positions past 4 GiB (nothing is written there)
    f = fopen("/data/far.bin", "w+b");
    check(f && fseeko(f, 0x180000001, 0) == 0 && ftello(f) == 0x180000001 && ftell(f) == 0x180000001 && fgetc(f) == -1 &&
              fseeko(f, -0x180000000, 1) == 0 && ftello(f) == 1 && fclose(f) == 0, "a position past 4 GiB");

    // a name outside ASCII
    f = fopen("/data/caf\xc3\xa9 \xe6\x97\xa5.txt", "wb");
    check(f && fputs("text", f) == 0 && fclose(f) == 0, "a UTF-8 name");
#ifndef _WIN32  // (d1-native.exe's manifest makes UTF-8 its code page; this test has none)
    check(fs::exists(root / "data" / "data" / fs::path(u8"caf\u00e9 \u65e5.txt")), "the UTF-8 name on the disk");
#endif
    f = fopen("/data/caf\xc3\xa9 \xe6\x97\xa5.txt", "rb");
    check(f && fread(b, 1, 64, f) == 4 && fclose(f) == 0, "reading a UTF-8 name");

    // one stream, several threads: every line whole
    f = fopen("/data/threads.txt", "wb");
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&, t] { for (int i = 0; i < 5000; ++i) fprintf(f, "thread %d line %d end\n", t, i); });
    for (auto& t : threads) t.join();
    check(fclose(f) == 0, "closing after threads");
    {
        std::ifstream in(root / "data" / "data" / "threads.txt");
        int lines = 0, next[4] = {};
        for (std::string line; std::getline(in, line); ++lines) {
            int t = -1, i = -1, n = -1;
            check(std::sscanf(line.c_str(), "thread %d line %d end%n", &t, &i, &n) == 2 && n == int(line.size()) && t >= 0 && t < 4 &&
                      i == next[t]++, "a line of one thread");
        }
        check(lines == 20000, "the lines of all threads");
    }

    // the standard streams
    const auto printf = entry<Printf>("printf");
    const auto puts = entry<Puts>("puts");
    const auto perror = entry<Perror>("perror");
    const auto vprintf = entry<List>("vprintf");
    const auto vfprintf = entry<ListOn>("vfprintf");
    const auto getchar = entry<Get>("getchar");
    void* const in = object("_Stdin");
    void* const out = object("_Stdout");
    void* const err = object("_Stderr");
    std::fflush(nullptr);
    g_report = dup(2);
    const fs::path files[] = {root / "in.txt", root / "out.txt", root / "err.txt"};
    std::ofstream(files[0], std::ios::binary) << "ab";
    for (int i = 0; i < 3; ++i) {
#ifdef _WIN32
        const int to = _wopen(files[i].c_str(), (i ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY) | O_BINARY, 0600);
#else
        const int to = open(files[i].c_str(), i ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY, 0600);
#endif
        check(to >= 0 && dup2(to, i) >= 0, "standard streams on files");
        close(to);
    }
    check(getchar() == 'a' && fgetc(in) == 'b' && getchar() == -1, "standard input");
    check(printf("%s:%d:%s\n", "file", 12, "text") == 13 && puts("a line") == 0 && printf("held") == 4, "printf and puts");
    check(text_of(files[1]) == "file:12:text\na line\n", "standard output, line by line");
    uint64_t words[] = {5, uint64_t("five")};
    const d1::pc_libc::SysvVaList list{48, 176, reinterpret_cast<uint8_t*>(words), nullptr};
    check(vprintf(" %d %s\n", &list) == 8 && vfprintf(err, "%d-%s\n", &list) == 7, "formats with a va_list");
    errno = 35;
    perror("pthread_mutex_lock(&m)");
    errno = 1000;
    perror(nullptr);
    check(text_of(files[2]) == "5-five\npthread_mutex_lock(&m): Resource temporarily unavailable\nerror_code=0x000003e8\n", "perror");
    check(text_of(files[1]) == "file:12:text\na line\nheld 5 five\n", "a held start of a line");
    check(ftell(out) == -1 && fseek(out, 0, 0) == -1 && !ferror(out), "standard output has no position");

    // iostreams: the last of the static initialisers' objects flushes standard output and error
    for (const char* which : {"_ZNSt8ios_base4Init", "_ZNSt6_Winit"}) {
        const auto make = entry<User>((std::string(which) + "C1Ev").c_str()), destroy = entry<User>((std::string(which) + "D1Ev").c_str());
        char users[2];
        const std::string before = text_of(files[1]);
        make(&users[0]), make(&users[1]);
        fputs("part", out);
        destroy(&users[0]);
        check(text_of(files[1]) == before, "a stream initialiser destroyed");
        destroy(&users[1]);
        check(text_of(files[1]) == before + "part", "the last stream initialiser destroyed");
    }
    check(object("_ZSt4cout") != object("_ZSt4cerr"), "cout and cerr");
    fputs("rest", out);
    check(fflush(nullptr) == 0 && text_of(files[1]).ends_with("partpartrest"), "every stream flushed");

    check(!d1::native_stdio_import(d1::nid_of("_Stdout"), false) && !d1::native_stdio_import(d1::nid_of("printf"), true) &&
              !d1::native_stdio_import(d1::nid_of("sscanf"), false), "an import that is not here");
    d1::file_device::drain();
    return 0;
}
