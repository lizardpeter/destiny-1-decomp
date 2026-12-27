// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Unit tests for the launcher's auto-updater: version parsing and comparison, allowed URLs, GitHub latest-release JSON,
// SHA256SUMS.txt parsing and real file hashing, archive path rules, swap planning, filesystem swap and rollback, stale
// .update cleanup, and restart argument handling.
#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "update.h"
#include "update_win.h"

namespace fs = std::filesystem;
namespace {

int failures = 0;
void expect(bool ok, const char* what, int line) {
    if (!ok) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
        ++failures;
    }
}
#define EXPECT(cond) expect((cond), #cond, __LINE__)

void put(const fs::path& p, const std::string& bytes) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}
std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}
bool has(const std::string& text, const std::string& needle) { return text.find(needle) != std::string::npos; }

void testVersions() {
    using namespace d1l;
    Version v{};
    EXPECT(parseVersion("0.1.7", v) && v.major == 0 && v.minor == 1 && v.patch == 7);
    EXPECT(parseVersion("12.345.6789", v) && versionText(v) == "12.345.6789");
    EXPECT(!parseVersion("", v) && !parseVersion("0.1", v) && !parseVersion("0.1.7.1", v));
    EXPECT(!parseVersion("0.1.7-beta", v) && !parseVersion("v0.1.7", v) && !parseVersion("1000000000.0.0", v));

    EXPECT(parseReleaseTag("v0.1.8", v) && versionText(v) == "0.1.8");
    EXPECT(!parseReleaseTag("0.1.8", v) && !parseReleaseTag("v0.1.8-TESTPIN", v) && !parseReleaseTag("v", v));

    EXPECT(compareVersions({0, 1, 7}, {0, 1, 8}) < 0);
    EXPECT(compareVersions({0, 1, 8}, {0, 1, 8}) == 0);
    EXPECT(compareVersions({0, 2, 0}, {0, 1, 9}) > 0);
    EXPECT(compareVersions({1, 0, 0}, {0, 99, 99}) > 0);
    EXPECT(isNewer({0, 1, 8}, {0, 1, 7}) && !isNewer({0, 1, 7}, {0, 1, 7}) && !isNewer({0, 1, 6}, {0, 1, 7}));

    EXPECT(releaseVersionText("Project Tiger tester release 0.1.7  \r\nSource commit: abc\r\n") == "0.1.7");
    EXPECT(releaseVersionText("nothing here").empty());
    EXPECT(installedVersion("Project Tiger tester release 0.1.7\nSource commit: abc\n", v) && versionText(v) == "0.1.7");
    EXPECT(!installedVersion("Project Tiger tester release 0.1.7-TESTPIN\n", v));
    EXPECT(!installedVersion("developer checkout", v));
}

