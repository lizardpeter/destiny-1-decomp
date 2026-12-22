// The console's message window (include/engine/platform/system_dialog.h). Verified by
// tests/replay/verify_system_dialog.py. The names are made up (records/names.tsv).
#include "engine/platform/system_dialog.h"

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
D1_GAME_ABI int32_t dialog_status() { return call<D1_GAME_ABI int32_t()>(0x012aba00)(); }  // sceMsgDialogUpdateStatus
void dialog_end() { call<D1_GAME_ABI int32_t()>(0x012aba10)(); }                           // sceMsgDialogTerminate
void dialog_begin() { call<D1_GAME_ABI int32_t()>(0x012aba20)(); }                         // sceMsgDialogInitialize
int32_t dialog_open(MessageDialog& d) {                                                    // sceMsgDialogOpen
    d.base_size = 0x30;
    d.base_check = uint32_t(reinterpret_cast<uintptr_t>(&d)) + 0xc0d1a109u;
    d.size = sizeof d;
    return call<D1_GAME_ABI int32_t(const MessageDialog*)>(0x012aba30)(&d);
}
}  // namespace

D1_GAME_ABI void message_screen_tick(MessageScreen* screen) {
    message_screen_step(screen, [] {
        if (dialog_status() != kDialogFinished) return false;
        dialog_end();
        return true;
    });
}
D1_FAITHFUL(0079eec0, message_screen_tick);

D1_GAME_ABI void message_screen_show(MessageScreen* screen) {
    MessageDialog d{};
    d.system = screen->messages[--screen->count];
    uint64_t player;
    call<D1_GAME_ABI uint8_t(uint64_t*)>(0x00244ee0)(&player);
    d.mode = kDialogSystem;
    d.user = call<D1_GAME_ABI int32_t(uint64_t*)>(0x00245ef0)(&player);
    dialog_begin();
    if (dialog_open(d) == 0) {
        screen->state = 2;
    } else {
        dialog_end();
        screen->state = 1;
        screen->count = 0;
    }
}
D1_FAITHFUL(0079ef50, message_screen_show);

D1_GAME_ABI void stop_message_show(const char* text, uint8_t closable) {
    if (dialog_status() != 0) dialog_end();
    dialog_begin();
    MessageText t{};
    t.buttons = closable ? 0 : 2;
    t.text = text;
    MessageDialog d{};
    d.mode = kDialogText;
    d.text = &t;
    dialog_open(d);
}
D1_FAITHFUL(00b40660, stop_message_show);

D1_GAME_ABI uint8_t stop_message_closed() { return dialog_status() == kDialogFinished; }
D1_FAITHFUL(00b40770, stop_message_closed);

D1_GAME_ABI void stop_end() {
    call<D1_GAME_ABI void()>(0x000be970)();  // no exception handler any more
    __builtin_trap();
}
D1_FAITHFUL(00b40790, stop_end);

D1_GAME_ABI void crash_progress(CrashProgress* p, int32_t percent, const char* what) {
    const char* const phase = crash_phase(p);
    switch (p->phase) {
    case 0:
    case 3: p->background = 0xffff0000, p->text = 0xffffffff; break;
    case 2: p->background = 0xffff99ff, p->text = 0xffffffff; break;
    case 4: p->background = 0xffff6600, p->text = 0xffffffff; break;
    case 5: p->background = 0xffffff00, p->text = 0xff000000; break;
    case 6: p->background = p->failed ? 0xff333333 : 0xff0000ff, p->text = 0xffffffff; break;
    default: break;
    }
    if (p->for_players) p->background = 0xff000000, p->text = 0xffffffff;
    if (!what) what = &image_global<const char>(0x012ad038);  // ""
    crash_progress_note(p, phase, percent, what);
    if (image_global<uint8_t>(kCrashScreen) && p->on_screen && p->drawing && p->background) {
        const auto draw = call<D1_GAME_ABI void(CrashProgress*, const char*, ...)>(0x0005b310);
        if (!p->for_players) {
            draw(p, &image_global<const char>(0x0160f88d), phase, percent, what);
        } else if (p->phase == 6) {
            p->waiting = -1;
            draw(p, &image_global<const char>(0x0160f80a));  // "Thanks for your patience!..."
        } else {
            if (p->waiting == -1) p->waiting = 0;
            draw(p, &image_global<const char>(0x0160f7d4));  // "Oops, something bad happened..."
        }
    }
    call<D1_GAME_ABI void()>(0x00f84810)();  // sceGnmSubmitDone: the GPU is still in use
}
D1_FAITHFUL(0005b0e0, crash_progress);

}  // namespace d1::engine::platform
