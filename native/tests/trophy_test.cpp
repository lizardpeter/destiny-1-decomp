// The trophies' file (trophy_store.h), the pack's icons (trophy_pack.h, picture.h), notices' times and places
// (display_notice.h) and, given a pack and a folder, the pictures: every icon and a notice, for a look.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

#include "../src/notice_card.h"
#include "../src/trophy_pack.h"
#include "../src/trophy_store.h"

namespace d1 {
void log(const char*, ...) {}
}  // namespace d1
using namespace d1;
static int g_failed;
#define CHECK(x) ((x) ? (void)0 : (void)(++g_failed, std::printf("line %d: %s\n", __LINE__, #x)))

static void store() {
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "d1-trophy-test", file = folder / "a.txt";
    fs::remove_all(folder);
    using R = TrophyStore::Result;
    bool all = false;
    {
        TrophyStore s;
        CHECK(s.load(file) && s.count() == 0);
        CHECK(s.earn(5, 100, all) == R::kNew && !all && s.earn(5, 200, all) == R::kHad);
        CHECK(s.earn(-1, 1, all) == R::kNone && s.earn(61, 1, all) == R::kNone && s.earn(60, 300, all) == R::kNew && !all);
        CHECK(s.save());
    }
    {
        std::ifstream f(file);
        const std::string text{std::istreambuf_iterator<char>(f), {}};
        CHECK(text == "5 100 Use of Weapons\n60 300 Splicer God\n");
        CHECK(!fs::exists(folder / "a.txt.new"));
    }
    TrophyStore s;
    CHECK(s.load(file) && s.count() == 2 && s.earned(5) && s.earned(60) && !s.earned(6) && !s.earned(-1) && !s.earned(61));
    for (int i = 41; i >= 1; --i) {
        if (i == 5) continue;
        CHECK(s.earn(i, 400, all) == R::kNew && all == (i == 1));  // the last of the 41
    }
    CHECK(s.earned(kPlatinum) && s.count() == 43);
    CHECK(s.earn(42, 500, all) == R::kNew && !all);  // only once
    CHECK(s.save() && s.load(file) && s.count() == 44);
    std::ofstream(file, std::ios::binary) << "junk\n99 5 x\n61 5 one too many\n-3 5\n7 0 zero time\n8\n" << std::string(1000, 'z') << "\n9 77 Bane of the Kell";
    CHECK(s.load(file) && s.count() == 2 && s.earned(7) && s.earned(9) && s.save());
    for (int i = 1; i <= 41; ++i) s.earn(i, 1, all), CHECK(all == (i == 41));  // (the other way round)
    // a file that can't be read is never written over
    fs::remove(file);
    fs::create_directory(file);
    CHECK(!s.load(file) && s.earn(3, 1, all) == R::kNew && !s.save() && fs::is_directory(file) && !fs::exists(folder / "a.txt.new"));
    fs::remove_all(folder);
}

static void notices() {
    using namespace d1::ng;
    using std::chrono::milliseconds;
    Notices n;
    Notices::Clock::time_point t{};
    CHECK(!n.now(t).notice);
    const auto a = std::make_shared<Notice>(), b = std::make_shared<Notice>();
    n.post(a), n.post(b);
    t += milliseconds(9000);
    CHECK(n.now(t).notice == a && n.now(t).part == 0);  // its time begins when it is first shown
    CHECK(n.now(t + milliseconds(125)).part == 0.5f && n.now(t + milliseconds(250)).part == 1 && n.now(t + milliseconds(5000)).part == 1);
    CHECK(n.now(t + milliseconds(5375)).part > 0.49f && n.now(t + milliseconds(5375)).part < 0.51f);
    t += milliseconds(5500);
    CHECK(n.now(t).notice == b && n.now(t).part == 0 && n.now(t + milliseconds(1000)).part == 1);
    CHECK(!n.now(t + milliseconds(60000)).notice && !n.now(t + milliseconds(60001)).notice);
    for (const auto [w, h] : {std::pair{1920u, 1080u}, {3840u, 2160u}, {1280u, 720u}, {640u, 480u}, {500u, 2000u}, {3440u, 1440u}, {1u, 1u}}) {
        const NoticePlace all = notice_place(400, 104, 1, w, h);
        CHECK(all.w == 0 || (all.x > 0 && all.x + int32_t(all.w) < int32_t(w) && all.w == all.full && all.y + all.h <= h));
        CHECK(notice_place(400, 104, 0, w, h).w == 0);
        for (float p = 0; p <= 1; p += 0.01f) {
            const NoticePlace q = notice_place(400, 104, p, w, h);
            CHECK(q.w == 0 || (q.w <= q.full && q.x >= 0 && q.x + int32_t(q.w) <= int32_t(w)));
        }
    }
    CHECK(notice_place(400, 104, 1, 3840, 2160).w == 800);
}

static void save(const std::string& file, uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba) {
    std::ofstream f(file, std::ios::binary);
    f << "P7\nWIDTH " << w << "\nHEIGHT " << h << "\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
    f.write(reinterpret_cast<const char*>(rgba.data()), std::streamsize(rgba.size()));
}

int main(int argc, char** argv) {
    store(), notices();
    CHECK(!trophy_icon({}, 0) && !trophy_icon(std::vector<uint8_t>(200, 0xff), 0) && !png::read(nullptr, 0));
    if (argc > 2) {
        std::ifstream f(argv[1], std::ios::binary);
        std::vector<uint8_t> pack{std::istreambuf_iterator<char>(f), {}};
        for (int i = 0; i < kTrophyCount; ++i) {
            const auto icon = trophy_icon(pack, i);
            CHECK(icon.has_value());
            if (icon) save(std::string(argv[2]) + "/" + std::to_string(i) + ".pam", icon->w, icon->h, icon->rgba);
        }
        CHECK(!trophy_icon(pack, 61));
        for (double s : {1.0, 2.0}) {
            const auto n = notice_card(trophy_icon(pack, 27), "Gold trophy earned", "Epic Raider", 0xe0b040, s);
            CHECK(n->rgba.size() == size_t(n->pixels_w) * n->pixels_h * 4);
            save(std::string(argv[2]) + "/card" + std::to_string(int(s)) + ".pam", n->pixels_w, n->pixels_h, n->rgba);
        }
        // damaged packs and icons: no picture or a wrong one, never a fault
        uint32_t seed = 1;
        for (int i = 0; i < 3000; ++i) {
            std::vector<uint8_t> bad(pack.begin(), pack.begin() + 700000);
            for (int k = 0; k < 6; ++k) {
                seed = seed * 1103515245 + 12345;
                bad[(seed >> 8) % (i % 2 ? 6000 : 700000)] = uint8_t(seed >> 3);
            }
            if (i % 5 == 0) bad.resize(376336 + (seed >> 9) % 90000);
            (void)trophy_icon(bad, i % 3);
        }
    }
    std::printf(g_failed ? "%d failed\n" : "trophies: all passed\n", g_failed);
    return g_failed != 0;
}