void testUrlsAndReleaseJson() {
    using namespace d1l;
    EXPECT(urlAllowed("https://d1reimagined.com/api/releases/latest"));
    EXPECT(urlAllowed("https://api.github.com/repos/p3n1cillin/d1reimagined-source/releases/latest"));
    EXPECT(urlAllowed("HTTPS://objects.githubusercontent.com/file.zip"));
    EXPECT(urlAllowed("http://127.0.0.1:8080/latest.json"));
    EXPECT(urlAllowed("http://localhost/release.zip"));
    EXPECT(!urlAllowed("http://example.com/release.zip"));
    EXPECT(!urlAllowed("https://user@github.com/release.zip"));
    EXPECT(!urlAllowed("https://github.com\\evil/release.zip"));
    EXPECT(!urlAllowed("http://127.0.0.1:badport/a"));
    EXPECT(!urlAllowed("https://git hub.com/a"));
    EXPECT(!urlAllowed("ftp://github.com/a"));

    // Downloads come from the release hosts only.
    EXPECT(assetUrlAllowed("https://github.com/p3n1cillin/d1reimagined-source/releases/download/v0.1.8/SHA256SUMS.txt"));
    EXPECT(assetUrlAllowed("https://objects.githubusercontent.com/a/b.zip"));
    EXPECT(assetUrlAllowed("https://release-assets.githubusercontent.com/a/b.zip"));
    EXPECT(assetUrlAllowed("HTTPS://D1Reimagined.com/a.zip"));
    EXPECT(assetUrlAllowed("https://github.com:443/a.zip"));
    EXPECT(assetUrlAllowed("http://127.0.0.1:8080/a.zip"));
    EXPECT(assetUrlAllowed("http://localhost/a.zip"));
    EXPECT(assetUrlAllowed("https://git.d1reimagined.com/project-tiger/project-tiger-source/releases/download/v0.1.8/SHA256SUMS.txt"));
    EXPECT(!assetUrlAllowed("https://evil.d1reimagined.com/a.zip"));  // no wildcard subdomains
    EXPECT(!assetUrlAllowed("https://d1reimagined.com.evil.example/a.zip"));
    EXPECT(!assetUrlAllowed("https://example.com/a.zip"));
    EXPECT(!assetUrlAllowed("https://raw.githubusercontent.com/a/b.zip"));
    EXPECT(!assetUrlAllowed("https://github.com.evil.example/a.zip"));
    EXPECT(!assetUrlAllowed("https://evilgithub.com/a.zip"));
    EXPECT(!assetUrlAllowed("https://github.com:8443/a.zip"));
    EXPECT(!assetUrlAllowed("https://github.com@evil.example/a.zip"));
    EXPECT(!assetUrlAllowed("http://github.com/a.zip"));
    EXPECT(!assetUrlAllowed("http://example.com/a.zip"));
    {
        ReleaseInfo foreign;
        std::string foreignWhy;
        EXPECT(!parseLatestRelease(
            "{\"tag_name\":\"v0.1.8\",\"assets\":[{\"name\":\"ProjectTiger-tester-0.1.8.zip\",\"browser_download_url\":\"https://example.com/ProjectTiger-tester-0.1.8.zip\"},"
            "{\"name\":\"SHA256SUMS.txt\",\"browser_download_url\":\"https://github.com/a/SHA256SUMS.txt\"}]}",
            foreign, foreignWhy));
        EXPECT(foreignWhy.find("release hosts") != std::string::npos);
        EXPECT(!parseLatestRelease(
            "{\"tag_name\":\"v0.1.8\",\"assets\":[{\"name\":\"ProjectTiger-tester-0.1.8.zip\",\"browser_download_url\":\"https://github.com/a/ProjectTiger-tester-0.1.8.zip\"},"
            "{\"name\":\"SHA256SUMS.txt\",\"browser_download_url\":\"https://example.com/SHA256SUMS.txt\"}]}",
            foreign, foreignWhy));
    }

    const std::string good =
        "{"
        "\"tag_name\":\"v0.1.8\","
        "\"draft\":false,"
        "\"prerelease\":false,"
        "\"assets\":["
        "{\"name\":\"ProjectTiger-tester-0.1.8.zip\",\"size\":12345,\"browser_download_url\":\"https://github.com/a/ProjectTiger-tester-0.1.8.zip\"},"
        "{\"name\":\"SHA256SUMS.txt\",\"size\":128,\"browser_download_url\":\"https://github.com/a/SHA256SUMS.txt\"}"
        "]"
        "}";
    ReleaseInfo info;
    std::string why;
    EXPECT(parseLatestRelease(good, info, why) && why.empty());
    EXPECT(info.tag == "v0.1.8" && versionText(info.version) == "0.1.8");
    EXPECT(info.zipName == "ProjectTiger-tester-0.1.8.zip" && info.zipSize == 12345);
    EXPECT(info.zipUrl == "https://github.com/a/ProjectTiger-tester-0.1.8.zip");
    EXPECT(info.sumsUrl == "https://github.com/a/SHA256SUMS.txt");

    const std::string goodWithDigest =
        "{"
        "\"tag_name\":\"v0.1.8\","
        "\"draft\":false,"
        "\"prerelease\":false,"
        "\"assets\":["
        "{\"name\":\"ProjectTiger-tester-0.1.8.zip\",\"size\":12345,\"digest\":\"sha256:0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF\",\"browser_download_url\":\"https://github.com/a/ProjectTiger-tester-0.1.8.zip\"},"
        "{\"name\":\"SHA256SUMS.txt\",\"size\":128,\"browser_download_url\":\"https://github.com/a/SHA256SUMS.txt\"}"
        "]"
        "}";
    EXPECT(parseLatestRelease(goodWithDigest, info, why) &&
           info.zipDigest == "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");

    const std::string badDigest =
        "{"
        "\"tag_name\":\"v0.1.8\","
        "\"assets\":["
        "{\"name\":\"ProjectTiger-tester-0.1.8.zip\",\"size\":12345,\"digest\":\"sha256:nothex\",\"browser_download_url\":\"https://github.com/a/ProjectTiger-tester-0.1.8.zip\"},"
        "{\"name\":\"SHA256SUMS.txt\",\"size\":128,\"browser_download_url\":\"https://github.com/a/SHA256SUMS.txt\"}"
        "]"
        "}";
    EXPECT(!parseLatestRelease(badDigest, info, why));

    EXPECT(!parseLatestRelease("not json", info, why) && !why.empty());
    EXPECT(!parseLatestRelease("{\"draft\":true,\"tag_name\":\"v0.1.8\"}", info, why) && has(why, "draft"));
    EXPECT(!parseLatestRelease("{\"prerelease\":true,\"tag_name\":\"v0.1.8\"}", info, why) && has(why, "pre-release"));
    EXPECT(!parseLatestRelease("{\"tag_name\":\"v0.1.8-rc1\"}", info, why));
    EXPECT(!parseLatestRelease("{\"tag_name\":\"v0.1.8\",\"assets\":[{\"name\":\"SHA256SUMS.txt\",\"browser_download_url\":\"https://github.com/a/s\"}]}", info, why));
    EXPECT(!parseLatestRelease("{\"tag_name\":\"v0.1.8\",\"assets\":[{\"name\":\"ProjectTiger-tester-0.1.7.zip\",\"browser_download_url\":\"https://github.com/a/z\"},{\"name\":\"SHA256SUMS.txt\",\"browser_download_url\":\"https://github.com/a/s\"}]}", info, why));
    EXPECT(!parseLatestRelease("{\"tag_name\":\"v0.1.8\",\"assets\":[{\"name\":\"ProjectTiger-tester-0.1.8.zip\",\"browser_download_url\":\"https://github.com/a/z1\"},{\"name\":\"ProjectTiger-tester-0.1.8.zip\",\"browser_download_url\":\"https://github.com/a/z2\"},{\"name\":\"SHA256SUMS.txt\",\"browser_download_url\":\"https://github.com/a/s\"}]}", info, why));
    EXPECT(!parseLatestRelease("{\"tag_name\":\"v0.1.8\",\"assets\":[{\"name\":\"ProjectTiger-tester-0.1.8.zip\",\"browser_download_url\":\"https://github.com/a/z\"}]}", info, why));
    EXPECT(!parseLatestRelease("{\"tag_name\":\"v0.1.8\",\"assets\":[{\"name\":\"ProjectTiger-tester-0.1.8.zip\",\"browser_download_url\":\"https://github.com/a/z\"},{\"name\":\"SHA256SUMS.txt\",\"browser_download_url\":\"https://github.com/a/s1\"},{\"name\":\"SHA256SUMS.txt\",\"browser_download_url\":\"https://github.com/a/s2\"}]}", info, why));
    EXPECT(!parseLatestRelease("{\"tag_name\":\"v0.1.8\",\"assets\":[{\"name\":\"ProjectTiger-tester-0.1.8.zip\",\"browser_download_url\":\"http://evil.invalid/z\"},{\"name\":\"SHA256SUMS.txt\",\"browser_download_url\":\"https://github.com/a/s\"}]}", info, why));
    EXPECT(!parseLatestRelease("{\"tag_name\":\"v0.1.8\",\"assets\":[{\"name\":\"ProjectTiger-tester-0.1.8.zip\",\"size\":999999999999,\"browser_download_url\":\"https://github.com/a/z\"},{\"name\":\"SHA256SUMS.txt\",\"browser_download_url\":\"https://github.com/a/s\"}]}", info, why));

    // A release that also carries a zip under another name: only the ProjectTiger- one is taken, and another name alone is no release.
    const std::string both =
        "{\"tag_name\":\"v0.1.8\",\"assets\":["
        "{\"name\":\"Other-tester-0.1.8.zip\",\"size\":12345,\"browser_download_url\":\"https://github.com/a/Other-tester-0.1.8.zip\"},"
        "{\"name\":\"ProjectTiger-tester-0.1.8.zip\",\"size\":12345,\"browser_download_url\":\"https://github.com/a/ProjectTiger-tester-0.1.8.zip\"},"
        "{\"name\":\"SHA256SUMS.txt\",\"size\":128,\"browser_download_url\":\"https://github.com/a/SHA256SUMS.txt\"}]}";
    EXPECT(parseLatestRelease(both, info, why) && info.zipName == "ProjectTiger-tester-0.1.8.zip" &&
           info.zipUrl == "https://github.com/a/ProjectTiger-tester-0.1.8.zip");
    const std::string otherOnly =
        "{\"tag_name\":\"v0.1.8\",\"assets\":["
        "{\"name\":\"Other-tester-0.1.8.zip\",\"size\":12345,\"browser_download_url\":\"https://github.com/a/Other-tester-0.1.8.zip\"},"
        "{\"name\":\"SHA256SUMS.txt\",\"size\":128,\"browser_download_url\":\"https://github.com/a/SHA256SUMS.txt\"}]}";
    EXPECT(!parseLatestRelease(otherOnly, info, why));
}

