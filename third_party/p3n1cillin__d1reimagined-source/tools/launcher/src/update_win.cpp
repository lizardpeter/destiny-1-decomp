// SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Destiny.exe - updating itself to the latest release at start, the Windows side (see update_win.h). TLS certificates are always
// validated (no security flag is turned off); plain http is used only for 127.0.0.1 / localhost (update.h urlAllowed).
#include "update_win.h"

#include <bcrypt.h>
#include <tlhelp32.h>
#include <winhttp.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <map>
#include <memory>
#include <set>
#include <mutex>
#include <random>
#include <thread>
#include <unordered_set>

#include "d1l/session.h"
#include "remote_knobs.h"
#include "win_util.h"

#ifndef D1L_VERSION
#define D1L_VERSION ""
#endif

namespace d1_update {
namespace {

using d1lw::narrow;
using d1lw::widen;

// --- paths ------------------------------------------------------------------------------------------------------------------
// The \\?\ form, so that a path over 260 characters (the repository snapshot has deep ones) still works.
std::wstring lp(std::wstring p) {
    std::replace(p.begin(), p.end(), L'/', L'\\');
    if (p.rfind(L"\\\\?\\", 0) == 0) return p;
    if (p.rfind(L"\\\\", 0) == 0) return L"\\\\?\\UNC\\" + p.substr(2);
    if (p.size() >= 3 && p[1] == L':') return L"\\\\?\\" + p;
    return p;
}

std::wstring join(const std::wstring& base, const std::string& rel) {
    std::wstring w = widen(rel);
    std::replace(w.begin(), w.end(), L'/', L'\\');
    return base + L"\\" + w;
}

bool isFolder(const std::wstring& p) {
    const DWORD a = GetFileAttributesW(lp(p).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

// A folder and the ones above it; false when it is not there afterwards.
bool ensureDir(const std::wstring& path) {
    std::wstring p = path;
    std::replace(p.begin(), p.end(), L'/', L'\\');
    for (size_t i = 3; i <= p.size(); ++i) {
        if (i == p.size() || p[i] == L'\\') CreateDirectoryW(lp(p.substr(0, i)).c_str(), nullptr);
    }
    return isFolder(p);
}

std::string errorText(DWORD code) { return "Windows error " + std::to_string(code); }

bool moveOne(const std::wstring& from, const std::wstring& to, std::string& why, const std::string& rel) {
    const size_t cut = to.find_last_of(L'\\');
    if (cut != std::wstring::npos) ensureDir(to.substr(0, cut));
    if (MoveFileExW(lp(from).c_str(), lp(to).c_str(), 0)) return true;
    const DWORD e = GetLastError();
    why = (e == ERROR_SHARING_VIOLATION || e == ERROR_ACCESS_DENIED ? "a file is in use or not writable: " : "a file could not be moved: ") + rel + " (" +
          errorText(e) + ")";
    return false;
}

bool doMove(const d1l::Move& m, const std::wstring& root, const std::wstring& unpacked, const std::wstring& backup, std::string& why) {
    switch (m.kind) {
    case d1l::MoveKind::RootToBackup: return moveOne(join(root, m.rel), join(backup, m.rel), why, m.rel);
    case d1l::MoveKind::UnpackedToRoot: return moveOne(join(unpacked, m.rel), join(root, m.rel), why, m.rel);
    case d1l::MoveKind::RootToUnpacked: return moveOne(join(root, m.rel), join(unpacked, m.rel), why, m.rel);
    case d1l::MoveKind::BackupToRoot: return moveOne(join(backup, m.rel), join(root, m.rel), why, m.rel);
    }
    return false;
}

constexpr wchar_t kMarker[] = L"ROLLBACK-FAILED.txt";       // beside the backup: the only copy of some files is in there, so nothing deletes it
constexpr wchar_t kSwapJournal[] = L"SWAP-IN-PROGRESS.txt";  // written before applySwap; deleted after the restarted exe or rollback finishes

void writeMarker(const std::wstring& root, const std::string& why) {
    ensureDir(updateFolder(root));
    d1lw::writeFile(lp(updateFolder(root) + L"\\" + kMarker),
                    "An update could not be put back completely. The old files are in the backup-* folder here.\r\n" + why + "\r\n");
}

bool hasMarker(const std::wstring& root) { return d1lw::exists(lp(updateFolder(root) + L"\\" + kMarker)); }
std::wstring swapJournalPath(const std::wstring& root) { return updateFolder(root) + L"\\" + kSwapJournal; }
bool hasSwapJournal(const std::wstring& root) { return d1lw::exists(lp(swapJournalPath(root))); }

bool writeFileDurable(const std::wstring& path, std::string_view bytes) {
    HANDLE f = CreateFileW(lp(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const BOOL ok = WriteFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &put, nullptr) && put == bytes.size();
    if (ok) FlushFileBuffers(f);
    CloseHandle(f);
    return ok;
}

std::wstring normWin(std::wstring p) {
    std::replace(p.begin(), p.end(), L'/', L'\\');
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    return p;
}

bool isReparseAt(const std::wstring& p) {
    const DWORD a = GetFileAttributesW(lp(p).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}

bool checkSwapPathsSafe(const std::wstring& root, const std::wstring& unpacked, const std::wstring& backup, const d1l::SwapPlan& plan,
                        std::string& why) {
    if (hasReparsePointInTree(root, root, why) || hasReparsePointInTree(root, unpacked, why) ||
        hasReparsePointInTree(root, backup, why) || hasReparsePointInTree(unpacked, unpacked, why) ||
        hasReparsePointInTree(backup, backup, why)) {
        return false;
    }
    std::unordered_set<std::wstring> cleanDirs;
    const auto checkOne = [&](const std::wstring& treeRoot, const std::wstring& fullPath) -> bool {
        const std::wstring r = normWin(treeRoot), p = normWin(fullPath);
        const std::wstring prefix = (!r.empty() && r.back() == L'\\') ? r : (r + L"\\");
        const std::wstring lowPrefix = widen(d1l::lowerAscii(narrow(prefix)));
        const std::wstring lowP = widen(d1l::lowerAscii(narrow(p)));
        if (lowP.compare(0, lowPrefix.size(), lowPrefix) != 0) return !hasReparsePointInTree(treeRoot, fullPath, why);
        for (size_t i = prefix.size(); i <= p.size(); ++i) {
            if (i < p.size() && p[i] != L'\\') continue;
            if (i < p.size() && cleanDirs.find(lowP.substr(0, i)) != cleanDirs.end()) continue;
            const std::wstring sub = p.substr(0, i);
            if (isReparseAt(sub)) {
                why = "a link or junction is at " + narrow(sub.substr(prefix.size()));
                return false;
            }
            if (i < p.size()) cleanDirs.insert(lowP.substr(0, i));
        }
        return true;
    };
    for (const d1l::Move& m : plan.moves) {
        if (!checkOne(root, join(root, m.rel)) || !checkOne(backup, join(backup, m.rel)) || !checkOne(unpacked, join(unpacked, m.rel))) {
            return false;
        }
    }
    return true;
}

// --- HTTP -------------------------------------------------------------------------------------------------------------------
struct Handle {
    HINTERNET h = nullptr;
    explicit Handle(HINTERNET v = nullptr) : h(v) {}
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

using Sink = std::function<bool(const char*, DWORD)>;  // false: stop (error already set)
using LengthFn = std::function<void(std::uint64_t)>;

std::string statusWords(int status) {
    if (status == 403 || status == 429) return "The update server is limiting requests from this connection (HTTP " + std::to_string(status) + ")";
    if (status == 404) return "the file was not found (HTTP 404)";
    return "the server answered HTTP " + std::to_string(status);
}

// GET with redirects followed (WinHTTP never follows https to http). `budgetMs` > 0: the whole call must end within it.
// `releaseHostsOnly`: the address (and the one a redirect ends at) must be on the release hosts (update.h assetUrlAllowed).
// With `releaseHostsOnly` redirects are not left to WinHTTP: each one is read here and its address checked against the allowlist before it
// is requested (at most kMaxHops of them); the final address is checked once more before any of the body is read.
constexpr int kMaxHops = 5;
bool httpGet(const std::string& url, const wchar_t* accept, bool quick, DWORD budgetMs, const Sink& sink, const LengthFn& onLength, std::string& error, bool followRedirects = true,
             bool releaseHostsOnly = false, int hops = 0) {
    const ULONGLONG began = GetTickCount64();
    URL_COMPONENTSW u{};
    u.dwStructSize = sizeof u;
    u.dwSchemeLength = u.dwHostNameLength = u.dwUrlPathLength = u.dwExtraInfoLength = static_cast<DWORD>(-1);
    const std::wstring wurl = widen(url);
    if (!(releaseHostsOnly ? d1l::assetUrlAllowed(url) : d1l::urlAllowed(url)) || !WinHttpCrackUrl(wurl.c_str(), 0, 0, &u)) {
        error = releaseHostsOnly ? "the address is not one of the release hosts" : "the address is not allowed";
        return false;
    }
    const bool secure = u.nScheme == INTERNET_SCHEME_HTTPS;
    const std::wstring host(u.lpszHostName, u.dwHostNameLength);
    const std::wstring path = std::wstring(u.lpszUrlPath, u.dwUrlPathLength) + std::wstring(u.lpszExtraInfo, u.dwExtraInfoLength);
    const std::wstring agent = widen(std::string("D1ReimaginedLauncher/") + D1L_VERSION);
    Handle session(WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.h) {
        error = "no connection could be opened";
        return false;
    }
    if (budgetMs && budgetMs <= 3000) {
        const int ms = static_cast<int>(budgetMs);
        WinHttpSetTimeouts(session.h, ms, ms, ms, ms);
    } else if (quick) WinHttpSetTimeouts(session.h, 4000, 4000, 5000, 5000);
    else WinHttpSetTimeouts(session.h, 10000, 10000, 30000, 30000);
    if (secure) {
        DWORD protocols = 0x00000800 /* TLS 1.2 */ | 0x00002000 /* TLS 1.3 */;
        if (!WinHttpSetOption(session.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols)) {
            protocols = 0x00000800;
            if (!WinHttpSetOption(session.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols)) {
                error = "secure connections are not available";
                return false;
            }
        }
    }
    Handle connect(WinHttpConnect(session.h, host.c_str(), u.nPort, 0));
    if (!connect.h) {
        error = "no connection could be opened";
        return false;
    }
    Handle request(WinHttpOpenRequest(connect.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0));
    if (!request.h) {
        error = "no request could be made";
        return false;
    }
    if (!followRedirects || releaseHostsOnly) {  // a redirect is then an HTTP 3xx answer, which is an error here
        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof policy);
    }
    const std::wstring header = std::wstring(L"Accept: ") + accept;
    if (!WinHttpSendRequest(request.h, header.c_str(), static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.h, nullptr)) {
        const DWORD e = GetLastError();
        error = e == ERROR_WINHTTP_TIMEOUT ? "the server did not answer in time" : "the server could not be reached (" + errorText(e) + ")";
        return false;
    }
    if (releaseHostsOnly) {  // where the redirects ended: checked before any of the body is read
        DWORD finalSize = 0;
        WinHttpQueryOption(request.h, WINHTTP_OPTION_URL, nullptr, &finalSize);  // the needed size, in bytes: signed asset addresses are long
        std::wstring finalUrl(finalSize / sizeof(wchar_t) + 1, L'\0');
        finalSize = static_cast<DWORD>(finalUrl.size() * sizeof(wchar_t));
        if (finalSize <= sizeof(wchar_t) || !WinHttpQueryOption(request.h, WINHTTP_OPTION_URL, finalUrl.data(), &finalSize)) {
            error = "the download was refused because the address it ended at could not be read (" + errorText(GetLastError()) + ")";
            return false;
        }
        finalUrl.resize(wcslen(finalUrl.c_str()));
        if (!d1l::assetUrlAllowed(narrow(finalUrl))) {
            error = "the download was sent to an address that is not one of the release hosts";
            return false;
        }
    }
    DWORD status = 0, size = sizeof status;
    if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) {
        error = "the server's answer could not be read";
        return false;
    }
    if (releaseHostsOnly && (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)) {
        DWORD locSize = 0;
        WinHttpQueryHeaders(request.h, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &locSize, WINHTTP_NO_HEADER_INDEX);
        std::wstring loc(locSize / sizeof(wchar_t) + 1, L'\0');
        locSize = static_cast<DWORD>(loc.size() * sizeof(wchar_t));
        if (locSize <= sizeof(wchar_t) || !WinHttpQueryHeaders(request.h, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, loc.data(), &locSize, WINHTTP_NO_HEADER_INDEX)) {
            error = "the download was refused because a redirect did not say where to";
            return false;
        }
        loc.resize(wcslen(loc.c_str()));
        std::string next = narrow(loc);
        if (!next.empty() && next[0] == '/') next = std::string(secure ? "https://" : "http://") + narrow(host) + (u.nPort != (secure ? 443 : 80) ? ":" + std::to_string(u.nPort) : std::string()) + next;
        if (hops >= kMaxHops) {
            error = "the download was refused because it was redirected too many times";
            return false;
        }
        if (!d1l::assetUrlAllowed(next)) {
            error = "the download was redirected to an address that is not one of the release hosts";
            return false;
        }
        return httpGet(next, accept, quick, budgetMs ? (budgetMs > GetTickCount64() - began ? static_cast<DWORD>(budgetMs - (GetTickCount64() - began)) : 1) : 0, sink, onLength, error,
                       followRedirects, releaseHostsOnly, hops + 1);
    }
    if (status != 200) {
        error = statusWords(static_cast<int>(status));
        return false;
    }
    if (onLength) {
        wchar_t len[32] = L"";
        DWORD lenSize = sizeof len;
        if (WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, len, &lenSize, WINHTTP_NO_HEADER_INDEX)) {
            onLength(_wcstoui64(len, nullptr, 10));
        }
    }
    for (;;) {
        if (budgetMs && GetTickCount64() - began > budgetMs) {
            error = "the server did not answer in time";
            return false;
        }
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(request.h, &avail)) {
            const DWORD e = GetLastError();
            error = e == ERROR_WINHTTP_TIMEOUT ? "the connection stalled" : "the connection broke (" + errorText(e) + ")";
            return false;
        }
        if (avail == 0) return true;
        std::vector<char> buf(std::min<DWORD>(avail, 1 << 17));
        DWORD got = 0;
        if (!WinHttpReadData(request.h, buf.data(), static_cast<DWORD>(buf.size()), &got)) {
            error = "the connection broke (" + errorText(GetLastError()) + ")";
            return false;
        }
        if (got == 0) return true;
        if (!sink(buf.data(), got)) return false;
    }
}

bool fetchText(const std::string& url, size_t cap, bool quick, DWORD budgetMs, std::string& body, std::string& error, bool releaseHostsOnly = false) {
    body.clear();
    return httpGet(url, L"application/vnd.github+json, text/plain, */*", quick, budgetMs,
                   [&](const char* p, DWORD n) {
                       body.append(p, n);
                       if (body.size() > cap) {
                           error = "the answer is larger than expected";
                           return false;
                       }
                       return true;
                   },
                   nullptr, error, true, releaseHostsOnly);
}

// --- the run ----------------------------------------------------------------------------------------------------------------
struct Shared {
    std::mutex lock;
    State state;
    Config config;
    d1l::ReleaseInfo info;
    bool haveInfo = false;
    bool busy = false;      // a worker is running
    bool swapping = false;  // the swap or the restart is under way
    ULONGLONG lastPost = 0;
};
Shared& shared() {
    static Shared* s = new Shared;  // leaked on purpose: a worker may still run when the launcher quits
    return *s;
}

// True on the background staging thread: it must not change what the update screen shows or post to the window.
thread_local bool tlQuiet = false;

void post() {
    if (tlQuiet) return;
    HWND w;
    {
        std::lock_guard<std::mutex> g(shared().lock);
        w = shared().config.window;
        shared().lastPost = GetTickCount64();
    }
    if (w) PostMessageW(w, kMsgUpdate, 0, 0);
}
void log(const std::wstring& line) {
    LogFn fn;
    {
        std::lock_guard<std::mutex> g(shared().lock);
        fn = shared().config.log;
    }
    if (fn) fn(line);
}
void log(const std::string& line) { log(widen(line)); }

void setPhase(Phase p, const std::string& failure = {}) {
    if (tlQuiet) return;
    {
        std::lock_guard<std::mutex> g(shared().lock);
        shared().state.phase = p;
        shared().state.failure = failure;
    }
    post();
}
void setStep(Step s) {
    if (tlQuiet) return;
    {
        std::lock_guard<std::mutex> g(shared().lock);
        shared().state.step = s;
        shared().state.done = 0;
        if (s != Step::Download) shared().state.total = 0;
        shared().swapping = s == Step::Install || s == Step::Restart;
    }
    post();
}
void setProgress(std::uint64_t done, std::uint64_t total, bool force) {
    if (tlQuiet) return;
    bool send;
    {
        std::lock_guard<std::mutex> g(shared().lock);
        shared().state.done = done;
        if (total) shared().state.total = total;
        send = force || GetTickCount64() - shared().lastPost >= 100;
    }
    if (send) post();
}

std::wstring quoteArg(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (const wchar_t c : a) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        if (c == L'"') out.append(slashes * 2 + 1, L'\\');
        else out.append(slashes, L'\\');
        slashes = 0;
        out.push_back(c);
    }
    out.append(slashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

struct Run {
    std::wstring root, dir, unpacked, backup, zipPath;
    std::string target;
};

bool freeSpaceOk(const std::wstring& root, std::uint64_t zipSize, std::string& why) {
    if (zipSize == 0) return true;
    ULARGE_INTEGER avail{};
    if (!GetDiskFreeSpaceExW(root.c_str(), &avail, nullptr, nullptr)) return true;  // cannot tell: the download itself fails if the drive is full
    const std::uint64_t need = zipSize * 3;
    if (avail.QuadPart >= need) return true;
    why = "There is not enough free space for the update: it needs " + std::to_string(need / (1024 * 1024)) + " MB on the drive Destiny is on, and " +
          std::to_string(avail.QuadPart / (1024 * 1024)) + " MB is free.";
    return false;
}

bool download(const std::string& url, const std::wstring& to, std::uint64_t expectSize, std::string& why) {
    const std::wstring part = to + L".part";
    HANDLE f = CreateFileW(lp(part).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        why = "the update file could not be created (" + errorText(GetLastError()) + ")";
        return false;
    }
    std::uint64_t written = 0, announced = 0;
    std::string error;
    const bool ok = httpGet(
        url, L"application/octet-stream", false, 0,
        [&](const char* p, DWORD n) {
            DWORD put = 0;
            if (!WriteFile(f, p, n, &put, nullptr) || put != n) {
                error = "the update file could not be written (" + errorText(GetLastError()) + ")";
                return false;
            }
            written += n;
            setProgress(written, std::max(announced, expectSize), false);
            return true;
        },
        [&](std::uint64_t n) {
            announced = n;
            setProgress(0, std::max(announced, expectSize), true);
        },
        error, true, true);
    CloseHandle(f);
    if (!ok) {
        DeleteFileW(lp(part).c_str());
        why = error;
        return false;
    }
    if ((expectSize && written != expectSize) || (announced && written != announced)) {
        DeleteFileW(lp(part).c_str());
        why = "the download ended early or has the wrong size (" + std::to_string(written) + " bytes of " +
              std::to_string(expectSize ? expectSize : announced) + ")";
        return false;
    }
    setProgress(written, written, true);
    DeleteFileW(lp(to).c_str());
    if (!MoveFileExW(lp(part).c_str(), lp(to).c_str(), 0)) {
        why = "the update file could not be kept (" + errorText(GetLastError()) + ")";
        return false;
    }
    return true;
}

bool runTar(const std::wstring& args, const std::wstring& workDir, DWORD timeoutMs, std::string& out, std::string& why) {
    const std::wstring sys = d1lw::envVar(L"SystemRoot");
    const std::wstring tar = (sys.empty() ? std::wstring(L"C:\\Windows") : sys) + L"\\System32\\tar.exe";
    if (!d1lw::exists(tar)) {
        why = "Windows' own tar.exe was not found, so the update cannot be unpacked";
        return false;
    }
    DWORD code = 1;
    if (!d1lw::runCapture(quoteArg(tar) + L" " + args, workDir, timeoutMs, out, code)) {
        why = "tar.exe did not finish in time";
        return false;
    }
    if (code != 0) {
        why = "tar.exe could not read the update (exit code " + std::to_string(code) + ")";
        return false;
    }
    return true;
}

// Download, verify (SHA256SUMS.txt and the release's digest) and unpack the release into r.dir. The install is not touched.
// `rels` gets the unpacked files, `zipSha` the zip's verified SHA-256.
bool stageRelease(const d1l::ReleaseInfo& info, const Run& r, std::vector<std::string>& rels, std::string& zipSha, std::string& why) {
    setStep(Step::Download);
    if (!freeSpaceOk(r.root, info.zipSize, why)) return false;
    if (!ensureDir(r.dir)) {
        why = "The update folder could not be made inside the install.";
        return false;
    }
    std::string sums, error;
    if (!fetchText(info.sumsUrl, 64 * 1024, false, 60000, sums, error, true)) {
        why = "The checksum list could not be downloaded: " + error;
        return false;
    }
    d1lw::writeFile(lp(r.dir + L"\\" + widen(d1l::kSumsName)), sums);
    std::string expected;
    if (!d1l::findSha256(sums, info.zipName, expected)) {
        why = std::string(d1l::kSumsName) + " has no usable line for " + info.zipName + ".";
        return false;
    }
    if (!info.zipDigest.empty() && info.zipDigest != expected) {
        why = "The release metadata's SHA-256 for " + info.zipName + " does not match " + std::string(d1l::kSumsName) + ".";
        return false;
    }
    if (!download(info.zipUrl, r.zipPath, info.zipSize, error)) {
        why = "The update could not be downloaded: " + error;
        return false;
    }
    log("update: downloaded " + info.zipName);

    setStep(Step::Verify);
    std::string actual;
    if (!sha256File(r.zipPath, actual)) {
        why = "The downloaded update could not be read back to check it.";
        return false;
    }
    if (actual != expected) {
        DeleteFileW(lp(r.zipPath).c_str());
        why = "The downloaded update is damaged: its SHA-256 does not match the published one. It was deleted.";
        log("update: SHA-256 mismatch, download deleted");
        return false;
    }
    log("update: SHA-256 matches");

    setStep(Step::Unpack);
    std::string out, vout;
    if (!runTar(L"-tf " + quoteArg(r.zipPath), r.dir, 180000, out, error) ||
        !runTar(L"-tvf " + quoteArg(r.zipPath), r.dir, 180000, vout, error)) {
        why = "The update could not be unpacked: " + error;
        return false;
    }
    std::string refused;
    if (!d1l::checkArchiveListing(out, refused) || !d1l::checkArchiveVerboseModes(vout, refused)) {
        why = "The update was refused because it holds " + refused;
        return false;
    }
    if (!deleteTree(r.unpacked) || !ensureDir(r.unpacked)) {
        why = "The folder for the unpacked update could not be prepared.";
        return false;
    }
    out.clear();
    if (!runTar(L"-xf " + quoteArg(r.zipPath) + L" -C " + quoteArg(r.unpacked), r.dir, 1800000, out, error)) {
        why = "The update could not be unpacked: " + error;
        return false;
    }
    if (!listFiles(r.unpacked, rels, error)) {
        why = "The unpacked update was refused: " + error;
        return false;
    }
    d1l::Version inZip;
    if (!d1l::installedVersion(d1lw::readFile(lp(r.unpacked + L"\\RELEASE.txt")), inZip) || d1l::compareVersions(inZip, info.version) != 0) {
        why = "The unpacked update does not say it is tester release " + r.target + " (RELEASE.txt).";
        return false;
    }
    if (!d1lw::exists(lp(r.unpacked + L"\\Destiny.exe"))) {
        why = "The unpacked update has no Destiny.exe.";
        return false;
    }
    zipSha = expected;
    return true;
}

// The swap of the unpacked files into the install, and the restart. False with `why`: the install is then as it was.
bool installUnpacked(const Run& r, const Config& cfg, const std::vector<std::string>& rels, std::string& why) {
    std::string error;
    const d1l::SwapPlan plan = d1l::planSwap(rels, [&](const std::string& rel) { return existsIn(r.root, rel); });
    if (!plan.ok) {
        why = "The update was refused: " + plan.problem + ".";
        return false;
    }
    log("update: unpacked " + std::to_string(rels.size()) + " files");

    if (anotherInstanceRunning()) {
        why = "Another copy of Destiny is running from this folder. Close it and try again.";
        return false;
    }
    if (!checkSwapPathsSafe(r.root, r.unpacked, r.backup, plan, why)) {
        why = "The update was refused: " + why + ".";
        return false;
    }

    setStep(Step::Install);
    if (!hasMarker(r.root)) deleteTree(r.backup);
    if (!ensureDir(updateFolder(r.root)) ||
        !writeFileDurable(swapJournalPath(r.root),
                          d1l::formatSwapJournal({d1l::versionText(cfg.installed), r.target, plan.moves}))) {
        why = "The update swap journal could not be written.";
        return false;
    }
    bool rolledBack = true;
    if (!applySwap(r.root, r.unpacked, r.backup, plan, error, rolledBack)) {
        if (rolledBack) DeleteFileW(lp(swapJournalPath(r.root)).c_str());
        else writeMarker(r.root, error);
        why = "The update could not be installed: " + error + (rolledBack ? " Nothing was changed." : "");
        return false;
    }
    log("update: installed (" + std::to_string(plan.moves.size()) + " moves, the old files are in the backup folder)");

    setStep(Step::Restart);
    std::wstring cmd = quoteArg(r.root + L"\\Destiny.exe");
    const std::vector<std::string> args = d1l::restartArgs(cfg.args, cfg.installed);
    for (const std::string& a : args) cmd += L" " + quoteArg(widen(a));
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW((r.root + L"\\Destiny.exe").c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, r.root.c_str(), &si, &pi)) {
        const DWORD e = GetLastError();
        std::string undoWhy;
        const bool back = undoSwap(r.root, r.unpacked, r.backup, plan, undoWhy);
        if (back) DeleteFileW(lp(swapJournalPath(r.root)).c_str());
        else writeMarker(r.root, undoWhy);
        why = "The new Destiny could not be started (" + errorText(e) + ")." + (back ? " The old version was put back." : " " + undoWhy);
        return false;
    }
    DeleteFileW(lp(swapJournalPath(r.root)).c_str());
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    log("update: restarted into " + r.target);
    return true;
}

// The whole update from a known newer release. False with `why` in plain words; the install is then as it was.
bool doUpdate(const d1l::ReleaseInfo& info, std::string& why) {
    Config cfg;
    {
        std::lock_guard<std::mutex> g(shared().lock);
        cfg = shared().config;
    }
    Run r;
    r.root = cfg.root;
    r.target = d1l::versionText(info.version);
    r.dir = updateFolder(r.root) + L"\\" + widen(r.target);
    r.unpacked = r.dir + L"\\unpacked";
    r.backup = updateFolder(r.root) + L"\\backup-" + widen(d1l::versionText(cfg.installed));
    r.zipPath = r.dir + L"\\" + widen(info.zipName);

    if (hasMarker(r.root)) {
        why = "An earlier update could not be put back completely (.update\\ROLLBACK-FAILED.txt). Download the latest release zip fresh.";
        return false;
    }
    if (hasSwapJournal(r.root)) {
        why = "An earlier update did not finish cleanly (.update\\SWAP-IN-PROGRESS.txt). Restart Destiny to recover.";
        return false;
    }
    if (hasReparsePointInTree(r.root, r.dir, why) || hasReparsePointInTree(r.root, r.backup, why)) {
        return false;
    }

    std::vector<std::string> rels;
    std::string zipSha;
    if (!stageRelease(info, r, rels, zipSha, why)) return false;
    return installUnpacked(r, cfg, rels, why);
}

void runUpdateWorker() {
    d1l::ReleaseInfo info;
    {
        std::lock_guard<std::mutex> g(shared().lock);
        info = shared().info;
    }
    setPhase(Phase::Updating);
    std::string why;
    const bool ok = doUpdate(info, why);
    {
        std::lock_guard<std::mutex> g(shared().lock);
        shared().swapping = false;
        shared().busy = false;
    }
    if (ok) {
        setPhase(Phase::Restarting);
    } else {
        log("update failed: " + why);
        setPhase(Phase::Failed, why);
    }
}

// --- staged updates -----------------------------------------------------------------------------------------------------------
bool noUpdateCheck() { return d1lw::envVar(widen(d1l::kNoUpdateCheckEnv).c_str()) == L"1"; }

std::wstring stagingRoot(const std::wstring& root) { return root + L"\\" + widen(d1l::kStagingFolder); }
std::wstring readyPath(const std::wstring& root) { return stagingRoot(root) + L"\\" + widen(d1l::kReadyName); }

// Size and SHA-256 of every file of `rels` below `base`.
bool hashFiles(const std::wstring& base, const std::vector<std::string>& rels, std::vector<d1l::ManifestEntry>& out, std::string& why) {
    out.clear();
    for (const std::string& rel : rels) {
        const std::wstring path = join(base, rel);
        HANDLE f = CreateFileW(lp(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        LARGE_INTEGER size{};
        const bool sized = f != INVALID_HANDLE_VALUE && GetFileSizeEx(f, &size);
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        d1l::ManifestEntry e;
        if (!sized || !sha256File(path, e.sha256)) {
            why = "a staged file could not be read: " + rel;
            return false;
        }
        e.size = static_cast<std::uint64_t>(size.QuadPart);
        e.rel = rel;
        out.push_back(std::move(e));
    }
    return true;
}

// The staged files of `r` are the release they say: the zip still has the SHA-256 that was verified, RELEASE.txt names the tag, Destiny.exe is
// there, the unpacked tree holds no link and its paths are all ones an update may write.
bool verifyStagedFiles(const std::wstring& root, const d1l::ReadyInfo& r, std::string& why) {
    d1l::Version v;
    d1l::parseReleaseTag(r.tag, v);
    const std::wstring dir = stagingRoot(root) + L"\\" + widen(r.tag);
    const std::wstring unpacked = dir + L"\\unpacked";
    if (hasReparsePointInTree(root, dir, why)) return false;
    std::string actual;
    if (!sha256File(dir + L"\\" + widen(d1l::zipNameFor(v)), actual)) {
        why = "the staged zip could not be read";
        return false;
    }
    if (actual != r.sha256) {
        why = "the staged zip no longer matches its SHA-256";
        return false;
    }
    d1l::Version inZip;
    if (!d1l::installedVersion(d1lw::readFile(lp(unpacked + L"\\RELEASE.txt")), inZip) || d1l::compareVersions(inZip, v) != 0) {
        why = "the staged files do not say they are " + r.tag + " (RELEASE.txt)";
        return false;
    }
    if (!d1lw::exists(lp(unpacked + L"\\Destiny.exe"))) {
        why = "the staged files have no Destiny.exe";
        return false;
    }
    std::vector<std::string> rels;
    if (!listFiles(unpacked, rels, why)) return false;
    for (const std::string& rel : rels) {
        std::string norm, bad;
        if (!d1l::checkRelPath(rel, norm, bad)) {
            why = "the staged files hold " + bad;
            return false;
        }
    }
    // Every file, as the background download left it: the manifest written at stage time before ready.json.
    std::vector<d1l::ManifestEntry> manifest, onDisk;
    if (!d1l::parseManifest(d1lw::readFile(lp(dir + L"\\" + widen(d1l::kManifestName))), manifest, why)) return false;
    if (!hashFiles(unpacked, rels, onDisk, why)) return false;
    return d1l::manifestMatches(manifest, onDisk, why);
}

// Moves the verified staged release to .update\<version> (the place the swap journal and its recovery expect) and installs it.
bool installStaged(const Config& cfg, const d1l::ReadyInfo& ready, std::string& why) {
    d1l::Version v;
    d1l::parseReleaseTag(ready.tag, v);
    Run r;
    r.root = cfg.root;
    r.target = d1l::versionText(v);
    r.dir = updateFolder(r.root) + L"\\" + widen(r.target);
    r.unpacked = r.dir + L"\\unpacked";
    r.backup = updateFolder(r.root) + L"\\backup-" + widen(d1l::versionText(cfg.installed));
    if (hasMarker(r.root) || hasSwapJournal(r.root)) {
        why = "an earlier update needs attention (.update folder)";
        return false;
    }
    if (hasReparsePointInTree(r.root, r.dir, why) || hasReparsePointInTree(r.root, r.backup, why)) return false;
    if (!deleteTree(r.dir) || !ensureDir(updateFolder(r.root))) {
        why = "the update folder could not be prepared";
        return false;
    }
    if (!MoveFileExW(lp(stagingRoot(r.root) + L"\\" + widen(ready.tag)).c_str(), lp(r.dir).c_str(), 0)) {
        why = "the staged files could not be moved (" + errorText(GetLastError()) + ")";
        return false;
    }
    DeleteFileW(lp(readyPath(r.root)).c_str());  // from here the staged copy is spent whatever happens: no endless retry
    deleteTree(stagingRoot(r.root));
    std::vector<std::string> rels;
    if (!listFiles(r.unpacked, rels, why)) return false;
    return installUnpacked(r, cfg, rels, why);
}

// One background look: a release newer than the running one is downloaded, verified and unpacked into update-staging\<tag>; ready.json is
// written last. Never touches the live install. Runs on a thread of its own: tlQuiet keeps the update screen's state as it is.
bool stageLatestOnce(const Config& cfg) {
    tlQuiet = true;
    struct Reset {
        ~Reset() { tlQuiet = false; }
    } reset;
    if (noUpdateCheck()) return false;
    if (hasMarker(cfg.root) || hasSwapJournal(cfg.root)) return false;
    std::string url = d1l::kLatestReleaseUrl;
    if (const std::wstring over = d1lw::envVar(widen(d1l::kApiOverrideEnv).c_str()); !over.empty()) url = narrow(over);
    std::string body, error;
    if (!d1l::urlAllowed(url) || !fetchText(url, 1024 * 1024, true, 10000, body, error)) return false;
    d1l::ReleaseInfo info;
    if (!d1l::parseLatestRelease(body, info, error) || !d1l::isNewer(info.version, cfg.installed)) return false;
    d1l::ReadyInfo have;
    std::string why;
    if (d1l::parseReady(d1lw::readFile(lp(readyPath(cfg.root))), have, why) && have.tag == info.tag) return false;  // already staged
    log("update: staging " + info.tag + " in the background (the install is not touched)");
    deleteTree(stagingRoot(cfg.root));
    Run r;
    r.root = cfg.root;
    r.target = d1l::versionText(info.version);
    r.dir = stagingRoot(cfg.root) + L"\\" + widen(info.tag);
    r.unpacked = r.dir + L"\\unpacked";
    r.zipPath = r.dir + L"\\" + widen(info.zipName);
    std::vector<std::string> rels;
    std::string zipSha;
    if (hasReparsePointInTree(r.root, r.dir, why) || !stageRelease(info, r, rels, zipSha, why) ||
        !d1l::planSwap(rels, [&](const std::string& rel) { return existsIn(r.root, rel); }).ok) {
        log("update: background staging of " + info.tag + " failed: " + (why.empty() ? std::string("the files cannot be installed") : why));
        deleteTree(stagingRoot(cfg.root));
        return false;
    }
    {   // the manifest first: apply checks every file against it
        std::vector<d1l::ManifestEntry> entries;
        if (!hashFiles(r.unpacked, rels, entries, why) ||
            !writeFileDurable(r.dir + L"\\" + widen(d1l::kManifestName), d1l::formatManifest(entries))) {
            log("update: the manifest of " + info.tag + " could not be written; the staged files were removed");
            deleteTree(stagingRoot(cfg.root));
            return false;
        }
    }
    if (!writeReady(cfg.root, {info.tag, d1l::stagedDirFor(info.tag), zipSha})) {
        log("update: ready.json could not be written; the staged files were removed");
        deleteTree(stagingRoot(cfg.root));
        return false;
    }
    log("update: " + info.tag + " ready: applies next time you start");
    return true;
}

void backgroundLoop() {
    for (;;) {
        static std::mt19937 rng{std::random_device{}()};
        std::this_thread::sleep_for(std::chrono::seconds(d1l::backgroundIntervalSeconds(static_cast<unsigned>(rng()))));
        Config cfg;
        bool idle;
        {
            std::lock_guard<std::mutex> g(shared().lock);
            cfg = shared().config;
            idle = !shared().busy && (shared().state.phase == Phase::Done || shared().state.phase == Phase::Idle);
        }
        if (!idle) continue;
        try {
            stageLatestOnce(cfg);
        } catch (const std::exception& e) {
            log(std::string("update: the background look failed (") + e.what() + "); trying again later");
        } catch (...) {
            log("update: the background look failed; trying again later");
        }
    }
}

void runCheckWorker() {
    setPhase(Phase::Checking);
    Config cfg;
    {
        std::lock_guard<std::mutex> g(shared().lock);
        cfg = shared().config;
    }
    const auto finish = [&](const std::string& line) {
        log(line);
        {
            std::lock_guard<std::mutex> g(shared().lock);
            shared().busy = false;
        }
        setPhase(Phase::Done);
    };
    if (!recoverInterruptedSwap(cfg.root, cfg.log)) {
        return finish("update: previous swap could not be recovered; continuing without an update");
    }
    removeStaleFolders(cfg.root, cfg.installed, cfg.log);
    if (noUpdateCheck()) return finish("update check: switched off (D1_NO_UPDATE_CHECK=1); continuing without an update");
    // An update the last run downloaded in the background goes first, before any look at the server.
    d1l::ReadyInfo staged;
    if (checkStaged(cfg.root, cfg.installed, staged, cfg.log) == StagedOutcome::Ready) {
        d1l::Version stagedVersion;
        d1l::parseReleaseTag(staged.tag, stagedVersion);
        {
            std::lock_guard<std::mutex> g(shared().lock);
            shared().state.target = d1l::versionText(stagedVersion);
        }
        setPhase(Phase::Updating);
        log("update: applying the staged " + staged.tag);
        std::string why;
        const bool ok = installStaged(cfg, staged, why);
        {
            std::lock_guard<std::mutex> g(shared().lock);
            shared().swapping = false;
        }
        if (ok) {
            {
                std::lock_guard<std::mutex> g(shared().lock);
                shared().busy = false;
            }
            return setPhase(Phase::Restarting);
        }
        log("update: the staged " + staged.tag + " could not be installed (" + why + "); continuing with the normal check");
        deleteTree(stagingRoot(cfg.root));
        setPhase(Phase::Checking);
    }
    std::string url = d1l::kLatestReleaseUrl;
    if (const std::wstring over = d1lw::envVar(widen(d1l::kApiOverrideEnv).c_str()); !over.empty()) url = narrow(over);
    if (!d1l::urlAllowed(url)) return finish("update check: the release address is not allowed (https only); continuing without an update");
    std::string body, error;
    if (!fetchText(url, 1024 * 1024, true, 10000, body, error)) {
        return finish("update check: could not ask for the latest release: " + error + "; continuing without an update");
    }
    d1l::ReleaseInfo info;
    if (!d1l::parseLatestRelease(body, info, error)) return finish("update check: " + error + "; continuing without an update");
    if (!d1l::isNewer(info.version, cfg.installed)) {
        return finish("update check: installed " + d1l::versionText(cfg.installed) + ", latest " + d1l::versionText(info.version) + ", nothing to do");
    }
    log("update check: " + d1l::versionText(cfg.installed) + " to " + d1l::versionText(info.version) + " is available");
    {
        std::lock_guard<std::mutex> g(shared().lock);
        shared().info = info;
        shared().haveInfo = true;
        shared().state.target = d1l::versionText(info.version);
    }
    runUpdateWorker();
}

bool listInto(const std::wstring& base, const std::wstring& sub, std::vector<std::string>& rels, std::string& why) {
    const std::wstring dir = sub.empty() ? base : base + L"\\" + sub;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(lp(dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        why = "a folder could not be read: " + narrow(sub);
        return false;
    }
    bool ok = true;
    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        const std::wstring rel = sub.empty() ? name : sub + L"\\" + name;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            why = "the archive holds a link: " + narrow(rel);
            ok = false;
        } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            ok = listInto(base, rel, rels, why);
        } else {
            std::string n = narrow(rel);
            std::replace(n.begin(), n.end(), '\\', '/');
            rels.push_back(std::move(n));
        }
    } while (ok && FindNextFileW(h, &fd));
    FindClose(h);
    return ok;
}

}  // namespace

// --- files ------------------------------------------------------------------------------------------------------------------
bool sha256File(const std::wstring& path, std::string& hexLower) {
    HANDLE f = CreateFileW(lp(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    bool ok = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 && BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) >= 0;
    std::vector<unsigned char> buf(1 << 20);
    while (ok) {
        DWORD got = 0;
        if (!ReadFile(f, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr)) {
            ok = false;
            break;
        }
        if (got == 0) break;
        ok = BCryptHashData(hash, buf.data(), got, 0) >= 0;
    }
    unsigned char digest[32] = {};
    if (ok) ok = BCryptFinishHash(hash, digest, sizeof digest, 0) >= 0;
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(f);
    if (!ok) return false;
    static const char* hex = "0123456789abcdef";
    hexLower.clear();
    for (const unsigned char b : digest) {
        hexLower.push_back(hex[b >> 4]);
        hexLower.push_back(hex[b & 15]);
    }
    return true;
}

bool listFiles(const std::wstring& dir, std::vector<std::string>& rels, std::string& why) {
    rels.clear();
    if (!listInto(dir, L"", rels, why)) return false;
    std::sort(rels.begin(), rels.end());
    return true;
}

d1l::ExistsIn existsIn(const std::wstring& root, const std::string& rel) {
    const DWORD a = GetFileAttributesW(lp(join(root, rel)).c_str());
    if (a == INVALID_FILE_ATTRIBUTES) return d1l::ExistsIn::No;
    return (a & FILE_ATTRIBUTE_DIRECTORY) ? d1l::ExistsIn::Folder : d1l::ExistsIn::File;
}

bool applySwap(const std::wstring& root, const std::wstring& unpacked, const std::wstring& backup, const d1l::SwapPlan& plan, std::string& why,
               bool& rolledBack) {
    rolledBack = true;
    if (!plan.ok) {
        why = plan.problem;
        return false;
    }
    if (!checkSwapPathsSafe(root, unpacked, backup, plan, why)) return false;
    for (size_t i = 0; i < plan.moves.size(); ++i) {
        if (doMove(plan.moves[i], root, unpacked, backup, why)) continue;
        for (const d1l::Move& undo : d1l::rollbackMoves(plan, i)) {
            std::string undoWhy;
            if (!doMove(undo, root, unpacked, backup, undoWhy)) {
                rolledBack = false;
                why += "; and putting it back failed: " + undoWhy;
            }
        }
        return false;
    }
    return true;
}

bool undoSwap(const std::wstring& root, const std::wstring& unpacked, const std::wstring& backup, const d1l::SwapPlan& plan, std::string& why) {
    bool ok = true;
    for (const d1l::Move& undo : d1l::rollbackMoves(plan, plan.moves.size())) {
        std::string one;
        if (!doMove(undo, root, unpacked, backup, one)) {
            ok = false;
            why += (why.empty() ? "" : "; ") + one;
        }
    }
    return ok;
}

bool deleteTree(const std::wstring& dir) {
    const DWORD a = GetFileAttributesW(lp(dir).c_str());
    if (a == INVALID_FILE_ATTRIBUTES) return true;
    if (!(a & FILE_ATTRIBUTE_DIRECTORY) || (a & FILE_ATTRIBUTE_REPARSE_POINT)) {
        SetFileAttributesW(lp(dir).c_str(), FILE_ATTRIBUTE_NORMAL);
        return (a & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(lp(dir).c_str()) != 0 : DeleteFileW(lp(dir).c_str()) != 0;
    }
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(lp(dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring name = fd.cFileName;
            if (name != L"." && name != L"..") deleteTree(dir + L"\\" + name);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    SetFileAttributesW(lp(dir).c_str(), FILE_ATTRIBUTE_NORMAL);
    return RemoveDirectoryW(lp(dir).c_str()) != 0;
}

std::wstring updateFolder(const std::wstring& root) { return root + L"\\.update"; }

bool hasReparsePointInTree(const std::wstring& root, const std::wstring& path, std::string& why) {
    const std::wstring r = normWin(root), p = normWin(path);
    if (isReparseAt(r)) {
        why = "a link or junction is in the install path";
        return true;
    }
    const std::wstring prefix = (!r.empty() && r.back() == L'\\') ? r : (r + L"\\");
    const std::wstring lowR = widen(d1l::lowerAscii(narrow(r)));
    const std::wstring lowPrefix = widen(d1l::lowerAscii(narrow(prefix)));
    const std::wstring lowP = widen(d1l::lowerAscii(narrow(p)));
    if (lowP == lowR) return false;
    if (lowP.compare(0, lowPrefix.size(), lowPrefix) == 0) {
        for (size_t i = prefix.size(); i <= p.size(); ++i) {
            if (i == p.size() || p[i] == L'\\') {
                const std::wstring sub = p.substr(0, i);
                if (isReparseAt(sub)) {
                    why = "a link or junction is at " + narrow(sub.substr(prefix.size()));
                    return true;
                }
            }
        }
        return false;
    }
    if (isReparseAt(p)) {
        why = "a link or junction is in the update path";
        return true;
    }
    return false;
}

bool recoverInterruptedSwap(const std::wstring& root, const LogFn& logFn) {
    if (!hasSwapJournal(root)) return true;
    if (hasMarker(root)) return false;
    const std::string text = d1lw::readFile(lp(swapJournalPath(root)));
    d1l::SwapJournal j;
    if (!d1l::parseSwapJournal(text, j)) {
        writeMarker(root, "The interrupted swap journal is unreadable or damaged.");
        if (logFn) logFn(L"update: interrupted swap journal could not be read");
        return false;
    }
    const std::wstring unpacked = updateFolder(root) + L"\\" + widen(j.toVersion) + L"\\unpacked";
    const std::wstring backup = updateFolder(root) + L"\\backup-" + widen(j.fromVersion);
    std::string why;
    if (hasReparsePointInTree(root, updateFolder(root), why) ||
        hasReparsePointInTree(root, unpacked, why) ||
        hasReparsePointInTree(root, backup, why)) {
        writeMarker(root, why);
        if (logFn) logFn(L"update: interrupted swap refused because of a link: " + widen(why));
        return false;
    }
    bool ok = true;
    for (size_t i = j.moves.size(); i-- > 0;) {
        const d1l::Move& m = j.moves[i];
        const std::wstring rootFile = join(root, m.rel);
        const std::wstring unpackedFile = join(unpacked, m.rel);
        const std::wstring backupFile = join(backup, m.rel);
        if (hasReparsePointInTree(root, rootFile, why) ||
            hasReparsePointInTree(root, unpackedFile, why) ||
            hasReparsePointInTree(root, backupFile, why)) {
            ok = false;
            break;
        }
        if (m.kind == d1l::MoveKind::UnpackedToRoot) {
            if (existsIn(root, m.rel) == d1l::ExistsIn::File && existsIn(unpacked, m.rel) == d1l::ExistsIn::No) {
                std::string one;
                if (!moveOne(rootFile, unpackedFile, one, m.rel)) {
                    ok = false;
                    why += (why.empty() ? "" : "; ") + one;
                }
            }
        } else if (m.kind == d1l::MoveKind::RootToBackup) {
            if (existsIn(backup, m.rel) == d1l::ExistsIn::File && existsIn(root, m.rel) == d1l::ExistsIn::No) {
                std::string one;
                if (!moveOne(backupFile, rootFile, one, m.rel)) {
                    ok = false;
                    why += (why.empty() ? "" : "; ") + one;
                }
            }
        }
    }
    if (!ok) {
        writeMarker(root, why);
        if (logFn) logFn(L"update: could not finish rolling back an interrupted swap: " + widen(why));
        return false;
    }
    DeleteFileW(lp(swapJournalPath(root)).c_str());
    if (logFn) logFn(L"update: rolled back an interrupted update swap (" + widen(j.fromVersion) + L" -> " + widen(j.toVersion) + L")");
    return true;
}

void removeStaleFolders(const std::wstring& root, const d1l::Version& installed, const LogFn& logFn) {
    const std::wstring base = updateFolder(root);
    if (!isFolder(base) || isReparseAt(root) || isReparseAt(base) || hasMarker(root) || hasSwapJournal(root)) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(lp(base + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    std::vector<std::wstring> names;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && wcscmp(fd.cFileName, L".") != 0 && wcscmp(fd.cFileName, L"..") != 0) {
            names.push_back(fd.cFileName);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    for (const std::wstring& n : names) {
        if (!d1l::isStaleUpdateFolder(narrow(n), installed)) continue;
        const bool gone = deleteTree(base + L"\\" + n);
        if (logFn) logFn(std::wstring(L"update: removed the leftover folder ") + n + (gone ? L"" : L" (not completely)"));
    }
    RemoveDirectoryW(lp(base).c_str());  // only when empty
}

void removeAfterUpdate(const std::wstring& root, const LogFn& logFn) {
    if (hasMarker(root) || hasSwapJournal(root) || isReparseAt(root) || isReparseAt(updateFolder(root))) {
        if (logFn) logFn(L"update: the .update folder is kept (an earlier update needs attention)");
        return;
    }
    bool gone = false;
    for (int i = 0; i < 30; ++i) {
        gone = deleteTree(updateFolder(root));
        if (gone) break;
        Sleep(150);
    }
    if (logFn) logFn(gone ? L"update: removed the .update folder (download and backup)" : L"update: the .update folder could not be removed completely");
}

// --- staged updates (public) --------------------------------------------------------------------------------------------------
bool writeReady(const std::wstring& root, const d1l::ReadyInfo& ready) {
    if (!ensureDir(stagingRoot(root))) return false;
    const std::wstring tmp = readyPath(root) + L".tmp";
    if (!writeFileDurable(tmp, d1l::formatReady(ready))) return false;
    return MoveFileExW(lp(tmp).c_str(), lp(readyPath(root)).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

void discardStaging(const std::wstring& root) { deleteTree(stagingRoot(root)); }

StagedOutcome checkStaged(const std::wstring& root, const d1l::Version& installed, d1l::ReadyInfo& ready, const LogFn& logFn) {
    const std::wstring stage = stagingRoot(root);
    const bool folder = isFolder(stage);
    const std::string text = folder ? d1lw::readFile(lp(readyPath(root))) : std::string();
    std::string why;
    const d1l::StagedAction act = d1l::decideStaged(
        text, folder, installed, [&](const d1l::ReadyInfo& r, std::string& w) { return verifyStagedFiles(root, r, w); }, ready, why);
    if (act == d1l::StagedAction::None) return StagedOutcome::None;
    if (act == d1l::StagedAction::Apply) return StagedOutcome::Ready;
    const bool gone = deleteTree(stage);
    if (logFn) logFn(widen("update: staged update discarded (" + why + ")" + (gone ? "" : "; not completely removed")));
    return StagedOutcome::Discarded;
}

bool stageLatest(const Config& config) { return stageLatestOnce(config); }

void startBackground(const Config& config) {
    {
        std::lock_guard<std::mutex> g(shared().lock);
        shared().config = config;
    }
    std::thread(backgroundLoop).detach();
}

// --- client knobs -----------------------------------------------------------------------------------------------------------
bool fetchSmallText(const std::string& url, size_t cap, DWORD budgetMs, std::string& body, std::string& error, bool followRedirects) {
    body.clear();
    return httpGet(url, L"application/json, */*", true, budgetMs,
                   [&](const char* p, DWORD n) {
                       body.append(p, n);
                       if (body.size() > cap) {
                           error = "the answer is larger than expected";
                           return false;
                       }
                       return true;
                   },
                   nullptr, error, followRedirects);
}

// fetchSmallText on a thread of its own, held to `budgetMs` in all: on a timeout the thread is left to finish by itself. It owns copies of
// everything it uses and touches no shared state after the caller has given up.
bool fetchWithDeadline(const std::string& url, size_t cap, DWORD budgetMs, std::string& body, std::string& error) {
    struct Box {
        std::mutex m;
        std::condition_variable cv;
        bool done = false, ok = false;
        std::string body, error;
    };
    const auto box = std::make_shared<Box>();
    try {
        std::thread([box, url, cap, budgetMs] {
            std::string b, e;
            bool ok = false;
            try {
                ok = fetchSmallText(url, cap, budgetMs, b, e);
            } catch (...) {
                e = "the fetch failed";
            }
            std::lock_guard<std::mutex> g(box->m);
            box->ok = ok;
            box->body = std::move(b);
            box->error = std::move(e);
            box->done = true;
            box->cv.notify_all();
        }).detach();
    } catch (...) {
        error = "the fetch could not be started";
        return false;
    }
    std::unique_lock<std::mutex> lk(box->m);
    if (!box->cv.wait_for(lk, std::chrono::milliseconds(budgetMs), [&] { return box->done; })) {
        error = "no answer within " + std::to_string(budgetMs / 1000) + " s";
        return false;
    }
    body = box->body;
    error = box->error;
    return box->ok;
}

std::vector<std::pair<std::string, std::string>> clientKnobsImpl(const std::wstring& root, const std::string& launcherEnvText, const std::string& allowText, const LogFn& logFn) {
    const auto say = [&](const std::string& line) {
        if (logFn) logFn(widen("client knobs: " + line));
    };
    if (d1lw::envVar(widen(d1l::kNoRemoteKnobsEnv).c_str()) == L"1") {
        say("switched off (D1_NO_REMOTE_KNOBS=1)");
        return {};
    }
    std::string releaseUrl = d1l::kLatestReleaseUrl;
    if (const std::wstring over = d1lw::envVar(widen(d1l::kApiOverrideEnv).c_str()); !over.empty()) releaseUrl = narrow(over);
    const std::string url = d1l::clientKnobsUrl(releaseUrl, narrow(d1lw::envVar(widen(d1l::kClientKnobsUrlEnv).c_str())));
    const std::wstring cache = root.empty() ? std::wstring() : root + L"\\" + widen(d1l::kClientKnobsCacheName);
    std::string fetched, error;
    if (url.empty()) {
        error = "no allowed address";
    } else if (!fetchWithDeadline(url, d1l::kClientKnobsMaxBytes, d1l::kClientKnobsTimeoutMs, fetched, error)) {
        fetched.clear();
    }
    if (fetched.empty() && !error.empty()) say("the server's document could not be fetched (" + error + ")");
    const std::set<std::string> allowed = d1l::parseAllowList(allowText);
    if (allowed.empty()) say("the release's remote-knobs.allow is missing or empty: no knob is allowed");
    const d1l::ResolvedKnobs got = d1l::resolveClientKnobs(fetched, cache.empty() ? std::string() : d1lw::readFile(lp(cache)), allowed);
    for (const std::string& n : got.notes) say(n.rfind("client knobs: ", 0) == 0 ? n.substr(14) : n);
    if (!got.cacheToWrite.empty() && !cache.empty() && !writeFileDurable(cache, got.cacheToWrite)) say("the cache could not be written");
    for (const std::string& d : got.knobs.dropped) say(d);
    // The tester's own knobs win: the process environment and launcher.env.
    const std::map<std::string, std::string> own = d1l::parseKnobs(launcherEnvText);
    const auto isSet = [&](const std::string& key) {
        if (own.find(key) != own.end()) return true;
        SetLastError(0);
        const DWORD n = GetEnvironmentVariableW(widen(key).c_str(), nullptr, 0);
        return n > 0 || GetLastError() != ERROR_ENVVAR_NOT_FOUND;
    };
    std::vector<std::string> skipped;
    const auto applied = d1l::applyPrecedence(got.knobs.accepted, isSet, &skipped);
    std::string keys;
    for (const auto& kv : applied) keys += (keys.empty() ? "" : ", ") + kv.first;
    say("from the " + got.source + ": " + std::to_string(applied.size()) + " applied" + (keys.empty() ? "" : " (" + keys + ")"));
    if (!skipped.empty()) {
        std::string list;
        for (const std::string& k : skipped) list += (list.empty() ? "" : ", ") + k;
        say("left as the tester set them: " + list);
    }
    return applied;
}

bool anotherInstanceRunning() {
    wchar_t self[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(nullptr, self, static_cast<DWORD>(std::size(self)));
    if (n == 0 || n >= std::size(self)) return false;
    const std::wstring mine(self, n);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof pe;
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &pe); ok && !found; ok = Process32NextW(snap, &pe)) {
        if (pe.th32ProcessID == GetCurrentProcessId() || _wcsicmp(pe.szExeFile, L"Destiny.exe") != 0) continue;
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        if (!p) continue;
        wchar_t path[MAX_PATH * 2];
        DWORD len = static_cast<DWORD>(std::size(path));
        if (QueryFullProcessImageNameW(p, 0, path, &len)) found = _wcsicmp(std::wstring(path, len).c_str(), mine.c_str()) == 0;
        CloseHandle(p);
    }
    CloseHandle(snap);
    return found;
}

// --- the update -------------------------------------------------------------------------------------------------------------
void start(const Config& config) {
    {
        std::lock_guard<std::mutex> g(shared().lock);
        shared().config = config;
        shared().state = State{};
        shared().state.phase = Phase::Checking;
        shared().busy = true;
    }
    std::thread(runCheckWorker).detach();
}

State state() {
    std::lock_guard<std::mutex> g(shared().lock);
    return shared().state;
}

void retry() {
    {
        std::lock_guard<std::mutex> g(shared().lock);
        if (shared().busy || !shared().haveInfo || shared().state.phase != Phase::Failed) return;
        shared().busy = true;
        shared().state.done = shared().state.total = 0;
        shared().state.step = Step::Download;
    }
    std::thread(runUpdateWorker).detach();
}

bool closeAllowed() {
    std::lock_guard<std::mutex> g(shared().lock);
    return !shared().swapping;
}

std::vector<std::pair<std::string, std::string>> clientKnobsForStart(const std::wstring& root, const std::string& launcherEnvText,
                                                                    const std::string& allowText, const LogFn& logFn) {
    try {
        return clientKnobsImpl(root, launcherEnvText, allowText, logFn);
    } catch (...) {
        if (logFn) logFn(L"client knobs: skipped (an error); the start goes on without them");
        return {};
    }
}

}  // namespace d1_update
