// What the friends list and the player's presence say to the backend and read back (native_friends.h), without the network.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "json_look.h"
#include "session_messages.h"

namespace d1::friend_messages {

constexpr size_t kMostPresence = 0x80;
constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

inline std::string base64(const uint8_t* data, size_t size) {
    std::string out;
    for (size_t i = 0; i < size; i += 3) {
        const size_t n = size - i < 3 ? size - i : 3;
        const uint32_t v = uint32_t(data[i]) << 16 | uint32_t(n > 1 ? data[i + 1] : 0) << 8 | (n > 2 ? data[i + 2] : 0);
        out += kDigits[v >> 18], out += kDigits[v >> 12 & 63];
        out += n > 1 ? kDigits[v >> 6 & 63] : '=', out += n > 2 ? kDigits[v & 63] : '=';
    }
    return out;
}
// Empty when the text isn't base64 or holds more than a presence can.
inline std::vector<uint8_t> from_base64(std::string_view text) {
    std::vector<uint8_t> out;
    if (text.size() % 4 || text.size() > (kMostPresence + 2) / 3 * 4) return out;
    size_t padding = 0;
    while (padding < 2 && padding < text.size() && text[text.size() - 1 - padding] == '=') ++padding;
    uint32_t v = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        const size_t digit = i >= text.size() - padding ? 0 : std::string_view(kDigits, 64).find(text[i]);
        if (digit == std::string_view::npos) return {};
        v = v << 6 | uint32_t(digit);
        if (i % 4 == 3) out.insert(out.end(), {uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)});
    }
    out.resize(out.size() - padding);
    if (out.size() > kMostPresence) out.clear();
    return out;
}

struct Friend {
    std::string name;
    bool online = false;
    std::vector<uint8_t> presence;
};
inline std::vector<Friend> friends(std::string_view answer, std::string_view me, size_t most) {
    std::vector<Friend> all;
    for (const std::string_view one : json_look::objects_in(answer, "friendList")) {
        const std::string_view name = json_look::text_after(one, "onlineId");
        if (all.size() == most) break;
        if (!session_messages::is_player_name(name) || name == me) continue;
        all.push_back({std::string(name), json_look::text_after(one, "onlineStatus") == "online", from_base64(json_look::text_after(one, "gameData"))});
    }
    return all;
}
inline std::string presence_body(const uint8_t* data, size_t size) { return "{\"gameData\":\"" + base64(data, size) + "\"}"; }

}  // namespace d1::friend_messages
