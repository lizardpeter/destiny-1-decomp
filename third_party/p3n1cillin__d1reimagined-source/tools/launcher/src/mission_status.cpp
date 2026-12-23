// SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Project Tiger launcher - the live mission status, the pure parts (see mission_status.h).
#include "mission_status.h"

#include <algorithm>

#include "d1l/json.h"
#include "update.h"

namespace d1l {
namespace {

bool knownStatus(std::string_view s) { return s == "works" || s == "issues" || s == "broken" || s == "crash" || s == "untested"; }

// Plain text: control characters (C0, DEL, C1) and the bidi and format controls that can reorder or hide text are dropped, and at most
// kMissionStatusNoteMax characters are kept (UTF-8 sequences are never cut in the middle; a stray continuation byte is dropped).
bool dropped(unsigned c) {
    return c < 0x20 || c == 0x7f || (c >= 0x80 && c <= 0x9f) || c == 0x200e || c == 0x200f || (c >= 0x202a && c <= 0x202e) ||
           (c >= 0x2066 && c <= 0x2069);
}

std::string cleanNote(const std::string& in) {
    std::string out;
    std::size_t chars = 0;
    for (std::size_t i = 0; i < in.size();) {
        const unsigned char c = static_cast<unsigned char>(in[i]);
        std::size_t len = 1;
        unsigned cp = c;
        if (c >= 0xC0) {
            len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
            cp = c & (0xFF >> (len + 1));
            for (std::size_t k = 1; k < len && i + k < in.size() && (static_cast<unsigned char>(in[i + k]) & 0xC0) == 0x80; ++k) {
                cp = (cp << 6) | (static_cast<unsigned char>(in[i + k]) & 0x3F);
            }
        } else if (c >= 0x80) {
            ++i;  // a stray continuation byte
            continue;
        }
        const std::size_t take = std::min(len, in.size() - i);
        if (!dropped(cp)) {
            if (chars == kMissionStatusNoteMax) break;
            ++chars;
            out.append(in, i, take);
        }
        i += take;
    }
    return out;
}

}  // namespace

std::string missionStatusUrl(std::string_view releaseUrl, std::string_view override) {
    std::string url;
    if (!override.empty()) {
        url = std::string(override);
    } else {
        const std::size_t scheme = releaseUrl.find("://");
        if (scheme == std::string_view::npos) return {};
        const std::size_t end = releaseUrl.find_first_of("/?#", scheme + 3);
        url = std::string(releaseUrl.substr(0, end)) + kMissionStatusPath;
    }
    return urlAllowed(url) ? url : std::string();
}

MissionStatusMap parseMissionStatus(std::string_view text) {
    MissionStatusMap out;
    if (text.empty() || text.size() > kMissionStatusMaxBytes) return out;
    Json doc;
    std::string error;
    if (!Json::parse(text, doc, error) || !doc.isObject()) return out;
    const Json* version = doc.find("version");
    if (!version || version->type() != Json::Type::Number || version->asString() != "1") return out;
    const Json* missions = doc.find("missions");
    if (!missions || !missions->isObject()) return out;
    for (const auto& [key, value] : missions->members()) {
        int index = 0;
        if (!parseActivityIndex(key, index) || !value.isObject()) continue;
        const Json* status = value.find("status");
        if (!status || !status->isString() || !knownStatus(status->asString())) continue;
        const Json* note = value.find("note");
        out[index] = {status->asString(), note && note->isString() ? cleanNote(note->asString()) : std::string()};
    }
    return out;
}

std::string missionStatusLabel(const MissionStatus& s) {
    const auto with = [&](const char* word) { return std::string("(") + word + (s.note.empty() ? "" : ": " + s.note) + ")"; };
    if (s.status == "works") return "(works)";
    if (s.status == "untested") return "(untested)";
    if (s.status == "issues") return with("issues");
    if (s.status == "broken") return with("broken");
    if (s.status == "crash") return with("crashes");
    return {};
}

std::string missionMarker(const Activity& a, const MissionStatusMap* live) {
    if (live) {
        const auto it = live->find(a.index);
        if (it != live->end()) {
            std::string label = missionStatusLabel(it->second);
            if (!label.empty()) return label;
        }
    }
    return labMarker(a);
}

}  // namespace d1l
