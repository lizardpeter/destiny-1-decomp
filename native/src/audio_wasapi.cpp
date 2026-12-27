// The sound device on Windows: WASAPI in shared mode, driven by the engine's event.
//
// Windows' audio engine mixes in periods, 10 ms by default. The device gets the shortest period its driver has
// (IAudioClient3, Windows 10: down to 128 samples, 2.7 ms at 48 kHz), with other programs still heard. That is only given at
// the device's own rate: the game's 48 kHz is brought to it here (pc_resample.h). What is kept in its buffer: DeviceBuffer
// (audio_schedule.h). A device IAudioClient3 refuses is opened at the default period with the engine's converter. The thread is under MMCSS, so a busy game doesn't hold it up.
#include "audio_device.h"

#include "wasapi.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#include "audio_schedule.h"
#include "port.h"
#include "pc_audio.h"
#include "pc_resample.h"

namespace d1::audio {
namespace {
std::thread& g_thread = *new std::thread;  // (never destroyed: it may run at exit)
std::atomic<bool> g_running{false}, g_stop{false}, g_changed{false};
std::atomic<uint32_t> g_buffered{0};
HANDLE g_event = nullptr;  // the engine's, and a wake to stop
double now_ms() {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t), QueryPerformanceFrequency(&f);
    return double(t.QuadPart) * 1000 / double(f.QuadPart);
}

// Another default device: the stream is opened again on it.
struct Changes final : IMMNotificationClient {
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        *out = IsEqualIID(id, __uuidof(IUnknown)) || IsEqualIID(id, __uuidof(IMMNotificationClient)) ? this : nullptr;
        return *out ? S_OK : E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eRender && role == eConsole) g_changed = true, SetEvent(g_event);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
} g_changes;

struct Stream {
    Com<IMMDeviceEnumerator> devices;
    Com<IMMDevice> device;
    Com<IAudioClient> client;
    Com<IAudioRenderClient> render;
    uint32_t channels = 0, period = 0, buffer = 0, rate = kRate;  // (in the stream's samples, at its rate)
    Resampler resampler;                                          // when that isn't the game's
    DeviceBuffer own;
    double woken = 0;
    bool watching = false;
    ~Stream() {
        if (client.p) client->Stop();
        if (watching) devices->UnregisterEndpointNotificationCallback(&g_changes);
    }

    // `n` samples of the stream's as the game's.
    uint32_t of_the_game(uint32_t n) const { return uint32_t((uint64_t(n) * kRate + rate - 1) / rate); }
    void kept() { g_buffered = of_the_game(own.keep()) + (rate == kRate ? 0 : uint32_t(resampler.delay())); }

