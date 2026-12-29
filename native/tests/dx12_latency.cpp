// The low latency modes on Direct3D 12 (gfx/dx12/latency.h) with a driver played here: which mode a setting comes to, the
// calls of a frame in order, a change of mode, and a driver that stops answering.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

#include "../gfx/dx12/latency.h"

using namespace d1;
using namespace d1::dx12;
using enum nb::LowLatencyWish;

static std::string calls;
struct Played : LatencyDriver {
    nb::LowLatencyFound found;
    bool answers = true;
    explicit Played(nb::LowLatencyFound f) : found(f) {}
    nb::LowLatencyFound has() const override { return found; }
    bool set(nb::LowLatency m) override { return calls += std::string("[") + nb::low_latency_name(m) + "]", true; }
    bool sleep(uint64_t f) override { return calls += "sleep" + std::to_string(f) + " ", answers; }
    void mark(uint64_t f, Mark m) override { calls += std::to_string(int(m)) + "@" + std::to_string(f) + " "; }
};
static void check(const char* what, const std::string& got, const std::string& wanted) {
    if (got != wanted) std::printf("%s: %s, wanted %s\n", what, got.c_str(), wanted.c_str()), std::exit(1);
}

int main() {
    const auto mode = [](nb::LowLatencyWish w, nb::LowLatencyFound f) { return std::string(nb::low_latency_name(nb::low_latency_mode(w, f))); };
    check("auto, nothing", mode(Auto, {}), "built in");
    check("auto, Intel", mode(Auto, {.xell = true}), "built in");
    check("boost, NVIDIA", mode(ReflexBoost, {.reflex = true}), "NVIDIA Reflex + Boost");
    check("boost, AMD", mode(ReflexBoost, {.anti_lag = true}), "built in");
    check("off, NVIDIA", mode(Off, {.reflex = true}), "off");
    check("the setting", mode(nb::low_latency_wish("xell"), {.xell = true}), "Intel Xe Low Latency");
    {
        auto made = std::make_unique<Played>(nb::LowLatencyFound{.reflex = true});
        Played& driver = *made;
        Latency l(std::move(made));
        l.wish(Reflex);
        check("held", l.start(1) ? "yes" : "no", "yes");
        l.mark(1, Mark::simulation_end), l.mark(1, Mark::submit_start), l.mark(0, Mark::present_start);
        check("a frame", std::exchange(calls, ""), "[NVIDIA Reflex]sleep1 0@1 6@1 1@1 2@1 ");
        l.wish(ReflexBoost), l.start(2);
        check("boost", std::exchange(calls, ""), "[NVIDIA Reflex + Boost]sleep2 0@2 6@2 ");
        l.wish(BuiltIn);
        check("not held", l.start(3) ? "yes" : "no", "no");
        l.mark(3, Mark::submit_start);
        check("built in", std::exchange(calls, ""), "[off]");
        l.wish(Reflex), driver.answers = false;
        check("no answer", l.start(4) ? "yes" : "no", "no");
        check("then", nb::low_latency_name(l.mode()), "built in");
        l.start(5), l.mark(5, Mark::submit_start);
        check("not asked again", std::exchange(calls, ""), "[NVIDIA Reflex]sleep4 ");
    }
    {
        Latency l(std::make_unique<Played>(nb::LowLatencyFound{.xell = true}));
        l.wish(XeLL);
        l.start(1);
    }
    check("switched off at the end", std::exchange(calls, ""), "[Intel Xe Low Latency]sleep1 0@1 6@1 [off]");
    std::puts("DX12 low latency modes passed");
}
