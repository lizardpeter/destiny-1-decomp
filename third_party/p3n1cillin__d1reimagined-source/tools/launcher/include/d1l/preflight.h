// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Project Tiger launcher - the memory check before the emulator starts. shadPS4 on Windows backs the guest's memory with one file mapping
// that Windows must be able to commit at once (src/core/address_space.cpp: CreateFileMapping2 with SEC_COMMIT, BackingSize =
// ORBIS_KERNEL_TOTAL_MEM_DEV_PRO + ORBIS_KERNEL_FLEXIBLE_MEMORY_SIZE, plus the config's extra_dmem_in_mbytes and extra_fmem_in_mbytes).
// When Windows cannot, the emulator dies at boot with no window. This is the decision (pure, unit tested) and the readers of its inputs
// from text; the Windows reads (free commit, page-file drive space) live in diag_win.cpp.
#pragma once

#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace d1l {

// The emulator's fixed backing size in MB: 7936 (ORBIS_KERNEL_TOTAL_MEM_DEV_PRO) + 512 (ORBIS_KERNEL_FLEXIBLE_MEMORY_SIZE).
constexpr unsigned long long kEmulatorBackingMb = 7936 + 512;
// Room kept for the emulator's other allocations (the process, graphics, the servers) on top of the backing size. A
// judgement, not a measurement: the check refuses only when even the backing plus this cannot fit.
constexpr unsigned long long kCommitMarginMb = 512;

// extra_dmem_in_mbytes + extra_fmem_in_mbytes from the General group of the emulator's config.json text. 0 for text that does not parse,
// a missing group or key, or a value that is not a whole number of at least 0 (the emulator then adds nothing or its own default, 0).
unsigned long long extraMemoryMb(const std::string& configJson);

// The memory the start needs, in MB: the backing size, the config's extras, the margin.
unsigned long long commitNeededMb(unsigned long long extraMb);

// One entry of the registry's PagingFiles list ("C:\pagefile.sys 1024 4096", "?:\pagefile.sys", "c:\pagefile.sys 0 0").
struct PagingFile {
    char drive = 0;            // upper-case drive letter; 0 = "?:" (Windows picks the system drive)
    bool systemManaged = false;  // "?:\..." or sizes 0 0: Windows grows the file as needed
    unsigned long long initialMb = 0, maxMb = 0;
    bool onLetterDrive = true;  // false: the path is not on a letter drive, its free space cannot be read here
};
// Parses the list. An entry that cannot be read is kept with onLetterDrive = false.
std::vector<PagingFile> parsePagingFiles(const std::vector<std::string>& lines);

struct Growth {
    bool known = false;
    unsigned long long bytes = 0;  // how much more commit the page files can add (0 when known and none)
    char drive = 0;                // the drive holding the page file that can grow most (0 = none)
};
// How much the page files can still grow. `freeBytes(drive, out)` reads the free space of a drive (false when it cannot be read);
// `systemDrive` is what "?:" means. Space on one drive is counted once. A system-managed file may grow up to the free space; one with a
// range up to its maximum. Not known when the list could not be read or an entry cannot be followed.
Growth pageFileGrowth(bool listRead, const std::vector<PagingFile>& files, char systemDrive,
                      const std::function<bool(char, unsigned long long&)>& freeBytes);

enum class Verdict { Ok, Warn, Refuse };
struct Preflight {
    Verdict verdict = Verdict::Ok;
    std::string message;  // the plain text for the player (Refuse; Warn gets a short note for the log)
    std::string log;      // the technical line for the event log (always filled)
    std::string refusedBy;  // drivePreflight's Refuse: what a second press accepts
};
// Decides. Refuse only when it is known not to fit: availBytes + growableBytes < needMb. When the growth is not known and the free commit
// alone is too small, Warn (the emulator may still start). `drive` names the page-file drive for the message ("C:"), may be empty.
// Only when the fit depends on the page file growing, `probe(bytes, error)` (if given) tries the allocation itself: bytes = the need without
// the margin; false = Windows refused it (`error` goes in the log) and the result is Refuse, asking to free the part missing from the free
// commit now (never 0).
using CommitProbe = std::function<bool(unsigned long long bytes, std::string& error)>;
Preflight commitPreflight(unsigned long long needMb, unsigned long long availCommitBytes, unsigned long long growableBytes, bool growthKnown,
                          const std::string& drive = std::string(), const CommitProbe& probe = CommitProbe());

