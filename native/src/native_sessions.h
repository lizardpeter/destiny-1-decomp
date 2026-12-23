// The fireteam's session on the port's backend (P0102): the 78 bytes another player's game needs to reach this one, kept
// under an id, and who is in it. The engine asks here and looks once a frame; the network is on a thread of its own.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace d1 {
constexpr size_t kNativeSessionKeys = 78;
enum class NativeSessionState { kNone, kWaiting, kDone, kFailed };

// The player's own session: one piece of work at a time (another replaces it). The poll tells its end once; a new
// session's id is then in id.
void native_session_host(const uint8_t (&keys)[kNativeSessionKeys]);
void native_session_join(const char* id);
void native_session_leave(const char* id);
NativeSessionState native_session_poll(std::string& id);
// Gives it up: it has failed. A session that is made or joined after that is left again.
void native_session_cancel();

// Another player's session, to join: its keys and the player to join in it.
struct NativeFoundSession {
    std::string player;
    uint8_t keys[kNativeSessionKeys];
};
void native_session_find(const char* id);
NativeSessionState native_session_found(NativeFoundSession& found);
void native_session_find_cancel();
}  // namespace d1
