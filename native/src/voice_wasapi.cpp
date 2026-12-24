// Voice chat's microphone and headset on Windows: the default communications devices, through WASAPI in shared mode at
// the engine's own period, converted by it to 48 kHz mono where they differ.
//
// Each has a thread that opens it while it is wanted and opens the next one when it goes away. The streams are of the
// kind "game chat" and the devices are opened by name, not by their role: Windows would take a role's stream for a call
// and turn the player's music down for as long as the fireteam lasts.
#include "voice_device.h"

#include "wasapi.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <mutex>
#include <thread>
#include <vector>

#include "port.h"
#include "voice_chat.h"

namespace d1::voice {
namespace {
using audio::Com;

class Line final : public IMMNotificationClient {
public:
    Line(EDataFlow flow, const char* what) : flow_(flow), what_(what), event_(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
        const HANDLE looked = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        std::thread(&Line::run, this, looked).detach();
        WaitForSingleObject(looked, 5000);  // (so that `present` answers from the first call)
        // (`looked` stays: the thread may still set it)
    }
    void want(bool on, Said said, Wanted wanted) {
        if (on) said_ = said, wanted_ = wanted;
        if (want_.exchange(on) != on) SetEvent(event_);
    }
    bool present() const { return present_; }
    bool apart() const { return apart_; }

    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        *out = IsEqualIID(id, __uuidof(IUnknown)) || IsEqualIID(id, __uuidof(IMMNotificationClient)) ? this : nullptr;
        return *out ? S_OK : E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        return flow == flow_ && role != eMultimedia ? changed() : S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

private:
    HRESULT changed() { return changed_ = true, SetEvent(event_), S_OK; }
    bool go_on() const { return want_ && !changed_; }

    HRESULT default_device(IMMDevice** out) {
        Com<IMMDevice> role;
        HRESULT r = devices_->GetDefaultAudioEndpoint(flow_, eCommunications, &role.p);
        if (FAILED(r)) return r;
        LPWSTR name = nullptr;
        if (FAILED(r = role->GetId(&name))) return r;
        r = devices_->GetDevice(name, out);
        CoTaskMemFree(name);
        return r;
    }

    // Whether the default device for calls is another than the one for games.
    bool differs() {
        LPWSTR name[2] = {};
        for (int i = 0; i < 2; ++i) {
            Com<IMMDevice> d;
            if (SUCCEEDED(devices_->GetDefaultAudioEndpoint(flow_, i ? eConsole : eCommunications, &d.p))) d->GetId(&name[i]);
        }
        const bool r = name[0] && name[1] && std::wcscmp(name[0], name[1]) != 0;
        for (LPWSTR n : name) CoTaskMemFree(n);
        return r;
    }

