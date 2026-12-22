// The engine's text boxes: a text field of the interface (00963da0), the e-mail address (0059e8f0) and the password a
// build can ask for (0079e1f0). One at a time (026536a0); the text comes from the console's keyboard dialog, on the PC
// (P0096) from a window with a text box. Names and layouts are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::platform {

struct TextRequest {
    int32_t user;
    uint32_t kind;       // +0x04: kTextAny ...
    char16_t title[0x40];  // +0x08
    char16_t hint[0x40];   // +0x88: shown while nothing is typed
    uint32_t max;        // +0x108: characters
    uint32_t pad_10c;
    void* check;         // +0x110: (text, out ok, check_context): not ok asks again
    void* check_context;
    void* done;          // +0x120: (text, done_context)
    void* done_context;
};
static_assert(offsetof(TextRequest, max) == 0x108 && sizeof(TextRequest) == 0x130);
constexpr uint32_t kTextAny = 0, kTextMail = 1, kTextPassword = 2;

// (the console's SceImeDialogParam)
struct KeyboardDialog {
    int32_t user;
    int32_t type;       // +0x04: 0 any, 1 latin, 3 mail
    uint64_t languages;
    uint32_t enter_label, input_method;
    void* filter;       // +0x18
    uint32_t options;   // +0x20: 4 password
    uint32_t max;       // +0x24
    char16_t* text;     // +0x28
    float x, y;         // +0x30
    uint32_t align_x, align_y;
    const char16_t* hint;   // +0x40
    const char16_t* title;  // +0x48
    uint8_t reserved[0x10];
};
static_assert(offsetof(KeyboardDialog, title) == 0x48 && sizeof(KeyboardDialog) == 0x60);

struct TextEntry {
    void* functions;        // 01910350: ... tick +0x10, start +0x18, close +0x20
    TextRequest request;    // +0x08
    uint8_t open;           // +0x138
    uint8_t pad_139[7];
    KeyboardDialog dialog;  // +0x140
    char16_t text[0x100];   // +0x1a0
    uint64_t covered_at;    // +0x3a0: when the console's dialog was last seen in front (ms)
    uint8_t closing;        // +0x3a8
    uint8_t pad_3a9[7];
};
static_assert(offsetof(TextEntry, open) == 0x138 && offsetof(TextEntry, dialog) == 0x140 && offsetof(TextEntry, text) == 0x1a0);
static_assert(offsetof(TextEntry, covered_at) == 0x3a0 && sizeof(TextEntry) == 0x3b0);
constexpr uint64_t kNoText = 0x01621c36;  // u""

D1_GAME_ABI void text_entry_tick(TextEntry* entry);   // 00295d80
D1_GAME_ABI uint8_t text_entry_show(TextEntry* entry);  // 00295f10: for its request
D1_GAME_ABI void text_entry_close(TextEntry* entry);  // 00296010: whoever asked has gone

// The text to whoever asked (empty if the player closed the box); asked again if they don't take it.
inline void text_entry_deliver(TextEntry* entry, const char16_t* text) {
    uint8_t taken = 1;
    game_function<D1_GAME_ABI void(TextEntry*, const char16_t*, uint8_t*)>(0x00295b40)(entry, text, &taken);
    if (taken)
        entry->open = 0;
    else
        game_function<D1_GAME_ABI uint8_t(TextEntry*)>(0x00295f10)(entry);
}

}  // namespace d1::engine::platform
