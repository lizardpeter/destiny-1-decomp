// Requests of the port's own to its backend, off the game's threads (P0102, P0106).
#pragma once
#include <functional>
#include <string>

namespace d1 {
struct BackendReply;
// Runs a job on the requests' thread. They run in the order they were given, so a session is left before the next is made.
void backend_run(std::function<void()> job);
// (On that thread.) One request as this player; true when the backend answers 200. Anything else is logged.
bool backend_ask(const char* service, const char* method, const std::string& path, const char* type, const std::string& body, BackendReply& reply);
}  // namespace d1
