#pragma once
// Voice chat on the PC, under the engine's voice functions (P0098, enhanced/evil/shared/engine/source/engine/platform/
// voice.cpp). The engine decides who hears whom, and its network packets carry the frames; this has the
// microphone, the codec and what is heard. A talker is one of the engine's 20 player slots.
#include <cstdint>

namespace d1 {

constexpr int kVoiceTalkers = 20;
constexpr uint32_t kVoiceRate = 48000;
constexpr uint32_t kVoiceFrameBytes = 200;  // the most a frame may have

void voice_start();
void voice_stop();
// Each of the engine's ticks. company: someone is there to talk to; the devices are open only then.
void voice_tick(bool company);
bool voice_has_microphone();
// Whether the engine lets the player be heard (the voice_chat setting has its say too).
void voice_send(bool on);
void voice_talk_key(bool down);
bool voice_frame_waiting();
uint32_t voice_next_frame(uint8_t* out);  // its bytes; 0: none
void voice_link(double waited_ms);        // each tick that speaks: how long its oldest frame has waited to be sent

// A frame of a talker's. lost: frames missing before it. gain: 0 to 1. headset, mix: where it is heard, on the headset
// itself or in the game's own sound (voice_mix takes it from there).
void voice_hear(int talker, const uint8_t* frame, uint32_t size, uint32_t lost, float gain, bool headset, bool mix);
void voice_gain(int talker, float gain);
void voice_silence(int talker);  // what is still to be heard of a talker is dropped; -1: of all
uint32_t voice_mix(int talker, int16_t* out, uint32_t frames);  // kVoiceRate; how many there are: all or none

}  // namespace d1
