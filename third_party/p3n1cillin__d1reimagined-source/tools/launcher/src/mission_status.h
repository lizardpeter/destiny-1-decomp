// SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Project Tiger launcher - the live mission status the project's server serves (GET <origin>/api/mission-status), the pure parts (no Windows
// calls, unit tested): the address, the strict parse, the label shown after a mission's name, and a small thread-safe holder. The fetch itself
// is in destiny_main.cpp (update_win.h fetchSmallText, on a thread of its own). Nothing is cached: a failure of any kind keeps the label
// baked into the build (the lab column of activities.tsv, d1l::labMarker).
//
//   {"version": 1, "missions": {"168": {"status": "works|issues|broken|crash|untested", "note": "plain text, at most 100 chars",
//                                       "updated": "2026-12-12T10:00:00Z"}}}
//
// The note is plain text: it is drawn as text and never interpreted. Control characters are dropped and a longer note is cut to 100 characters.
#pragma once

#include <map>
#include <mutex>
#include <string>
#include <string_view>

#include "d1l/activities.h"

namespace d1l {

constexpr const char* kMissionStatusPath = "/api/mission-status";
constexpr const char* kMissionStatusUrlEnv = "D1_MISSION_STATUS_URL";  // the full address (a test server)
constexpr int kMissionStatusTimeoutMs = 3000;
constexpr std::size_t kMissionStatusMaxBytes = 256 * 1024;  // a larger answer is not ours
constexpr std::size_t kMissionStatusNoteMax = 100;          // characters shown

struct MissionStatus {
    std::string status;  // "works", "issues", "broken", "crash" or "untested"
    std::string note;    // plain text, already cleaned and cut
};
using MissionStatusMap = std::map<int, MissionStatus>;  // by activity index

// <origin of releaseUrl>/api/mission-status ("" when releaseUrl has no usable origin). `override` (D1_MISSION_STATUS_URL), when not empty, is
// used as it is. The result must still pass update.h urlAllowed; "" when it does not.
std::string missionStatusUrl(std::string_view releaseUrl, std::string_view override);

// The document's valid entries. An empty map when the text is too large, not JSON, not an object, or its version is not 1. An entry with an
// unknown status or an index that is not 1-65535 (a decimal string) is left out, the others stand.
MissionStatusMap parseMissionStatus(std::string_view json);

// The label for a mission: "(works)", "(issues: note)", "(issues)", "(broken: note)", "(broken)", "(crashes: note)", "(crashes)",
// "(untested)". "" for an unknown status.
std::string missionStatusLabel(const MissionStatus& s);

// What the picker shows after an activity's name: the live label when the server gave one for it, else the baked one (labMarker).
std::string missionMarker(const Activity& a, const MissionStatusMap* live);

// The fetched statuses, set once from a worker thread and read by the UI thread.
class MissionStatusBoard {
public:
    void set(MissionStatusMap m) {
        std::lock_guard<std::mutex> g(mutex_);
        map_ = std::move(m);
    }
    std::string marker(const Activity& a) const {
        std::lock_guard<std::mutex> g(mutex_);
        return missionMarker(a, &map_);
    }

private:
    mutable std::mutex mutex_;
    MissionStatusMap map_;
};

}  // namespace d1l
