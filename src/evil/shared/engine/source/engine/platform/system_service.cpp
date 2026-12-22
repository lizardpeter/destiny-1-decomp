// The engine's questions to the console's system software (include/engine/platform/system_service.h). Verified by
// tests/replay/verify_system_service.py. The names are made up (records/names.tsv).
#include "engine/platform/system_service.h"

#include <cstring>

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
D1_GAME_ABI int32_t initial_user(int32_t* user) { return call<D1_GAME_ABI int32_t(int32_t*)>(0x012aac40)(user); }
}  // namespace

D1_GAME_ABI uint8_t system_services_init() {
    call<D1_GAME_ABI int32_t()>(0x012aa840)();  // sceCommonDialogInitialize
    call<D1_GAME_ABI int32_t()>(0x012aa850)();  // sceSystemServiceEnableSuspendNotification
    return 1;
}
D1_FAITHFUL(00002280, system_services_init);

D1_GAME_ABI void system_modules_unload() {
    const auto* const modules = &image_global<const uint16_t>(0x012ad0a0);
    for (int i = 12; i >= 0; --i)
        if (call<D1_GAME_ABI int32_t(uint32_t)>(0x012aa860)(modules[i]) == 0)  // sceSysmoduleIsLoaded
            call<D1_GAME_ABI int32_t(uint32_t)>(0x012aa870)(modules[i]);        // sceSysmoduleUnloadModule
}
D1_FAITHFUL(000022c0, system_modules_unload);

D1_GAME_ABI void application_state_tick() {
    SystemStatus now;
    if (call<D1_GAME_ABI int32_t(SystemStatus*)>(0x012aabf0)(&now) == 0) {  // sceSystemServiceGetStatus
        auto& last = image_global<SystemStatus>(kSystemStatus);
        if (last.background != now.background)
            call<D1_GAME_ABI void(int32_t)>(0x00067090)(now.background ? kToBackground : kToFront);
        std::memcpy(&last, &now, sizeof last);
    }
    auto& at = image_global<uint64_t>(kSuspendAt);
    const uint64_t due = at;
    if (due <= call<D1_GAME_ABI uint64_t()>(0x000694d0)()) {
        at = ~0ull;
        call<D1_GAME_ABI int32_t()>(0x012aac00)();  // sceSystemServiceDeclareReadyForSuspend
    }
}
D1_FAITHFUL(00067490, application_state_tick);

D1_GAME_ABI uint8_t user_name(char* out, int32_t size) {
    const auto copy = call<D1_GAME_ABI char*(char*, const char*, int64_t)>(0x00065030);
    if (call<D1_GAME_ABI uint8_t()>(0x000014d0)()) return 1;
    int32_t user;
    int32_t error = initial_user(&user);
    if (error == int32_t(0x80960002)) {  // not initialized
        error = call<D1_GAME_ABI int32_t(const void*)>(0x012aac50)(nullptr);  // sceUserServiceInitialize
        if (error == 0) error = initial_user(&user);
    }
    char name[0x11];
    if (error == 0 && call<D1_GAME_ABI int32_t(int32_t, char*, uint64_t)>(0x012aac60)(user, name, sizeof name) == 0) {
        copy(out, name, size);
        return 1;
    }
    copy(out, &image_global<const char>(0x0160fa68), size);  // "unknown_user"
    return 0;
}
D1_FAITHFUL(000687d0, user_name);

D1_GAME_ABI void language_init() {
    int32_t console = 1;
    call<D1_GAME_ABI int32_t(int32_t, int32_t*)>(0x012ab6b0)(1, &console);  // sceSystemServiceParamGetInt: the language
    uint32_t language = 0;
    if (uint64_t(int64_t(console)) < 0x13) language = (&image_global<uint32_t>(kLanguageOfConsole))[console];
    image_global<uint32_t>(kLanguage) = language;
}
D1_FAITHFUL(00291870, language_init);

D1_GAME_ABI void network_events_tick() {
    call<D1_GAME_ABI int32_t()>(0x012ab6f0)();  // sceNpCheckCallback
    SystemStatus status;
    call<D1_GAME_ABI int32_t(SystemStatus*)>(0x012aabf0)(&status);
    for (int32_t i = 0; i < status.events; ++i) {
        SystemEvent event;
        call<D1_GAME_ABI int32_t(SystemEvent*)>(0x012ab700)(&event);  // sceSystemServiceReceiveEvent
        if (event.type == kEventResume) {
            call<D1_GAME_ABI void(int32_t)>(0x00067090)(kResumed);
        } else if (event.type == kEventSuspend) {
            call<D1_GAME_ABI void(int32_t)>(0x00067090)(kSuspending);
            call<D1_GAME_ABI void()>(0x00067550)();
        } else if (event.type == kEventInvitation) {
            std::memcpy(&image_global<Invitation>(kInvitationSession), event.data, sizeof(Invitation));
            __atomic_store_n(&image_global<int32_t>(kPendingEvents + kInvitation * 4), 1, __ATOMIC_SEQ_CST);
        }
    }
    tell_network_events();
}
D1_FAITHFUL(00295460, network_events_tick);

}  // namespace d1::engine::platform