void testChecksums(const fs::path& dir) {
    using namespace d1l;
    const std::string hA = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    const std::string hB = "FEDCBA9876543210FEDCBA9876543210FEDCBA9876543210FEDCBA9876543210";
    std::string hex;
    EXPECT(findSha256(hA + "  other.txt\r\n" + hB + " *ProjectTiger-tester-0.1.8.zip\r\n", "ProjectTiger-tester-0.1.8.zip", hex));
    EXPECT(hex == lowerAscii(hB));
    EXPECT(findSha256(hA + "  a.zip\n" + hA + " *a.zip\n", "a.zip", hex) && hex == hA);
    EXPECT(!findSha256(hA + "  a.zip\n" + hB + "  a.zip\n", "a.zip", hex));
    EXPECT(!findSha256(hA + "  other.zip\n", "a.zip", hex));
    EXPECT(!findSha256("short  a.zip\n", "a.zip", hex));

    const fs::path emptyFile = dir / "empty.bin";
    const fs::path abcFile = dir / "abc.bin";
    put(emptyFile, "");
    put(abcFile, "abc");
    std::string actual;
    EXPECT(d1_update::sha256File(emptyFile.wstring(), actual));
    EXPECT(actual == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT(d1_update::sha256File(abcFile.wstring(), actual));
    EXPECT(actual == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT(!d1_update::sha256File((dir / "missing.bin").wstring(), actual));
}

void testArchivePathsAndPlan() {
    using namespace d1l;
    std::string norm, why;
    EXPECT(checkRelPath("Destiny.exe", norm, why) && norm == "Destiny.exe");
    EXPECT(checkRelPath("bin\\servers\\d1-relay.exe", norm, why) && norm == "bin/servers/d1-relay.exe");
    EXPECT(checkRelPath("bin/shadPS4/shadPS4.exe", norm, why) && norm == "bin/shadPS4/shadPS4.exe");

    for (const char* bad : {
             "", "/Destiny.exe", "\\Destiny.exe", "../x", "a/../b", "./Destiny.exe", "a//b",
             "C:Destiny.exe", "Destiny.exe:stream", "bad<name", "bad|name", "bad ", "bad.",
             "CON", "con.txt", "sub/NUL.exe", "COM1", "LPT9.dat", "aux",
             ".update/foo", ".UPDATE/foo", "bin/shadPS4/user/file.txt", "bin/shadPS4/USER/save",
             "config.json", "sub/CONFIG.JSON", "paths.json", "launcher.env", "sub/Tester-Key.txt",
         }) {
        EXPECT(!checkRelPath(bad, norm, why));
    }
    for (const char* okName : {"console.txt", "nullify.bin", "com10.txt", "bin/com0.dll"}) {
        EXPECT(checkRelPath(okName, norm, why));
    }

    EXPECT(checkArchiveListing("./\n./Destiny.exe\r\n./bin/\r\n./bin/pwsh/pwsh.exe\r\n", why));
    EXPECT(!checkArchiveListing("docs/a.txt\nDOCS/A.TXT\n", why));
    EXPECT(!checkArchiveListing("docs/\ndocs\n", why));
    EXPECT(!checkArchiveListing("Destiny.exe\nbin/shadPS4/user/config.json\n", why));
    EXPECT(!checkArchiveListing("Destiny.exe\n../escape.exe\n", why));
    EXPECT(checkArchiveVerboseModes("-rw-rw-rw-  0 0 0 10 Jan 01 00:00 Destiny.exe\r\ndrwxr-xr-x  0 0 0 0 Jan 01 00:00 bin/\r\n", why));
    EXPECT(!checkArchiveVerboseModes("-rw-rw-rw-  0 0 0 10 Jan 01 00:00 ok.txt\nlrwxrwxrwx  0 0 0 0 Jan 01 00:00 bad\n", why));
    EXPECT(!checkArchiveVerboseModes("hrw-r--r--  0 0 0 0 Jan 01 00:00 link\n", why));

    const auto rootHasFiles = [](const std::string& rel) {
        return rel == "Destiny.exe" ? ExistsIn::File : ExistsIn::No;
    };
    const SwapPlan plan = planSwap({"Destiny.exe", "RELEASE.txt", "new.dll"}, rootHasFiles);
    EXPECT(plan.ok && plan.moves.size() == 4);
    EXPECT(plan.moves[0].kind == MoveKind::UnpackedToRoot && plan.moves[0].rel == "new.dll");
    EXPECT(plan.moves[1].kind == MoveKind::UnpackedToRoot && plan.moves[1].rel == "RELEASE.txt");
    EXPECT(plan.moves[2].kind == MoveKind::RootToBackup && plan.moves[2].rel == "Destiny.exe");
    EXPECT(plan.moves[3].kind == MoveKind::UnpackedToRoot && plan.moves[3].rel == "Destiny.exe");

    const auto undo3 = rollbackMoves(plan, 3);
    EXPECT(undo3.size() == 3);
    EXPECT(undo3[0].kind == MoveKind::BackupToRoot && undo3[0].rel == "Destiny.exe");
    EXPECT(undo3[1].kind == MoveKind::RootToUnpacked && undo3[1].rel == "RELEASE.txt");
    EXPECT(undo3[2].kind == MoveKind::RootToUnpacked && undo3[2].rel == "new.dll");

    const SwapJournal j{"0.1.7", "0.1.8", plan.moves};
    SwapJournal parsedJ;
    EXPECT(parseSwapJournal(formatSwapJournal(j), parsedJ) && parsedJ.fromVersion == "0.1.7" && parsedJ.toVersion == "0.1.8" &&
           parsedJ.moves.size() == 4 && parsedJ.moves[2].kind == MoveKind::RootToBackup && parsedJ.moves[3].rel == "Destiny.exe");
    EXPECT(!parseSwapJournal("from=0.1.7\nto=0.1.8\n", parsedJ));
    EXPECT(!parseSwapJournal("from=bad\nto=0.1.8\nU Destiny.exe\n", parsedJ));
    EXPECT(!parseSwapJournal("from=0.1.7\nto=0.1.8\nU ../evil.exe\n", parsedJ));

    EXPECT(!planSwap({}, rootHasFiles).ok);
    EXPECT(!planSwap({"Destiny.exe", "destiny.exe"}, rootHasFiles).ok);
    EXPECT(!planSwap({"bin/servers"}, [](const std::string& rel) {
        return rel == "bin/servers" ? ExistsIn::Folder : ExistsIn::No;
    }).ok);
    EXPECT(!planSwap({"bin/shadPS4/user/x.txt"}, rootHasFiles).ok);
}

void testFilesystemSwapAndCleanup(const fs::path& base) {
    using namespace d1l;
    using namespace d1_update;

    // 1. Clean swap, backup, undoSwap, listFiles.
    const fs::path install = base / "swap-ok";
    const fs::path unpacked = install / ".update" / "0.1.8" / "unpacked";
    const fs::path backup = install / ".update" / "backup-0.1.7";
    put(install / "Destiny.exe", "old-exe");
    put(install / "bin" / "keep.txt", "keep-me");
    put(install / "user-config.txt", "user-kept");
    put(unpacked / "Destiny.exe", "new-exe");
    put(unpacked / "RELEASE.txt", "Project Tiger tester release 0.1.8\n");
    // the native game's mods: a changed one replaces the old, a new one arrives, the player's files stay
    put(install / "bin" / "native" / "mods" / "chat" / "main.js", "old-chat");
    put(install / "bin" / "native" / "user" / "mods.json", "player's");
    put(unpacked / "bin" / "native" / "mods" / "chat" / "main.js", "new-chat");
    put(unpacked / "bin" / "native" / "mods" / "new" / "mod.json", "{}");

    std::vector<std::string> rels;
    std::string why;
    EXPECT(listFiles(unpacked.wstring(), rels, why));
    EXPECT(rels.size() == 4);
    EXPECT(existsIn(install.wstring(), "Destiny.exe") == ExistsIn::File);
    EXPECT(existsIn(install.wstring(), "bin") == ExistsIn::Folder);
    EXPECT(existsIn(install.wstring(), "missing") == ExistsIn::No);

    const SwapPlan plan = planSwap(rels, [&](const std::string& rel) { return existsIn(install.wstring(), rel); });
    EXPECT(plan.ok);
    bool rolledBack = false;
    EXPECT(applySwap(install.wstring(), unpacked.wstring(), backup.wstring(), plan, why, rolledBack) && rolledBack);
    EXPECT(slurp(install / "Destiny.exe") == "new-exe");
    EXPECT(slurp(install / "RELEASE.txt") == "Project Tiger tester release 0.1.8\n");
    EXPECT(slurp(install / "bin" / "keep.txt") == "keep-me");
    EXPECT(slurp(install / "bin" / "native" / "mods" / "chat" / "main.js") == "new-chat");
    EXPECT(slurp(install / "bin" / "native" / "mods" / "new" / "mod.json") == "{}");
    EXPECT(slurp(install / "bin" / "native" / "user" / "mods.json") == "player's");
    EXPECT(slurp(backup / "Destiny.exe") == "old-exe");
    EXPECT(undoSwap(install.wstring(), unpacked.wstring(), backup.wstring(), plan, why));
    EXPECT(slurp(install / "Destiny.exe") == "old-exe");
    EXPECT(!fs::exists(install / "RELEASE.txt"));
    EXPECT(slurp(unpacked / "Destiny.exe") == "new-exe");

    // 2. Rollback when a target file is locked (exclusive handle held).
    const fs::path lockedRoot = base / "swap-locked";
    const fs::path lockedUnpacked = lockedRoot / ".update" / "0.1.8" / "unpacked";
    const fs::path lockedBackup = lockedRoot / ".update" / "backup-0.1.7";
    put(lockedRoot / "a.txt", "old-a");
    put(lockedRoot / "b.txt", "old-b");
    put(lockedUnpacked / "a.txt", "new-a");
    put(lockedUnpacked / "b.txt", "new-b");
    HANDLE lockH = CreateFileW((lockedRoot / "b.txt").wstring().c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    EXPECT(lockH != INVALID_HANDLE_VALUE);
    const SwapPlan lockPlan = planSwap({"a.txt", "b.txt"}, [&](const std::string& rel) { return existsIn(lockedRoot.wstring(), rel); });
    EXPECT(lockPlan.ok);
    rolledBack = false;
    EXPECT(!applySwap(lockedRoot.wstring(), lockedUnpacked.wstring(), lockedBackup.wstring(), lockPlan, why, rolledBack));
    EXPECT(rolledBack);
    CloseHandle(lockH);
    EXPECT(slurp(lockedRoot / "a.txt") == "old-a");
    EXPECT(slurp(lockedRoot / "b.txt") == "old-b");
    EXPECT(slurp(lockedUnpacked / "a.txt") == "new-a");
    EXPECT(slurp(lockedUnpacked / "b.txt") == "new-b");

    // 3. Stale folder detection and cleanup + ROLLBACK-FAILED.txt protection.
    EXPECT(isStaleUpdateFolder("0.1.6", {0, 1, 7}));
    EXPECT(isStaleUpdateFolder("0.1.7", {0, 1, 7}));
    EXPECT(isStaleUpdateFolder("backup-0.1.7", {0, 1, 7}));
    EXPECT(!isStaleUpdateFolder("0.1.8", {0, 1, 7}));
    EXPECT(!isStaleUpdateFolder("backup-0.1.8", {0, 1, 7}));
    EXPECT(!isStaleUpdateFolder("notes", {0, 1, 7}));

    const fs::path cleanRoot = base / "cleanup";
    put(cleanRoot / ".update" / "0.1.7" / "x.txt", "old");
    put(cleanRoot / ".update" / "backup-0.1.6" / "y.txt", "old");
    put(cleanRoot / ".update" / "0.1.8" / "z.txt", "future");
    removeStaleFolders(cleanRoot.wstring(), {0, 1, 7}, nullptr);
    EXPECT(!fs::exists(cleanRoot / ".update" / "0.1.7"));
    EXPECT(!fs::exists(cleanRoot / ".update" / "backup-0.1.6"));
    EXPECT(fs::exists(cleanRoot / ".update" / "0.1.8" / "z.txt"));

    put(cleanRoot / ".update" / "ROLLBACK-FAILED.txt", "keep");
    removeStaleFolders(cleanRoot.wstring(), {0, 1, 9}, nullptr);
    EXPECT(fs::exists(cleanRoot / ".update" / "0.1.8" / "z.txt"));
    removeAfterUpdate(cleanRoot.wstring(), nullptr);
    EXPECT(fs::exists(cleanRoot / ".update" / "ROLLBACK-FAILED.txt"));
    fs::remove(cleanRoot / ".update" / "ROLLBACK-FAILED.txt");
    removeAfterUpdate(cleanRoot.wstring(), nullptr);
    EXPECT(!fs::exists(cleanRoot / ".update"));

    // 4. Simulated mid-swap hard termination recovered via SWAP-IN-PROGRESS.txt (in a path with spaces).
    const fs::path crashRoot = base / "install with spaces";
    const fs::path crashUnpacked = crashRoot / ".update" / "0.1.8" / "unpacked";
    const fs::path crashBackup = crashRoot / ".update" / "backup-0.1.7";
    put(crashRoot / "a.txt", "old-a");
    put(crashRoot / "Destiny.exe", "old-exe");
    put(crashUnpacked / "a.txt", "new-a");
    put(crashUnpacked / "Destiny.exe", "new-exe");
    const SwapPlan crashPlan = planSwap({"Destiny.exe", "a.txt"}, [&](const std::string& rel) { return existsIn(crashRoot.wstring(), rel); });
    EXPECT(crashPlan.ok && crashPlan.moves.size() == 4);
    put(crashRoot / ".update" / "SWAP-IN-PROGRESS.txt", formatSwapJournal({"0.1.7", "0.1.8", crashPlan.moves}));
    // Apply only part of the swap: a.txt moved to backup and replaced, Destiny.exe only backed up before termination.
    fs::create_directories(crashBackup);
    fs::rename(crashRoot / "a.txt", crashBackup / "a.txt");
    fs::rename(crashUnpacked / "a.txt", crashRoot / "a.txt");
    fs::rename(crashRoot / "Destiny.exe", crashBackup / "Destiny.exe");
    removeStaleFolders(crashRoot.wstring(), {0, 1, 7}, nullptr);
    removeAfterUpdate(crashRoot.wstring(), nullptr);
    EXPECT(fs::exists(crashRoot / ".update" / "SWAP-IN-PROGRESS.txt"));
    EXPECT(recoverInterruptedSwap(crashRoot.wstring(), nullptr));
    EXPECT(!fs::exists(crashRoot / ".update" / "SWAP-IN-PROGRESS.txt"));
    EXPECT(slurp(crashRoot / "a.txt") == "old-a");
    EXPECT(slurp(crashRoot / "Destiny.exe") == "old-exe");
    EXPECT(slurp(crashUnpacked / "a.txt") == "new-a");
    EXPECT(slurp(crashUnpacked / "Destiny.exe") == "new-exe");

    // 4b. Mid-swap recovery when repo marker files and RELEASE.txt were moved to backup before interruption.
    const fs::path repoCrash = base / "repo-marker-crash";
    const fs::path repoUnpacked = repoCrash / ".update" / "0.1.9" / "unpacked";
    const fs::path repoBackup = repoCrash / ".update" / "backup-0.1.8";
    put(repoCrash / "tools" / "launcher" / "Start-D1Session.ps1", "old-start");
    put(repoCrash / "tools" / "ps4_setup" / "d1-full-game.ps1", "old-full");
    put(repoCrash / "RELEASE.txt", "Project Tiger tester release 0.1.8\n");
    put(repoCrash / "Destiny.exe", "old-exe");
    put(repoUnpacked / "tools" / "launcher" / "Start-D1Session.ps1", "new-start");
    put(repoUnpacked / "tools" / "ps4_setup" / "d1-full-game.ps1", "new-full");
    put(repoUnpacked / "RELEASE.txt", "Project Tiger tester release 0.1.9\n");
    put(repoUnpacked / "Destiny.exe", "new-exe");
    const SwapPlan repoPlan = planSwap(
        {"tools/launcher/Start-D1Session.ps1", "tools/ps4_setup/d1-full-game.ps1", "RELEASE.txt", "Destiny.exe"},
        [&](const std::string& rel) { return existsIn(repoCrash.wstring(), rel); });
    EXPECT(repoPlan.ok);
    put(repoCrash / ".update" / "SWAP-IN-PROGRESS.txt", formatSwapJournal({"0.1.8", "0.1.9", repoPlan.moves}));
    fs::create_directories(repoBackup / "tools" / "launcher");
    fs::create_directories(repoBackup / "tools" / "ps4_setup");
    fs::rename(repoCrash / "tools" / "launcher" / "Start-D1Session.ps1", repoBackup / "tools" / "launcher" / "Start-D1Session.ps1");
    fs::rename(repoCrash / "tools" / "ps4_setup" / "d1-full-game.ps1", repoBackup / "tools" / "ps4_setup" / "d1-full-game.ps1");
    fs::rename(repoCrash / "RELEASE.txt", repoBackup / "RELEASE.txt");
    EXPECT(!fs::exists(repoCrash / "RELEASE.txt"));
    EXPECT(recoverInterruptedSwap(repoCrash.wstring(), nullptr));
    EXPECT(!fs::exists(repoCrash / ".update" / "SWAP-IN-PROGRESS.txt"));
    EXPECT(slurp(repoCrash / "tools" / "launcher" / "Start-D1Session.ps1") == "old-start");
    EXPECT(slurp(repoCrash / "tools" / "ps4_setup" / "d1-full-game.ps1") == "old-full");
    EXPECT(slurp(repoCrash / "RELEASE.txt") == "Project Tiger tester release 0.1.8\n");

    // 5. Reparse point / junction in a target ancestor is refused before moving files.
    const fs::path jRoot = base / "junction-test" / "root";
    const fs::path jTarget = base / "junction-test" / "outside";
    const fs::path jUnpacked = jRoot / ".update" / "0.1.8" / "unpacked";
    const fs::path jBackup = jRoot / ".update" / "backup-0.1.7";
    fs::create_directories(jRoot);
    put(jTarget / "x.txt", "outside-keep");
    put(jUnpacked / "bin" / "x.txt", "new-x");
    const std::wstring mklinkCmd =
        L"cmd.exe /c mklink /J \"" + (jRoot / "bin").wstring() + L"\" \"" + jTarget.wstring() + L"\" >nul 2>&1";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    std::wstring cmdMut = mklinkCmd;
    if (CreateProcessW(nullptr, cmdMut.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 10000);
        DWORD exitCode = 1;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        EXPECT(exitCode == 0);
        EXPECT(hasReparsePointInTree(jRoot.wstring(), (jRoot / "bin" / "x.txt").wstring(), why));
        const SwapPlan jPlan = planSwap({"bin/x.txt"}, [&](const std::string& rel) { return existsIn(jRoot.wstring(), rel); });
        EXPECT(jPlan.ok);
        rolledBack = false;
        EXPECT(!applySwap(jRoot.wstring(), jUnpacked.wstring(), jBackup.wstring(), jPlan, why, rolledBack));
        EXPECT(slurp(jTarget / "x.txt") == "outside-keep");
        EXPECT(slurp(jUnpacked / "bin" / "x.txt") == "new-x");
        RemoveDirectoryW((jRoot / "bin").wstring().c_str());
    }

    // 6. removeStaleFolders and removeAfterUpdate never follow or delete a .update junction.
    const fs::path jUpdateRoot = base / "junction-update" / "root";
    const fs::path jOutside = base / "junction-update" / "outside";
    fs::create_directories(jUpdateRoot);
    put(jOutside / "0.1.7" / "keep.txt", "outside-stale");
    const std::wstring mkUpdate =
        L"cmd.exe /c mklink /J \"" + (jUpdateRoot / ".update").wstring() + L"\" \"" + jOutside.wstring() + L"\" >nul 2>&1";
    STARTUPINFOW siU{};
    siU.cb = sizeof siU;
    PROCESS_INFORMATION piU{};
    std::wstring cmdU = mkUpdate;
    if (CreateProcessW(nullptr, cmdU.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &siU, &piU)) {
        WaitForSingleObject(piU.hProcess, 10000);
        DWORD exitU = 1;
        GetExitCodeProcess(piU.hProcess, &exitU);
        CloseHandle(piU.hThread);
        CloseHandle(piU.hProcess);
        EXPECT(exitU == 0);
        removeStaleFolders(jUpdateRoot.wstring(), {0, 1, 8}, nullptr);
        removeAfterUpdate(jUpdateRoot.wstring(), nullptr);
        EXPECT(fs::exists(jUpdateRoot / ".update"));
        EXPECT(slurp(jOutside / "0.1.7" / "keep.txt") == "outside-stale");
        RemoveDirectoryW((jUpdateRoot / ".update").wstring().c_str());
    }
}

// The manifest the background download writes before ready.json: every unpacked file with its size and SHA-256.
void writeManifestFor(const fs::path& root, const std::string& tag) {
    using namespace d1l;
    using namespace d1_update;
    const fs::path unpacked = root / kStagingFolder / tag / "unpacked";
    std::vector<std::string> rels;
    std::string why;
    EXPECT(listFiles(unpacked.wstring(), rels, why));
    std::vector<ManifestEntry> entries;
    for (const std::string& rel : rels) {
        ManifestEntry e;
        EXPECT(sha256File((unpacked / rel).wstring(), e.sha256));
        e.size = fs::file_size(unpacked / rel);
        e.rel = rel;
        entries.push_back(e);
    }
    put(root / kStagingFolder / tag / kManifestName, formatManifest(entries));
}

// A staged release as the background download leaves it: <root>\update-staging\<tag>\ with the zip and unpacked files, ready.json last.
void makeStaged(const fs::path& root, const std::string& tag, const std::string& zipBytes, bool withReady, const std::string& releaseTxtVersion) {
    using namespace d1l;
    using namespace d1_update;
    Version v;
    parseReleaseTag(tag, v);
    const fs::path dir = root / kStagingFolder / tag;
    put(dir / zipNameFor(v), zipBytes);
    put(dir / "unpacked" / "RELEASE.txt", "tester release " + releaseTxtVersion + "\n");
    put(dir / "unpacked" / "Destiny.exe", "new exe");
    put(dir / "unpacked" / "bin" / "tool.txt", "tool");
    writeManifestFor(root, tag);
    if (!withReady) return;
    std::string hex;
    sha256File((dir / zipNameFor(v)).wstring(), hex);
    EXPECT(writeReady(root.wstring(), {tag, stagedDirFor(tag), hex}));
}

void testStagedUpdates(const fs::path& base) {
    using namespace d1l;
    using namespace d1_update;
    const Version running{0, 1, 8};
    ReadyInfo ready;

    // ready.json: the exact text, and what is refused
    {
        std::string why;
        const ReadyInfo r{"v0.1.9", stagedDirFor("v0.1.9"), std::string(64, 'a')};
        ReadyInfo back;
        EXPECT(parseReady(formatReady(r), back, why) && back.tag == r.tag && back.dir == "update-staging/v0.1.9" && back.sha256 == r.sha256);
        EXPECT(!parseReady("{}", back, why));
        EXPECT(!parseReady("nonsense", back, why));
        EXPECT(!parseReady(formatReady({"v0.1.9-TESTPIN", "update-staging/v0.1.9-TESTPIN", std::string(64, 'a')}), back, why));
        EXPECT(!parseReady(formatReady({"v0.1.9", "..\\..\\evil", std::string(64, 'a')}), back, why));  // the folder is always the tag's own
        EXPECT(!parseReady(formatReady({"v0.1.9", stagedDirFor("v0.1.9"), "abc"}), back, why));
    }
    // the order of the decision: nothing, then ready.json, then "newer", and only then the files are looked at
    {
        int asked = 0;
        const auto verify = [&](const ReadyInfo&, std::string&) { ++asked; return true; };
        std::string why;
        EXPECT(decideStaged("", false, running, verify, ready, why) == StagedAction::None && asked == 0);
        EXPECT(decideStaged("", true, running, verify, ready, why) == StagedAction::Discard && asked == 0);  // a folder without ready.json
        EXPECT(decideStaged("garbage", true, running, verify, ready, why) == StagedAction::Discard && asked == 0);
        const std::string same = formatReady({"v0.1.8", stagedDirFor("v0.1.8"), std::string(64, 'b')});
        EXPECT(decideStaged(same, true, running, verify, ready, why) == StagedAction::Discard && asked == 0);  // not newer: files not read
        const std::string older = formatReady({"v0.1.7", stagedDirFor("v0.1.7"), std::string(64, 'b')});
        EXPECT(decideStaged(older, true, running, verify, ready, why) == StagedAction::Discard && asked == 0);
        const std::string newer = formatReady({"v0.1.9", stagedDirFor("v0.1.9"), std::string(64, 'b')});
        EXPECT(decideStaged(newer, true, running, verify, ready, why) == StagedAction::Apply && asked == 1 && ready.tag == "v0.1.9");
        EXPECT(decideStaged(newer, true, running, [](const ReadyInfo&, std::string& w) { w = "bad"; return false; }, ready, why) ==
                   StagedAction::Discard &&
               why == "bad");
    }
    // an update may never write its own staging folder or the knobs cache
    {
        std::string norm, why;
        EXPECT(!checkRelPath("update-staging/v0.1.9/x", norm, why));
        EXPECT(!checkRelPath("Update-Staging\\ready.json", norm, why));
        EXPECT(!checkRelPath("client-knobs.cache.json", norm, why));
    }
    // on disk
    const fs::path root = base / "staged-root";
    fs::remove_all(root);
    fs::create_directories(root);
    const std::wstring wroot = root.wstring();
    EXPECT(checkStaged(wroot, running, ready, nullptr) == StagedOutcome::None);

    makeStaged(root, "v0.1.9", "zip-bytes", true, "0.1.9");
    EXPECT(slurp(root / "update-staging" / "ready.json").find("\"tag\": \"v0.1.9\"") != std::string::npos);
    EXPECT(checkStaged(wroot, running, ready, nullptr) == StagedOutcome::Ready && ready.tag == "v0.1.9");
    EXPECT(fs::exists(root / "update-staging" / "v0.1.9" / "unpacked" / "Destiny.exe"));  // checking installs and deletes nothing
    EXPECT(!fs::exists(root / "Destiny.exe"));

    // the running version has caught up (the tester updated by hand): the staged copy is dropped
    EXPECT(checkStaged(wroot, Version{0, 1, 9}, ready, nullptr) == StagedOutcome::Discarded);
    EXPECT(!fs::exists(root / "update-staging"));

    // verification failure: the zip changed after it was checked
    makeStaged(root, "v0.1.9", "zip-bytes", true, "0.1.9");
    put(root / "update-staging" / "v0.1.9" / "ProjectTiger-tester-0.1.9.zip", "tampered");
    EXPECT(checkStaged(wroot, running, ready, nullptr) == StagedOutcome::Discarded);
    EXPECT(!fs::exists(root / "update-staging"));

    // the unpacked files say another version
    makeStaged(root, "v0.1.9", "zip-bytes", true, "0.1.7");
    EXPECT(checkStaged(wroot, running, ready, nullptr) == StagedOutcome::Discarded);
    EXPECT(!fs::exists(root / "update-staging"));

    // no Destiny.exe in the staged files
    makeStaged(root, "v0.1.9", "zip-bytes", true, "0.1.9");
    fs::remove(root / "update-staging" / "v0.1.9" / "unpacked" / "Destiny.exe");
    EXPECT(checkStaged(wroot, running, ready, nullptr) == StagedOutcome::Discarded);
    EXPECT(!fs::exists(root / "update-staging"));

    // the manifest: any file that differs from it after staging, even by one byte, discards the staging
    {
        const char* names[] = {"changed content", "extra file", "missing file", "no manifest", "bad manifest"};
        for (int i = 0; i < 5; ++i) {
            makeStaged(root, "v0.1.9", "zip-bytes", true, "0.1.9");
            const fs::path un = root / "update-staging" / "v0.1.9" / "unpacked";
            if (i == 0) put(un / "bin" / "tool.txt", "t00l");  // same size, other bytes
            if (i == 1) put(un / "bin" / "extra.txt", "x");
            if (i == 2) fs::remove(un / "bin" / "tool.txt");
            if (i == 3) fs::remove(root / "update-staging" / "v0.1.9" / "manifest.txt");
            if (i == 4) put(root / "update-staging" / "v0.1.9" / "manifest.txt", "garbage\n");
            std::wstring logged;
            EXPECT(checkStaged(wroot, running, ready, [&](const std::wstring& l) { logged += l; }) == StagedOutcome::Discarded);
            EXPECT(!fs::exists(root / "update-staging"));
            if (!logged.empty() && i < 3) EXPECT(logged.find(L"discarded") != std::wstring::npos);
            (void)names;
        }
    }
    // a good manifest passes, and so does the pure comparison
    {
        using namespace d1l;
        const std::string h(64, 'a');
        std::vector<ManifestEntry> m, back;
        m.push_back({h, 3, "a b/c.txt"});
        std::string why;
        EXPECT(parseManifest(formatManifest(m), back, why) && back.size() == 1 && back[0].rel == "a b/c.txt" && back[0].size == 3);
        EXPECT(manifestMatches(m, back, why));
        back[0].size = 4;
        EXPECT(!manifestMatches(m, back, why));
        EXPECT(!parseManifest("", back, why));
        EXPECT(!parseManifest(h + " 3 ../x\n", back, why));
        EXPECT(!parseManifest(h + " x y\n", back, why));
        EXPECT(!parseManifest(h + " 3 a\n" + h + " 3 A\n", back, why));  // twice, any case
    }

    // an unfinished download (no ready.json) is discarded at the next start, never applied
    makeStaged(root, "v0.1.9", "zip-bytes", false, "0.1.9");
    EXPECT(checkStaged(wroot, running, ready, nullptr) == StagedOutcome::Discarded);
    EXPECT(!fs::exists(root / "update-staging"));

    // a staged path an update may not write
    makeStaged(root, "v0.1.9", "zip-bytes", false, "0.1.9");
    put(root / "update-staging" / "v0.1.9" / "unpacked" / "launcher.env", "D1_X=1");
    writeManifestFor(root, "v0.1.9");  // the manifest is right: the path itself is what is refused
    {
        std::string hex;
        sha256File((root / "update-staging" / "v0.1.9" / "ProjectTiger-tester-0.1.9.zip").wstring(), hex);
        EXPECT(writeReady(wroot, {"v0.1.9", stagedDirFor("v0.1.9"), hex}));
    }
    EXPECT(checkStaged(wroot, running, ready, nullptr) == StagedOutcome::Discarded);
    EXPECT(!fs::exists(root / "update-staging"));

    // the log says what was dropped
    {
        std::wstring logged;
        makeStaged(root, "v0.1.9", "zip-bytes", true, "0.1.7");
        checkStaged(wroot, running, ready, [&](const std::wstring& line) { logged += line; });
        EXPECT(logged.find(L"discarded") != std::wstring::npos);
    }
    fs::remove_all(root);
}

void testRestartArgs() {
    using namespace d1l;
    for (unsigned r : {0u, 1u, 300u, 600u, 601u, 123456789u}) {
        const int s = backgroundIntervalSeconds(r);
        EXPECT(s >= 1500 && s <= 2100);
    }
    EXPECT(backgroundIntervalSeconds(0) == 1500 && backgroundIntervalSeconds(600) == 2100 && backgroundIntervalSeconds(300) == 1800);
    const std::vector<std::string> next = restartArgs({"--orbit", "--updated-from", "0.1.6", "--other"}, {0, 1, 7});
    EXPECT(next == std::vector<std::string>({"--orbit", "--other", "--updated-from", "0.1.7"}));
    Version old{};
    EXPECT(updatedFromArg(next, old) && versionText(old) == "0.1.7");
    EXPECT(!updatedFromArg({"--orbit"}, old));
    EXPECT(!updatedFromArg({"--updated-from", "bad"}, old));
}

}  // namespace

int main() {
    const fs::path temp = fs::temp_directory_path() / "d1launcher-test-update";
    fs::remove_all(temp);
    fs::create_directories(temp);

    testVersions();
    testUrlsAndReleaseJson();
    testChecksums(temp);
    testArchivePathsAndPlan();
    testFilesystemSwapAndCleanup(temp);
    testRestartArgs();
    testStagedUpdates(temp);

    fs::remove_all(temp);
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("ok\n");
    return 0;
}
