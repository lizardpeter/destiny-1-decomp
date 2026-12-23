// SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The in-game report request (see d1l/ingame_report.h).
#include "d1l/ingame_report.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <system_error>
#include <thread>

#include "d1l/file_guard.h"
#include "d1l/json.h"

namespace d1l {
namespace {

constexpr const char* kReportRequestPrefix = "report-request.";


std::string printableAscii(std::string_view s, std::size_t maxChars) {
    std::string out;
    for (const char c : s) {
        if (out.size() >= maxChars) break;
        const unsigned char u = static_cast<unsigned char>(c);
        out += (u >= 0x20 && u < 0x7f) ? c : ' ';
    }
    return out;
}

std::string trimSpaces(std::string s) {
    const std::size_t a = s.find_first_not_of(' ');
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(' ') - a + 1);
}

bool wholeNumber(const Json& j, std::int64_t& v) {
    if (j.type() != Json::Type::Number) return false;
    const std::string& t = j.asString();
    if (t.empty() || t.size() > 18) return false;
    std::size_t i = t[0] == '-' ? 1 : 0;
    if (i == t.size()) return false;
    for (; i < t.size(); ++i) {
        if (t[i] < '0' || t[i] > '9') return false;
    }
    v = std::strtoll(t.c_str(), nullptr, 10);
    return true;
}

std::string jsonText(std::string_view s) {
    std::string out;
    for (const char c : printableAscii(s, 400)) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out;
}

}  // namespace

bool parseInGameRequest(std::string_view text, InGameRequest& out, std::string& error) {
    out = InGameRequest{};
    error.clear();
    if (text.size() > kInGameRequestMaxBytes) {
        error = "request too large";
        return false;
    }
    Json j;
    std::string perr;
    if (!Json::parse(text, j, perr) || !j.isObject()) {
        error = "not a JSON object";
        return false;
    }
    std::int64_t ms = 0;
    if (const Json* t = j.find("requested_unix_ms"); t && wholeNumber(*t, ms) && ms > 0) out.requestedUnixMs = ms;
    std::int64_t schema = 0;
    const Json* s = j.find("schema");
    if (!s || !wholeNumber(*s, schema) || schema != 1) {
        error = "wrong schema";
        return false;
    }
    if (out.requestedUnixMs <= 0) {
        error = "requested_unix_ms missing or not a positive whole number";
        return false;
    }
    const Json* note = j.find("note");
    if (!note || !note->isString()) {
        error = "note missing or not text";
        return false;
    }
    const Json* shot = j.find("screenshot_requested");
    if (!shot || shot->type() != Json::Type::Bool) {
        error = "screenshot_requested missing or not true/false";
        return false;
    }
    if (const Json* pos = j.find("position"); pos && pos->type() != Json::Type::Null) {
        if (pos->type() != Json::Type::Array || pos->items().size() != 3) {
            error = "position is not null or three numbers";
            return false;
        }
        for (int i = 0; i < 3; ++i) {
            const Json& n = pos->items()[static_cast<std::size_t>(i)];
            if (n.type() != Json::Type::Number) {
                error = "position is not null or three numbers";
                return false;
            }
            const double d = std::strtod(n.asString().c_str(), nullptr);
            if (!std::isfinite(d)) {
                error = "position is not finite";
                return false;
            }
            out.position[i] = d;
        }
        out.hasPosition = true;
    }
    out.note = trimSpaces(printableAscii(note->asString(), kInGameNoteMax));
    out.screenshotRequested = shot->asBool();
    return true;
}

std::string inGameDescription(const InGameRequest& r) {
    std::string d = "[in-game] " + (r.note.empty() ? std::string("(no note)") : r.note);
    if (r.hasPosition) {
        char buf[96];
        std::snprintf(buf, sizeof buf, " (position %.2f, %.2f, %.2f)", r.position[0], r.position[1], r.position[2]);
        d += buf;
    }
    return d;
}

std::string inGameResultJson(std::int64_t requestedUnixMs, bool ok, std::string_view id, std::string_view message) {
    return "{\"schema\":1,\"requested_unix_ms\":" + std::to_string(requestedUnixMs) + ",\"ok\":" + (ok ? "true" : "false") + ",\"id\":\"" +
           jsonText(id) + "\",\"message\":\"" + jsonText(message) + "\"}";
}

std::string inGameFailureMessage(SendOutcome outcome, int httpStatus) {
    switch (outcome) {
    case SendOutcome::Created: return {};
    case SendOutcome::NetworkError: return "offline";
    case SendOutcome::LocalOnly: return "own local servers: saved on this PC, not sent";
    default: break;
    }
    return httpStatus > 0 ? "upload failed: " + std::to_string(httpStatus) : "upload failed";
}

