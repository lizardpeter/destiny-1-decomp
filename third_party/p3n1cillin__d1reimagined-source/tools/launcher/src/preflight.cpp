// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The memory check before the emulator starts (d1l/preflight.h).
#include "d1l/preflight.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <map>
#include <set>

#include "d1l/diag.h"
#include "d1l/json.h"

namespace d1l {

namespace {
constexpr unsigned long long kMb = 1024ull * 1024ull;
constexpr unsigned long long kMaxExtraMb = 1ull << 20;  // far beyond any real setting; keeps the sum from overflowing

unsigned long long extraOf(const Json& general, const char* key) {
    const Json* v = general.find(key);
    if (!v || v->type() != Json::Type::Number) return 0;
    const long long n = v->asInt(0);
    if (n <= 0) return 0;
    return std::min<unsigned long long>(static_cast<unsigned long long>(n), kMaxExtraMb);
}

// Whole decimal number at the start of `s` (after blanks); false when there is none.
bool readNumber(const std::string& s, size_t& pos, unsigned long long& out) {
    while (pos < s.size() && s[pos] == ' ') ++pos;
    if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos]))) return false;
    unsigned long long v = 0;
    while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) {
        v = v * 10 + static_cast<unsigned>(s[pos] - '0');
        if (v > (1ull << 40)) v = 1ull << 40;
        ++pos;
    }
    out = v;
    return true;
}

// Rounded up to a multiple of 256 MB so the number the player is told to free is easy to act on.
unsigned long long roundUpBytes(unsigned long long bytes) {
    const unsigned long long step = 256 * kMb;
    return (bytes + step - 1) / step * step;
}
namespace fs = std::filesystem;

bool realDir(const fs::path& p) {
    std::error_code ec;
    return fs::symlink_status(p, ec).type() == fs::file_type::directory;  // a junction has its own type, so it is not one
}

std::vector<fs::path> entries(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) out.push_back(it->path());
    return out;
}

// "<yyyymmdd>-<hhmmss>-play-<yyyymmdd>-<hhmmss>" ('0' = a digit), else "".
std::string launcherRunName(const fs::path& p) {
    static const char shape[] = "00000000-000000-play-00000000-000000";
    const auto name = p.filename().native();
    if (name.size() != sizeof shape - 1) return {};
    std::string out;
    for (size_t i = 0; i < name.size(); ++i) {
        const bool fits = shape[i] == '0' ? name[i] >= '0' && name[i] <= '9' : name[i] == static_cast<fs::path::value_type>(shape[i]);
        if (!fits) return {};
        out += static_cast<char>(name[i]);
    }
    return out;
}

// A text value of paths.json as a path; empty when there is none.
fs::path jsonPath(const std::string& pathsJson, const char* key) {
    Json j;
    std::string error;
    if (!Json::parse(pathsJson, j, error) || !j.isObject()) return {};
    const Json* v = j.find(key);
    if (!v || !v->isString()) return {};
    const std::string& text = v->asString();
    return fs::path(std::u8string(text.begin(), text.end()));
}

fs::file_time_type lastChange(const fs::path& run) {
    std::vector<fs::path> look = entries(run);
    if (realDir(run / "boot")) {
        const std::vector<fs::path> boot = entries(run / "boot");
        look.insert(look.end(), boot.begin(), boot.end());
    }
    look.push_back(run);
    fs::file_time_type last = fs::file_time_type::min();
    for (const fs::path& p : look) {
        std::error_code ec;
        const fs::file_time_type at = fs::last_write_time(p, ec);
        if (!ec && at > last) last = at;
    }
    return last;
}

// Removes what it can; a link or junction is removed itself, its target is never entered.
void removeTree(const fs::path& p, unsigned long long& bytes) {
    std::error_code ec;
    const fs::file_type type = fs::symlink_status(p, ec).type();
    if (type == fs::file_type::directory) {
        for (const fs::path& child : entries(p)) removeTree(child, bytes);
    }
    std::uintmax_t size = type == fs::file_type::regular ? fs::file_size(p, ec) : 0;
    if (ec) size = 0;
    if (fs::remove(p, ec) && !ec) bytes += size;
}
}  // namespace

