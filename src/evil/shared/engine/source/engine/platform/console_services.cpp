// Sony's NP Toolkit, the console's store and its profile screen (include/engine/platform/console_services.h). Verified by
// tests/replay/verify_console_services.py. The names are made up (records/names.tsv).
#include "engine/platform/console_services.h"

#include <cstring>
#include <initializer_list>

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
void drop(const ToolkitString& s) {
    if (s.room >= 0x10) call<D1_GAME_ABI void(void*)>(0x012aaa40)(s.text);  // operator delete
}

struct alignas(32) StoreDialog {  // (the console's SceNpCommerceDialogParam)
    uint64_t size;
    uint8_t reserved[0x24];
    uint32_t magic;       // +0x2c
    uint32_t whole_size;  // +0x30
    int32_t user, mode, service;
    const void* targets;  // +0x40
    uint64_t target_count, unknown_50, unknown_58[5];
};
static_assert(offsetof(StoreDialog, targets) == 0x40 && sizeof(StoreDialog) == 0x80);
uint32_t magic_of(const void* p) { return uint32_t(reinterpret_cast<uintptr_t>(p)) + 0xc0d1a109u; }
int32_t open(StoreDialog& d) {
    d.size = 0x30, d.whole_size = 0x80, d.magic = magic_of(&d);
    return call<D1_GAME_ABI int32_t(const StoreDialog*)>(0x012ab660)(&d);  // sceNpCommerceDialogOpen
}
int32_t initial_user(int32_t* user) { return call<D1_GAME_ABI int32_t(int32_t*)>(0x012aac40)(user); }  // sceUserServiceGetInitialUser
}  // namespace

// ------------------------------------------------------------------ the toolkit
D1_GAME_ABI void toolkit_start() {
    void* const memory = call<D1_GAME_ABI void*(uint32_t, uint32_t, uint32_t, uint32_t, const char*, void*)>(0x000af600)(
        0xffff, 1, kToolkitMemory, 0x19, &image_global<const char>(0x01621b0e), &image_global<uint8_t>(kToolkitArena));
    std::memset(memory, 0, kToolkitMemory);
    no_network_events();
    ToolkitSettings s;
    std::memset(static_cast<void*>(&s), 0, sizeof s);
    s.out = image_global<const void*>(0x01a1f300);
    s.err = image_global<const void*>(0x01a1f308);
    std::memcpy(s.title, call<D1_GAME_ABI const void*()>(0x00296240)(), sizeof s.title);
    s.event = &image_global<uint8_t>(0x00294e40);
    s.text.room = 0xf;
    s.memory = memory;
    s.memory_size = kToolkitMemory;
    s.unknown_120 = -1;
    call<D1_GAME_ABI int32_t(ToolkitSettings*, uint32_t)>(0x00f8fe10)(&s, 0);
    for (const uint32_t kind : {5u, 2u, 3u})
        call<D1_GAME_ABI void(const void*, uint32_t)>(0x00f8fff0)(call<D1_GAME_ABI const void*(uint32_t)>(0x00296250)(kind), kind);
    const char* const id = call<D1_GAME_ABI const char*()>(0x00296270)();
    ToolkitString text;
    text.size = 0, text.room = 0xf, text.inside[0] = 0;
    call<D1_GAME_ABI void(ToolkitString*, const char*, uint64_t)>(0x0100b3d0)(&text, id, std::strlen(id));
    call<D1_GAME_ABI void(ToolkitString*)>(0x00f90000)(&text);
    drop(text);
    call<D1_GAME_ABI int32_t(const void*, void*)>(0x012ab6c0)(&image_global<uint8_t>(0x00295330), nullptr);  // sceNpRegisterPlusEventCallback
    call<D1_GAME_ABI int32_t(const void*, void*)>(0x012ab6d0)(&image_global<uint8_t>(0x00295360), nullptr);  // sceNpRegisterGamePresenceCallback
    drop(s.text);
}
D1_FAITHFUL(00294bb0, toolkit_start);

D1_GAME_ABI void toolkit_stop() {
    call<D1_GAME_ABI int32_t()>(0x012ab6e0)();  // sceNpUnregisterPlusEventCallback
    call<D1_GAME_ABI int32_t()>(0x00f8ff50)();
    call<D1_GAME_ABI void(uint32_t)>(0x000af8f0)(image_global<uint16_t>(kToolkitArena));
    image_global<uint16_t>(kToolkitArena) = 0xffff;
}
D1_FAITHFUL(00295430, toolkit_stop);

// ------------------------------------------------------------------ the store
D1_GAME_ABI void store_open(const StoreRequest* request) {
    Store& s = store();
    s.step = kStoreLooking;
    std::memcpy(&s.request, request, sizeof s.request);
    call<D1_GAME_ABI void(void*, const StoreRequest*)>(0x002b5670)(&s.look, request);
    call<D1_GAME_ABI void(void*)>(0x0023afb0)(&s.look);
}
D1_FAITHFUL(002b5620, store_open);

