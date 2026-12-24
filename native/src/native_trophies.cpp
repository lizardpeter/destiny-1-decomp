// The player's trophies (native_trophies.h).
#include "native_trophies.h"

#include <chrono>
#include <deque>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
#include <utility>

#include "frontend.h"
#include "port.h"
#include "notice_card.h"
#include "runtime.h"
#include "settings.h"
#include "trophy_pack.h"
#include "trophy_store.h"

namespace d1 {
namespace {
std::filesystem::path path_of(const std::string& utf8) { return reinterpret_cast<const char8_t*>(utf8.c_str()); }

struct Trophies {
    std::mutex lock;
    TrophyStore store;
    std::deque<int> to_show;
    bool showing = false;  // a thread is making pictures
    Trophies() {
        const std::string file = rt().data_root + "/trophies/" + (settings().account.empty() ? settings().name : settings().account) + ".txt";
        if (store.load(path_of(file))) log("trophies: %d of %d earned (%s)", store.count(), kTrophyCount, file.c_str());
        else log("trophies: %s can't be read; it is left as it is, and new trophies aren't saved", file.c_str());
    }
};
Trophies& trophies() {
    static Trophies& t = *new Trophies;
    return t;
}

void post(const std::optional<Picture>& icon, const std::string& small, const std::string& large, uint32_t edge) {
    uint32_t w = 0, h = 0;
    frontend::drawable_size(w, h);
    ng::notices().post(notice_card(icon, small, large, edge, std::clamp(ng::notice_scale(w, h), 0.5, 4.0)));
}
void show() {
    std::ifstream f(path_of(rt().app0 + "/sce_sys/trophy/trophy00.trp"), std::ios::binary);
    const std::vector<uint8_t> pack{std::istreambuf_iterator<char>(f), {}};
    Trophies& t = trophies();
    for (;;) {
        std::unique_lock l(t.lock);
        if (t.to_show.empty()) {
            t.showing = false;
            return;
        }
        if (t.to_show.size() > 4) {  // (an account that earned many before)
            const std::string n = std::to_string(t.to_show.size());
            t.to_show.clear();
            l.unlock();
            post(trophy_icon(pack, kPlatinum), "Trophies earned", n + " trophies", 0x3a7bd5);
            continue;
        }
        const int id = t.to_show.front();
        t.to_show.pop_front();
        l.unlock();
        const Trophy& trophy = kTrophies[id];
        const uint32_t edge = trophy.grade == 'p' ? 0x7fa8e8 : trophy.grade == 'g' ? 0xe0b040 : trophy.grade == 's' ? 0xb8c0c8 : 0xb87333;
        const char* const grade = trophy.grade == 'p' ? "Platinum" : trophy.grade == 'g' ? "Gold" : trophy.grade == 's' ? "Silver" : "Bronze";
        post(trophy_icon(pack, id), std::string(grade) + " trophy earned", trophy.name, edge);
    }
}
}  // namespace

void native_trophies_earned(uint32_t (&earned)[4]) {
    Trophies& t = trophies();
    std::lock_guard l(t.lock);
    for (int i = 0; i < 128; ++i)
        if (i % 32 == 0) earned[i / 32] = t.store.earned(i);
        else earned[i / 32] |= uint32_t(t.store.earned(i)) << i % 32;
}

bool native_trophy_unlock(int32_t trophy, int32_t& platinum) {
    platinum = -1;
    Trophies& t = trophies();
    std::lock_guard l(t.lock);
    bool all = false;
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    switch (t.store.earn(trophy, now, all)) {
    case TrophyStore::Result::kNone: return log("trophies: there is no trophy %d", trophy), false;
    case TrophyStore::Result::kHad: return true;
    case TrophyStore::Result::kNew: break;
    }
    const bool saved = t.store.save();
    log("trophies: earned %d, %s%s%s", trophy, kTrophies[trophy].name, all ? ", and with it the platinum" : "", saved ? "" : " (NOT SAVED)");
    t.to_show.push_back(trophy);
    if (all) platinum = kPlatinum, t.to_show.push_back(kPlatinum);
    if (!std::exchange(t.showing, true)) std::thread(show).detach();
    return true;
}
}  // namespace d1
