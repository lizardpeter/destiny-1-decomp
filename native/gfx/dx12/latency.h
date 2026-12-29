// The graphics card makers' low latency modes on Direct3D 12: NVIDIA Reflex (and Boost), AMD Anti-Lag 2, Intel Xe Low
// Latency. The driver holds the game back at a frame's start, before it reads its input, by what the marks each frame
// leaves on its way tell it. Without one, frame_line.h's own timing does.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include "../backend/low_latency_mode.h"

struct ID3D12Device;

namespace d1::dx12 {

// A frame's way. (NVAPI's and XeLL's numbers.)
enum class Mark : int { simulation_start = 0, simulation_end = 1, submit_start = 2, submit_end = 3, present_start = 4, present_end = 5, input = 6 };

// One maker's interface. Every call says whether it went well.
class LatencyDriver {
public:
    virtual ~LatencyDriver() = default;
    virtual nb::LowLatencyFound has() const = 0;
    virtual bool set(nb::LowLatency mode) = 0;  // one that it has, or Off
    virtual bool sleep(uint64_t frame) = 0;     // returns when the frame may begin
    virtual void mark(uint64_t, Mark) {}
};
// The one that this device's driver offers; null: none. says: which, or why not, for the log.
std::unique_ptr<LatencyDriver> find_latency_driver(ID3D12Device* device, std::string& says);

class Latency {
public:
    explicit Latency(std::unique_ptr<LatencyDriver> driver = nullptr) : driver_(std::move(driver)) {}
    ~Latency() { if (driver_ && vendor(mode_)) driver_->set(nb::LowLatency::Off); }
    void wish(nb::LowLatencyWish w) { wish_ = w; }
    nb::LowLatencyFound has() const { return driver_ && !failed_ ? driver_->has() : nb::LowLatencyFound{}; }
    nb::LowLatency mode() const { return nb::low_latency_mode(wish_, has()); }
    // The main loop, right before a frame reads its input. True: the driver decided how long that waited.
    bool start(uint64_t frame) {
        const nb::LowLatency now = mode(), before = mode_;
        if (now != before && driver_ && (vendor(now) || vendor(before)) && !driver_->set(vendor(now) ? now : nb::LowLatency::Off)) return failed_ = true, mode_ = nb::LowLatency::Off, false;
        mode_ = now;
        if (!vendor(now)) return false;
        if (!driver_->sleep(frame)) return failed_ = true, mode_ = nb::LowLatency::Off, false;
        mark(frame, Mark::simulation_start), mark(frame, Mark::input);
        return true;
    }
    // Any thread. Frame 0 is none of the game's.
    void mark(uint64_t frame, Mark what) const {
        if (frame && vendor(mode_)) driver_->mark(frame, what);
    }

private:
    static bool vendor(nb::LowLatency m) { return m != nb::LowLatency::Off && m != nb::LowLatency::BuiltIn; }
    const std::unique_ptr<LatencyDriver> driver_;
    std::atomic<nb::LowLatencyWish> wish_{nb::LowLatencyWish::Auto};
    std::atomic<nb::LowLatency> mode_{nb::LowLatency::Off};  // the last start()'s
    std::atomic<bool> failed_{false};                        // it said no: not asked again
};

}  // namespace d1::dx12