D1_GAME_ABI void store_open_code(const StoreRequest* request) {
    Store& s = store();
    std::memcpy(&s.request, request, sizeof s.request);
    int32_t user = -1;
    initial_user(&user);
    call<D1_GAME_ABI int32_t()>(0x012ab650)();  // sceNpCommerceDialogInitialize
    StoreDialog d{};
    d.user = user, d.mode = 2;
    if (const int32_t error = open(d)) s.result = kStoreCodeNotOpened, s.code = error;
    else s.step = kStoreCode;
}
D1_FAITHFUL(002b5740, store_open_code);

D1_GAME_ABI void store_tick() {
    Store& s = store();
    if (s.step >= kStoreCategory && s.step <= kStoreCode) {
        if (call<D1_GAME_ABI int32_t()>(0x012ab630)() != 3) return;  // sceNpCommerceDialogUpdateStatus
        alignas(32) int32_t result[0x20];
        call<D1_GAME_ABI int32_t(void*)>(0x012ab640)(result);  // sceNpCommerceDialogGetResult
        call<D1_GAME_ABI int32_t()>(0x012ab580)();             // sceNpCommerceDialogTerminate
        if (result[0] == 0 || result[0] == 2) {
            s.result = kStoreBought;
        } else {
            s.result = result[0] == 1 ? kStoreClosed : kStoreFailed;
            s.code = result[0];
        }
        s.step = kStoreIdle;
        return;
    }
    if (s.step != kStoreLooking || call<D1_GAME_ABI uint8_t(void*)>(0x0023a180)(&s.look)) return;
    if (!call<D1_GAME_ABI uint8_t(void*)>(0x0023a1a0)(&s.look)) {
        s.result = kStoreNotFound;
        s.code = call<D1_GAME_ABI int32_t(void*)>(0x00071db0)(&s.look);
        s.step = kStoreIdle;
        return;
    }
    if (call<D1_GAME_ABI uint8_t()>(0x012ab800)()) return;  // sceCommonDialogIsUsed
    call<D1_GAME_ABI int32_t()>(0x012ab650)();              // sceNpCommerceDialogInitialize
    int32_t user;
    initial_user(&user);
    StoreDialog d{};
    const char* target;
    uint32_t step;
    if (s.request.category[0]) target = s.request.category, d.mode = 0, step = kStoreCategory;
    else if (s.look.owned) target = s.look.product, d.mode = 1, step = kStoreProduct;
    else target = s.look.offer, d.mode = 4, step = kStoreCheckout;
    d.user = user;
    d.service = s.look.service;
    d.targets = &target;
    d.target_count = 1;
    if (const int32_t error = open(d)) s.result = kStoreNotOpened, s.code = error, step = kStoreIdle;
    s.step = step;
}
D1_FAITHFUL(002b53d0, store_tick);

// ------------------------------------------------------------------ a player's profile
D1_GAME_ABI void profile_dialog_shutdown() {
    call<D1_GAME_ABI void(void*)>(0x002946f0)(profile_listener());
    call<D1_GAME_ABI int32_t()>(0x012abbb0)();  // sceNpProfileDialogTerminate
}
D1_FAITHFUL(00b405a0, profile_dialog_shutdown);

D1_GAME_ABI void console_dialogs_tick() {
    if (call<D1_GAME_ABI int32_t()>(0x012abbc0)() == 3) call<D1_GAME_ABI int32_t()>(0x012abbb0)();  // sceNpProfileDialogUpdateStatus, Terminate
    if (call<D1_GAME_ABI int32_t()>(0x012abbd0)() == 3) {                                           // sceErrorDialogUpdateStatus
        call<D1_GAME_ABI void(uint32_t)>(0x002949c0)(8);
        call<D1_GAME_ABI int32_t()>(0x012abbe0)();  // sceErrorDialogTerminate
    }
}
D1_FAITHFUL(00b405c0, console_dialogs_tick);

D1_GAME_ABI int32_t profile_dialog_open(uint64_t, PlayerIdentity player) {
    int32_t user;
    if (initial_user(&user) != 0) return -1;
    OnlineId id;
    call<D1_GAME_ABI void(const PlayerIdentity*, OnlineId*)>(0x002b8460)(&player, &id);
    struct alignas(32) {  // (SceNpProfileDialogParam)
        uint64_t size;
        uint8_t reserved[0x24];
        uint32_t magic;
        uint64_t whole_size;  // +0x30
        int32_t mode, user;
        uint8_t online_id[0x14];  // +0x40
        uint8_t unknown_54[0x2c];
    } d{};
    static_assert(offsetof(decltype(d), online_id) == 0x40 && sizeof d == 0x80);
    d.size = 0x30, d.whole_size = 0x80, d.magic = magic_of(&d);
    d.mode = 1, d.user = user;
    std::memcpy(d.online_id, &id, sizeof d.online_id);
    call<D1_GAME_ABI int32_t()>(0x012abc10)();                  // sceNpProfileDialogInitialize
    return call<D1_GAME_ABI int32_t(const void*)>(0x012abc20)(&d);  // sceNpProfileDialogOpen
}
D1_FAITHFUL(00b407f0, profile_dialog_open);

}  // namespace d1::engine::platform
