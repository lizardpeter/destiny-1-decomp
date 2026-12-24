// A settings file from before a default changed (settings.cpp): gets today's default where the file has the old one as this
// program wrote it, and keeps everything of the player's.
#include "settings.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

namespace d1 {
void log(const char*, ...) {}
}  // namespace d1

static const char* const kFile = "settings-update-test.cfg";
static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what), ++failures;
}
static std::string load(const std::string& text) {
    std::ofstream(kFile, std::ios::binary) << text;
    d1::load_settings(kFile);
    std::ifstream f(kFile, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

int main() {
    const std::string first =
        "# Simulation ticks per second. 30 is the console's rate; higher rates wait on the game's\n"
        "# systems tuned for 30 ticks a second being fixed (docs/frame-scheduler.md).\n";
    const std::string second =
        "# Simulation ticks per second. 30 is the console's rate. The game's constants for 30 ticks are\n"
        "# scaled to this one, so 60 and 120 keep its speeds and times; they cost more processor time and\n"
        "# have been played less (docs/frame-scheduler.md).\n";
    const std::string rate = "tick_rate = 30                 # [D1_TICK_RATE]\n";
    for (const std::string& comment : {first, second}) {
        const std::string now = load("fov = 100\n\n" + comment + rate + "\nname = Tester\n");
        check(d1::settings().tick_rate == 120 && d1::settings().fov == 100 && d1::settings().name == "Tester", "today's default, the rest kept");
        check(now.rfind("fov = 100\n\n# ", 0) == 0 && now.ends_with("\n\nname = Tester\n"), "the file around it is as it was");
        check(load(now) == now && d1::settings().tick_rate == 120, "and stays so");
        // Windows' line ends
        std::string dos;
        for (const char c : "fov = 100\n" + comment + rate) dos += c == '\n' ? "\r\n" : std::string(1, c);
        const std::string dos_now = load(dos);
        check(d1::settings().tick_rate == 120, "with Windows' line ends");
        for (size_t i = 0; i < dos_now.size(); ++i) check(dos_now[i] != '\n' || (i && dos_now[i - 1] == '\r'), "which are kept");
        // the player's own
        const std::string mine = comment + "tick_rate = 60                 # [D1_TICK_RATE]\n";
        check(load(mine) == mine && d1::settings().tick_rate == 60, "a rate the player set");
    }
    // 30 set in today's file
    std::remove(kFile);
    d1::load_settings(kFile);
    check(d1::settings().tick_rate == 120, "a new file");
    std::ifstream f(kFile, std::ios::binary);
    std::string text(std::istreambuf_iterator<char>(f), {});
    f.close();
    const size_t at = text.find("tick_rate = 120");
    check(at != std::string::npos, "has the setting");
    if (at != std::string::npos) text.replace(at, 15, "tick_rate = 30 ");
    check(load(text) == text && d1::settings().tick_rate == 30, "30, set by the player");
    std::remove(kFile);
    std::printf("settings update: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
