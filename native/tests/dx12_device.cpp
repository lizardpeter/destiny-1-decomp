// Windows integration. Run in the directory containing the three generated DXIL files.
#include "../gfx/dx12/device.h"
#include <cstdio>
#include <fstream>
#include <stdexcept>
using namespace d1::dx12;
struct Shader {
    std::vector<char> bytes;
    explicit Shader(const char* name) {
        std::ifstream f(name, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(f), {});
        if (bytes.empty()) throw std::runtime_error(name);
    }
    operator D3D12_SHADER_BYTECODE() const { return {bytes.data(), bytes.size()}; }
};

int main(int argc, char** argv) try {
    bool warp = argc == 2 && !std::strcmp(argv[1], "--warp");
    HWND window = CreateWindowExW(0, L"STATIC", L"D1 DX12", WS_OVERLAPPEDWINDOW, 0, 0, 320, 240,
                                  nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!window) return 1;
    {
        Device device(window, 128, 128, warp);
        const float positions[][4] = {{-0.75f,-0.75f,0,1}, {0,0.75f,0,1}, {0.75f,-0.75f,0,1}};
        const uint16_t indices[] = {0,1,2};
        auto vb = device.buffer(sizeof positions, D3D12_HEAP_TYPE_UPLOAD, positions);
        auto ib = device.buffer(sizeof indices, D3D12_HEAP_TYPE_UPLOAD, indices);
        Mesh mesh{{vb.resource->GetGPUVirtualAddress(), vb.bytes, 16},
                  {ib.resource->GetGPUVirtualAddress(), ib.bytes, DXGI_FORMAT_R16_UINT}};
        d1::NativeFixedState state{};
        state.write_mask = 15;
        D3D12_INPUT_ELEMENT_DESC layout[] = {{"TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT}};
        Shader vs("mesh.dxil"), ps("color.dxil"), sample("sample.dxil");
        auto solid = device.pipeline(vs, ps, layout, state);
        auto textured = device.pipeline(vs, sample, layout, state);
        ComPtr<ID3D12Resource> texture;
        std::array<UINT, 32> slots{};
        slots[16] = 7;
        const float red[64] = {1,0,0,1};
        auto tint = device.buffer(sizeof red, D3D12_HEAP_TYPE_UPLOAD, red);
        std::array<D3D12_CONSTANT_BUFFER_VIEW_DESC, 32> constants{};
        constants[16] = {tint.resource->GetGPUVirtualAddress(), tint.bytes};
        const float clear[] = {0,0,1,1};
        for (UINT i = 0; i < 12; ++i) {
            UINT size = i < 6 ? 128 : 97;
            device.resize(size, size);
            device.begin(clear);
            if (!i) texture = device.upload_rgba(7, 1, 1, std::array<uint32_t,1>{0xff00ff00});
            device.bind(slots);
            device.constants(constants, 1u << 16);
            if (i & 1) mesh.indices = {};
            else mesh.indices = {ib.resource->GetGPUVirtualAddress(), ib.bytes, DXGI_FORMAT_R16_UINT};
            device.draw(i & 1 ? textured.Get() : solid.Get(), mesh, 3, 1, 0, 0);
            if (i % 6 < 4) {
                device.present(false);
                continue;
            }
            auto pixels = device.buffer(device.pitch() * size, D3D12_HEAP_TYPE_READBACK);
            device.present(false, &pixels);
            void* ptr;
            check(pixels.resource->Map(0, nullptr, &ptr));
            auto p = static_cast<const uint32_t*>(ptr);
            uint32_t edge = p[0], center = p[size / 2 * (device.pitch() / 4) + size / 2];
            D3D12_RANGE none{};
            pixels.resource->Unmap(0, &none);
            if (edge != 0xffff0000 || center != (i & 1 ? 0xff00ff00 : 0xff0000ff)) {
                std::fprintf(stderr, "frame %u: edge %08x center %08x\n", i, edge, center);
                return 2;
            }
        }
        device.drain();
    }
    DestroyWindow(window);
    if (GetModuleHandleW(L"vulkan-1.dll")) return 3;
    std::puts("DX12 mesh, texture, clear, resize and readback passed");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 4;
}
