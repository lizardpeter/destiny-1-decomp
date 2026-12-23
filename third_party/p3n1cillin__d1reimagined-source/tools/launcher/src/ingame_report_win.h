// SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Destiny.exe - the in-game "Report a problem" request: while a session runs, a worker checks once a second for the request file the
// emulator's F10 panel writes (D1_REPORT_REQUEST), sends a bug report the way the Report a problem button does, and writes the answer
// to D1_REPORT_RESULT. At most kInGameMaxPerSession reports a session, kInGameMinGapMs apart. The pure parts are d1l/ingame_report.h (tested).
#pragma once

#include <string>

#include "d1l/diag.h"
#include "report_upload.h"

namespace d1_ingame {

// The request and result files (D1_REPORT_REQUEST / D1_REPORT_RESULT) and the emulator's screenshots folder ("" when unknown).
struct Paths {
    std::wstring request, result, screenshots;
};

// A session starts: deletes both files and starts this session's worker (an earlier session's is told to stop). UI thread.
void begin(const Paths& paths);
// What a report built now is made from. Until it is given the worker leaves a request in place; call it once after begin() and again when the
// session's facts change in a way a report should show. Gathering it reads files, so never call it per frame. UI thread.
void publish(const d1_upload::Inputs& in, const d1l::SessionFacts& facts);
// The session ended: the worker stops (a send in flight finishes, its report was queued first, but no result is left behind), both files are deleted.
void end();
// At exit: waits up to `maxWaitMs` for the workers to finish and joins them; one still sending is let go (its state is its own, so that is safe).
// True when a worker was still sending after maxWaitMs: the caller then ends the process without running static
// destructors (the report was queued first and is retried at the next start).
bool shutdown(int maxWaitMs);

}  // namespace d1_ingame
