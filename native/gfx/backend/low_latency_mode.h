// The low latency modes by name, and which one a setting comes to on a graphics card: the same for Vulkan (low_latency.h)
// and Direct3D 12 (dx12/latency.h).
#pragma once
#include <cstdint>
#include <string_view>

namespace d1::nb {

enum class LowLatency : uint8_t { Off, BuiltIn, Reflex, ReflexBoost, AntiLag, XeLL };  // Boost: and the GPU's clocks kept up
enum class LowLatencyWish : uint8_t { Auto, Off, BuiltIn, Reflex, ReflexBoost, AntiLag, XeLL };

// What the driver has.
struct LowLatencyFound { bool reflex = false, anti_lag = false, xell = false; };

// The setting's text (low_latency in d1-native.cfg).
inline LowLatencyWish low_latency_wish(std::string_view s) {
    return s == "off"            ? LowLatencyWish::Off
           : s == "built-in"     ? LowLatencyWish::BuiltIn
           : s == "reflex"       ? LowLatencyWish::Reflex
           : s == "reflex-boost" ? LowLatencyWish::ReflexBoost
           : s == "anti-lag"     ? LowLatencyWish::AntiLag
           : s == "xell"         ? LowLatencyWish::XeLL
                                 : LowLatencyWish::Auto;
}
// Auto, or a mode the card hasn't, is our own timing. It holds under a vendor's mode as well: those shorten the driver's queue, and
// this engine hands the GPU a frame only when it is done with the last, so there is none to shorten.
inline LowLatency low_latency_mode(LowLatencyWish wish, LowLatencyFound has) {
    if (wish == LowLatencyWish::Off) return LowLatency::Off;
    if (wish == LowLatencyWish::ReflexBoost && has.reflex) return LowLatency::ReflexBoost;
    if (wish == LowLatencyWish::AntiLag && has.anti_lag) return LowLatency::AntiLag;
    if (wish == LowLatencyWish::XeLL && has.xell) return LowLatency::XeLL;
    if (wish == LowLatencyWish::Reflex && has.reflex) return LowLatency::Reflex;
    return LowLatency::BuiltIn;
}
inline const char* low_latency_name(LowLatency mode) {
    switch (mode) {
    case LowLatency::Off: return "off";
    case LowLatency::BuiltIn: return "built in";
    case LowLatency::Reflex: return "NVIDIA Reflex";
    case LowLatency::ReflexBoost: return "NVIDIA Reflex + Boost";
    case LowLatency::AntiLag: return "AMD Anti-Lag 2";
    case LowLatency::XeLL: return "Intel Xe Low Latency";
    }
    return "";
}
inline bool is_reflex(LowLatency m) { return m == LowLatency::Reflex || m == LowLatency::ReflexBoost; }

}  // namespace d1::nb