    // Opens the device and moves its samples until it is no longer wanted, gone or no longer the default.
    HRESULT stream() {
        Com<IMMDevice> device;
        Com<IAudioClient> client;
        HRESULT r = default_device(&device.p);
        if (FAILED(r) || FAILED(r = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client.out()))) return r;
        Com<IAudioClient2> kind;
        if (SUCCEEDED(client->QueryInterface(__uuidof(IAudioClient2), kind.out()))) {
            AudioClientProperties p{};
            p.cbSize = sizeof p, p.eCategory = AudioCategory_GameChat;
            kind->SetClientProperties(&p);
        }
        const WAVEFORMATEXTENSIBLE f = audio::float_format(kRate, 1, 4);
        constexpr DWORD kFlags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                 AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        UINT32 buffer = 0;
        REFERENCE_TIME period = 100000;
        if (FAILED(r = client->Initialize(AUDCLNT_SHAREMODE_SHARED, kFlags, 0, 0, &f.Format, nullptr)) ||
            FAILED(r = client->GetBufferSize(&buffer)) || FAILED(r = client->SetEventHandle(event_)))
            return r;
        client->GetDevicePeriod(&period, nullptr);
        Com<IAudioCaptureClient> in;
        Com<IAudioRenderClient> out;
        r = flow_ == eCapture ? client->GetService(__uuidof(IAudioCaptureClient), in.out()) : client->GetService(__uuidof(IAudioRenderClient), out.out());
        if (FAILED(r)) return r;
        if (FAILED(r = client->Start())) return r;
        log("voice: %s: %s, %.1f ms period", what_, audio::device_name(device.p).c_str(), double(period) / 10000);
        failed_ = S_OK;
        const HANDLE task = audio::join_mmcss("Pro Audio");
        const uint32_t ahead = std::min<uint32_t>(buffer, uint32_t(2 * period * kRate / 10000000));
        while (go_on() && SUCCEEDED(r)) {
            r = in.p ? hear(in.p) : play(client.p, out.p, ahead);
            if (SUCCEEDED(r)) WaitForSingleObject(event_, 200);
        }
        client->Stop();
        if (task) AvRevertMmThreadCharacteristics(task);
        return r;
    }
    HRESULT hear(IAudioCaptureClient* in) {
        for (;;) {
            BYTE* p;
            UINT32 n;
            DWORD flags;
            HRESULT r = in->GetBuffer(&p, &n, &flags, nullptr, nullptr);
            if (r == AUDCLNT_S_BUFFER_EMPTY || FAILED(r)) return r;
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) quiet_.assign(std::max<size_t>(quiet_.size(), n), 0);
            said_.load()(flags & AUDCLNT_BUFFERFLAGS_SILENT ? quiet_.data() : reinterpret_cast<const float*>(p), n);
            if (FAILED(r = in->ReleaseBuffer(n))) return r;
        }
    }
    HRESULT play(IAudioClient* client, IAudioRenderClient* out, uint32_t ahead) {
        UINT32 held;
        HRESULT r = client->GetCurrentPadding(&held);
        if (FAILED(r) || held >= ahead) return r;
        BYTE* p;
        if (FAILED(r = out->GetBuffer(ahead - held, &p))) return r;
        wanted_.load()(reinterpret_cast<float*>(p), ahead - held);
        return out->ReleaseBuffer(ahead - held, 0);
    }

    void run(HANDLE looked) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), devices_.out());
        if (devices_.p) devices_->RegisterEndpointNotificationCallback(this);
        for (;;) {
            changed_ = false;
            Com<IMMDevice> device;
            present_ = devices_.p && SUCCEEDED(devices_->GetDefaultAudioEndpoint(flow_, eCommunications, &device.p));
            apart_ = present_ && differs();
            SetEvent(looked);
            if (!want_ || !present_) {
                WaitForSingleObject(event_, INFINITE);
                continue;
            }
            const HRESULT r = stream();
            if (SUCCEEDED(r)) continue;
            if (r != failed_)
                log("voice: %s can't be used (%08lx)%s", what_, static_cast<unsigned long>(r),
                    r == E_ACCESSDENIED ? ": Windows' privacy settings keep it from desktop apps" : "");
            failed_ = r;
            WaitForSingleObject(event_, 1000);
        }
    }

    const EDataFlow flow_;
    const char* const what_;
    const HANDLE event_;
    std::atomic<bool> want_{false}, changed_{false}, present_{false}, apart_{false};
    std::atomic<Said> said_{nullptr};
    std::atomic<Wanted> wanted_{nullptr};
    Com<IMMDeviceEnumerator> devices_;
    std::vector<float> quiet_;
    HRESULT failed_ = S_OK;
};
// (never destroyed: their threads run at exit)
Line& microphone_line() {
    static Line& l = *new Line(eCapture, "microphone");
    return l;
}
Line& headset_line() {
    static Line& l = *new Line(eRender, "headset");
    return l;
}
}  // namespace

bool microphone_present() { return microphone_line().present(); }
void microphone(bool on, Said said) { microphone_line().want(on, said, nullptr); }
void headset(bool on, Wanted wanted) { headset_line().want(on, nullptr, wanted); }
bool headset_apart() { return headset_line().apart(); }

}  // namespace d1::voice
