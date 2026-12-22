// What the engine asks the console's system software for: the language, the user's name, whether the game is in front
// or about to be suspended, and what the player chose in the system's own screens (joining a session). On the PC
// (P0095) these come from the PC and the port's settings (native/src/native_system.h).
// Names and layouts are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::platform {

// The engine's languages (names 01910160, package suffixes 00291910: en jpn de fr sp mx it kor cht chs pt pl).
constexpr uint32_t kLanguages = 12;
constexpr uint64_t kLanguage = 0x018dc828;          // the one the player wants (the content decides what is shown)
constexpr uint64_t kLanguageOfConsole = 0x015b9d20;  // [0x13]: the console's language numbers to the engine's

// (the console's SceSystemServiceStatus)
struct SystemStatus {
    int32_t events;      // waiting to be received
    uint8_t system_ui;   // +0x04
    uint8_t background;  // +0x05: another application is in front
    uint8_t rest[0x82];
};
static_assert(sizeof(SystemStatus) == 0x88);
constexpr uint64_t kSystemStatus = 0x01a23368;
constexpr uint64_t kSuspendAt = 0x018dab48;  // when to tell the console the game can be suspended (ms), -1 not at all

// What application_state_set (00067090) takes.
enum ApplicationEvent : int32_t { kResumed = 0x10, kSuspending = 0x11, kToFront = 0x12, kToBackground = 0x13 };

// (the console's SceSystemServiceEvent)
struct SystemEvent {
    int32_t type;
    uint8_t data[0x2000];
};
constexpr int32_t kEventResume = 0x10000000, kEventSuspend = 0x20001000, kEventInvitation = 0x10000002;

// Network events waiting for their listeners, set by any thread: [kind], nonzero when it happened.
constexpr uint32_t kNetworkEvents = 0x34;
constexpr uint64_t kPendingEvents = 0x02653500;
constexpr uint32_t kOnline = 0x1f, kOffline = 0x20, kInvitation = 0x24;
constexpr uint64_t kEventsForAll = 0x48eb980c01040;  // kinds told once
constexpr uint64_t kEventsPerUser = 0xc0000;         // kinds told for each signed-in user
// The invitation's session (the event's parameter: session id at 0, invitation id 0x30, flags 0x70, online id 0x78).
struct Invitation {
    uint8_t bytes[0x8c];
};
constexpr uint64_t kInvitationSession = 0x026535d4;

D1_GAME_ABI uint8_t system_services_init();                  // 00002280
D1_GAME_ABI void system_modules_unload();                    // 000022c0
D1_GAME_ABI void application_state_tick();                   // 00067490
D1_GAME_ABI uint8_t user_name(char* out, int32_t size);      // 000687d0
D1_GAME_ABI void language_init();                            // 00291870
D1_GAME_ABI void network_events_tick();                      // 00295460

// The part of network_events_tick after the console's own events: the listeners are told what is pending.
inline void tell_network_events() {
    auto* const pending = &image_global<int32_t>(kPendingEvents);
    if (__atomic_load_n(&pending[kOffline], __ATOMIC_SEQ_CST) && __atomic_load_n(&pending[kOnline], __ATOMIC_SEQ_CST)) {
        // both happened since the last look: what counts is what holds now
        uint8_t online, unused;
        game_function<D1_GAME_ABI void(uint8_t*, uint8_t*)>(0x002e82f0)(&online, &unused);
        game_function<D1_GAME_ABI void(uint32_t)>(0x002949c0)(online ? kOnline : kOffline);
        __atomic_store_n(&pending[kOffline], 0, __ATOMIC_SEQ_CST);
        __atomic_store_n(&pending[kOnline], 0, __ATOMIC_SEQ_CST);
    }
    for (uint32_t kind = 0; kind != kNetworkEvents; ++kind) {
        if (__atomic_exchange_n(&pending[kind], 0, __ATOMIC_SEQ_CST) == 0 || kind > 0x32) continue;
        if (kEventsForAll >> kind & 1) {
            game_function<D1_GAME_ABI void(uint32_t)>(0x002949c0)(kind);
        } else if (kEventsPerUser >> kind & 1) {
            const auto users = game_function<D1_GAME_ABI uint32_t()>(0x002449b0);
            if (users() == 0) continue;
            uint32_t i = 0;
            do {
                uint64_t user;
                game_function<D1_GAME_ABI void(uint32_t, uint64_t*)>(0x002449c0)(i, &user);
                game_function<D1_GAME_ABI void(uint32_t, uint64_t*)>(0x00294a00)(kind, &user);
            } while (++i < users());
        }
    }
}

}  // namespace d1::engine::platform
