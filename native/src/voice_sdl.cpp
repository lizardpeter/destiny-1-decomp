// Voice chat's microphone and headset through SDL, on systems other than Windows. (A build without a window has none.)
#include "voice_device.h"

#if D1_FRONTEND_SDL
#include <SDL.h>

#include "port.h"
#include "voice_chat.h"
#endif

namespace d1::voice {
#if D1_FRONTEND_SDL
namespace {
struct Line {
    int capture;
    SDL_AudioDeviceID id = 0;
    Uint32 tried = 0;
    Said said = nullptr;
    Wanted wanted = nullptr;

    static void SDLCALL moved(void* self, Uint8* p, int bytes) {
        const Line* l = static_cast<Line*>(self);
        if (l->capture) l->said(reinterpret_cast<const float*>(p), uint32_t(bytes) / sizeof(float));
        else l->wanted(reinterpret_cast<float*>(p), uint32_t(bytes) / sizeof(float));
    }
    void want(bool on) {
        if (id && (!on || SDL_GetAudioDeviceStatus(id) == SDL_AUDIO_STOPPED)) SDL_CloseAudioDevice(id), id = 0;
        if (!on || id || (tried && SDL_GetTicks() - tried < 1000)) return;
        if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return;
        SDL_AudioSpec want{}, have{};
        want.freq = kRate, want.format = AUDIO_F32SYS, want.channels = 1, want.samples = kFrameSamples;
        want.callback = moved, want.userdata = this;
        id = SDL_OpenAudioDevice(nullptr, capture, &want, &have, 0);
        if (id) SDL_PauseAudioDevice(id, 0);
        if (id || !tried) log("voice: %s: %s", capture ? "microphone" : "headset", id ? "default device (SDL)" : SDL_GetError());
        tried = id ? 0 : SDL_GetTicks() | 1;
    }
};
Line g_microphone{1}, g_headset{0};
}  // namespace

bool microphone_present() {
    static Uint32 looked = 0;  // (asked every tick; looked up once a second)
    static bool present = false;
    if (looked && SDL_GetTicks() - looked < 1000) return present;
    looked = SDL_GetTicks() | 1;
    return present = (SDL_WasInit(SDL_INIT_AUDIO) || SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) && SDL_GetNumAudioDevices(1) > 0;
}
void microphone(bool on, Said said) { g_microphone.said = said, g_microphone.want(on); }
void headset(bool on, Wanted wanted) { g_headset.wanted = wanted, g_headset.want(on); }
bool headset_apart() { return false; }  // (both are the default device)
#else
bool headset_apart() { return false; }
bool microphone_present() { return false; }
void microphone(bool, Said) {}
void headset(bool, Wanted) {}
#endif
}  // namespace d1::voice