std::vector<fs::path> cleanableStaging(const std::string& pathsJson, bool workspaceInEnv, const fs::path& defaultData, const fs::path& pathsJsonFolder) {
    if (workspaceInEnv) return {};
    fs::path data = defaultData;
    if (!pathsJson.empty()) {
        Json j;
        std::string error;
        if (!Json::parse(pathsJson, j, error) || !j.isObject() || j.find("workspace") || j.find("staging")) return {};
        if (const Json* r = j.find("root"); r && r->isString() && !r->asString().empty()) {
            const std::string& root = r->asString();
            data = fs::path(std::u8string(root.begin(), root.end()));
        }
    }
    std::vector<fs::path> out;
    if (!data.empty()) out.push_back(data / "d1preservation-main" / "cfw-staging");
    if (!pathsJsonFolder.empty()) out.push_back(pathsJsonFolder / "staging");
    return out;
}

CleanUp removeOldRuns(const std::vector<fs::path>& staging, bool lowSpace, fs::file_time_type now) {
    struct Run {
        std::string name;
        fs::path dir;
    };
    std::vector<Run> runs;
    for (const fs::path& s : staging) {
        for (const char* sub : {"full-game", "contained-boot"}) {
            if (!realDir(s / sub)) continue;
            for (const fs::path& dir : entries(s / sub)) {
                const std::string name = launcherRunName(dir);
                if (!name.empty() && realDir(dir)) runs.push_back({name, dir});
            }
        }
    }
    std::sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return a.name > b.name; });  // newest first: the stamp leads

    const size_t keep = lowSpace ? 3 : 10;
    std::map<fs::path, int> perParent;
    std::set<fs::path> refusedKept;
    std::set<std::string> keptSessions;  // the play-... part of the kept runs
    std::vector<Run> old;
    std::vector<fs::file_time_type> changed;
    for (const Run& run : runs) changed.push_back(lastChange(run.dir));
    const size_t latest = static_cast<size_t>(std::max_element(changed.begin(), changed.end()) - changed.begin());
    // With the clock set back, new files carry the wrong time too: this session's run is the latest one that is not after now.
    size_t recent = runs.size();
    for (size_t i = 0; i < runs.size(); ++i)
        if (changed[i] <= now && (recent == runs.size() || changed[i] > changed[recent])) recent = i;
    for (size_t i = 0; i < runs.size(); ++i) {
        const fs::path parent = runs[i].dir.parent_path();
        std::error_code ec;
        const bool nearReport = perParent[parent]++ < 3;
        const bool refused = fs::exists(runs[i].dir / "boot-refused.txt", ec) && refusedKept.insert(parent).second;
        if (i < keep || i == latest || i == recent || nearReport || refused || (!lowSpace && changed[i] > now - std::chrono::hours(24)))
            keptSessions.insert(runs[i].name.substr(16));
        else
            old.push_back(runs[i]);
    }

    CleanUp r;
    for (const Run& run : old) {
        removeTree(run.dir, r.bytes);
        std::error_code ec;
        if (fs::exists(run.dir, ec)) continue;  // in use: tried again at a later start
        ++r.removed;
        const std::string session = run.name.substr(16);
        const fs::path trace = run.dir.parent_path().parent_path() / session;
        if (!keptSessions.count(session) && realDir(trace)) removeTree(trace, r.bytes);
    }
    return r;
}

unsigned long long extraMemoryMb(const std::string& configJson) {
    Json root;
    std::string error;
    if (!Json::parse(configJson, root, error) || !root.isObject()) return 0;
    const Json* general = root.find("General");
    if (!general || !general->isObject()) return 0;
    return extraOf(*general, "extra_dmem_in_mbytes") + extraOf(*general, "extra_fmem_in_mbytes");
}

unsigned long long commitNeededMb(unsigned long long extraMb) { return kEmulatorBackingMb + extraMb + kCommitMarginMb; }

