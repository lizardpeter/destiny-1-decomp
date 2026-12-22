// The PC as the engine's system software (P0095): the player's language and name, messages, sessions to join.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace d1 {
// The language the game starts in (engine/platform/system_service.h: 0 english ... 11 polish): the `language`
// setting's, or with "auto" the PC's, if the game folder has its files; else English.
uint32_t native_language();
const char* native_player_name();
// Once a frame, on the main loop's thread: what the port does with the game's state (the join key, research tools).
void native_app_tick();
// A session to join (the engine's Invitation, system_service.h): handed over by the port, taken by the engine once.
void native_post_invitation(const void* invitation, size_t size);
bool native_take_invitation(void* invitation, size_t size);
// A message (UTF-8) in a window of its own beside the game's. One at a time: showing another while one is open
// waits for it on the window's own thread.
void native_message_show(const std::string& text);
bool native_message_open();
// The game's own stop: its message to the player, and its end (which doesn't return), with the reason for the log.
void native_stop_message_show(const char* text);
[[noreturn]] void native_stop(const char* reason);
// A text box in a window of its own, one at a time. The poll tells how it stands: kAccepted (with the text, UTF-16) and
// kClosed (by the player, by native_text_entry_close, or none was open) end it.
enum class NativeTextEntry { kOpen, kAccepted, kClosed };
void native_text_entry_open(const std::u16string& title, const std::u16string& hint, uint32_t max, bool password);
NativeTextEntry native_text_entry_poll(std::u16string& text);
void native_text_entry_close();
}  // namespace d1
