#pragma once
#include "context.h"
#include "display.h"
#include <optional>

namespace d1::dx12 {
// One application window. Construct before starting recording workers,
// stop and join them before destruction. Resources outlive the display
// completion thread and all queued command lists.
class Runtime {
    Programs programs;
    static inline Runtime* installed = nullptr;
public:
    Device device;
    Geometry geometry;
    Pipelines pipelines;
    Display display;
    std::optional<MaterialIndex> materials;

    Runtime(HWND window, UINT width, UINT height, bool warp, bool vsync,
            std::istream& shaders, std::istream* textures = nullptr)
        : programs(shaders), device(window, width, height, warp), pipelines(device, programs),
          display(device, vsync) {
        if (textures) device.texture_index.load(*textures);
        installed = this;
    }
    ~Runtime();
    static Runtime& active() {
        if (!installed) throw std::logic_error("DX12 runtime not started");
        return *installed;
    }
};
}
