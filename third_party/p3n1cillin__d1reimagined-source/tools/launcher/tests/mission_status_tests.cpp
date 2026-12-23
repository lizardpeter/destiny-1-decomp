// SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Unit tests for the live mission status (src/mission_status.h): the address, the strict parse, the note cleaning (control and
// text-direction characters, the 100 character cut), the labels, and the merge with the baked lab labels.
#include <cstdio>
#include <string>

#include "mission_status.h"

namespace {

int failures = 0;
void expect(bool ok, const char* what, int line) {
    if (!ok) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
        ++failures;
    }
}
#define EXPECT(cond) expect((cond), #cond, __LINE__)

std::string doc(const std::string& missions, const std::string& version = "1") {
    return "{\"version\": " + version + ", \"missions\": {" + missions + "}}";
}
std::string entry(const std::string& key, const std::string& status, const std::string& note = "") {
    return "\"" + key + "\": {\"status\": \"" + status + "\", \"note\": \"" + note + "\"}";
}

void address() {
    EXPECT(d1l::missionStatusUrl("https://example.test/repos/x/releases/latest", "") == "https://example.test/api/mission-status");
    EXPECT(d1l::missionStatusUrl("https://example.test", "") == "https://example.test/api/mission-status");
    EXPECT(d1l::missionStatusUrl("no-scheme", "").empty());
    EXPECT(d1l::missionStatusUrl("https://example.test/x", "https://other.test/s.json") == "https://other.test/s.json");
    EXPECT(d1l::missionStatusUrl("https://example.test/x", "http://other.test/s.json").empty());  // https only
}

void parsing() {
    const auto m = d1l::parseMissionStatus(doc(entry("168", "works") + "," + entry("5", "issues", "hangs at the door") + "," + entry("7", "crash")));
    EXPECT(m.size() == 3 && m.at(168).status == "works" && m.at(5).note == "hangs at the door" && m.at(7).note.empty());

    // not ours: wrong version, not JSON, not an object, too large, no missions
    EXPECT(d1l::parseMissionStatus(doc(entry("1", "works"), "2")).empty());
    EXPECT(d1l::parseMissionStatus("not json").empty());
    EXPECT(d1l::parseMissionStatus("[]").empty());
    EXPECT(d1l::parseMissionStatus("").empty());
    EXPECT(d1l::parseMissionStatus("{\"version\": 1}").empty());
    EXPECT(d1l::parseMissionStatus(doc(entry("1", "works")) + std::string(d1l::kMissionStatusMaxBytes, ' ')).empty());

    // a bad entry is left out, the others stand
    const auto some = d1l::parseMissionStatus(
        doc(entry("1", "works") + "," + entry("2", "fine") + "," + entry("0", "works") + "," + entry("70000", "works") + "," + entry("x", "works") +
            "," + entry("-3", "works") + ",\"4\": 5," + entry("6", "untested")));
    EXPECT(some.size() == 2 && some.count(1) == 1 && some.count(6) == 1);
}

