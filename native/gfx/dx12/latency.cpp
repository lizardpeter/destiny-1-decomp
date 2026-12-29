// The makers' interfaces (latency.h), as their own headers declare them. Forge's gpu/dx12/src/latency.rs, in C++.
#include "latency.h"

#include <d3d12.h>
#include <wrl/client.h>

#include <string>

namespace d1::dx12 {
namespace {
using Microsoft::WRL::ComPtr;
using nb::LowLatency;

struct Library {
    HMODULE module = nullptr;
    ~Library() { if (module) FreeLibrary(module); }
    template <class F>
    bool find(F& f, const char* name) const { return (f = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(module, name)))) != nullptr; }
};

// NVIDIA Reflex, through NVAPI (part of the display driver). nvapi.h: NV_SET_SLEEP_MODE_PARAMS_V1, NV_LATENCY_MARKER_PARAMS_V1.
struct NvSleepMode {
    uint32_t version = sizeof(NvSleepMode) | 1 << 16;
    uint8_t low_latency = 0, boost = 0;
    uint32_t minimum_interval_us = 0;
    uint8_t use_markers = 0, use_min_queue_time = 0;
    uint8_t reserved[30] = {};
};
struct NvMarker {
    uint32_t version = sizeof(NvMarker) | 1 << 16;
    uint64_t frame = 0;
    int32_t marker = 0;
    uint64_t reserved0 = 0;
    uint8_t reserved[56] = {};
};
static_assert(sizeof(NvSleepMode) == 0x2c && sizeof(NvMarker) == 0x58);

class Reflex final : public LatencyDriver {
public:
    static std::unique_ptr<LatencyDriver> open(ID3D12Device* device, std::string& why) {
        auto made = std::make_unique<Reflex>();
        made->device_ = device;
        made->library_.module = LoadLibraryExW(L"nvapi64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        void* (*query)(uint32_t);
        int (*initialize)();
        if (!made->library_.module || !made->library_.find(query, "nvapi_QueryInterface")) return why = "no nvapi64.dll", nullptr;
        // (the numbers of nvapi_interface.h)
        const auto find = [&](auto& f, uint32_t id) { return (f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(query(id))) != nullptr; };
        if (!find(initialize, 0x0150e828) || !find(made->set_mode_, 0xac1ca9e0) || !find(made->sleep_, 0x852cd1d2) || !find(made->mark_, 0xd9984c05))
            return why = "this driver has no Reflex", nullptr;
        if (const int r = initialize()) return why = "NvAPI_Initialize says " + std::to_string(r), nullptr;
        if (!made->set(LowLatency::Off)) return why = "the driver refuses Reflex on this graphics card", nullptr;
        return made;
    }
    nb::LowLatencyFound has() const override { return {.reflex = true}; }
    bool set(LowLatency mode) override {
        NvSleepMode m;
        m.low_latency = nb::is_reflex(mode), m.boost = mode == LowLatency::ReflexBoost;
        return set_mode_(device_.Get(), &m) == 0;
    }
    bool sleep(uint64_t) override { return sleep_(device_.Get()) == 0; }
    void mark(uint64_t frame, Mark what) override {
        NvMarker m;
        m.frame = frame, m.marker = int32_t(what);
        mark_(device_.Get(), &m);
    }

private:
    Library library_;
    ComPtr<IUnknown> device_;
    int (*set_mode_)(IUnknown*, NvSleepMode*) = nullptr;
    int (*sleep_)(IUnknown*) = nullptr;
    int (*mark_)(IUnknown*, NvMarker*) = nullptr;
};

// AMD Radeon Anti-Lag 2: an interface of the display driver, as AMD's ffx_antilag2_dx12.h reaches it.
struct AntiLagState {  // APIData_v1
    uint32_t size = sizeof(AntiLagState), version = 1;
    uint32_t mode = 2;  // 1 on, 2 off
    const char* control = nullptr;
    uint32_t control_length = 0, max_fps = 0;
};
static_assert(sizeof(AntiLagState) == 32);
struct IAmdExtAntiLagApi : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE UpdateAntiLagState(void* state) = 0;
};
constexpr GUID kAntiLagApi = {0x44085fbe, 0xe839, 0x40c5, {0xbf, 0x38, 0x0e, 0xbc, 0x5a, 0xb4, 0xd0, 0xa6}};

