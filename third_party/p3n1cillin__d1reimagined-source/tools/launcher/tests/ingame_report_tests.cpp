// SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Unit tests for the in-game report request (d1l/ingame_report.h): the strict parse, the description, the result file, the failure text,
// the screenshot pick by time and size, and the pick on a temporary folder.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "d1l/ingame_report.h"
#include "d1l/json.h"

namespace {

int failures = 0;
void expect(bool ok, const char* what, int line) {
    if (!ok) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
        ++failures;
    }
}
#define EXPECT(cond) expect((cond), #cond, __LINE__)

const char* kGood = "{\"schema\":1,\"requested_unix_ms\":1796000000123,\"note\":\"door is stuck\",\"position\":[1.5,-2,300.25],\"screenshot_requested\":true}";

void parsing() {
    d1l::InGameRequest r;
    std::string err;
    EXPECT(d1l::parseInGameRequest(kGood, r, err));
    EXPECT(r.requestedUnixMs == 1796000000123LL && r.note == "door is stuck" && r.hasPosition && r.position[0] == 1.5 && r.position[1] == -2 &&
           r.position[2] == 300.25 && r.screenshotRequested);
    EXPECT(d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":5,\"note\":\"\",\"position\":null,\"screenshot_requested\":false}", r, err));
    EXPECT(!r.hasPosition && !r.screenshotRequested && r.note.empty());
    // position left out: the same as null
    EXPECT(d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":5,\"note\":\"x\",\"screenshot_requested\":false}", r, err) && !r.hasPosition);
    // non-printable characters are replaced, the ends trimmed
    EXPECT(d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":5,\"note\":\"  a\\tb\\u00e9  \",\"screenshot_requested\":false}", r, err));
    EXPECT(r.note == "a b");  // the tab and the two bytes of e-acute became spaces; the ends are trimmed
    // the note is capped
    EXPECT(d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":5,\"note\":\"" + std::string(5000, 'n') + "\",\"screenshot_requested\":false}", r, err) &&
           r.note.size() == d1l::kInGameNoteMax);
}

void refusals() {
    d1l::InGameRequest r;
    std::string err;
    EXPECT(!d1l::parseInGameRequest("", r, err));
    EXPECT(!d1l::parseInGameRequest("not json", r, err));
    EXPECT(!d1l::parseInGameRequest("[1,2]", r, err));
    EXPECT(!d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":5,\"note\":\"x\",", r, err));  // cut off
    // wrong schema: the time is still recovered for the result file
    EXPECT(!d1l::parseInGameRequest("{\"schema\":2,\"requested_unix_ms\":77,\"note\":\"x\",\"screenshot_requested\":false}", r, err) && r.requestedUnixMs == 77);
    EXPECT(!d1l::parseInGameRequest("{\"schema\":\"1\",\"requested_unix_ms\":77,\"note\":\"x\",\"screenshot_requested\":false}", r, err));
    EXPECT(!d1l::parseInGameRequest("{\"requested_unix_ms\":77,\"note\":\"x\",\"screenshot_requested\":false}", r, err));
    // missing or mistyped fields
    EXPECT(!d1l::parseInGameRequest("{\"schema\":1,\"note\":\"x\",\"screenshot_requested\":false}", r, err));
    EXPECT(!d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":1.5,\"note\":\"x\",\"screenshot_requested\":false}", r, err));
    EXPECT(!d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":0,\"note\":\"x\",\"screenshot_requested\":false}", r, err));
    EXPECT(!d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":5,\"screenshot_requested\":false}", r, err));
    EXPECT(!d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":5,\"note\":3,\"screenshot_requested\":false}", r, err));
    EXPECT(!d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":5,\"note\":\"x\"}", r, err));
    EXPECT(!d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":5,\"note\":\"x\",\"screenshot_requested\":\"yes\"}", r, err));
    // a bad position
    EXPECT(!d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":5,\"note\":\"x\",\"position\":[1,2],\"screenshot_requested\":false}", r, err));
    EXPECT(!d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":5,\"note\":\"x\",\"position\":[1,2,\"z\"],\"screenshot_requested\":false}", r, err));
    EXPECT(!d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":5,\"note\":\"x\",\"position\":\"1,2,3\",\"screenshot_requested\":false}", r, err));
    // too large to be ours
    EXPECT(!d1l::parseInGameRequest(std::string(d1l::kInGameRequestMaxBytes + 1, ' '), r, err));
}

