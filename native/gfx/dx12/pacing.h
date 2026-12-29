// The low latency mode of the running game (latency.h), for the settings and the overlay.
#pragma once
#include "../backend/low_latency_mode.h"

namespace d1::dx12 {
void low_latency_wish(nb::LowLatencyWish wish);
nb::LowLatency low_latency_mode();
nb::LowLatencyFound low_latency_found();
}
