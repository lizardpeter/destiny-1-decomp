// What the fireteam sessions say to the backend and read back (native_sessions.h), without the network: ids, the new
// session's body, and the names and ids in an answer. Everything read here comes from outside: every size is checked.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "json_look.h"

namespace d1::session_messages {
using namespace json_look;

constexpr size_t kKeys = 78;

// XXX-XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX in hex: what the engine keeps as numbers. (It goes into a request's path.)
inline bool is_session_id(std::string_view id) {
    constexpr std::string_view shape = "xxx-xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx";
    if (id.size() != shape.size()) return false;
    for (size_t i = 0; i < id.size(); ++i) {
        const char c = id[i];
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (shape[i] == '-' ? c != '-' : !hex) return false;
    }
    return true;
}
// The same id as the backend writes it: the engine writes the hex digits small, the backend knows its ids in capitals.
inline std::string backend_id(std::string_view id) {
    std::string big(id);
    for (char& c : big)
        if (c >= 'a' && c <= 'f') c = char(c - 'a' + 'A');
    return big;
}
// A player's name: 1 to 16 letters, digits, - or _ (the rule for the `name` setting has them too).
inline bool is_player_name(std::string_view name) {
    if (name.empty() || name.size() > 16) return false;
    for (const char c : name)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_')) return false;
    return true;
}

// The id of the session just made; empty when the answer has none that can be used.
inline std::string new_session(std::string_view answer) {
    const std::string_view id = text_after(answer, "sessionId");
    return is_session_id(id) ? std::string(id) : std::string();
}
// The last player in a session, whom the engine takes for the one to join (as on the console); empty for nobody. Not this
// one, who may still be in it from a game that ended without leaving.
inline std::string last_member(std::string_view answer, std::string_view me) {
    std::string last;
    for (const std::string_view member : objects_in(answer, "members")) {
        const std::string_view name = text_after(member, "onlineId");
        if (is_player_name(name) && name != me) last = name;
    }
    return last;
}

constexpr const char* kBoundary = "d1-session-part";
// A new session: its keys. (The backend wants a description beside them.)
inline std::string new_session_body(const uint8_t (&keys)[kKeys]) {
    std::string b;
    const auto part = [&](const char* type, const char* name, std::string_view data) {
        b += std::string("--") + kBoundary + "\r\nContent-Type: " + type + "\r\nContent-Description: " + name + "\r\n\r\n";
        b += data, b += "\r\n";
    };
    part("application/json", "session-request", "{}");
    part("application/octet-stream", "session-data", {reinterpret_cast<const char*>(keys), kKeys});
    return b + "--" + kBoundary + "--\r\n";
}

}  // namespace d1::session_messages
