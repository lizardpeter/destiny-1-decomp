// The sound device on Windows: WASAPI in shared mode, driven by the engine's event.
//
// Windows' audio engine mixes in periods, 10 ms by default. A 48 kHz device gets the shortest period its driver has
// (IAudioClient3, Windows 10: down to 128 samples, 2.7 ms), with other programs still heard, and two periods kept in
// its buffer. A device at another rate, or one IAudioClient3 refuses, is opened at the default period with the
// engine's converter. The thread is under MMCSS, so a busy game doesn't hold it up.
#include "audio_device.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
// (after initguid.h, so the interface ids are defined here)
#include <audioclient.h>
#include <avrt.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#include "pc_audio.h"

namespace d1::audio {
namespace {
template <class T>
struct Com {
    T* p = nullptr;
    ~Com() { reset(); }
    void reset() {
        if (p) p->Release();
        p = nullptr;
    }
    T* operator->() const { return p; }
    void** out() { return reset(), reinterpret_cast<void**>(&p); }
};

std::thread& g_thread = *new std::thread;  // (never destroyed: it may run at exit)
std::atomic<bool> g_running{false}, g_stop{false}, g_changed{false};
HANDLE g_event = nullptr;  // the engine's, and a wake to stop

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

WAVEFORMATEXTENSIBLE float_format(uint32_t channels, DWORD mask) {
    WAVEFORMATEXTENSIBLE f{};
    f.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    f.Format.nChannels = WORD(channels);
    f.Format.nSamplesPerSec = kRate;
    f.Format.wBitsPerSample = 32;
    f.Format.nBlockAlign = WORD(channels * 4);
    f.Format.nAvgBytesPerSec = kRate * f.Format.nBlockAlign;
    f.Format.cbSize = sizeof f - sizeof f.Format;
    f.Samples.wValidBitsPerSample = 32;
    f.dwChannelMask = mask;
    f.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    return f;
}
std::string device_name(IMMDevice* d) {
    std::string name = "default device";
    Com<IPropertyStore> store;
    if (FAILED(d->OpenPropertyStore(STGM_READ, &store.p))) return name;
    PROPVARIANT v;
    PropVariantInit(&v);
    if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR) {
        char b[256];
        if (WideCharToMultiByte(CP_UTF8, 0, v.pwszVal, -1, b, sizeof b, nullptr, nullptr) > 0) name = b;
    }
    PropVariantClear(&v);
    return name;
}

struct Stream {
    Com<IMMDeviceEnumerator> devices;
    Com<IMMDevice> device;
    Com<IAudioClient> client;
    Com<IAudioRenderClient> render;
    uint32_t channels = 0, period = 0, buffer = 0;
    bool watching = false;
    ~Stream() {
        if (client.p) client->Stop();
        if (watching) devices->UnregisterEndpointNotificationCallback(&g_changes);
    }

    // The shortest period of a 48 kHz device.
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
        WAVEFORMATEX* own = nullptr;
        if (FAILED(r = ask->GetMixFormat(&own))) return failed("no mix format", r);
        channels = own->nChannels;
        const uint32_t rate = own->nSamplesPerSec;
        DWORD mask = own->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? reinterpret_cast<WAVEFORMATEXTENSIBLE*>(own)->dwChannelMask : 0;
        CoTaskMemFree(own);
        // The layouts the mix knows; any other gets stereo, placed by the engine's converter.
        const auto is = [&](uint32_t n, DWORD usual, DWORD other) {
            if (channels != n || (mask && mask != usual && mask != other)) return false;
            if (!mask) mask = usual;
            return true;
        };
        const bool known = is(1, 4, 4) || is(2, 3, 3) || is(4, 0x33, 0x603) || is(6, 0x3f, 0x60f) || is(8, 0x63f, 0x63f);
        if (!known) channels = 2, mask = 3;
        const WAVEFORMATEXTENSIBLE f = float_format(channels, mask);
        const bool shortest = known && rate == kRate && open_short_period(f);
        if (!shortest && !open_converted(f, r)) return failed("the stream can't be opened", r);
        if (FAILED(r = client->GetBufferSize(&buffer))) return failed("no buffer", r);
        if (FAILED(r = client->SetEventHandle(g_event))) return failed("no event", r);
        if (FAILED(r = client->GetService(__uuidof(IAudioRenderClient), render.out()))) return failed("no render client", r);
        char driver[64];
        std::snprintf(driver, sizeof driver, "WASAPI%s, %u Hz", shortest ? ", shortest period" : "", rate);
        out = {channels, period, ahead(), device_name(device.p), driver};
        return true;
    }
    uint32_t ahead() const { return std::min(buffer, 2 * period); }

    // Tops the device's buffer up to two periods. False: the device is gone.
    bool fill(Take take) {
        UINT32 held;
        if (FAILED(client->GetCurrentPadding(&held))) return false;
        if (held >= ahead()) return true;
        const uint32_t n = ahead() - held;
        BYTE* p;
        if (FAILED(render->GetBuffer(n, &p))) return false;
        take(reinterpret_cast<float*>(p), n, channels);
        return SUCCEEDED(render->ReleaseBuffer(n, 0));
    }
};

HANDLE join_mmcss(const char* task) {
    DWORD index = 0;
    HANDLE h = AvSetMmThreadCharacteristicsA(task, &index);
    if (h) AvSetMmThreadPriority(h, AVRT_PRIORITY_HIGH);
    return h;
}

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
void device_close() {
    if (!g_thread.joinable()) return;
    g_stop = true;
    SetEvent(g_event);
    g_thread.join();
}
void mixer_thread_priority() { join_mmcss("Pro Audio"); }

}  // namespace d1::audio
