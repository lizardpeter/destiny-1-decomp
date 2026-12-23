// The few looks the port takes into the backend's answers: a text by its key, and the objects of a list. Not a JSON
// reader: what doesn't look as expected is simply not found, and nothing past the text is read.
#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace d1::json_look {

inline size_t skip_space(std::string_view json, size_t at) {
    while (at < json.size() && (json[at] == ' ' || json[at] == '\t' || json[at] == '\r' || json[at] == '\n')) ++at;
    return at;
}
// Where the first "key"'s value begins; json's size when there is none.
inline size_t value_of(std::string_view json, std::string_view key) {
    const std::string quoted = '"' + std::string(key) + '"';
    size_t at = json.find(quoted);
    if (at == std::string_view::npos) return json.size();
    at = skip_space(json, at + quoted.size());
    return at < json.size() && json[at] == ':' ? skip_space(json, at + 1) : json.size();
}
// The text of the first "key"; empty when there is none. Only texts without escapes, which is all these are.
inline std::string_view text_after(std::string_view json, std::string_view key) {
    const size_t at = value_of(json, key);
    if (at >= json.size() || json[at] != '"') return {};
    const size_t close = json.find('"', at + 1);
    if (close == std::string_view::npos) return {};
    const std::string_view text = json.substr(at + 1, close - at - 1);
    return text.find('\\') == std::string_view::npos ? text : std::string_view{};
}
// The whole objects of the list "key".
inline std::vector<std::string_view> objects_in(std::string_view json, std::string_view key) {
    std::vector<std::string_view> objects;
    size_t at = value_of(json, key);
    if (at >= json.size() || json[at] != '[') return objects;
    for (at = skip_space(json, at + 1); at < json.size() && json[at] == '{';) {
        size_t end = at;
        int depth = 0;
        bool text = false;
        do {
            const char c = json[end];
            if (text && c == '\\') ++end;
            else if (c == '"') text = !text;
            else if (!text && (c == '{' || c == '[')) ++depth;
            else if (!text && (c == '}' || c == ']')) --depth;
        } while (++end < json.size() && depth != 0);
        if (depth != 0) return objects;
        objects.push_back(json.substr(at, end - at));
        at = skip_space(json, end);
        if (at < json.size() && json[at] == ',') at = skip_space(json, at + 1);
    }
    return objects;
}

}  // namespace d1::json_look
