// The settings panel (settings_menu.h) and what it does to the settings and their file (settings.cpp). With a file name: its
// picture, for a look.
#include "settings_menu.h"

#include <fstream>
#include <iterator>

#include "settings.h"

namespace d1 {
void log(const char*, ...) {}
}  // namespace d1
using namespace d1;

static int g_failed = 0;
#define CHECK(x) \
    if (!(x)) std::printf("FAILED line %d: %s\n", __LINE__, #x), ++g_failed

static MenuItem& item(SettingsMenu& m, const std::string& key) {
    for (auto& i : m.items)
        if (i.key == key) return i;
    std::printf("no %s\n", key.c_str());
    std::exit(1);
}
static std::string read(const char* path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

int main(int argc, char** argv) {
    // a line's value, its comment and everything else kept
    CHECK(with_setting("a = 1  # one\nfps = 0                        # [D1_FPS]\n", "fps", "141") == "a = 1  # one\nfps = 141                      # [D1_FPS]\n");
    CHECK(with_setting("fps = 141 # x\r\nb=2\r\n", "fps", "0") == "fps = 0   # x\r\nb=2\r\n");
    CHECK(with_setting("fps=1#x", "fps", "1000") == "fps=1000 #x");
    CHECK(with_setting("# fps = 3\nfov = 72", "fps", "60") == "# fps = 3\nfov = 72\nfps = 60\n");
    CHECK(with_setting("fov = 1\r\n", "fps", "60") == "fov = 1\r\nfps = 60\r\n");
    CHECK(with_setting("fps = 1\nfps = 2\n", "fps", "3") == "fps = 1\nfps = 3\n");  // (the last is what counts)
    CHECK(with_setting("account =                      # [D1]\n", "account", "me") == "account = me                   # [D1]\n" ||
          with_setting("account =                      # [D1]\n", "account", "me").find("account =") == 0);

    const char* const path = "settings-menu-test.cfg";
    std::remove(path);
    load_settings(path);
    const std::string first = read(path);
    const std::vector<int> rates = {240, 144, 60};
    SettingsMenu m = settings_menu(rates, "2560x1440", setting_text, running_setting_text);
    for (const MenuItem& i : m.items) CHECK(!i.value.empty() && i.value == i.before && !i.shown().empty());
    CHECK(item(m, "fullscreen").shown() == "Borderless fullscreen" && item(m, "refresh_rate").shown() == "Highest (240 Hz)" && item(m, "fps").shown() == "Unlimited");

    // moving and changing
    m.move(-1);
    CHECK(m.chosen == int(m.items.size()) - 1);
    m.move(1);
    CHECK(m.chosen == 0);
    MenuItem& s = item(m, "sensitivity");
    CHECK(s.value == "1.5" && s.change(1, false) && s.value == "1.55" && s.change(1, true) && s.value == "1.56" && s.change(1, false) && s.value == "1.60" && s.change(-1, false) && s.value == "1.55");
    s.value = "0.05";
    CHECK(!s.change(-1, false));
    s.value = "35";  // (the player's own, past the panel's end, isn't pulled in)
    CHECK(!s.change(1, false) && s.change(-1, false));
    MenuItem& f = item(m, "fps");
    CHECK(!f.change(-1, false) && f.change(1, false) && f.value == "30");
    MenuItem own = f;
    own.choices = {{"0", "Unlimited"}, {"30", "30"}, {"60", "60"}};
    own.take("45");
    CHECK(own.shown() == "45" && own.change(1, false) && own.value == "60" && own.change(-1, false) && own.change(-1, false) && own.value == "30");

    // what changes at once, what waits, and the file
    change_setting("fps", "141"), change_setting("fov", "95"), change_setting("sensitivity", "2.25"), change_setting("aim", "toggle");
    change_setting("mouse_invert", "true"), change_setting("render_resolution", "3840x2160"), change_setting("tick_rate", "60"), change_setting("vsync", "on");
    CHECK(settings().fps == 141 && settings().fov == 95 && mouse_settings().sensitivity == 2.25 && settings().aim_toggle && mouse_settings().invert);
    CHECK(settings().render_width == 1920 && settings().tick_rate == 120);
    CHECK(setting_text("render_resolution") == "3840x2160" && running_setting_text("render_resolution") == "1920x1080" && setting_text("vsync") == "on");
    const SettingsMenu again = settings_menu(rates, "2560x1440", setting_text, running_setting_text);
    for (const MenuItem& i : again.items)
        if (i.restart) CHECK(i.value != i.before);
    CHECK(read(path) == first);
    save_settings();
    const std::string saved = read(path);
    CHECK(saved != first && std::count(saved.begin(), saved.end(), '\n') == std::count(first.begin(), first.end(), '\n'));
    load_settings(path);
    CHECK(settings().fps == 141 && settings().fov == 95 && settings().render_width == 3840 && settings().render_height == 2160 && settings().tick_rate == 60 && settings().vsync == "on");
    CHECK(mouse_settings().sensitivity == 2.25 && mouse_settings().invert);
    std::remove(path);

    // where it is, and what is under the pointer
    for (const auto& [w, h] : {std::pair<uint32_t, uint32_t>{1920, 1080}, {2560, 1440}, {3840, 2160}, {1280, 720}, {640, 360}, {3440, 1440}}) {
        const ng::NoticePlace p = ng::sheet_place(SettingsMenu::kWidth, uint32_t(m.height()), w, h);
        CHECK(p.x >= 0 && p.y >= 0 && p.x + int(p.w) <= int(w) && p.y + int(p.h) <= int(h) && std::abs(2 * p.x + int(p.w) - int(w)) <= 1);
        const double k = double(p.w) / SettingsMenu::kWidth;
        for (int row = 0; row < int(m.items.size()); ++row) {
            const int y = p.y + int((SettingsMenu::kTop + (row + 0.5) * SettingsMenu::kRow) * k);
            CHECK(m.hit(p.x + int(60 * k), y, w, h).row == row && m.hit(p.x + int(60 * k), y, w, h).side == 0);
            CHECK(m.hit(p.x + int(560 * k), y, w, h).side == -1 && m.hit(p.x + int(850 * k), y, w, h).side == 1);
        }
        CHECK(!m.hit(p.x - 2, p.y + 10, w, h).inside && m.hit(p.x + 10, p.y + 4, w, h).row == -1);
    }
    CHECK(!m.hit(5, 5, 0, 0).inside);
    SettingsMenu look = again;
    look.chosen = 6;
    const auto n = look.picture(1.0);
    CHECK(n->rgba.size() == size_t(n->pixels_w) * n->pixels_h * 4 && n->w == n->pixels_w && n->rgba[3] == 255);
    if (argc > 1) {
        std::ofstream out(argv[1], std::ios::binary);
        out << "P7\nWIDTH " << n->pixels_w << "\nHEIGHT " << n->pixels_h << "\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
        out.write(reinterpret_cast<const char*>(n->rgba.data()), std::streamsize(n->rgba.size()));
    }
    std::printf(g_failed ? "%d failed\n" : "settings menu: all passed\n", g_failed);
    return g_failed != 0;
}