void notes() {
    // the note is plain text, kept as written
    const auto m = d1l::parseMissionStatus(doc(entry("1", "issues", "<b>hi</b>&amp;")));
    EXPECT(m.at(1).note == "<b>hi</b>&amp;");

    // C0 controls and DEL are dropped
    EXPECT(d1l::parseMissionStatus(doc(entry("1", "issues", "a\\u0001b\\u007fc\\nd\\te"))).at(1).note == "abcde");
    // C1 controls and the text-direction controls are dropped: LRM, RLM, LRE..RLO, LRI..PDI
    EXPECT(d1l::parseMissionStatus(doc(entry("1", "issues", "a\\u0085b\\u009fc"))).at(1).note == "abc");
    EXPECT(d1l::parseMissionStatus(doc(entry("1", "issues", "a\\u200eb\\u200fc"))).at(1).note == "abc");
    EXPECT(d1l::parseMissionStatus(doc(entry("1", "issues", "a\\u202ab\\u202bc\\u202cd\\u202de\\u202ef"))).at(1).note == "abcdef");
    EXPECT(d1l::parseMissionStatus(doc(entry("1", "issues", "a\\u2066b\\u2067c\\u2068d\\u2069e"))).at(1).note == "abcde");
    // neighbours of the ranges stay (U+200D joiner, U+2065, U+202F, U+206A is not a bidi control in the ranges)
    EXPECT(d1l::parseMissionStatus(doc(entry("1", "issues", "a\\u202fb"))).at(1).note == "a\xE2\x80\xAF" "b");
    // ordinary non-ASCII text stays
    EXPECT(d1l::parseMissionStatus(doc(entry("1", "issues", "caf\xC3\xA9 \xE2\x9C\x93"))).at(1).note == "caf\xC3\xA9 \xE2\x9C\x93");
    // a raw (unescaped) bidi override in the document is dropped too
    EXPECT(d1l::parseMissionStatus(doc(entry("1", "issues", "a\xE2\x80\xAE" "b"))).at(1).note == "ab");

    // cut to 100 characters, never in the middle of a UTF-8 sequence
    EXPECT(d1l::parseMissionStatus(doc(entry("1", "issues", std::string(300, 'x')))).at(1).note == std::string(100, 'x'));
    std::string accents;
    for (int i = 0; i < 150; ++i) accents += "\xC3\xA9";
    const std::string cut = d1l::parseMissionStatus(doc(entry("1", "issues", accents))).at(1).note;
    EXPECT(cut.size() == 200 && cut.substr(0, 2) == "\xC3\xA9" && cut.substr(198) == "\xC3\xA9");
    // dropped characters do not count toward the 100
    std::string padded;
    for (int i = 0; i < 120; ++i) padded += "\\u200e";
    EXPECT(d1l::parseMissionStatus(doc(entry("1", "issues", padded + std::string(100, 'y')))).at(1).note == std::string(100, 'y'));
}

void labels() {
    EXPECT(d1l::missionStatusLabel({"works", "ignored"}) == "(works)");
    EXPECT(d1l::missionStatusLabel({"untested", "ignored"}) == "(untested)");
    EXPECT(d1l::missionStatusLabel({"issues", "slow"}) == "(issues: slow)");
    EXPECT(d1l::missionStatusLabel({"issues", ""}) == "(issues)");
    EXPECT(d1l::missionStatusLabel({"broken", "no door"}) == "(broken: no door)");
    EXPECT(d1l::missionStatusLabel({"crash", "at load"}) == "(crashes: at load)");
    EXPECT(d1l::missionStatusLabel({"crash", ""}) == "(crashes)");
    EXPECT(d1l::missionStatusLabel({"mystery", "x"}).empty());
}

void merge() {
    d1l::Activity baked;
    baked.index = 10;
    baked.lab = "untested";
    d1l::Activity played;
    played.index = 11;
    played.lab = "whole-assisted";

    // no live data: the baked label
    EXPECT(d1l::missionMarker(baked, nullptr) == "(untested)");
    EXPECT(d1l::missionMarker(played, nullptr).empty());
    const d1l::MissionStatusMap empty;
    EXPECT(d1l::missionMarker(baked, &empty) == "(untested)");

    // live data wins for the activities it names, the others keep the baked label
    const d1l::MissionStatusMap live = {{10, {"works", ""}}, {11, {"broken", "no door"}}, {12, {"issues", "x"}}};
    EXPECT(d1l::missionMarker(baked, &live) == "(works)");
    EXPECT(d1l::missionMarker(played, &live) == "(broken: no door)");
    d1l::Activity other;
    other.index = 99;
    other.lab = "untested-stand-in-start";
    EXPECT(d1l::missionMarker(other, &live) == "(untested, placeholder start)");

    // the board: empty until set, then the live label
    d1l::MissionStatusBoard board;
    EXPECT(board.marker(baked) == "(untested)");
    board.set(live);
    EXPECT(board.marker(baked) == "(works)");
    board.set({});
    EXPECT(board.marker(baked) == "(untested)");
}

}  // namespace

int main() {
    address();
    parsing();
    notes();
    labels();
    merge();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("mission_status_tests: all passed");
    return 0;
}
