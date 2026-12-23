// The sound device through SDL, on systems other than Windows. (A build without a window has none.)
#include "audio_device.h"

#include "pc_audio.h"
#if D1_FRONTEND_SDL
#include <SDL.h>
#endif

namespace d1::audio {
#if D1_FRONTEND_SDL
namespace {
SDL_AudioDeviceID g_device = 0;
Take g_take;
uint32_t g_channels, g_buffered;
void SDLCALL callback(void*, Uint8* out, int bytes) {
    g_take(reinterpret_cast<float*>(out), uint32_t(bytes) / (g_channels * sizeof(float)), g_channels);
}
}  // namespace

bool device_open(Take take, Device& out, std::string& why) {
    device_close();
    const auto failed = [&] { return why = SDL_GetError(), false; };
    if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return failed();
    SDL_AudioSpec want{}, have{};
    want.freq = int(kRate), want.format = AUDIO_F32SYS, want.channels = 2, want.samples = 256;
    want.callback = callback;
    out.name = "default device";
#if SDL_VERSION_ATLEAST(2, 24, 0)
    SDL_AudioSpec own{};
    char* name = nullptr;
    if (SDL_GetDefaultAudioInfo(&name, &own, 0) == 0 && own.channels) want.channels = own.channels;
    if (name) out.name = name, SDL_free(name);
#endif
    if (want.channels != 1 && want.channels != 2 && want.channels != 4 && want.channels != 6 && want.channels != 8) want.channels = 2;
    g_take = take, g_channels = want.channels;
    g_device = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
    if (!g_device) return failed();
    out.channels = have.channels, out.period = g_buffered = have.samples;
    out.driver = std::string("SDL, ") + SDL_GetCurrentAudioDriver();
    SDL_PauseAudioDevice(g_device, 0);
    return true;
}
bool device_running() { return g_device && SDL_GetAudioDeviceStatus(g_device) != SDL_AUDIO_STOPPED; }
uint32_t device_buffered() { return g_buffered; }
void device_close() {
    if (g_device) SDL_CloseAudioDevice(g_device);
    g_device = 0;
}
#else
bool device_open(Take, Device&, std::string& why) { return why = "a build without a window", false; }
bool device_running() { return false; }
uint32_t device_buffered() { return 0; }
void device_close() {}
#endif
void mixer_thread_priority() {}
void stream_thread_priority() {}
}  // namespace d1::audio
