// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Unit tests for the memory check before the emulator starts (d1l/preflight.h): the need from the config's extras, the page-file list, how
// far the page files can grow, and the ok / warn / refuse decision with its message. Synthetic numbers only. Run: build.ps1 -Test.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "d1l/diag.h"
#include "d1l/preflight.h"

namespace {
int failures = 0;
void expect(bool ok, const char* what, int line) {
    if (!ok) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
        ++failures;
    }
}
#define EXPECT(cond) expect((cond), #cond, __LINE__)
bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }
constexpr unsigned long long MB = 1024ull * 1024ull;
constexpr unsigned long long GB = 1024ull * MB;
}  // namespace

int main() {
    using namespace d1l;

    // --- what the start needs: 7936 + 512 MB, the config's extras, the margin.
    EXPECT(kEmulatorBackingMb == 8448);
    EXPECT(commitNeededMb(0) == 8448 + kCommitMarginMb);
    EXPECT(commitNeededMb(1024) == 8448 + 1024 + kCommitMarginMb);
    EXPECT(extraMemoryMb("{\"General\":{\"extra_dmem_in_mbytes\":2048,\"extra_fmem_in_mbytes\":256}}") == 2304);
    EXPECT(extraMemoryMb("{\"General\":{\"extra_dmem_in_mbytes\":-5,\"extra_fmem_in_mbytes\":100}}") == 100);
    EXPECT(extraMemoryMb("{\"General\":{\"extra_dmem_in_mbytes\":\"big\"}}") == 0);
    EXPECT(extraMemoryMb("{\"General\":{}}") == 0 && extraMemoryMb("{}") == 0 && extraMemoryMb("") == 0 && extraMemoryMb("not json") == 0);
    EXPECT(extraMemoryMb("{\"General\":{\"extra_dmem_in_mbytes\":999999999999}}") <= (1ull << 20));

    // --- the page-file list.
    {
        const auto f = parsePagingFiles({"C:\\pagefile.sys 1024 4096", "?:\\pagefile.sys", "d:\\pagefile.sys 0 0", "\\\\?\\Volume{x}\\pagefile.sys 100 200", ""});
        EXPECT(f.size() == 4);
        EXPECT(f[0].drive == 'C' && !f[0].systemManaged && f[0].initialMb == 1024 && f[0].maxMb == 4096 && f[0].onLetterDrive);
        EXPECT(f[1].drive == 0 && f[1].systemManaged && f[1].onLetterDrive);
        EXPECT(f[2].drive == 'D' && f[2].systemManaged);
        EXPECT(!f[3].onLetterDrive);
        EXPECT(parsePagingFiles({}).empty());
    }

    // --- how far they can grow.
    {
        std::map<char, unsigned long long> freeSpace = {{'C', 50 * GB}, {'D', 3 * GB}};
        const auto freeOf = [&](char d, unsigned long long& out) {
            const auto it = freeSpace.find(d);
            if (it == freeSpace.end()) return false;
            out = it->second;
            return true;
        };
        // system managed on the system drive: up to the drive's free space
        Growth g = pageFileGrowth(true, parsePagingFiles({"?:\\pagefile.sys"}), 'c', freeOf);
        EXPECT(g.known && g.bytes == 50 * GB && g.drive == 'C');
        // a range: up to its maximum, never beyond the free space
        g = pageFileGrowth(true, parsePagingFiles({"C:\\pagefile.sys 1024 4096"}), 'C', freeOf);
        EXPECT(g.known && g.bytes == 3072 * MB);
        g = pageFileGrowth(true, parsePagingFiles({"D:\\pagefile.sys 1024 40960"}), 'C', freeOf);
        EXPECT(g.known && g.bytes == 3 * GB && g.drive == 0);  // capped by its maximum: no drive to free
        // a fixed size cannot grow, and names no drive (freeing disk space would not help)
        g = pageFileGrowth(true, parsePagingFiles({"C:\\pagefile.sys 4096 4096"}), 'C', freeOf);
        EXPECT(g.known && g.bytes == 0 && g.drive == 0);
        // a system-managed file next to a sized one names its own drive
        g = pageFileGrowth(true, parsePagingFiles({"C:\\pagefile.sys 4096 4096", "D:\\pagefile.sys"}), 'C', freeOf);
        EXPECT(g.known && g.drive == 'D');
        // two files on one drive: the drive's space is counted once
        g = pageFileGrowth(true, parsePagingFiles({"?:\\pagefile.sys", "C:\\pagefile.sys 0 0"}), 'C', freeOf);
        EXPECT(g.known && g.bytes == 50 * GB);
        // no page file at all: known, nothing to grow
        g = pageFileGrowth(true, {}, 'C', freeOf);
        EXPECT(g.known && g.bytes == 0 && g.drive == 0);
        // not known: list unreadable, an entry that cannot be followed, a drive that cannot be read
        EXPECT(!pageFileGrowth(false, parsePagingFiles({"?:\\pagefile.sys"}), 'C', freeOf).known);
        EXPECT(!pageFileGrowth(true, parsePagingFiles({"\\\\?\\Volume{x}\\pagefile.sys 1 2"}), 'C', freeOf).known);
        EXPECT(!pageFileGrowth(true, parsePagingFiles({"Z:\\pagefile.sys 0 0"}), 'C', freeOf).known);
    }

    // --- the decision.
    {
        const unsigned long long need = commitNeededMb(0);  // 8960 MB
        // enough free commit now
        Preflight p = commitPreflight(need, 12 * GB, 0, true, "C:");
        EXPECT(p.verdict == Verdict::Ok && !p.log.empty());
        p = commitPreflight(need, need * MB, 0, false);  // exactly enough, growth unknown: still ok
        EXPECT(p.verdict == Verdict::Ok);
        // short now, but the page file can grow enough
        p = commitPreflight(need, 5 * GB, 20 * GB, true, "C:");
        EXPECT(p.verdict == Verdict::Ok && has(p.log, "grow"));
        // known not to fit: refuse, with the amount to free and the drive, in plain words
        p = commitPreflight(need, 5 * GB, 1 * GB, true, "C:");
        EXPECT(p.verdict == Verdict::Refuse);
        EXPECT(has(p.message, "needs about " + formatBytes(need * MB)) && has(p.message, "only give it " + formatBytes(6 * GB)));
        EXPECT(has(p.message, "Free about " + formatBytes(2816 * MB) + " on C:") && has(p.message, "press Play again"));  // 2.75 GB short, rounded up to 256 MB
        EXPECT(!has(p.message, "commit") && !has(p.message, "0xC0000005"));
        EXPECT(has(p.log, "refused"));
        // known, no page file and no drive: the message points at the Windows setting
        p = commitPreflight(need, 2 * GB, 0, true);
        EXPECT(p.verdict == Verdict::Refuse && has(p.message, "page file") && has(p.message, "press Play again"));
        // a sized page file that can grow a little but not enough: no "free disk space" advice
        p = commitPreflight(need, 5 * GB, 1 * GB, true);
        EXPECT(p.verdict == Verdict::Refuse && has(p.message, "maximum") && !has(p.message, "Free about"));
        // growth not known and too little free commit: a warning, never a refusal
        p = commitPreflight(need, 2 * GB, 0, false);
        EXPECT(p.verdict == Verdict::Warn && !p.message.empty() && has(p.log, "not known"));
        p = commitPreflight(need, 0, 0, false, "C:");
        EXPECT(p.verdict == Verdict::Warn);
        // the page file looks big enough: the probe decides, with the need minus the margin
        unsigned long long asked = 0;
        p = commitPreflight(need, 5 * GB, 20 * GB, true, "C:", [&](unsigned long long b, std::string&) { asked = b; return true; });
        EXPECT(p.verdict == Verdict::Ok && has(p.log, "granted") && asked == (need - kCommitMarginMb) * MB);
        p = commitPreflight(need, 8 * GB, 20 * GB, true, "C:", [](unsigned long long, std::string& e) { e = "Windows error 1450"; return false; });
        EXPECT(p.verdict == Verdict::Refuse && has(p.log, "1450") && has(p.message, "Free about "));
        // never asked when the need already fits
        p = commitPreflight(need, 12 * GB, 0, true, "C:", [](unsigned long long, std::string&) { return false; });
        EXPECT(p.verdict == Verdict::Ok);
    }

    // --- free space: under 1 GB on either drive refuses and names it; a value that cannot be read is skipped.
    {
        const auto at = [](const char* drive, const char* use, unsigned long long free) { return DriveFree{drive, use, true, free}; };
        Preflight p = drivePreflight({at("C:", "for its data", 12 * MB), at("D:", "to run", 50 * GB)});
        EXPECT(p.verdict == Verdict::Refuse && has(p.log, "refused"));
        EXPECT(p.message == "Drive C: is almost full: 12 MB free. Destiny needs at least 1 GB there for its data. Free some space first, "
                            "or press Play again to try anyway.");
        // a second press accepts that refusal only: another full drive asks again
        const std::set<std::string> accepted = {p.refusedBy};
        EXPECT(drivePreflight({at("C:", "for its data", 12 * MB)}, accepted).verdict == Verdict::Warn);
        Preflight other = drivePreflight({at("C:", "for its data", 12 * MB), at("D:", "to run", 0)}, accepted);
        EXPECT(other.verdict == Verdict::Refuse && other.refusedBy == "D:|to run");
        p = drivePreflight({at("C:", "for its data", 1 * GB), at("D:", "to run", 0)});
        EXPECT(p.verdict == Verdict::Refuse && has(p.message, "Drive D: is almost full: 0 MB free") && has(p.message, "there to run"));
        p = drivePreflight({at("C:", "for its data", 1 * GB), DriveFree{"E:", "to run"}});
        EXPECT(p.verdict == Verdict::Ok && p.message.empty() && has(p.log, "not readable, skipped") && has(p.log, "-> ok"));

        // two drives: the session folders' on a full C:, data and emulator on a roomy E:
        const DriveReader read = [&](const std::filesystem::path& folder, const char* use) {
            const bool c = folder == "staging", f = folder == "local";
            return at(c ? "C:" : f ? "F:" : "E:", use, c || f ? 12 * MB : 100 * GB);
        };
        const std::vector<DriveFree> drives = startDrives("data", "staging", "emulator", "", read);
        EXPECT(sessionDriveLow(drives) && drivePreflight(drives).refusedBy == "C:|for its data");
        EXPECT(!sessionDriveLow(startDrives("data", "data", "emulator", "", read)));
        // %LOCALAPPDATA% on a full drive of its own is refused; on a drive already listed it is not listed again
        const std::vector<DriveFree> own = startDrives("data", "data", "emulator", "local", read);
        EXPECT(own.size() == 4 && drivePreflight(own).refusedBy == "F:|to run");
        EXPECT(startDrives("data", "data", "emulator", "data", read).size() == 3);
    }
    {
        namespace fs = std::filesystem;
        EXPECT(sessionStaging("", "", "", "", "conf") == fs::path("conf") / "staging");
        EXPECT(sessionStaging("{\"root\":\"r\"}", "", "", "", "conf") == fs::path("r") / "d1preservation-main" / "cfw-staging");
        EXPECT(sessionStaging("{\"root\":\"r\",\"workspace\":\"w\"}", "", "", "", "conf") == fs::path("w") / "cfw-staging");
        EXPECT(sessionStaging("{\"staging\":\"s\"}", "", "", "", "conf") == "s" && sessionStaging("{\"staging\":\"s\"}", "e", "", "", "conf") == "e");
        const fs::path release = fs::temp_directory_path() / "d1l-emulator-folder-test";
        fs::remove_all(release);
        EXPECT(emulatorFolder("", release, "") == release && emulatorFolder("", release, "{\"shadps4\":\"x\"}") == "x");
        fs::create_directories(release / "bin" / "shadPS4");
        std::ofstream(release / "bin" / "shadPS4" / "shadPS4.exe") << "x";
        EXPECT(emulatorFolder("", release, "{\"shadps4\":\"x\"}") == release / "bin" / "shadPS4" && emulatorFolder("e", release, "") == "e");
        fs::remove_all(release);
    }

    // --- old session folders: which Staging may be cleaned, and what stays.
    {
        namespace fs = std::filesystem;
        const fs::path data = "data", config = "config";
        EXPECT(cleanableStaging("", false, data, config).size() == 2);
        EXPECT(cleanableStaging("{\"root\":\"other\"}", false, data, config).front() == fs::path("other") / "d1preservation-main" / "cfw-staging");
        EXPECT(cleanableStaging("", true, data, config).empty() && cleanableStaging("not json", false, data, config).empty());
        EXPECT(cleanableStaging("{\"workspace\":\"w\"}", false, data, config).empty() && cleanableStaging("{\"staging\":\"s\"}", false, data, config).empty());

        const fs::path base = fs::temp_directory_path() / "d1l-clean-up-test";
        const fs::path staging = base / "staging", full = staging / "full-game", outside = base / "outside";
        const auto name = [](int day) {
            char b[48];
            std::snprintf(b, sizeof b, "202601%02d-000000-play-202601%02d-000000", day, day);
            return std::string(b);
        };
        const auto session = [&](int day) { return name(day).substr(16); };
        const auto put = [](const fs::path& file) {
            fs::create_directories(file.parent_path());
            std::ofstream(file) << "0123456789";
        };
        const auto make = [&] {
            fs::remove_all(base);
            for (int day = 1; day <= 14; ++day) put(full / name(day) / "boot" / "a.log");
            put(full / name(2) / "boot-refused.txt");
            put(staging / session(1) / "playtrace.txt");
            put(staging / session(14) / "playtrace.txt");
            put(full / "my-lab-run" / "a.log");
            put(full / "20250101-000000-fg2" / "a.log");
            put(staging / "sensor-cache" / "a.bin");
            put(outside / "keep.txt");
        };
        // a link inside an old run, and one that only looks like a run: a junction on Windows (no rights needed), else a symlink
        const auto link = [](const fs::path& at, const fs::path& to) {
#ifdef _WIN32
            return std::system(("mklink /J \"" + at.string() + "\" \"" + to.string() + "\" >nul").c_str()) == 0;
#else
            std::error_code ec;
            fs::create_directory_symlink(to, at, ec);
            return !ec;
#endif
        };
        const auto day = std::chrono::hours(24);
        const auto now = fs::file_time_type::clock::now() - std::chrono::minutes(1);  // the files below are all written after it

        make();
        EXPECT(link(full / name(1) / "link", outside) && link(full / "20250101-000000-play-20250101-000000", outside));
        fs::last_write_time(full / name(14) / "boot" / "a.log", now + std::chrono::hours(1));  // the one changed last
        // everything was written just now, so the 24 h rule keeps it all
        EXPECT(removeOldRuns({staging}, false, now).removed == 0);
        // two days later: the newest 10 stay (14..5), and the refused start (2)
        CleanUp c = removeOldRuns({staging}, false, now + 2 * day);
        EXPECT(c.removed == 3 && c.bytes == 40);
        EXPECT(!fs::exists(full / name(1)) && !fs::exists(full / name(3)) && !fs::exists(full / name(4)));
        EXPECT(fs::exists(full / name(2)) && fs::exists(full / name(5)) && fs::exists(full / name(14)));
        EXPECT(!fs::exists(staging / session(1)) && fs::exists(staging / session(14)));
        EXPECT(fs::exists(full / "my-lab-run") && fs::exists(full / "20250101-000000-fg2") && fs::exists(staging / "sensor-cache" / "a.bin"));
        EXPECT(fs::exists(outside / "keep.txt") && fs::exists(full / "20250101-000000-play-20250101-000000"));
        // little space: only the newest 3 and the refused one, whatever was changed today
        fs::last_write_time(full / name(14) / "boot" / "a.log", now + std::chrono::hours(1));
        c = removeOldRuns({staging}, true, now);
        EXPECT(c.removed == 7 && fs::exists(full / name(12)) && !fs::exists(full / name(11)) && fs::exists(full / name(2)));
        // a clock set back: the run changed last stays, whatever its name says
        make();
        fs::last_write_time(full / name(1) / "boot" / "a.log", now + std::chrono::hours(1));
        EXPECT(removeOldRuns({staging}, true, now).removed == 9 && fs::exists(full / name(1)) && !fs::exists(full / name(3)));
        // the clock set back to mid 2025: this session's run is stamped and timed then, the 2026 runs look newer
        make();
        const fs::path back = full / "20250601-000000-play-20250601-000000";
        put(back / "boot" / "a.log");
        const auto then = now - std::chrono::hours(24 * 550);
        for (const fs::path& p : {back / "boot" / "a.log", back / "boot", back}) fs::last_write_time(p, then);
        EXPECT(removeOldRuns({staging}, true, then + std::chrono::hours(1)).removed > 0 && fs::exists(back));
        fs::remove_all(base);
    }

    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("preflight_tests: all passed");
    return 0;
}
