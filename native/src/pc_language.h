// Which of the engine's languages a PC's language is, and which the game folder has files for.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

namespace d1::pc_language {

constexpr int kCount = 12;
// The engine's order (names 01910160, package suffixes 00291910).
constexpr std::string_view kNames[kCount] = {"english", "japanese", "german", "french", "spanish", "mexican", "italian", "korean",
                                             "chinese-traditional", "chinese-simplified", "portuguese", "polish"};
constexpr std::string_view kSuffixes[kCount] = {"en", "jpn", "de", "fr", "sp", "mx", "it", "kor", "cht", "chs", "pt", "pl"};

// The language of a package file's name ("ps4_x_0204_en_1.pkg": <name>_<id>_<language>_<patch>.pkg), -1: none.
inline int of_package(std::string_view file) {
    constexpr std::string_view end = ".pkg";
    if (file.size() < end.size() || file.substr(file.size() - end.size()) != end) return -1;
    file.remove_suffix(end.size());
    const size_t patch = file.rfind('_');
    if (patch == file.npos || patch == 0) return -1;
    const size_t language = file.rfind('_', patch - 1);
    if (language == file.npos) return -1;
    const std::string_view suffix = file.substr(language + 1, patch - language - 1);
    for (int i = 0; i < kCount; ++i)
        if (suffix == kSuffixes[i]) return i;
    return -1;
}

// The engine's languages for a system's ("fr-FR", "pt_BR.UTF-8", "zh-Hant-TW"), best first; -1: none.
struct Choice {
    int first = -1, second = -1;
};
inline Choice of_system(std::string_view tag) {
    std::string t;
    for (char c : tag) {
        if (c == '.' || c == '@') break;
        t += c == '_' ? '-' : char(c >= 'A' && c <= 'Z' ? c + 32 : c);
    }
    const std::string base = t.substr(0, t.find('-'));
    const auto has = [&](std::string_view part) { return (t + "-").find("-" + std::string(part) + "-") != std::string::npos; };
    if (base == "en") return {0};
    if (base == "ja") return {1};
    if (base == "de") return {2};
    if (base == "fr") return {3};
    if (base == "es") return base == t || has("es") ? Choice{4, 5} : Choice{5, 4};  // Spain's, or Latin America's
    if (base == "it") return {6};
    if (base == "ko") return {7};
    if (base == "zh") return has("hant") || has("tw") || has("hk") || has("mo") ? Choice{8, 9} : Choice{9, 8};
    if (base == "pt") return {10};
    if (base == "pl") return {11};
    return {};
}

// setting: "auto", an engine name ("french") or a language tag ("fr"). installed: a bit for each language.
inline int choose(std::string_view setting, std::string_view system, uint32_t installed) {
    Choice c;
    for (int i = 0; i < kCount; ++i)
        if (setting == kNames[i]) c = {i};
    if (c.first < 0) c = of_system(setting.empty() || setting == "auto" ? system : setting);
    if (c.first >= 0 && installed >> c.first & 1) return c.first;
    if (c.second >= 0 && installed >> c.second & 1) return c.second;
    return 0;
}

}  // namespace d1::pc_language