    // The device's shortest period, at its own rate.
    bool open_short_period(const WAVEFORMATEXTENSIBLE& f) {
        Com<IAudioClient3> c;
        if (FAILED(device->Activate(__uuidof(IAudioClient3), CLSCTX_ALL, nullptr, c.out()))) return false;
        AudioClientProperties p{};
        p.cbSize = sizeof p, p.eCategory = AudioCategory_GameMedia;
        c->SetClientProperties(&p);
        UINT32 usual, step, least, most;
        if (FAILED(c->GetSharedModeEnginePeriod(&f.Format, &usual, &step, &least, &most)) || !least) return false;
        HRESULT r = c->InitializeSharedAudioStream(AUDCLNT_STREAMFLAGS_EVENTCALLBACK, least, &f.Format, nullptr);
        if (r == AUDCLNT_E_ENGINE_PERIODICITY_LOCKED) {  // another program set the period: that one
            WAVEFORMATEX* now = nullptr;
            if (FAILED(c->GetCurrentSharedModeEnginePeriod(&now, &least))) return false;
            CoTaskMemFree(now);
            r = c->InitializeSharedAudioStream(AUDCLNT_STREAMFLAGS_EVENTCALLBACK, least, &f.Format, nullptr);
        }
        if (FAILED(r)) return false;
        period = least;
        client.p = c.p, c.p = nullptr;
        return true;
    }
    bool open_converted(const WAVEFORMATEXTENSIBLE& f, HRESULT& r) {
        if (FAILED(r = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client.out()))) return false;
        constexpr DWORD kFlags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                 AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if (FAILED(r = client->Initialize(AUDCLNT_SHAREMODE_SHARED, kFlags, 0, 0, &f.Format, nullptr))) return false;
        REFERENCE_TIME usual = 100000;
        client->GetDevicePeriod(&usual, nullptr);
        period = uint32_t(usual * kRate / 10000000);
        return true;
    }

    bool open(Device& out, std::string& why) {
        const auto failed = [&](const char* what, HRESULT r) {
            char b[96];
            std::snprintf(b, sizeof b, "%s (%08lx)", what, static_cast<unsigned long>(r));
            why = b;
            return false;
        };
        HRESULT r = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), devices.out());
        if (FAILED(r)) return failed("no device enumerator", r);
        g_changed = false;
        watching = SUCCEEDED(devices->RegisterEndpointNotificationCallback(&g_changes));
        if (FAILED(r = devices->GetDefaultAudioEndpoint(eRender, eConsole, &device.p))) return failed("no output device", r);
        Com<IAudioClient> ask;
        if (FAILED(r = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, ask.out()))) return failed("the device can't be used", r);
        WAVEFORMATEX* mix = nullptr;
        if (FAILED(r = ask->GetMixFormat(&mix))) return failed("no mix format", r);
        channels = mix->nChannels;
        const uint32_t own_rate = mix->nSamplesPerSec;
        DWORD mask = mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mix)->dwChannelMask : 0;
        CoTaskMemFree(mix);
        // The layouts the mix knows; any other gets stereo, placed by the engine's converter.
        const auto is = [&](uint32_t n, DWORD usual, DWORD other) {
            if (channels != n || (mask && mask != usual && mask != other)) return false;
            if (!mask) mask = usual;
            return true;
        };
        const bool known = is(1, 4, 4) || is(2, 3, 3) || is(4, 0x33, 0x603) || is(6, 0x3f, 0x60f) || is(8, 0x63f, 0x63f);
        if (!known) channels = 2, mask = 3;
        const bool shortest = known && (own_rate == kRate || Resampler::takes(kRate, own_rate)) &&
                              open_short_period(float_format(own_rate, channels, mask));
        if (!shortest && !open_converted(float_format(kRate, channels, mask), r)) return failed("the stream can't be opened", r);
        rate = shortest ? own_rate : kRate;
        if (rate != kRate) resampler.set(kRate, rate, channels);
        if (FAILED(r = client->GetBufferSize(&buffer))) return failed("no buffer", r);
        if (FAILED(r = client->SetEventHandle(g_event))) return failed("no event", r);
        if (FAILED(r = client->GetService(__uuidof(IAudioRenderClient), render.out()))) return failed("no render client", r);
        // Windows turns programs down while a call is on: not the game (voice chat is part of it)
        Com<IAudioSessionControl> session;
        Com<IAudioSessionControl2> session2;
        if (SUCCEEDED(client->GetService(__uuidof(IAudioSessionControl), session.out())) &&
            SUCCEEDED(session->QueryInterface(__uuidof(IAudioSessionControl2), session2.out())))
            session2->SetDuckingPreference(TRUE);
        char driver[64];
        std::snprintf(driver, sizeof driver, "WASAPI%s, %u Hz", shortest ? ", shortest period" : "", own_rate);
        own.set(period, buffer, shortest || (known && own_rate == kRate), rate);
        kept();
        out = {channels, of_the_game(period), device_name(device.p), driver};
        return true;
    }

    // Tops the device's buffer up to what is kept in it. False: the device is gone.
    bool fill(Take take) {
        UINT32 held;
        if (FAILED(client->GetCurrentPadding(&held))) return false;
        const double now = now_ms();
        if (const auto change = own.woke(now - woken, rate / 1000., held)) {
            kept();
            log(change == DeviceBuffer::kLess ? "audio: the device is punctual; %.1f ms kept in it now" : "audio: the device came up short; %.1f ms kept in it now",
                own.keep() * 1000. / rate);
        }
        woken = now;
        if (held >= own.keep()) return true;
        const uint32_t n = own.keep() - held;
        BYTE* p;
        if (FAILED(render->GetBuffer(n, &p))) return false;
        if (rate == kRate) take(reinterpret_cast<float*>(p), n, channels);
        else resampler.fill(reinterpret_cast<float*>(p), n, take);
        return SUCCEEDED(render->ReleaseBuffer(n, 0));
    }
};

void run(Take take, HANDLE opened, bool* ok, Device* out, std::string* why) {
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    {
        Stream s;
        *ok = s.open(*out, *why);
        g_running = *ok;
        const bool go = *ok;
        SetEvent(opened);  // (the caller's variables are its own again from here)
        if (go) {
            const HANDLE task = join_mmcss("Pro Audio");
            bool alive = s.fill(take) && SUCCEEDED(s.client->Start());
            while (alive && !g_stop && !g_changed) {
                WaitForSingleObject(g_event, 200);
                alive = s.fill(take);
            }
            g_running = false;
            if (task) AvRevertMmThreadCharacteristics(task);
        }
    }
    if (com) CoUninitialize();
}
}  // namespace

bool device_open(Take take, Device& out, std::string& why) {
    device_close();
    if (!g_event) g_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    const HANDLE opened = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bool ok = false;
    g_stop = false;
    g_thread = std::thread(run, take, opened, &ok, &out, &why);
    WaitForSingleObject(opened, INFINITE);
    CloseHandle(opened);
    if (!ok) g_thread.join();
    return ok;
}
bool device_running() { return g_running; }
uint32_t device_buffered() { return g_buffered; }
void device_close() {
    if (!g_thread.joinable()) return;
    g_stop = true;
    SetEvent(g_event);
    g_thread.join();
}
void mixer_thread_priority() { join_mmcss("Pro Audio"); }
void stream_thread_priority() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST); }

}  // namespace d1::audio
