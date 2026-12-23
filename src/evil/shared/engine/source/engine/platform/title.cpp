// The title's setup and the network platform's tick (include/engine/platform/title.h). Verified by
// tests/replay/verify_title.py. The file path is a proposal (docs/source-tree.md).
#include "engine/platform/title.h"

#include <cstring>

namespace d1::engine::platform {
namespace {
void* settings() { return game_function<D1_GAME_ABI void*()>(0x001de430)(); }  // the server's configuration
const char* setting(uint64_t getter) { return game_function<D1_GAME_ABI const char*(void*)>(getter)(settings()); }
void copy_text(void* to, const char* from, uint32_t room) { game_function<D1_GAME_ABI void(void*, const char*, uint32_t)>(0x00065030)(to, from, room); }
void from_hex(const char* text, void* to, uint64_t room) { game_function<D1_GAME_ABI void(const char*, void*, uint64_t)>(0x0008f080)(text, to, room); }
}  // namespace

D1_GAME_ABI bool title_setup() {
    TitleSecret title{};
    const char* text = setting(0x001dd9f0);
    copy_text(title.id, text && *text ? text : &image_global<const char>(0x015b9dc0), 0xd);  // "CUSA00219_00"
    text = setting(0x001dda50);
    from_hex(text && *text ? text : &image_global<const char>(0x015b9dd0), title.secret, sizeof title.secret);
    std::memcpy(&image_global<uint8_t>(kTitleSecret), &title, sizeof title);
    std::memset(&image_global<uint8_t>(kClientId), 0, 0x88);
    copy_text(&image_global<char>(kClientId), &image_global<const char>(0x01621c67), 0x80);
    std::memset(&image_global<uint8_t>(kClientSecret), 0, 0x20);
    copy_text(&image_global<char>(kClientSecret), &image_global<const char>(0x01621c56), 0x20);

    CommunicationIds& ids = image_global<CommunicationIds>(kCommunicationIds);
    if (setting(0x001ddaf0)) {
        copy_text(ids.main, setting(0x001ddaf0), 10);
        copy_text(ids.other, setting(0x001ddaf0), 10);
    }
    if (setting(0x001ddb80)) from_hex(setting(0x001ddb80), ids.passphrase, sizeof ids.passphrase);
    if (setting(0x001ddc00)) from_hex(setting(0x001ddc00), ids.signature, sizeof ids.signature);
    CommunicationId one;
    std::memcpy(one.passphrase, ids.passphrase, sizeof one.passphrase);
    std::memcpy(one.signature, ids.signature, sizeof one.signature);
    std::memcpy(one.id, ids.main, sizeof one.id);
    std::memcpy(&image_global<uint8_t>(kCommunicationMain), &one, sizeof one);
    std::memcpy(one.id, ids.other, sizeof one.id);
    for (const uint64_t to : kCommunicationOther) std::memcpy(&image_global<uint8_t>(to), &one, sizeof one);

    ContentRestriction r{};
    r.size = sizeof r;
    r.age = game_function<D1_GAME_ABI uint8_t(void*)>(0x001de330)(settings());
    return game_function<D1_GAME_ABI int32_t(const ContentRestriction*)>(0x012ab760)(&r) == 0;  // sceNpSetContentRestriction
}
D1_FAITHFUL(002962a0, title_setup);

D1_GAME_ABI void platform_tick() {
    const int32_t result = game_function<D1_GAME_ABI int32_t()>(0x012ab6f0)();  // sceNpCheckCallback
    if (result < 0) game_function<D1_GAME_ABI void(int32_t)>(0x0008e8a0)(result);
}
D1_FAITHFUL(002c1010, platform_tick);

}  // namespace d1::engine::platform
