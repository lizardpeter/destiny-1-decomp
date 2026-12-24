// What the port's own files share: the log, entry points for functions the game's code calls, the backend, the hooks' requests.
#pragma once
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "os.h"

namespace d1 {

// The entry point of a PC function for the game's code, which has the System V calling convention on every system.
template <auto F> struct GuestEntry;
template <class R, class... A, R (*F)(A...)> struct GuestEntry<F> {
    static D1_SYSV R call(A... a) { return F(a...); }
};
template <auto F> inline void* guest_entry() { return reinterpret_cast<void*>(&GuestEntry<F>::call); }

void log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void log_to_file(const std::string& path);  // also write the log to this file

const char* backend_host();  // the D1_BACKEND server (pc_network.cpp)
struct BackendReply {
    int status = 0;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
};
// A request to the backend, waited for, and its whole answer (pc_http.cpp).
bool backend_http(const std::string& method, const std::string& host, const std::string& path,
                  const std::vector<std::pair<std::string, std::string>>& headers, const void* data,
                  size_t size, BackendReply& out);

// Per-frame research tick (hooks.cpp).
void hooks_system_tick();
// Co-op test keys (frontend): F9 launches Earth patrol from orbit (D1_KEY_ACTIVITY=<index>
// for another activity), F10 joins the first friend in the roster. Both wait until the
// game is in a state that allows them.
void hooks_request_launch();
void hooks_request_join();
// Whether the engine takes a session to join now: in orbit or in the world (one that comes while loading is dropped, 0x57A260).
bool hooks_can_join();

// Current world-controller state name (e.g. "bootflow:start"), or null (hooks.cpp).
const char* game_state();

// Initialize the native filesystem roots before starting game threads.
bool init_pc_filesystem();

}  // namespace d1
