// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Destiny.exe - reads the facts of this PC (system.txt) and Windows' crash records of our programs (windows-events.txt) for a bug
// report. The text formats are d1l/diag.h (unit tested). Nothing here throws; what cannot be read says so and why.
#pragma once

#include <windows.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "d1l/diag.h"
#include "d1l/preflight.h"

namespace d1_diag {

// What the facts are read about.
struct Inputs {
    std::wstring release;      // the release folder (the one holding Destiny.exe's repository)
    std::wstring data;         // the data folder ("" when unknown)
    std::wstring game;         // the game dump folder from paths.json ("" when unknown)
    std::wstring emulator;     // the folder of shadPS4.exe ("" until a start was checked)
    std::wstring checkEmulator; // the emulator folder a start check resolved ("" : the release check resolves it itself)
    std::wstring pwsh;          // pwsh.exe, to run the lab's path resolver (tools\ps4_setup\D1Paths.ps1) for the release check ("" : not checked)
    d1l::SessionFacts session; // mode, session, start time
};

// The facts. Never throws. Bounded work (folder scans stop at a fixed number of entries).
d1l::SystemFacts gatherSystemFacts(const Inputs& in);
// The release check (d1l::releaseCheckLines) for the emulator and the relay (the server programs) the launcher is configured to start, as
// the start path resolves them: tools\ps4_setup\D1Paths.ps1 (ShadPS4, ServerBin), so D1_SHADPS4, D1_SERVER_BIN, a release's own bin and
// paths.json all count. Links, "..", short names and \\?\ are resolved when the folder exists. The version of a part is the RELEASE.txt at the
// root of its release (the folder above its "bin"). Empty (not checked) unless RELEASE.txt sits beside the launcher: a tester release.
// Starts pwsh for each folder that is not given: call it off the UI thread. Never throws.
std::vector<std::string> releaseCheck(const Inputs& in);
// The report's "[release folders]" section for `in` (d1l::releaseSectionText); for an Async of its own, so that a slow resolver costs
// only this section.
std::string releaseCheckSection(const Inputs& in);
// The "WARNING: " lines of a releaseCheck, without the prefix.
std::vector<std::string> releaseCheckWarnings(const std::vector<std::string>& lines);
// How many package files of the game dump folder `game` are online-only (OneDrive files on demand). Reads attributes only, so nothing is
// downloaded. 0 when the folder is empty/unknown or nothing is online-only. Never throws.
int gameOnlineOnlyCount(const std::wstring& game);
// What the memory check (d1l/preflight.h) needs from Windows: the free commit now and how far the page files can grow. Never throws.
struct CommitReading {
    bool ok = false;  // false: the memory status could not be read (`error` says why)
    unsigned long long availBytes = 0;
    d1l::Growth growth;  // known = false when the page-file list could not be read or followed
    std::string error;
};
CommitReading readCommit();
// Asks Windows for `bytes` of page-file-backed commit (a mapping, closed at once, nothing mapped or touched). False with the Windows error.
bool probeCommit(unsigned long long bytes, std::string& error);
// The free space this user has on the drive of `folder` (its nearest existing parent when it is not there yet), for drivePreflight.
d1l::DriveFree readDrive(const std::wstring& folder, const char* use);
// system.txt, ready to put in a report (not yet redacted).
std::string systemText(const Inputs& in);
// windows-events.txt: the Application log's records of our programs and the System log's display-driver resets, last 14 days. `roots`
// are the release folders (pwsh.exe counts as ours only inside one). Not yet redacted.
std::string windowsEventsText(const std::vector<std::string>& roots);

// A text made on another thread, waited for with a limit. The thread is never stopped: when the wait runs out it finishes by itself and
// its result is dropped.
class Async {
public:
    explicit Async(std::function<std::string()> make);
    // Waits until `deadlineTick` (GetTickCount64 value). False when it ran out; `out` is then untouched.
    bool wait(ULONGLONG deadlineTick, std::string& out) const;

private:
    struct State;
    std::shared_ptr<State> state_;
};

}  // namespace d1_diag
