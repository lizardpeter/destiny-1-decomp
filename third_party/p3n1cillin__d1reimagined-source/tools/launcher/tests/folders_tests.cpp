// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright 2026 Project Tiger contributors
//
// Which per-user folder is used, and the one-time move from its old name: a player's files are never lost.
#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>

#include "d1l/folders.h"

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

std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}
void put(const fs::path& p, const std::string& t) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary | std::ios::trunc) << t;
}
bool isLink(const fs::path& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
}
bool noLink(const std::wstring&, const std::wstring&) { return false; }
}  // namespace

int main() {
    using namespace d1l;
    const fs::path dir = fs::temp_directory_path() / L"d1launcher test folders Jos\u00e9";
    std::error_code ec;
    fs::remove_all(dir, ec);  // a junction is removed itself, never followed
    int n = 0;
    const auto base = [&] { const fs::path b = dir / std::to_wstring(n++); fs::create_directories(b); return b; };
    const auto key = [](const fs::path& folder) { return folder / "sub" / "tester-key.txt"; };

    {  // a fresh player: the new name, with the old one linked to it so an older launcher finds the same data
        const fs::path b = base(), now = b / "ProjectTiger", old = b / "d1reimagined";
        EXPECT(userFolder(b.wstring()) == now.wstring());
        EXPECT(moveOldFolder(b.wstring()) == FolderMove::Linked && !isLink(now) && isLink(old));
        put(key(now), "fresh");
        EXPECT(slurp(key(old)) == "fresh" && moveOldFolder(b.wstring()) == FolderMove::Nothing);
        EXPECT(userFolder(L"").empty() && moveOldFolder(L"") == FolderMove::Nothing);
    }
    {  // only the old folder (under either spelling): moved, a hidden junction left, old saved paths still open the file; twice is the same
        const fs::path b = base(), old = b / "D1Reimagined", now = b / "ProjectTiger";
        put(key(old), "k1");
        EXPECT(userFolder(b.wstring()) == (b / "d1reimagined").wstring());
        EXPECT(moveOldFolder(b.wstring()) == FolderMove::Moved);
        EXPECT(userFolder(b.wstring()) == now.wstring() && !isLink(now) && slurp(key(now)) == "k1");
        EXPECT(isLink(old) && (GetFileAttributesW(old.c_str()) & FILE_ATTRIBUTE_HIDDEN) && slurp(key(old)) == "k1");
        put(key(old), "k2");  // an older launcher writes through the old name: the same file
        EXPECT(slurp(key(now)) == "k2");
        EXPECT(moveOldFolder(b.wstring()) == FolderMove::Nothing && isLink(old) && slurp(key(now)) == "k2");
    }
    {  // a file held open: nothing moves and nothing is lost; the next start moves it
        const fs::path b = base(), old = b / "d1reimagined";
        put(key(old), "held");
        const HANDLE h = CreateFileW(key(old).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        EXPECT(h != INVALID_HANDLE_VALUE);
        EXPECT(moveOldFolder(b.wstring(), 300) == FolderMove::KeptOld);
        EXPECT(userFolder(b.wstring()) == old.wstring() && !isLink(old) && !fs::exists(b / "ProjectTiger") && slurp(key(old)) == "held");
        CloseHandle(h);
        EXPECT(moveOldFolder(b.wstring(), 300) == FolderMove::Moved && slurp(key(b / "ProjectTiger")) == "held");
    }
    {  // no link can be made: back to the old name
        const fs::path b = base(), old = b / "d1reimagined";
        put(key(old), "back");
        EXPECT(moveOldFolder(b.wstring(), 300, noLink) == FolderMove::KeptOld);
        EXPECT(!isLink(old) && !fs::exists(b / "ProjectTiger") && slurp(key(old)) == "back");
        EXPECT(!makeJunction((b / "j").wstring(), L"\\\\server\\share\\x") && !fs::exists(b / "j"));  // a share: no junction
    }
    {  // stopped between the rename and the link: the next start makes the link
        const fs::path b = base(), now = b / "ProjectTiger", old = b / "d1reimagined";
        put(key(now), "cut");
        EXPECT(moveOldFolder(b.wstring(), 300, noLink) == FolderMove::Nothing && !fs::exists(old));
        EXPECT(moveOldFolder(b.wstring()) == FolderMove::Linked && isLink(old) && slurp(key(old)) == "cut");
    }
    {  // the new name is a file, or a junction that leads nowhere: the old folder stays in use
        for (const bool dangling : {false, true}) {
            const fs::path b = base(), old = b / "d1reimagined", now = b / "ProjectTiger", gone = dir / "gone";
            put(key(old), "keep");
            if (dangling) {
                fs::create_directories(gone);
                EXPECT(makeJunction(now.wstring(), gone.wstring()));
                fs::remove(gone);
            } else {
                put(now, "a file");
            }
            EXPECT(userFolder(b.wstring()) == old.wstring());
            EXPECT(moveOldFolder(b.wstring()) == FolderMove::NewUnusable && !isLink(old) && slurp(key(old)) == "keep");
        }
    }
    {  // the new folder was deleted and our junction is left: the new name again, made again behind it
        const fs::path b = base(), old = b / "d1reimagined", now = b / "ProjectTiger";
        EXPECT(moveOldFolder(b.wstring()) == FolderMove::Linked);
        fs::remove(now);
        EXPECT(userFolder(b.wstring()) == now.wstring() && moveOldFolder(b.wstring()) == FolderMove::Nothing);
        EXPECT(fs::is_directory(now) && isLink(old));
    }
    {  // a player's own junction whose drive is away today: nothing is made beside it, and it is used again when the drive is back
        const fs::path b = base(), old = b / "d1reimagined", drive = dir / "drive";
        put(key(drive), "far");
        EXPECT(makeJunction(old.wstring(), drive.wstring()));
        fs::rename(drive, dir / "away");
        EXPECT(userFolder(b.wstring()) == old.wstring() && moveOldFolder(b.wstring()) == FolderMove::Nothing);
        EXPECT(!fs::exists(b / "ProjectTiger") && isLink(old));
        fs::rename(dir / "away", drive);
        EXPECT(slurp(key(userFolder(b.wstring()))) == "far");
    }
    {  // stopped while the junction was being made: the empty leftover under the other name is no obstacle
        const fs::path b = base(), now = b / "ProjectTiger", old = b / "d1reimagined";
        put(key(now), "half");
        fs::create_directories(b / "d1reimagined.new");
        EXPECT(moveOldFolder(b.wstring()) == FolderMove::Linked && isLink(old) && !fs::exists(b / "d1reimagined.new"));
    }
    // The table every resolver is held to (tests/folder_states.txt).
    std::ifstream table(fs::path(__FILE__).parent_path() / "../../../tests/folder_states.txt");
    int rows = 0;
    for (std::string line; std::getline(table, line);) {
        std::istringstream in(line);
        std::string was, is, used;
        if (line[0] == '#' || !(in >> was >> is >> used)) continue;
        ++rows;
        const fs::path b = base(), old = b / "d1reimagined", now = b / "ProjectTiger";
        const auto make = [&](const fs::path& at, const std::string& state) {
            const fs::path target = state == "ours" ? now : fs::path(at.wstring() + L"-target");
            if (state == "folder") fs::create_directories(at);
            if (state == "file") put(at, "a file");
            if (state == "live" || state == "dead" || state == "ours") {
                fs::create_directories(target);
                EXPECT(makeJunction(at.wstring(), target.wstring()));
                if (state != "live") fs::remove(target);
            }
        };
        make(old, was);
        make(now, is);
        expect(userFolder(b.wstring()) == (used == "new" ? now : old).wstring(), line.c_str(), __LINE__);
    }
    EXPECT(rows == 30);
    {  // both real: the new one is used, the old one is left as it is
        const fs::path b = base(), old = b / "d1reimagined", now = b / "ProjectTiger";
        put(key(old), "old");
        put(key(now), "new");
        EXPECT(moveOldFolder(b.wstring()) == FolderMove::BothExist && userFolder(b.wstring()) == now.wstring());
        EXPECT(!isLink(old) && slurp(key(old)) == "old" && slurp(key(now)) == "new");
    }
    {  // the old folder is itself a junction (a player moved their data elsewhere): used as it is
        const fs::path b = base(), elsewhere = dir / "elsewhere", old = b / "d1reimagined";
        put(key(elsewhere), "far");
        EXPECT(makeJunction(old.wstring(), elsewhere.wstring()));
        EXPECT(moveOldFolder(b.wstring()) == FolderMove::Nothing && userFolder(b.wstring()) == old.wstring());
        EXPECT(isLink(old) && !fs::exists(b / "ProjectTiger") && slurp(key(old)) == "far");
    }

    fs::remove_all(dir, ec);
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("folders_tests: all passed");
    return 0;
}