void description() {
    d1l::InGameRequest r;
    std::string err;
    d1l::parseInGameRequest(kGood, r, err);
    EXPECT(d1l::inGameDescription(r) == "[in-game] door is stuck (position 1.50, -2.00, 300.25)");
    r.hasPosition = false;
    EXPECT(d1l::inGameDescription(r) == "[in-game] door is stuck");
    r.note.clear();
    EXPECT(d1l::inGameDescription(r) == "[in-game] (no note)");
    r.hasPosition = true;
    EXPECT(d1l::inGameDescription(r) == "[in-game] (no note) (position 1.50, -2.00, 300.25)");
}

void result() {
    EXPECT(d1l::inGameResultJson(1796000000123LL, true, "R-ABCD1234", "") ==
           "{\"schema\":1,\"requested_unix_ms\":1796000000123,\"ok\":true,\"id\":\"R-ABCD1234\",\"message\":\"\"}");
    EXPECT(d1l::inGameResultJson(5, false, "", "offline") == "{\"schema\":1,\"requested_unix_ms\":5,\"ok\":false,\"id\":\"\",\"message\":\"offline\"}");
    // the text is escaped, and what is not printable ASCII is made so; the output always parses
    const std::string odd = d1l::inGameResultJson(5, false, "", "a \"q\" \\ \n \xc3\xa9");
    d1l::Json j;
    std::string err;
    EXPECT(d1l::Json::parse(odd, j, err) && j.find("ok") && !j.find("ok")->asBool(true) && j.find("message")->asString().find('\n') == std::string::npos);
    EXPECT(d1l::inGameFailureMessage(d1l::SendOutcome::NetworkError, 0) == "offline");
    EXPECT(d1l::inGameFailureMessage(d1l::SendOutcome::BadRequest, 400) == "upload failed: 400");
    EXPECT(d1l::inGameFailureMessage(d1l::SendOutcome::Unavailable, 503) == "upload failed: 503");
    EXPECT(d1l::inGameFailureMessage(d1l::SendOutcome::Other, 0) == "upload failed");
    EXPECT(!d1l::inGameFailureMessage(d1l::SendOutcome::LocalOnly, 0).empty());
}

void pick() {
    using C = d1l::ScreenshotCandidate;
    const std::uint64_t cap = d1l::kInGameScreenshotMaxBytes;
    EXPECT(d1l::pickScreenshot({}, 1000, cap) == -1);
    // older than the request: none; exactly at it counts; the newest wins
    EXPECT(d1l::pickScreenshot({{"a", 999, 10}}, 1000, cap) == -1);
    EXPECT(d1l::pickScreenshot({{"a", 1000, 10}}, 1000, cap) == 0);
    EXPECT(d1l::pickScreenshot({{"a", 1500, 10}, {"b", 2500, 10}, {"c", 800, 10}}, 1000, cap) == 1);
    // size: just under the cap is taken; at it, or the newest too large, nothing (no older stand-in)
    EXPECT(d1l::pickScreenshot({{"a", 1500, cap - 1}}, 1000, cap) == 0);
    EXPECT(d1l::pickScreenshot({{"a", 1500, cap}}, 1000, cap) == -1);
    EXPECT(d1l::pickScreenshot({{"old", 1500, 10}, {"new", 2500, cap + 5}}, 1000, cap) == -1);
}

void folder() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "d1l-ingame-report-test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const std::string png = std::string("\x89PNG\r\n\x1a\n", 8) + "body";
    const auto put = [&](const char* name, const std::string& bytes, std::chrono::milliseconds ageFromNow) {
        const fs::path p = dir / name;
        std::ofstream(p, std::ios::binary) << bytes;
        fs::last_write_time(p, fs::file_time_type::clock::now() + ageFromNow);
    };
    const auto nowMs = [] {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    };
    using ms = std::chrono::milliseconds;
    const std::int64_t requested = nowMs() - 10000;
    std::string out;
    EXPECT(!d1l::waitForScreenshot(dir, requested, 0, out));  // empty folder
    put("old.png", png + "OLD", ms(-60000));                  // before the request
    put("notes.txt", png, ms(-1000));                          // not a PNG name
    put("fake.png", "not a png at all", ms(-9000));            // newest so far, but no PNG signature: not taken
    EXPECT(!d1l::waitForScreenshot(dir, requested, 0, out));
    put("mid.png", png + "MID", ms(-4000));
    put("new.png", png + "NEW", ms(-2000));
    EXPECT(d1l::waitForScreenshot(dir, requested, 0, out) && out == png + "NEW");  // the newest at or after the request
    EXPECT(d1l::waitForScreenshot(dir, nowMs() + 60000, 0, out) == false);  // nothing written at or after a time in the future
    fs::remove_all(dir, ec);
}

