// Host operating-system layer: everything d1-native needs from Linux or Windows.
//
// The game's code uses the System V AMD64 calling convention (PS4 = FreeBSD). On Linux
// that is the native convention; on Windows every host function the game calls, and every
// game function the host calls, is declared D1_SYSV so the compiler converts.
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#define D1_SYSV __attribute__((sysv_abi))

#if defined(_WIN32)
#define D1_WINDOWS 1
#endif

namespace d1::os {

void init();  // process-wide setup: timer resolution, sockets, console encoding

// ---- virtual memory. prot is a mask of kRead | kWrite | kExec.
enum : int { kRead = 1, kWrite = 2, kExec = 4 };
// Committed, zeroed memory. exact: must start at addr (replacing anything mapped there, like
// MAP_FIXED); otherwise addr is a hint (0 = anywhere) and the host may choose.
void* alloc(uint64_t addr, uint64_t size, int prot, bool exact);
// Address space only (no memory), for later exact mappings inside it.
void* reserve(uint64_t addr, uint64_t size, bool exact);
bool release(void* addr, uint64_t size);
bool protect(void* addr, uint64_t size, int prot);
// Every byte of [addr, addr + size) committed and readable (no size: the byte at addr).
bool readable(const void* addr, uint64_t size);
// Bytes of the process's committed memory that can be read or written.
uint64_t committed_bytes();
// Write into memory regardless of its page protection (GPU writes into tracked pages).
bool write_backing(void* addr, const void* data, uint64_t size);
// Allocation granularity for addresses the host picks (16 KiB on Linux, 64 KiB on Windows).
uint64_t granularity();

// ---- threads and time
// The game's timebase: the CPU's time-stamp counter (the executable reads it inline too) and its
// frequency, from CPUID or measured once against the OS's monotonic clock (os_tsc.h)
// (Linux: CLOCK_MONOTONIC in nanoseconds; Windows: the performance counter).
uint64_t clock_ticks();
uint64_t clock_frequency();
// Wall-clock time: microseconds since 1970.
int64_t realtime_us();
uint32_t thread_id();
void sleep_us(uint64_t us);  // precise (sub-millisecond) on both systems
void set_thread_name(const char* name);
// The calling thread only gets the processor and the disk while nothing else wants them, from here on.
void background_thread();

// ---- files
std::string exe_dir();  // folder of the running executable, no trailing separator
bool is_dir(const std::string& path);
void make_dirs(const std::string& path);

// ---- user-facing errors: a message box on Windows (a console window may close at once)
void error_box(const std::string& text);
void message_box(const std::string& text, bool error);  // in front of the game; returns when it is closed
// A window that asks for a text, in front of the game; returns when it is closed, by the player or because `close` was
// set. True, with the text, if the player accepted it. (Linux, where only the tests run: D1_TEXT_TEST's text, or false.)
struct TextBox {
    std::u16string title, hint;
    uint32_t max;  // characters (UTF-16)
    bool password;
};
bool text_box(const TextBox& box, std::u16string& text, const std::atomic<bool>& close);
// A line of text in the system's font, white on nothing: a byte of coverage a pixel. Empty on Linux without FreeType.
struct TextPicture {
    int w = 0, h = 0;
    std::vector<uint8_t> coverage;
};
TextPicture text_picture(const std::string& text, int pixels, bool bold);
// The language the user has the system in, as a tag ("fr-FR", on Linux "fr_FR.UTF-8"); empty: unknown.
std::string user_language();

// ---- processes: start a helper (the backend) that dies with us
bool spawn_child(const std::string& exe, const std::string& args, const std::string& log_file);

}  // namespace d1::os
