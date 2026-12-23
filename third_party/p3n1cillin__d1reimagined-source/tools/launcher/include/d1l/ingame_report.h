// SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The in-game "Report a problem" request (the F10 panel writes it, the launcher sends the report and writes the answer back).
// Pure parts only: the request's strict parse, the report's description, the result file's text, the screenshot pick. The Windows side
// (the watcher thread, the upload) is src/ingame_report_win.cpp.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "d1l/upload.h"

namespace d1l {

constexpr const char* kReportRequestFileName = "report-request.json";
constexpr const char* kReportResultFileName = "report-result.json";
constexpr std::size_t kInGameRequestMaxBytes = 64 * 1024;       // a larger request file is not ours
constexpr std::size_t kInGameNoteMax = 1000;                    // characters of the note kept
constexpr std::size_t kInGameScreenshotMaxBytes = 10u * 1024u * 1024u;  // a PNG of this size or more is left out
constexpr int kInGameScreenshotWaitMs = 3000;
constexpr const char* kInGameScreenshotName = "screenshot.png";

struct InGameRequest {
    std::int64_t requestedUnixMs = 0;
    std::string note;  // printable ASCII only (anything else was replaced), at most kInGameNoteMax characters, trimmed
    bool hasPosition = false;
    double position[3] = {0, 0, 0};
    bool screenshotRequested = false;
};

// Parses the request file: one JSON object {"schema":1,"requested_unix_ms":<int>,"note":"<text>","position":[x,y,z] or null,
// "screenshot_requested":true|false}. False (and `error` set) when it is not JSON, not an object, schema is not 1, or a field is missing
// or of the wrong type. `out.requestedUnixMs` is filled when it could be read even though the request is refused (else 0).
bool parseInGameRequest(std::string_view text, InGameRequest& out, std::string& error);

// "[in-game] <note>", or "[in-game] (no note)"; with a position, " (position x, y, z)" follows.
std::string inGameDescription(const InGameRequest& r);

// The result file's bytes: {"schema":1,"requested_unix_ms":N,"ok":true|false,"id":"...","message":"..."}. id and message are reduced to
// printable ASCII and escaped.
std::string inGameResultJson(std::int64_t requestedUnixMs, bool ok, std::string_view id, std::string_view message);

// The message for a send that did not end as Created: "offline" (no answer), else "upload failed: <http status>"; the local-servers case says so.
std::string inGameFailureMessage(SendOutcome outcome, int httpStatus);

// How many in-game reports one session takes, and the least time between two (steady-clock milliseconds).
constexpr int kInGameMaxPerSession = 5;
constexpr std::int64_t kInGameMinGapMs = 60 * 1000;
enum class InGameGate { Ok, TooSoon, LimitReached };
// Whether a request may be sent: `accepted` reports were taken so far in this session, the last at `lastAcceptedMs` (any value when none).
InGameGate inGameGate(int accepted, std::int64_t lastAcceptedMs, std::int64_t nowMs);
// The result message for a refusal ("" for Ok).
std::string inGameGateMessage(InGameGate g);

// Takes the request file for this worker: renames it to a private name beside it (report-request.<tag>.taking), so the emulator's next
// atomic write cannot meet a half-done read, then reads (at most kInGameRequestMaxBytes) and deletes the private file.
// None: there was no request, or it could not be renamed yet (try again later; nothing was changed).
enum class TakeResult { None, Taken, Unreadable };
TakeResult takeRequestFile(const std::filesystem::path& request, std::string_view tag, std::string& bytes);
// Deletes private copies (report-request.*.taking) a stopped worker left beside `request`.
void removeTakenFiles(const std::filesystem::path& request);

// Reads at most `maxBytes` of a plain file; false when it is larger or unreadable.
bool readFileBounded(const std::filesystem::path& file, std::uint64_t maxBytes, std::string& out);

struct ScreenshotCandidate {
    std::string name;
    std::int64_t writeUnixMs = 0;
    std::uint64_t size = 0;
};
// The newest candidate written at or after `requestedUnixMs`; its index, or -1 when none. When that newest one is `maxBytes` or more,
// none is taken (-1): an older picture is not a stand-in.
int pickScreenshot(const std::vector<ScreenshotCandidate>& candidates, std::int64_t requestedUnixMs, std::uint64_t maxBytes);

// The *.png plain files of `folder` (no links, a PNG signature), the newest at or after `requestedUnixMs` read into `bytes`; waits up to
// `waitMs` for one to appear (polling). False when none came in time, it is too large, or it could not be read.
bool waitForScreenshot(const std::filesystem::path& folder, std::int64_t requestedUnixMs, int waitMs, std::string& bytes);

}  // namespace d1l
