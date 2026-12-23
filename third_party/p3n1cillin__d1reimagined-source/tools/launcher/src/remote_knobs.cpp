// SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Project Tiger launcher - the client knobs document, the pure parts (see remote_knobs.h).
#include "remote_knobs.h"

#include <set>

#include "d1l/json.h"
#include "update.h"

namespace d1l {
namespace {

bool upperDigitUnderscore(char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

bool contains(std::string_view s, std::string_view needle) { return s.find(needle) != std::string_view::npos; }

}  // namespace

std::set<std::string> parseAllowList(std::string_view text) {
    std::set<std::string> out;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t eol = text.find('\n', pos);
        if (eol == std::string_view::npos) eol = text.size();
        std::string_view line = text.substr(pos, eol - pos);
        pos = eol + 1;
        line = line.substr(0, line.find('#'));
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t' || line.front() == '\xEF' || line.front() == '\xBB' || line.front() == '\xBF')) line.remove_prefix(1);
        while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r')) line.remove_suffix(1);
        std::string why;
        if (!line.empty() && remoteKeyAllowed(line, why)) out.insert(std::string(line));
    }
    return out;
}

std::string clientKnobsUrl(std::string_view releaseUrl, std::string_view override) {
    std::string url;
    if (!override.empty()) {
        url = std::string(override);
    } else {
        const std::size_t scheme = releaseUrl.find("://");
        if (scheme == std::string_view::npos) return {};
        const std::size_t end = releaseUrl.find_first_of("/?#", scheme + 3);
        url = std::string(releaseUrl.substr(0, end)) + kClientKnobsPath;
    }
    return urlAllowed(url) ? url : std::string();
}

bool remoteKeyAllowed(std::string_view key, std::string& why) {
    if (key.size() < 4 || key.size() > 63 || key.substr(0, 3) != "D1_") {
        why = "the key is not D1_ followed by 1 to 60 of A-Z, 0-9 and _";
        return false;
    }
    for (const char c : key.substr(3)) {
        if (!upperDigitUnderscore(c)) {
            why = "the key is not D1_ followed by 1 to 60 of A-Z, 0-9 and _";
            return false;
        }
    }
    static const char* const names[] = {"D1_UPDATE_API", "D1_CLIENT_KNOBS_URL", "D1_NO_REMOTE_KNOBS", "D1_NO_UPDATE_CHECK"};
    for (const char* n : names) {
        if (key == n) {
            why = "the key is one a server may never set";
            return false;
        }
    }
    if (key.substr(0, 12) == "D1_LAUNCHER_") {
        why = "the launcher's own keys (D1_LAUNCHER_*) are never set from a server";
        return false;
    }
    static const char* const words[] = {"PATH", "DIR", "ROOT", "REPO", "URL", "API", "HOST", "ADDR", "KEY", "TOKEN", "EXE", "CMD"};
    for (const char* w : words) {
        if (contains(key, w)) {
            why = std::string("the key names a path, address, program or credential (") + w + ")";
            return false;
        }
    }
    return true;
}

bool remoteValueAllowed(std::string_view value, std::string& why) {
    if (value.size() > 64) {
        why = "the value is longer than 64 characters";
        return false;
    }
    for (const char c : value) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == ',' ||
                        c == '+' || c == '-';
        if (!ok) {
            why = "the value has a character outside A-Z a-z 0-9 _ . , + -";
            return false;
        }
    }
    return true;
}

ClientKnobs parseClientKnobs(std::string_view text, const std::set<std::string>& allowed) {
    ClientKnobs out;
    if (text.size() > kClientKnobsMaxBytes) {
        out.why = "the document is larger than expected";
        return out;
    }
    Json doc;
    std::string error;
    if (!Json::parse(text, doc, error) || !doc.isObject()) {
        out.why = "the document is not a JSON object";
        return out;
    }
    const Json* version = doc.find("version");
    if (!version || version->type() != Json::Type::Number || version->asString() != "1") {
        out.why = "the document's version is not 1";
        return out;
    }
    const Json* env = doc.find("env");
    if (!env || !env->isObject()) {
        out.why = "the document has no env object";
        return out;
    }
    out.usable = true;
    std::set<std::string> seen;
    for (const auto& [key, value] : env->members()) {
        std::string why;
        if (!remoteKeyAllowed(key, why)) {
            out.dropped.push_back("dropped " + key + ": " + why);
            continue;
        }
        if (allowed.find(key) == allowed.end()) {
            out.dropped.push_back("dropped " + key + ": not allowed");
            continue;
        }
        if (!value.isString()) {
            out.dropped.push_back("dropped " + key + ": the value is not a string");
            continue;
        }
        if (!remoteValueAllowed(value.asString(), why)) {
            out.dropped.push_back("dropped " + key + ": " + why);
            continue;
        }
        if (!seen.insert(key).second) {
            out.dropped.push_back("dropped " + key + ": listed twice");
            continue;
        }
        if (out.accepted.size() >= kClientKnobsMaxEntries) {
            out.dropped.push_back("dropped " + key + ": more than 64 entries");
            continue;
        }
        out.accepted.emplace_back(key, value.asString());
    }
    return out;
}

ResolvedKnobs resolveClientKnobs(std::string_view fetched, std::string_view cached, const std::set<std::string>& allowed) {
    ResolvedKnobs r;
    r.source = "none";
    if (!fetched.empty()) {
        ClientKnobs k = parseClientKnobs(fetched, allowed);
        if (k.usable) {
            r.knobs = std::move(k);
            r.source = "server";
            r.cacheToWrite = std::string(fetched);
            return r;
        }
        r.notes.push_back("client knobs: the server's document is not usable (" + k.why + ")");
    }
    if (!cached.empty()) {
        ClientKnobs k = parseClientKnobs(cached, allowed);
        if (k.usable) {
            r.knobs = std::move(k);
            r.source = "cache";
            return r;
        }
        r.notes.push_back("client knobs: the cached copy is not usable (" + k.why + ")");
    }
    return r;
}

std::vector<std::pair<std::string, std::string>> applyPrecedence(const std::vector<std::pair<std::string, std::string>>& accepted,
                                                                 const std::function<bool(const std::string&)>& isSet,
                                                                 std::vector<std::string>* skipped) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& kv : accepted) {
        if (isSet && isSet(kv.first)) {
            if (skipped) skipped->push_back(kv.first);
            continue;
        }
        out.push_back(kv);
    }
    return out;
}

std::string settingsWithRemote(std::string_view launcherEnvText, const std::vector<std::pair<std::string, std::string>>& applied) {
    std::string out(launcherEnvText);
    if (applied.empty()) return out;
    if (!out.empty() && out.back() != '\n') out += '\n';
    out += "# client knobs from the project's server (client-knobs.cache.json keeps the last good copy)\n";
    for (const auto& kv : applied) out += kv.first + "=" + kv.second + "\n";
    return out;
}

}  // namespace d1l
