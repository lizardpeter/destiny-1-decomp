#pragma once
#include "device.h"
#include "latency.h"
#include "../../src/frame_line.h"
#include "native_submission.h"
#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <exception>

namespace d1::dx12 {
// One display for the game's main window. The submission thread owns the
// swapchain. The completion thread waits on D3D12 fences, never on DXGI.
class Display {
public:
    explicit Display(Device&, bool vsync);
    ~Display();
    Display(const Display&) = delete;
    static Display& active();
    Device& device;
    frame_latency::FrameLine line;
    std::string latency_modes;  // which there are, for the log
    Latency latency;
    bool follow_settings = false;
    void present(int64_t arg, uint32_t* label, uint32_t value, Buffer* pixels = nullptr);
    NativeFlipCompletion status();
    void wait_event();
    void wait_flip(uint64_t tsc);
    void drain();
    uint64_t finished();
    void wait_gpu(uint64_t seen, uint32_t us);
private:
    struct Pending {
        uint64_t fence;
        int64_t arg;
        uint32_t* label;
        uint32_t value;
        bool interrupt;
        UINT frame;
        frame_latency::FrameLine::Frame sample;
    };
    void run();
    void check_worker() const;
    bool vsync;
    std::mutex lock;
    std::condition_variable changed;
    std::array<Pending, Device::count> pending{};
    uint64_t sent = 0, done = 0;
    NativeFlipCompletion flip{-1,0,0,0};
    bool stopping = false;
    unsigned events = 0;
    std::exception_ptr failed;
    std::thread worker;
};
}
