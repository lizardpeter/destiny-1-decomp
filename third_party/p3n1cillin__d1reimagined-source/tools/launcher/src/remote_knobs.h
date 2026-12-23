// SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Project Tiger launcher - the client knobs document the project's server serves (GET <origin>/api/client-knobs), the pure parts (no
// Windows calls, unit tested): the address, the strict validation, the cached copy as the fallback, and the precedence rule. A client fix
// that is a D1_* switch of the emulator can be flipped for every tester without a download. The fetch itself is in destiny_main.cpp.
//
//   {"version": 1, "env": {"D1_SOME_KNOB": "1", "D1_OTHER": ""}}
//
// Any other top-level field is ignored; a version other than 1 makes the whole document unusable. Paths, endpoints, executables and
// credentials can never be set from here: a key must be on the release's own allow list (remote-knobs.allow, next to the session script; a
// missing file allows nothing), and the key/value rules and the deny rules below still apply on top. A knob the tester set (process
// environment or launcher.env) always wins.
#pragma once

#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace d1l {

constexpr const char* kClientKnobsUrlEnv = "D1_CLIENT_KNOBS_URL";  // the full address (a test server)
constexpr const char* kNoRemoteKnobsEnv = "D1_NO_REMOTE_KNOBS";    // "1": nothing is fetched or cached
constexpr const char* kClientKnobsPath = "/api/client-knobs";
constexpr const char* kClientKnobsCacheName = "client-knobs.cache.json";  // in the install folder
constexpr int kClientKnobsTimeoutMs = 3000;
constexpr std::size_t kClientKnobsMaxEntries = 64;
constexpr std::size_t kClientKnobsMaxBytes = 64 * 1024;  // a larger answer is not ours

// <origin of releaseUrl>/api/client-knobs ("" when releaseUrl has no usable origin). `override` (D1_CLIENT_KNOBS_URL), when not empty,
// is used as it is. The result must still pass update.h urlAllowed; "" when it does not.
std::string clientKnobsUrl(std::string_view releaseUrl, std::string_view override);

// The names in remote-knobs.allow: one per line, the rest of a line after # is a comment; a line that is not a valid key is ignored.
std::set<std::string> parseAllowList(std::string_view text);
// Is `key` one a remote document may set? False with `why`: ^D1_[A-Z0-9_]{1,60}$ and none of the denied names or words.
bool remoteKeyAllowed(std::string_view key, std::string& why);
// ^[A-Za-z0-9_.,+-]{0,64}$ (the server checks the same set)
bool remoteValueAllowed(std::string_view value, std::string& why);

struct ClientKnobs {
    bool usable = false;                                         // a version 1 document that parsed
    std::vector<std::pair<std::string, std::string>> accepted;   // in the document's order
    std::vector<std::string> dropped;                            // one plain line per dropped entry (key only, never the value)
    std::string why;                                             // when !usable
};
// Parses and validates a document. A key not in `allowed` is dropped as "not allowed". At most kClientKnobsMaxEntries valid entries are
// accepted, the rest are dropped. A key listed twice: the first counts.
ClientKnobs parseClientKnobs(std::string_view json, const std::set<std::string>& allowed);

// What the start uses: the fetched document when it is usable (then `cacheToWrite` is its text, to keep as the last good copy), else the
// cached copy (when usable), else nothing. `fetched` is empty when the fetch failed.
struct ResolvedKnobs {
    ClientKnobs knobs;
    std::string source;        // "server", "cache" or "none"
    std::string cacheToWrite;  // empty: leave the cache as it is
    std::vector<std::string> notes;  // for the log
};
ResolvedKnobs resolveClientKnobs(std::string_view fetched, std::string_view cached, const std::set<std::string>& allowed);

// The accepted knobs the tester did not set. `isSet(key)` says whether the tester's process environment or launcher.env has the key (an
// empty value in launcher.env counts as set: it means "unset this knob"). `skipped` gets the keys that were not applied.
std::vector<std::pair<std::string, std::string>> applyPrecedence(const std::vector<std::pair<std::string, std::string>>& accepted,
                                                                 const std::function<bool(const std::string&)>& isSet,
                                                                 std::vector<std::string>* skipped = nullptr);

// launcher.env's text followed by the applied knobs as D1_KEY=VALUE lines: the file the session script reads (Start-D1Session.ps1 -Settings).
std::string settingsWithRemote(std::string_view launcherEnvText, const std::vector<std::pair<std::string, std::string>>& applied);

}  // namespace d1l
