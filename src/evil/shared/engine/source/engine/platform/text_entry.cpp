// The engine's text boxes on the console's keyboard dialog (include/engine/platform/text_entry.h). Verified by
// tests/replay/verify_text_entry.py. The names are made up (records/names.tsv).
#include "engine/platform/text_entry.h"

#include <cstring>

#include "engine/platform/system_service.h"

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
// The interface's clock: held (026553a8) or running, in ms.
uint64_t interface_ms() {
    return image_global<uint8_t>(0x026553a8) ? image_global<uint64_t>(0x026553b0) : call<D1_GAME_ABI uint64_t()>(0x000694d0)();
}
bool covered() {
    SystemStatus s{};
    call<D1_GAME_ABI int32_t(SystemStatus*)>(0x012aabf0)(&s);  // sceSystemServiceGetStatus
    return s.background;
}
}  // namespace

D1_GAME_ABI void text_entry_tick(TextEntry* entry) {
    if (!entry->open) return;
    const char16_t* text = &image_global<const char16_t>(kNoText);
    const int32_t status = call<D1_GAME_ABI int32_t()>(0x012ab710)();  // sceImeDialogGetStatus
    if (status == 2) {
        int32_t result[4] = {};
        const int32_t error = call<D1_GAME_ABI int32_t(int32_t*)>(0x012ab720)(result);  // sceImeDialogGetResult
        if (error == 0 && result[0] == 0) text = entry->text;
        call<D1_GAME_ABI int32_t()>(0x012ab730)();  // sceImeDialogTerm
    } else if (status != 0) {
        // Closing: the dialog can only be ended once it has been in front, and 2 s after.
        if (status == 1 && entry->closing) {
            uint64_t since;
            if (covered())
                entry->covered_at = since = interface_ms();
            else
                since = entry->covered_at;
            if (interface_ms() - since >= 2001) entry->closing = call<D1_GAME_ABI int32_t()>(0x012ab740)() != 0;  // sceImeDialogAbort
        }
        return;
    }
    text_entry_deliver(entry, text);
}
D1_FAITHFUL(00295d80, text_entry_tick);

D1_GAME_ABI uint8_t text_entry_show(TextEntry* entry) {
    entry->closing = 0;
    std::memset(static_cast<void*>(&entry->dialog), 0, offsetof(TextEntry, covered_at) - offsetof(TextEntry, dialog));
    KeyboardDialog& d = entry->dialog;
    d.user = -1;
    call<D1_GAME_ABI int32_t(int32_t*)>(0x012aac40)(&d.user);  // sceUserServiceGetInitialUser
    const uint32_t kind = entry->request.kind;
    d.type = (&image_global<int32_t>(0x015b9d90))[kind];
    if (kind == kTextPassword) d.options = 4;
    d.max = entry->request.max <= 0xff ? entry->request.max : 0xff;
    d.text = entry->text;
    d.x = d.y = 100.0f;
    d.title = entry->request.title;
    d.hint = entry->request.hint;
    call<D1_GAME_ABI int32_t(const KeyboardDialog*, const void*)>(0x012ab750)(&d, nullptr);  // sceImeDialogInit
    return 1;
}
D1_FAITHFUL(00295f10, text_entry_show);

D1_GAME_ABI void text_entry_close(TextEntry* entry) {
    entry->closing = 1;
    entry->covered_at = covered() ? interface_ms() : 0;
}
D1_FAITHFUL(00296010, text_entry_close);

}  // namespace d1::engine::platform