std::vector<PagingFile> parsePagingFiles(const std::vector<std::string>& lines) {
    std::vector<PagingFile> out;
    for (const std::string& raw : lines) {
        size_t b = 0;
        while (b < raw.size() && raw[b] == ' ') ++b;
        if (b >= raw.size()) continue;  // an empty entry is no page file
        PagingFile f;
        std::string lower = raw;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const size_t sys = lower.find(".sys", b);
        const bool shaped = raw.size() >= b + 3 && raw[b + 1] == ':' && raw[b + 2] == '\\' && sys != std::string::npos;
        if (!shaped || (!std::isalpha(static_cast<unsigned char>(raw[b])) && raw[b] != '?')) {
            f.onLetterDrive = false;
            out.push_back(f);
            continue;
        }
        f.drive = raw[b] == '?' ? 0 : static_cast<char>(std::toupper(static_cast<unsigned char>(raw[b])));
        size_t pos = sys + 4;
        unsigned long long a = 0, m = 0;
        const bool haveSizes = readNumber(raw, pos, a) && readNumber(raw, pos, m);
        f.initialMb = haveSizes ? a : 0;
        f.maxMb = haveSizes ? m : 0;
        f.systemManaged = raw[b] == '?' || !haveSizes || (a == 0 && m == 0);
        out.push_back(f);
    }
    return out;
}

Growth pageFileGrowth(bool listRead, const std::vector<PagingFile>& files, char systemDrive,
                      const std::function<bool(char, unsigned long long&)>& freeBytes) {
    Growth g;
    if (!listRead) return g;
    std::map<char, unsigned long long> left;  // free space still unclaimed, per drive
    unsigned long long best = 0;
    for (const PagingFile& f : files) {
        if (!f.onLetterDrive) return Growth{};  // cannot follow this entry
        const char drive = f.drive ? f.drive : static_cast<char>(std::toupper(static_cast<unsigned char>(systemDrive)));
        if (!drive) return Growth{};
        if (!left.count(drive)) {
            unsigned long long free = 0;
            if (!freeBytes || !freeBytes(drive, free)) return Growth{};
            left[drive] = free;
        }
        unsigned long long want = left[drive];  // system managed: up to the free space
        if (!f.systemManaged) want = std::min(want, f.maxMb > f.initialMb ? (f.maxMb - f.initialMb) * kMb : 0ull);
        left[drive] -= want;
        g.bytes += want;
        // Only a system-managed page file grows into its drive's free space, so only it names a drive to free; a sized one is
        // capped by its maximum, where freeing disk space does not help.
        if (f.systemManaged && (want > best || !g.drive)) {
            best = std::max(best, want);
            g.drive = drive;
        }
    }
    g.known = true;  // an empty list is known too: no page file, nothing to grow
    return g;
}

Preflight commitPreflight(unsigned long long needMb, unsigned long long availCommitBytes, unsigned long long growableBytes, bool growthKnown,
                          const std::string& drive, const CommitProbe& probe) {
    Preflight r;
    const unsigned long long need = needMb * kMb;
    r.log = "memory check: needs " + formatBytes(need) + ", Windows can commit " + formatBytes(availCommitBytes) + " now" +
            (growthKnown ? ", the page file can add up to " + formatBytes(growableBytes) : ", page-file growth not known");
    if (availCommitBytes >= need) {
        r.log += " -> ok";
        return r;
    }
    if (growthKnown && availCommitBytes + growableBytes >= need) {
        std::string err;
        if (!probe || probe((needMb - kCommitMarginMb) * kMb, err)) {
            r.log += probe ? " -> ok (needs the page file to grow; Windows granted the allocation)" : " -> ok (needs the page file to grow)";
            return r;
        }
        // The page file looked big enough but Windows refused the allocation: what to free is what the free commit lacks.
        r.verdict = Verdict::Refuse;
        r.log += " -> refused, the allocation was refused (" + err + ")";
        r.message = "The game needs about " + formatBytes(need) + " of memory it can reserve, and Windows can only give it " + formatBytes(availCommitBytes) + " right now. ";
        if (!drive.empty())
            r.message += "Free about " + formatBytes(roundUpBytes(need - availCommitBytes)) + " on " + drive + " (the drive with the page file), or close other programs, then press Play again.";
        else
            r.message += "Close other programs, or let Windows manage the page file size (or raise its maximum) in Windows' virtual memory settings, then press Play again.";
        return r;
    }
    const std::string needText = formatBytes(need);
    if (!growthKnown) {
        r.verdict = Verdict::Warn;
        r.log += " -> warning, started anyway";
        r.message = "Windows may not have enough memory free for the game (about " + needText + " needed). If it closes without a message, close other programs and free disk space.";
        return r;
    }
    const unsigned long long give = availCommitBytes + growableBytes;
    const unsigned long long shortBy = roundUpBytes(need - give);
    r.verdict = Verdict::Refuse;
    r.log += " -> refused, short by " + formatBytes(need - give);
    r.message = "The game needs about " + needText + " of memory it can reserve, and Windows can only give it " + formatBytes(give) + " right now. ";
    if (!drive.empty()) {
        // A system-managed page file grows into this drive's free space.
        r.message += "Free about " + formatBytes(shortBy) + " on " + drive + " (the drive with the page file), or close other programs, then press Play again.";
    } else {
        // No page file, or one with a set maximum: freeing disk space does not help.
        r.message += "Close other programs, or let Windows manage the page file size (or raise its maximum) in Windows' virtual memory settings, then press Play again.";
    }
    return r;
}

