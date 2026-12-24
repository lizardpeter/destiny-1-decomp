// The PC as the engine's system software (native_system.h).
#include "native_system.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "port.h"
#include "os.h"
#include "pc_language.h"
#include "runtime.h"
#include "settings.h"

namespace d1 {

// ------------------------------------------------------------------ language and name
uint32_t native_language() {
    static const uint32_t language = [] {
        namespace fs = std::filesystem;
        const std::string folder = rt().app0 + "/packages";
        uint32_t installed = 0;
        std::error_code e;
        for (fs::directory_iterator it(fs::path(reinterpret_cast<const char8_t*>(folder.c_str())), e), end; !e && it != end; it.increment(e)) {
            const std::u8string name = it->path().filename().u8string();
            const int l = pc_language::of_package({reinterpret_cast<const char*>(name.data()), name.size()});
            if (l >= 0) installed |= 1u << l;
        }
        const std::string system = os::user_language();
        const int chosen = pc_language::choose(settings().language, system, installed);
        std::string has;
        for (int i = 0; i < pc_language::kCount; ++i)
            if (installed >> i & 1) has += (has.empty() ? "" : ", ") + std::string(pc_language::kNames[i]);
        log("language: %s (setting %s, the PC's %s, installed: %s)", std::string(pc_language::kNames[chosen]).c_str(),
            settings().language.c_str(), system.empty() ? "unknown" : system.c_str(), has.empty() ? "none found" : has.c_str());
        return uint32_t(chosen);
    }();
    return language;
}

const char* native_player_name() { return settings().name.c_str(); }

void native_app_tick() { hooks_system_tick(); }

// ------------------------------------------------------------------ sessions to join
static std::mutex g_invitation_lock;
static std::vector<uint8_t> g_invitation;  // (the last one counts: a player joins one session)
void native_post_invitation(const void* invitation, size_t size) {
    std::lock_guard l(g_invitation_lock);
    const auto* p = static_cast<const uint8_t*>(invitation);
    g_invitation.assign(p, p + size);
}
bool native_take_invitation(void* invitation, size_t size) {
    std::lock_guard l(g_invitation_lock);
    if (g_invitation.size() != size) return false;
    std::memcpy(invitation, g_invitation.data(), size);
    g_invitation.clear();
    return true;
}

// ------------------------------------------------------------------ text boxes
// One window's; its thread keeps it until the window is gone, also after the engine has let go of it.
struct TextWindow {
    std::atomic<bool> close{false}, ended{false};
    bool accepted = false;
    std::u16string text;
};
static std::mutex g_text_lock;
static std::shared_ptr<TextWindow> g_text_window;
void native_text_entry_open(const std::u16string& title, const std::u16string& hint, uint32_t max, bool password) {
    std::lock_guard l(g_text_lock);
    if (g_text_window) g_text_window->close = true;
    g_text_window = std::make_shared<TextWindow>();
    log("text box: open (%u characters at most%s)", max, password ? ", a password" : "");
    std::thread([w = g_text_window, box = os::TextBox{title, hint, max, password}] {
        w->accepted = os::text_box(box, w->text, w->close);
        w->ended = true;
    }).detach();
}
NativeTextEntry native_text_entry_poll(std::u16string& text) {
    std::lock_guard l(g_text_lock);
    if (!g_text_window) return NativeTextEntry::kClosed;
    if (!g_text_window->ended && !g_text_window->close) return NativeTextEntry::kOpen;
    const auto w = std::exchange(g_text_window, nullptr);
    if (w->close || !w->accepted) return log("text box: closed"), NativeTextEntry::kClosed;
    log("text box: %zu characters", w->text.size());  // (not the text: it may be a password)
    text = std::move(w->text);
    return NativeTextEntry::kAccepted;
}
void native_text_entry_close() {
    std::lock_guard l(g_text_lock);
    if (g_text_window) g_text_window->close = true;
}

// ------------------------------------------------------------------ messages
// The windows' state outlives the program's end: a window may still be open then.
struct Messages {
    std::mutex lock;
    std::mutex one;  // held by the open window
    int open = 0;
    bool stop = false;  // the game's own stop had a message
};
static Messages& messages() {
    static Messages& m = *new Messages;
    return m;
}
static void show(const std::string& text, bool error) {
    log("message: %s", text.c_str());
    Messages& m = messages();
    {
        std::lock_guard l(m.lock);
        ++m.open;
    }
    std::thread([&m, text, error] {
        {
            std::lock_guard l(m.one);
            os::message_box(text, error);
        }
        std::lock_guard l(m.lock);
        --m.open;
    }).detach();
}
void native_message_show(const std::string& text) { show(text, false); }
bool native_message_open() {
    std::lock_guard l(messages().lock);
    return messages().open != 0;
}
void native_stop_message_show(const char* text) {
    {
        std::lock_guard l(messages().lock);
        messages().stop = true;
    }
    show(std::string(text) + "\n\nDetails are in d1-native.log.", true);
}
void dump_all_threads();  // runtime.cpp
void native_stop(const char* reason) {
    log("the game stopped itself (RELEASE_VHALT): %.1023s", *reason ? reason : "no reason given");
    dump_all_threads();
    std::fflush(nullptr);
    bool told;
    {
        std::lock_guard l(messages().lock);
        told = messages().stop;
    }
    if (!told)
        os::message_box("The game found a problem it can't continue from, and stopped:\n\n" + std::string(reason, strnlen(reason, 1023)) +
                            "\n\nDetails are in d1-native.log.", true);
    std::abort();
}

}  // namespace d1
