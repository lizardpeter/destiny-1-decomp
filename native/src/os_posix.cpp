// Linux implementation of os.h.
#include "os.h"
#include "os_tsc.h"

#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <string>
#include <cstring>

namespace d1::os {

void init() {}

static int host_prot(int p) {
    return (p & kRead ? PROT_READ : 0) | (p & kWrite ? PROT_WRITE : 0) | (p & kExec ? PROT_EXEC : 0);
}

void* alloc(uint64_t addr, uint64_t size, int prot, bool exact) {
    int fl = MAP_PRIVATE | MAP_ANONYMOUS | (exact ? MAP_FIXED : addr ? MAP_FIXED_NOREPLACE : 0);
    void* p = mmap(reinterpret_cast<void*>(addr), size, host_prot(prot), fl, -1, 0);
    if (p == MAP_FAILED && !exact && addr)
        p = mmap(nullptr, size, host_prot(prot), MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? nullptr : p;
}

void* reserve(uint64_t addr, uint64_t size, bool exact) {
    int fl = MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | (exact ? MAP_FIXED : addr ? MAP_FIXED_NOREPLACE : 0);
    void* p = mmap(reinterpret_cast<void*>(addr), size, PROT_NONE, fl, -1, 0);
    return p == MAP_FAILED ? nullptr : p;
}

bool release(void* addr, uint64_t size) { return munmap(addr, size) == 0; }
bool protect(void* addr, uint64_t size, int prot) { return mprotect(addr, size, host_prot(prot)) == 0; }

// The process's mappings, from /proc/self/maps: (start, end, readable, writable) for each.
template <class F>
static bool each_mapping(F&& f) {
    const int fd = open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    std::string text;
    char buf[65536];
    for (ssize_t n; (n = read(fd, buf, sizeof buf)) > 0;) text.append(buf, size_t(n));
    close(fd);
    for (size_t at = 0; at < text.size();) {
        size_t eol = text.find('\n', at);
        if (eol == std::string::npos) eol = text.size();
        unsigned long long lo = 0, hi = 0;
        char perms[5] = {};
        if (std::sscanf(text.c_str() + at, "%llx-%llx %4s", &lo, &hi, perms) == 3 && !f(uint64_t(lo), uint64_t(hi), perms[0] == 'r', perms[1] == 'w'))
            break;
        at = eol + 1;
    }
    return true;
}
bool readable(const void* addr, uint64_t size) {
    uint64_t at = uint64_t(addr);
    const uint64_t end = size ? at + size : at + 1;
    if (end < at) return false;
    bool covered = false;
    // (the maps are in address order: each readable mapping that contains the next byte moves it on)
    each_mapping([&](uint64_t lo, uint64_t hi, bool r, bool) {
        if (hi <= at) return true;
        if (lo > at || !r) return false;
        at = hi;
        if (at >= end) covered = true;
        return !covered;
    });
    return covered;
}
uint64_t committed_bytes() {
    uint64_t n = 0;
    each_mapping([&](uint64_t lo, uint64_t hi, bool r, bool w) {
        if (r || w) n += hi - lo;
        return true;
    });
    return n;
}

// /proc/self/mem ignores page protection.
bool write_backing(void* addr, const void* data, uint64_t size) {
    static int fd = open("/proc/self/mem", O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    return pwrite(fd, data, size, reinterpret_cast<off_t>(addr)) == static_cast<ssize_t>(size);
}

uint64_t granularity() { return 0x4000; }

uint32_t thread_id() { return uint32_t(syscall(SYS_gettid)); }

uint64_t clock_ticks() { return tsc::ticks(); }
uint64_t clock_frequency() {
    static const uint64_t f = tsc::measure(
        [] {
            timespec t;
            clock_gettime(CLOCK_MONOTONIC_RAW, &t);
            return uint64_t(t.tv_sec) * 1000000000u + uint64_t(t.tv_nsec);
        },
        [](int ms) { sleep_us(uint64_t(ms) * 1000); });
    return f;
}
int64_t realtime_us() {
    timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return int64_t(t.tv_sec) * 1000000 + t.tv_nsec / 1000;
}

void sleep_us(uint64_t us) {
    timespec ts{time_t(us / 1000000), long((us % 1000000) * 1000)};
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {}
}

void background_thread() { setpriority(PRIO_PROCESS, id_t(syscall(SYS_gettid)), 19); }
void set_thread_name(const char* name) {
    char n[16];
    std::strncpy(n, name, 15);
    n[15] = 0;
    pthread_setname_np(pthread_self(), n);
}

std::string exe_dir() {
    char b[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", b, sizeof b - 1);
    if (n <= 0) return ".";
    b[n] = 0;
    std::string s = b;
    auto slash = s.find_last_of('/');
    return slash == std::string::npos ? "." : s.substr(0, slash);
}

bool is_dir(const std::string& path) {
    struct stat s;
    return stat(path.c_str(), &s) == 0 && S_ISDIR(s.st_mode);
}

void make_dirs(const std::string& path) {
    for (size_t i = 1; i <= path.size(); ++i)
        if (i == path.size() || path[i] == '/') mkdir(path.substr(0, i).c_str(), 0755);
}

void error_box(const std::string&) {}  // the terminal shows the log
void message_box(const std::string&, bool) {}

bool text_box(const TextBox& box, std::u16string& text, const std::atomic<bool>&) {
    const char* const test = getenv("D1_TEXT_TEST");  // (ASCII)
    if (!test) return false;
    text.assign(test, test + strlen(test));
    if (text.size() > box.max) text.resize(box.max);
    return true;
}

__attribute__((weak)) TextPicture text_picture(const std::string&, int, bool) { return {}; }  // (os_posix_text.cpp's where that is built)

std::string user_language() {
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"})
        if (const char* v = getenv(name); v && *v) return v;
    return {};
}

bool spawn_child(const std::string& exe, const std::string& args, const std::string& log_file) {
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        prctl(PR_SET_PDEATHSIG, SIGTERM);  // the backend goes away with the game
        int fd = open(log_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) { dup2(fd, 1); dup2(fd, 2); close(fd); }
        execl("/bin/sh", "sh", "-c", ("exec \"" + exe + "\" " + args).c_str(), nullptr);
        _exit(127);
    }
    return true;
}

}  // namespace d1::os
