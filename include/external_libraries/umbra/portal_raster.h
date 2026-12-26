// Umbra's projected portal. Layouts from 00f5f4cb and 00f61620.
#pragma once

#include "external_libraries/umbra/portal_coverage.h"

namespace umbra {

// Four corners in winding order. Each edge gets the same displacement
// for both ends when the corresponding dot product is positive.
struct alignas(16) PortalQuad {
    float x[4], y[4], w[4], displacement[4];
};
struct alignas(16) PortalDirections {
    float x[4], y[4], w[4];
};
static_assert(offsetof(PortalQuad, displacement) == 0x30 && sizeof(PortalQuad) == 0x40);
static_assert(offsetof(PortalDirections, w) == 0x20 && sizeof(PortalDirections) == 0x30);

D1_GAME_ABI void init_raster_constants();
D1_GAME_ABI bool raster_portal(Coverage* dst, const PixelRect* rect, const PortalQuad* quad,
                              const PortalDirections* directions, const Coverage* src);

}  // namespace umbra
