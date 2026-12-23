#pragma once
// What the game's sound output (audio_wasapi.cpp) and voice chat's devices (voice_wasapi.cpp) share of WASAPI.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
// (after initguid.h, so the interface ids are defined here)
#include <audioclient.h>
#include <audiopolicy.h>
#include <avrt.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>

#include <cstdint>
#include <string>

namespace d1::audio {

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

inline WAVEFORMATEXTENSIBLE float_format(uint32_t rate, uint32_t channels, DWORD mask) {
    WAVEFORMATEXTENSIBLE f{};
    f.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    f.Format.nChannels = WORD(channels);
    f.Format.nSamplesPerSec = rate;
    f.Format.wBitsPerSample = 32;
    f.Format.nBlockAlign = WORD(channels * 4);
    f.Format.nAvgBytesPerSec = rate * f.Format.nBlockAlign;
    f.Format.cbSize = sizeof f - sizeof f.Format;
    f.Samples.wValidBitsPerSample = 32;
    f.dwChannelMask = mask;
    f.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    return f;
}
inline std::string device_name(IMMDevice* d) {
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

inline HANDLE join_mmcss(const char* task) {
    DWORD index = 0;
    HANDLE h = AvSetMmThreadCharacteristicsA(task, &index);
    if (h) AvSetMmThreadPriority(h, AVRT_PRIORITY_HIGH);
    return h;
}

}  // namespace d1::audio
