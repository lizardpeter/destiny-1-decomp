// P0096: the engine's text boxes in a window of the PC's: its keyboard, layouts, input methods and clipboard. (The
// console's keyboard dialog was never there: every text box was answered at once, with nothing.)
#include "engine/platform/text_entry.h"

#include <algorithm>
#include <cstring>

#include "native_system.h"

namespace d1::engine::platform {
namespace {
template <size_t N>
std::u16string text_of(const char16_t (&s)[N]) { return {s, std::find(s, s + N, u'\0')}; }
}  // namespace

D1_GAME_ABI void text_entry_tick_enhanced(TextEntry* entry) {
    if (!entry->open) return;
    std::u16string text;
    switch (native_text_entry_poll(text)) {
    case NativeTextEntry::kOpen: return;
    case NativeTextEntry::kAccepted: {
        const size_t n = std::min(text.size(), std::size(entry->text) - 1);
        std::memcpy(entry->text, text.data(), n * sizeof(char16_t));
        entry->text[n] = 0;
        text_entry_deliver(entry, entry->text);
        break;
    }
    case NativeTextEntry::kClosed: text_entry_deliver(entry, u""); break;
    }
}
D1_ENHANCED(00295d80, text_entry_tick_enhanced);

D1_GAME_ABI uint8_t text_entry_show_enhanced(TextEntry* entry) {
    const TextRequest& r = entry->request;
    std::memset(entry->text, 0, sizeof entry->text);
    native_text_entry_open(text_of(r.title), text_of(r.hint), std::min<uint32_t>(r.max, std::size(entry->text) - 1), r.kind == kTextPassword);
    return 1;
}
D1_ENHANCED(00295f10, text_entry_show_enhanced);

D1_GAME_ABI void text_entry_close_enhanced(TextEntry*) { native_text_entry_close(); }
D1_ENHANCED(00296010, text_entry_close_enhanced);

}  // namespace d1::engine::platform