class AntiLag final : public LatencyDriver {
public:
    static std::unique_ptr<LatencyDriver> open(ID3D12Device* device, std::string& why) {
        // (the driver loads it with the device; not there, not theirs)
        const HMODULE driver = GetModuleHandleW(L"amdxc64.dll");
        HRESULT(__cdecl * create)(IUnknown*, REFIID, void**) = nullptr;
        if (driver) create = reinterpret_cast<decltype(create)>(reinterpret_cast<void*>(GetProcAddress(driver, "AmdExtD3DCreateInterface")));
        auto made = std::make_unique<AntiLag>();
        made->device_ = device;
        if (!create || FAILED(create(device, kAntiLagApi, reinterpret_cast<void**>(made->api_.GetAddressOf()))) || !made->api_ || !made->set(LowLatency::Off))
            return why = "this driver has no Anti-Lag 2", nullptr;
        return made;
    }
    nb::LowLatencyFound has() const override { return {.anti_lag = true}; }
    bool set(LowLatency mode) override {
        AntiLagState s;
        s.mode = mode == LowLatency::AntiLag ? 1 : 2;
        return api_->UpdateAntiLagState(&s) == S_OK;
    }
    bool sleep(uint64_t) override { return SUCCEEDED(api_->UpdateAntiLagState(nullptr)); }

private:
    ComPtr<ID3D12Device> device_;
    ComPtr<IAmdExtAntiLagApi> api_;
};

// Intel Xe Low Latency: libxell.dll, Intel's library, next to the game (xell.h, xell_d3d12.h).
class Xell final : public LatencyDriver {
public:
    ~Xell() override { if (context_) destroy_(context_); }
    static std::unique_ptr<LatencyDriver> open(ID3D12Device* device, std::string& why) {
        auto made = std::make_unique<Xell>();
        made->device_ = device;
        Library& l = made->library_;
        l.module = LoadLibraryExW(L"libxell.dll", nullptr, LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
        int (*create)(ID3D12Device*, void**);
        if (!l.module) return why = "no libxell.dll next to the game", nullptr;
        if (!l.find(create, "xellD3D12CreateContext") || !l.find(made->set_mode_, "xellSetSleepMode") || !l.find(made->sleep_, "xellSleep") ||
            !l.find(made->mark_, "xellAddMarkerData") || !l.find(made->destroy_, "xellDestroyContext"))
            return why = "libxell.dll is another version", nullptr;
        if (const int r = create(device, &made->context_)) {
            made->context_ = nullptr;
            return why = r == -1 ? "this graphics card has no Xe Low Latency" : r == -2 ? "Xe Low Latency needs a newer Intel driver" : "xellD3D12CreateContext says " + std::to_string(r), nullptr;
        }
        return made;
    }
    nb::LowLatencyFound has() const override { return {.xell = true}; }
    bool set(LowLatency mode) override {
        const struct { uint32_t minimum_interval_us, flags; } m{0, mode == LowLatency::XeLL};
        return set_mode_(context_, &m) == 0;
    }
    bool sleep(uint64_t frame) override { return sleep_(context_, uint32_t(frame)) == 0; }
    void mark(uint64_t frame, Mark what) override { mark_(context_, uint32_t(frame), int(what)); }

private:
    Library library_;  // (gone after the context)
    ComPtr<ID3D12Device> device_;
    void* context_ = nullptr;
    int (*set_mode_)(void*, const void*) = nullptr;
    int (*sleep_)(void*, uint32_t) = nullptr;
    int (*mark_)(void*, uint32_t, int) = nullptr;
    int (*destroy_)(void*) = nullptr;
};
}  // namespace

std::unique_ptr<LatencyDriver> find_latency_driver(ID3D12Device* device, std::string& says) {
    // (by what each driver offers for this device, never by the card's name)
    std::string why[3];
    std::unique_ptr<LatencyDriver> found = Reflex::open(device, why[0]);
    if (!found) found = AntiLag::open(device, why[1]);
    if (!found) found = Xell::open(device, why[2]);
    says = found ? std::string("built in, ") + nb::low_latency_name(nb::low_latency_mode(nb::LowLatencyWish::Auto, found->has()))
                 : "built in (Reflex: " + why[0] + "; Anti-Lag 2: " + why[1] + "; Xe Low Latency: " + why[2] + ")";
    return found;
}

}  // namespace d1::dx12