InGameGate inGameGate(int accepted, std::int64_t lastAcceptedMs, std::int64_t nowMs) {
    if (accepted >= kInGameMaxPerSession) return InGameGate::LimitReached;
    if (accepted > 0 && nowMs - lastAcceptedMs < kInGameMinGapMs) return InGameGate::TooSoon;
    return InGameGate::Ok;
}

std::string inGameGateMessage(InGameGate g) {
    switch (g) {
    case InGameGate::Ok: return {};
    case InGameGate::TooSoon: return "a report was sent less than a minute ago";
    case InGameGate::LimitReached: break;
    }
    return "the in-game report limit for this session is reached";
}

bool readFileBounded(const std::filesystem::path& file, std::uint64_t maxBytes, std::string& out) {
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(file, ec);
    if (ec || size > maxBytes) return false;
    std::ifstream f(file, std::ios::binary);
    if (!f) return false;
    std::string data(static_cast<std::size_t>(size), '\0');
    f.read(data.data(), static_cast<std::streamsize>(data.size()));
    if (static_cast<std::size_t>(f.gcount()) != data.size()) return false;
    char extra;
    if (f.read(&extra, 1) && f.gcount() > 0) return false;  // it grew past what was measured
    out = std::move(data);
    return true;
}

TakeResult takeRequestFile(const std::filesystem::path& request, std::string_view tag, std::string& bytes) {
    namespace fs = std::filesystem;
    bytes.clear();
    fs::path mine = request.parent_path() / (std::string(kReportRequestPrefix) + std::string(tag) + ".taking");
    std::error_code ec;
    fs::rename(request, mine, ec);
    if (ec) return TakeResult::None;
    const bool ok = readFileBounded(mine, kInGameRequestMaxBytes, bytes);
    fs::remove(mine, ec);
    if (!ok) bytes.clear();
    return ok ? TakeResult::Taken : TakeResult::Unreadable;
}

void removeTakenFiles(const std::filesystem::path& request) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::directory_iterator it(request.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        const std::string prefix = kReportRequestPrefix;
        if (name.size() > prefix.size() + 7 && name.compare(0, prefix.size(), prefix) == 0 && name.compare(name.size() - 7, 7, ".taking") == 0) {
            std::error_code e2;
            fs::remove(it->path(), e2);
        }
    }
}

int pickScreenshot(const std::vector<ScreenshotCandidate>& candidates, std::int64_t requestedUnixMs, std::uint64_t maxBytes) {
    int best = -1;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].writeUnixMs < requestedUnixMs) continue;
        if (best < 0 || candidates[i].writeUnixMs > candidates[static_cast<std::size_t>(best)].writeUnixMs) best = static_cast<int>(i);
    }
    if (best >= 0 && candidates[static_cast<std::size_t>(best)].size >= maxBytes) return -1;
    return best;
}

bool waitForScreenshot(const std::filesystem::path& folder, std::int64_t requestedUnixMs, int waitMs, std::string& bytes) {
    namespace fs = std::filesystem;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(waitMs);
    for (;;) {
        std::vector<ScreenshotCandidate> cands;
        std::error_code ec;
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            const fs::file_status st = it->symlink_status(e2);  // a link is never followed
            if (e2 || st.type() != fs::file_type::regular) continue;
            std::string ext = it->path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext != ".png") continue;
            const auto wt = it->last_write_time(e2);
            const std::uintmax_t size = it->file_size(e2);
            if (e2) continue;
            const auto sys = std::chrono::clock_cast<std::chrono::system_clock>(wt);
            cands.push_back({it->path().filename().string(),
                             std::chrono::duration_cast<std::chrono::milliseconds>(sys.time_since_epoch()).count(), static_cast<std::uint64_t>(size)});
        }
        const int pick = pickScreenshot(cands, requestedUnixMs, kInGameScreenshotMaxBytes);
        if (pick >= 0) {
            std::string data;
            static const char sig[] = "\x89PNG\r\n\x1a\n";
            if (readFileBounded(folder / cands[static_cast<std::size_t>(pick)].name, kInGameScreenshotMaxBytes - 1, data) && data.size() >= 8 && data.compare(0, 8, sig, 8) == 0) {
                bytes = std::move(data);
                return true;
            }
            // not readable yet (the emulator may still be writing it): try again until the deadline
        } else if (!cands.empty()) {
            // candidates exist but the newest one qualifies only if recent enough; the too-large case ends the wait at once
            std::vector<ScreenshotCandidate> any;
            for (const auto& c : cands) {
                if (c.writeUnixMs >= requestedUnixMs) any.push_back(c);
            }
            if (!any.empty()) return false;  // the newest recent picture is too large
        }
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
}

}  // namespace d1l
