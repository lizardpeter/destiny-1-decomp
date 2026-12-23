// SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Project Tiger launcher - updating Destiny.exe to the latest release at start, the pure parts (no Windows calls, unit tested): the
// version of a release tag and of RELEASE.txt, the choice of assets in the GitHub "latest release" JSON, the SHA256SUMS.txt lines, the
// rule for which URLs may be fetched, the rule for which archive paths may be written, the swap plan (what is moved where, and in what
// order it is put back) and the leftovers of an earlier update. The network, the files and the screen are update_win.cpp.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace d1l {

// --- versions ---------------------------------------------------------------------------------------------------------------
struct Version {
    int major = 0, minor = 0, patch = 0;
};
// "X.Y.Z": three numbers of one to nine digits, nothing else. False for anything other.
bool parseVersion(std::string_view text, Version& out);
// A release tag: ^v(\d+)\.(\d+)\.(\d+)$. A tag with a suffix (v0.1.8-TESTPIN) or no "v" is not a release to update to.
bool parseReleaseTag(std::string_view tag, Version& out);
int compareVersions(const Version& a, const Version& b);  // <0, 0, >0
std::string versionText(const Version& v);               // "0.1.8"
// The text after "tester release " on the first line that has it in RELEASE.txt, up to the end of that line, trailing blanks removed
// ("" when there is none). The launcher's own label is built from this; parseVersion decides whether it is a version.
std::string releaseVersionText(std::string_view releaseTxt);
// The installed version from RELEASE.txt ("tester release X.Y.Z"); false when it has none.
bool installedVersion(std::string_view releaseTxt, Version& out);

// --- where to fetch from ----------------------------------------------------------------------------------------------------
// Our own domain, not a code host: the Worker answers in the GitHub "latest release" JSON shape (tag_name,
// assets[name, browser_download_url, size, digest]) for wherever the releases are hosted, so moving hosts never
// strands an installed launcher again (launchers up to 0.1.14 point at api.github.com).
constexpr const char* kLatestReleaseUrl = "https://d1reimagined.com/api/releases/latest";
constexpr const char* kApiOverrideEnv = "D1_UPDATE_API";
// https always; plain http only to 127.0.0.1 or localhost (a fake release server for the tests). No user name in the URL.
bool urlAllowed(std::string_view url);
// Where the zip and SHA256SUMS.txt may come from: the release hosts only. https to github.com, objects.githubusercontent.com and
// release-assets.githubusercontent.com (GitHub's own asset hosts that a github.com release download redirects to), d1reimagined.com or
// git.d1reimagined.com (the project's documented mirror); moving release hosting anywhere else needs a launcher release first;
// plain http to 127.0.0.1 / localhost only (the tests' fake release server). Exact host names, default port. Also applied to the
// address a download ends up at after redirects.
bool assetUrlAllowed(std::string_view url);

// --- the release JSON -------------------------------------------------------------------------------------------------------
constexpr std::uint64_t kZipSizeMax = 8ull * 1024 * 1024 * 1024;  // a larger zip is not ours
struct ReleaseInfo {
    Version version;
    std::string tag;       // "v0.1.8"
    std::string zipName;   // ProjectTiger-tester-0.1.8.zip
    std::string zipUrl;
    std::uint64_t zipSize = 0;  // the asset's size in the JSON (0: not stated)
    std::string zipDigest;      // optional lowercase 64-hex SHA-256 from asset digest
    std::string sumsUrl;        // SHA256SUMS.txt
};
// `zipNameFor("0.1.8")`: the one name the zip of a release may have.
std::string zipNameFor(const Version& v);
constexpr const char* kSumsName = "SHA256SUMS.txt";
// The newest-release answer of the API. False with `why` (plain words, for the log) when it is not a release to consider: bad JSON, a
// draft or pre-release, a tag that is not vX.Y.Z, a missing or wrongly named zip, a missing SHA256SUMS.txt, a URL that may not be fetched.
bool parseLatestRelease(std::string_view json, ReleaseInfo& out, std::string& why);
// True when `latest` is strictly newer than `installed`.
bool isNewer(const Version& latest, const Version& installed);

// --- SHA256SUMS.txt ---------------------------------------------------------------------------------------------------------
// The hash of the line "<64 hex> <space or *><name>" whose name is exactly `fileName` (case-sensitive), as lower-case hex. Other lines
// are ignored; LF and CRLF both end a line. False when there is none, or when two lines for the name disagree.
bool findSha256(std::string_view sums, std::string_view fileName, std::string& hexLower);
bool isHex64(std::string_view s);
std::string lowerAscii(std::string_view s);

// --- archive paths and the swap plan ----------------------------------------------------------------------------------------
// One relative path of the unpacked release ('/' or '\' between parts; the plan keeps '/'). Refused: empty, absolute, a drive letter or
// stream (':'), "." or ".." parts, empty parts, control characters, parts ending in a blank or a dot, the .update folder, a path under
// bin/shadPS4/user/ and a file named config.json, paths.json, launcher.env or tester-key.txt (any letter case): the user's data is
// never written by an update. `norm` is the path with '/' only; `why` says what is wrong.
bool checkRelPath(std::string_view rel, std::string& norm, std::string& why);
// The names of an archive listing (one per line, as `tar -tf` prints them): each must pass checkRelPath, a trailing '/' (a folder) and
// a leading "./" are allowed. False with `why` naming the first refused entry.
bool checkArchiveListing(std::string_view listing, std::string& why);
// Verbose archive listing (`tar -tvf`): every non-empty line must start with '-' (regular file) or 'd' (folder).
bool checkArchiveVerboseModes(std::string_view verboseListing, std::string& why);