Preflight drivePreflight(const std::vector<DriveFree>& folders, const std::set<std::string>& accepted) {
    Preflight r;
    r.log = "drive check:";
    for (const DriveFree& f : folders) {
        const std::string free = std::to_string(f.freeBytes / kMb) + " MB free";
        r.log += " " + f.drive + " " + (f.read ? free : std::string("free space not readable, skipped")) + " (" + f.use + ");";
        if (!f.read || f.freeBytes >= kDriveNeedBytes || r.verdict == Verdict::Refuse) continue;
        const std::string entry = f.drive + "|" + f.use;
        if (accepted.count(entry)) {
            r.verdict = Verdict::Warn;
            continue;
        }
        r.verdict = Verdict::Refuse;
        r.refusedBy = entry;
        r.message = "Drive " + f.drive + " is almost full: " + free + ". Destiny needs at least 1 GB there " + f.use +
                    ". Free some space first, or press Play again to try anyway.";
    }
    r.log += r.verdict == Verdict::Refuse ? " -> refused" : r.verdict == Verdict::Warn ? " -> refused before; Play pressed again, starting anyway" : " -> ok";
    return r;
}

std::vector<DriveFree> startDrives(const fs::path& data, const fs::path& staging, const fs::path& emulator, const fs::path& local, const DriveReader& read) {
    std::vector<DriveFree> drives = {read(data, "for its data"), read(staging, "for its data"), read(emulator, "to run")};
    if (!local.empty()) {
        const DriveFree own = read(local, "to run");
        if (std::none_of(drives.begin(), drives.end(), [&](const DriveFree& d) { return d.drive == own.drive; })) drives.push_back(own);
    }
    return drives;
}

bool sessionDriveLow(const std::vector<DriveFree>& drives) { return drives.size() > 1 && drives[1].read && drives[1].freeBytes < kLowSpaceBytes; }

fs::path sessionStaging(const std::string& pathsJson, const fs::path& envStaging, const fs::path& envWorkspace, const fs::path& envRoot,
                        const fs::path& pathsJsonFolder) {
    if (!envStaging.empty()) return envStaging;
    if (const fs::path p = jsonPath(pathsJson, "staging"); !p.empty()) return p;
    fs::path workspace = !envWorkspace.empty() ? envWorkspace : jsonPath(pathsJson, "workspace");
    if (workspace.empty()) {
        const fs::path root = !envRoot.empty() ? envRoot : jsonPath(pathsJson, "root");
        if (!root.empty()) workspace = root / "d1preservation-main";
    }
    return workspace.empty() ? pathsJsonFolder / "staging" : workspace / "cfw-staging";
}

fs::path emulatorFolder(const fs::path& envEmulator, const fs::path& release, const std::string& pathsJson) {
    if (!envEmulator.empty()) return envEmulator;
    std::error_code ec;
    const fs::path bundled = release / "bin" / "shadPS4";
    if (fs::exists(bundled / "shadPS4.exe", ec)) return bundled;
    const fs::path configured = jsonPath(pathsJson, "shadps4");
    return configured.empty() ? release : configured;
}

}  // namespace d1l
