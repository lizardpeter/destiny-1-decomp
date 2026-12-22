// os::text_box on Windows: another thread types into the window as a player does (key messages), accepts, cancels, or
// asks for it to be closed. With an argument ("show", "message"): opens the window and prints what came back.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <thread>

#include "../src/os.h"

namespace d1 {
void log(const char*, ...) {}
}  // namespace d1
using namespace d1::os;

static int g_failed;
#define CHECK(x) ((x) ? (void)0 : (void)(++g_failed, std::printf("line %d: %s\n", __LINE__, #x)))

static HWND find() {
    for (int i = 0; i < 500; ++i, Sleep(10))
        if (HWND w = FindWindowW(L"#32770", L"Destiny"); w && IsWindowVisible(w)) return w;
    return nullptr;
}
static std::wstring item(HWND w, int id) {
    wchar_t t[512] = {};
    GetDlgItemTextW(w, id, t, 512);
    return t;
}
struct Result {
    bool accepted;
    std::u16string text;
};
template <class Player>
static Result ask(const TextBox& box, Player player) {
    std::atomic<bool> close{false};
    Result r{};
    std::thread t([&] {
        const HWND w = find();
        CHECK(w != nullptr);
        if (w) player(w, GetDlgItem(w, 100), close);
    });
    r.accepted = text_box(box, r.text, close);
    t.join();
    CHECK(FindWindowW(L"#32770", L"Destiny") == nullptr);
    return r;
}
static void type(HWND field, const wchar_t* s) {
    for (; *s; ++s) SendMessageW(field, WM_CHAR, *s, 0);
}

int main(int argc, char** argv) {
    if (argc > 1) {
        if (!std::strcmp(argv[1], "message")) return message_box("Problem reading game content. Please close and restart Destiny to try again.", true), 0;
        const std::atomic<bool> close{false};
        std::u16string text;
        const bool ok = text_box({u"Enter your message", u"What other players will see", 40, argc > 2}, text, close);
        std::printf("accepted %d:", ok);
        for (char16_t c : text) std::printf(" %04x", c);
        std::printf("\n");
        return 0;
    }
    const auto ok = [](HWND w) { PostMessageW(w, WM_COMMAND, IDOK, 0); };
    Result r = ask({u"Title \u00e9 & more", u"A hint", 20, false}, [&](HWND w, HWND field, std::atomic<bool>&) {
        CHECK(item(w, 102) == L"Title \u00e9 & more" && item(w, 101) == L"A hint" && item(w, 100).empty());
        CHECK(!(GetWindowLongW(field, GWL_STYLE) & ES_PASSWORD));
        CHECK(GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_TOPMOST);
        type(field, L"caf\u00e9 \u65e5\u672c");
        ok(w);
    });
    CHECK(r.accepted && r.text == u"caf\u00e9 \u65e5\u672c");
    r = ask({u"", u"", 5, true}, [&](HWND w, HWND field, std::atomic<bool>&) {
        CHECK(GetWindowLongW(field, GWL_STYLE) & ES_PASSWORD);
        type(field, L"1234567");  // more than it takes
        ok(w);
    });
    CHECK(r.accepted && r.text == u"12345");
    r = ask({u"t", u"h", 5, false}, [&](HWND w, HWND, std::atomic<bool>&) { ok(w); });
    CHECK(r.accepted && r.text.empty());
    r = ask({u"t", u"h", 5, false}, [&](HWND w, HWND field, std::atomic<bool>&) { type(field, L"abc"), PostMessageW(w, WM_COMMAND, IDCANCEL, 0); });
    CHECK(!r.accepted && r.text.empty());
    r = ask({u"t", u"h", 5, false}, [&](HWND w, HWND, std::atomic<bool>&) { PostMessageW(w, WM_CLOSE, 0, 0); });
    CHECK(!r.accepted);
    r = ask({u"t", u"h", 5, false}, [&](HWND, HWND field, std::atomic<bool>& close) { type(field, L"abc"), close = true; });
    CHECK(!r.accepted && r.text.empty());
    r = ask({u"t", u"h", 255, false}, [&](HWND w, HWND field, std::atomic<bool>&) { type(field, std::wstring(300, L'x').c_str()), ok(w); });
    CHECK(r.accepted && r.text == std::u16string(255, u'x'));
    std::printf(g_failed ? "%d failed\n" : "text box: all passed\n", g_failed);
    return g_failed != 0;
}