// Free space before a start: with less than this on the drive of the data folder or of the emulator, the start is refused. The same
// limit and words are in linux/d1-linux.sh and macos/d1-mac.sh (check_drives).
constexpr unsigned long long kDriveNeedBytes = 1024ull * 1024ull * 1024ull;
struct DriveFree {
    std::string drive;  // "C:" or the folder the volume is mounted on
    std::string use;    // ends "needs at least 1 GB there ...": "for its data", "to run"
    bool read = false;  // false: the free space could not be read, this folder is skipped
    unsigned long long freeBytes = 0;
};
// Refuse names the first folder whose drive has too little and is not in `accepted` ("drive|use": the player pressed Play again for
// it); `refusedBy` is its entry. Warn: every such folder was accepted. Ok: none is short. The log line (always filled) lists them all.
Preflight drivePreflight(const std::vector<DriveFree>& folders, const std::set<std::string>& accepted = {});

// The folders a start writes to, in this order: the data folder, the Staging folder (session folders), the emulator's, and `local`
// (%LOCALAPPDATA%: settings, logs, PowerShell's own files) when its drive is not listed already.
using DriveReader = std::function<DriveFree(const std::filesystem::path&, const char*)>;
std::vector<DriveFree> startDrives(const std::filesystem::path& data, const std::filesystem::path& staging, const std::filesystem::path& emulator,
                                   const std::filesystem::path& local, const DriveReader& read);
// Whether the drive of the session folders (the second of startDrives) is low enough to keep fewer old ones.
bool sessionDriveLow(const std::vector<DriveFree>& drives);
// Where D1Paths.ps1 would put Staging and the emulator for a tester, resolved without pwsh (which dies on a full drive).
std::filesystem::path sessionStaging(const std::string& pathsJson, const std::filesystem::path& envStaging, const std::filesystem::path& envWorkspace,
                                     const std::filesystem::path& envRoot, const std::filesystem::path& pathsJsonFolder);
std::filesystem::path emulatorFolder(const std::filesystem::path& envEmulator, const std::filesystem::path& release, const std::string& pathsJson);

// Old session folders. Each launcher start leaves one (logs, screenshots, the play trace) and they once filled a tester's drive, so the
// launcher removes old ones at a Play. linux/d1_ui_bridge.py (clean_old_runs) is the same rule for Linux and macOS.
// Only <Staging>\full-game and <Staging>\contained-boot folders named <stamp>-play-<date>-<time> (the launcher's own run names, never a
// lab run's), and each removed one's <Staging>\play-<date>-<time> play-trace folder. Kept: the newest 10; in each of the two parents
// the newest 3 and the newest refused start (what a bug report reads); anything changed in the last 24 h; and always the most recently changed one, and the latest one not changed after now (a clock set back). With little space left, only
// the newest 3 in place of the 10 and no 24 h rule. Links and junctions are never followed.
constexpr unsigned long long kLowSpaceBytes = 5 * kDriveNeedBytes;
struct CleanUp {
    int removed = 0;  // session folders
    unsigned long long bytes = 0;
};
// The Staging folders that may be cleaned: none for a lab or developer workspace (`workspaceInEnv`: D1_STAGING, D1_WORKSPACE or D1_ROOT
// is set; or paths.json names "workspace" or "staging"), nor when paths.json cannot be understood.
std::vector<std::filesystem::path> cleanableStaging(const std::string& pathsJson, bool workspaceInEnv, const std::filesystem::path& defaultData,
                                                    const std::filesystem::path& pathsJsonFolder);
CleanUp removeOldRuns(const std::vector<std::filesystem::path>& staging, bool lowSpace, std::filesystem::file_time_type now);

}  // namespace d1l
