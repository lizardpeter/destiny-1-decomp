// Windows: the settings file while another program has it (settings.cpp): waited for, and never written over.
#include "settings.h"

#include <windows.h>

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

namespace d1 {
void log(const char*, ...) {}
}  // namespace d1

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what), ++failures;
}

int main() {
    const char* const kFile = "settings-file-test.cfg";
    const std::string mine = "name = Tester\nfov = 100\n";
    std::ofstream(kFile, std::ios::binary) << mine;
    const HANDLE h = CreateFileA(kFile, GENERIC_READ, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    std::thread let_go([h] { Sleep(60), CloseHandle(h); });
    d1::load_settings(kFile);
    let_go.join();
    std::ifstream f(kFile, std::ios::binary);
    check(std::string(std::istreambuf_iterator<char>(f), {}) == mine, "the player's file is as it was");
    check(d1::settings().name == "Tester" && d1::settings().fov == 100, "and its settings are used");
    f.close(), DeleteFileA(kFile);
    std::printf("settings file: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