void gate() {
    using G = d1l::InGameGate;
    const std::int64_t gap = d1l::kInGameMinGapMs;
    EXPECT(d1l::inGameGate(0, 0, 0) == G::Ok);                       // the first one at once
    EXPECT(d1l::inGameGate(1, 1000, 1000 + gap - 1) == G::TooSoon);  // less than a minute after the last
    EXPECT(d1l::inGameGate(1, 1000, 1000 + gap) == G::Ok);           // a minute is enough
    EXPECT(d1l::inGameGate(4, 1000, 1000 + gap) == G::Ok);
    EXPECT(d1l::inGameGate(d1l::kInGameMaxPerSession, 1000, 1000 + 100 * gap) == G::LimitReached);  // the sixth, however late
    EXPECT(d1l::inGameGate(d1l::kInGameMaxPerSession, 1000, 1000) == G::LimitReached);                // the limit wins over the interval
    EXPECT(d1l::inGameGateMessage(G::TooSoon) == "a report was sent less than a minute ago");
    EXPECT(d1l::inGameGateMessage(G::LimitReached) == "the in-game report limit for this session is reached");
    EXPECT(d1l::inGameGateMessage(G::Ok).empty());
    EXPECT(d1l::kInGameMaxPerSession == 5 && gap == 60000);
}

void take() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "d1l-ingame-take-test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const fs::path req = dir / d1l::kReportRequestFileName;
    std::string out;
    EXPECT(d1l::takeRequestFile(req, "r1", out) == d1l::TakeResult::None);  // no request: nothing happens
    std::ofstream(req, std::ios::binary) << kGood;
    EXPECT(d1l::takeRequestFile(req, "r1", out) == d1l::TakeResult::Taken && out == kGood);
    EXPECT(!fs::exists(req));  // the public name is free again for the emulator's next write
    EXPECT(fs::directory_iterator(dir) == fs::directory_iterator());  // and the private copy is gone
    // a request the emulator writes while ours is taken is not touched by it
    std::ofstream(req, std::ios::binary) << "x";
    std::ofstream(dir / "report-request.r9.taking", std::ios::binary) << "left by a stopped worker";
    d1l::removeTakenFiles(req);
    EXPECT(fs::exists(req) && !fs::exists(dir / "report-request.r9.taking"));
    // too large to be ours: Unreadable, and still consumed
    std::ofstream(req, std::ios::binary) << std::string(d1l::kInGameRequestMaxBytes + 1, ' ');
    EXPECT(d1l::takeRequestFile(req, "r2", out) == d1l::TakeResult::Unreadable && out.empty() && !fs::exists(req));
    // the bounded read
    const fs::path f = dir / "f.bin";
    std::ofstream(f, std::ios::binary) << "12345";
    EXPECT(d1l::readFileBounded(f, 5, out) && out == "12345");
    EXPECT(!d1l::readFileBounded(f, 4, out));
    EXPECT(!d1l::readFileBounded(dir / "missing", 100, out));
    fs::remove_all(dir, ec);
}

void unreadableTime() {
    // a request whose time cannot be read is still answered, with requested_unix_ms 0 (the emulator accepts its own or 0)
    d1l::InGameRequest r;
    std::string err;
    EXPECT(!d1l::parseInGameRequest("garbage", r, err) && r.requestedUnixMs == 0);
    EXPECT(!d1l::parseInGameRequest("{\"schema\":1,\"requested_unix_ms\":\"soon\",\"note\":\"x\",\"screenshot_requested\":false}", r, err) && r.requestedUnixMs == 0);
    EXPECT(d1l::inGameResultJson(r.requestedUnixMs, false, "", "the request could not be read") ==
           "{\"schema\":1,\"requested_unix_ms\":0,\"ok\":false,\"id\":\"\",\"message\":\"the request could not be read\"}");
}

}  // namespace

int main() {
    parsing();
    refusals();
    description();
    result();
    pick();
    folder();
    gate();
    take();
    unreadableTime();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("ingame_report_tests: ok");
    return 0;
}