enum class ExistsIn { No, File, Folder };
enum class MoveKind {
    RootToBackup,    // <root>\rel -> <backup>\rel
    UnpackedToRoot,  // <unpacked>\rel -> <root>\rel
    RootToUnpacked,  // undo of UnpackedToRoot
    BackupToRoot,    // undo of RootToBackup
};
struct Move {
    MoveKind kind;
    std::string rel;  // '/' separated
};
struct SwapPlan {
    bool ok = false;
    std::string problem;      // when !ok
    std::vector<Move> moves;  // in the order they are done
};
// The moves that install the unpacked files: for each path, first its old file to the backup (when the install has one), then the new
// file in. A path that is a folder in the install, two paths that differ only by letter case, or a refused path make the plan not ok.
// `inRoot` tells what <root>\rel is now. Files of the install that the release does not have are not in the plan: they stay.
SwapPlan planSwap(const std::vector<std::string>& unpackedRels, const std::function<ExistsIn(const std::string&)>& inRoot);
// What puts back the first `done` moves of the plan: the inverse of each, last first.
std::vector<Move> rollbackMoves(const SwapPlan& plan, std::size_t done);

struct SwapJournal {
    std::string fromVersion;
    std::string toVersion;
    std::vector<Move> moves;
};
std::string formatSwapJournal(const SwapJournal& j);
bool parseSwapJournal(std::string_view text, SwapJournal& out);

// --- the .update folder -----------------------------------------------------------------------------------------------------
// A folder name inside <root>\.update: "X.Y.Z" (a download) or "backup-X.Y.Z" (the files an update replaced). True when it is a leftover
// to delete at start: its version is not newer than the installed one. A name that is neither is left alone.
bool isStaleUpdateFolder(std::string_view name, const Version& installed);

// The command-line arguments of the restart: the ones this run got without any --updated-from pair, then --updated-from <old>.
std::vector<std::string> restartArgs(const std::vector<std::string>& args, const Version& old);
// The value after --updated-from, when it is a version.
bool updatedFromArg(const std::vector<std::string>& args, Version& old);

// --- staged updates (downloaded in the background while the game runs, applied at the next start) -----------------------------
// <install>/update-staging/<tag>/ holds the verified zip and its unpacked files; <install>/update-staging/ready.json is written last,
// when everything checked out. Nothing in the live install is touched until the next start applies it.
constexpr const char* kStagingFolder = "update-staging";
constexpr const char* kReadyName = "ready.json";
constexpr int kBackgroundCheckMinutes = 30;
// The wait before the next background look, in seconds: 30 minutes plus or minus up to 5 minutes (`rnd` is any random number), so that
// testers do not all ask the server at the same moment after a release.
int backgroundIntervalSeconds(unsigned rnd);
constexpr const char* kNoUpdateCheckEnv = "D1_NO_UPDATE_CHECK";  // "1": no check, no staging, no applying
struct ReadyInfo {
    std::string tag;     // "v0.1.9"
    std::string dir;     // "update-staging/v0.1.9" (relative to the install)
    std::string sha256;  // lowercase hex SHA-256 of the staged zip
};
std::string formatReady(const ReadyInfo& r);
std::string stagedDirFor(std::string_view tag);  // "update-staging/<tag>"
// False with `why` when the text is not a ready.json of this version (tag vX.Y.Z, dir = stagedDirFor(tag), a SHA-256).
bool parseReady(std::string_view text, ReadyInfo& out, std::string& why);
enum class StagedAction {
    None,     // nothing staged
    Apply,    // swap the staged files in, then restart
    Discard,  // delete the staging folder and go on with the running version
};
// What the start does first. `readyText` is ready.json's content ("" when absent). The staged release must be strictly newer than
// `installed`; only then is `verify` asked (it checks the staged files; false with a reason = discard). `out` is set for Apply.
// The staged files' manifest (manifest.txt in the staging folder of the tag, written before ready.json): one line per unpacked file,
// "<sha256> <size> <relative path>". At apply every file is checked against it, and no other file may be there.
struct ManifestEntry {
    std::string sha256;  // lowercase hex
    std::uint64_t size = 0;
    std::string rel;     // '/' separated
};
constexpr const char* kManifestName = "manifest.txt";
std::string formatManifest(const std::vector<ManifestEntry>& entries);
// False with `why` for a malformed line, a path checkRelPath refuses, or a path listed twice (any letter case). An empty manifest is refused.
bool parseManifest(std::string_view text, std::vector<ManifestEntry>& out, std::string& why);
// The staged files (`actual`, with their hashes) against the manifest: false with `why` naming the first difference (a missing, extra, resized
// or changed file).
bool manifestMatches(const std::vector<ManifestEntry>& manifest, const std::vector<ManifestEntry>& actual, std::string& why);

StagedAction decideStaged(std::string_view readyText, bool stagingFolderExists, const Version& installed,
                          const std::function<bool(const ReadyInfo&, std::string&)>& verify, ReadyInfo& out, std::string& why);

}  // namespace d1l
