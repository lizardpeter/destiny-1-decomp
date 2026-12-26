#include "../gfx/dx12/patch_library.h"
#include <iostream>
#include <sstream>

int main(int argc, char** argv) try {
    if (argc != 3)
        return 2;
    std::ifstream file(argv[1], std::ios::binary);
    d1::dx12::Programs raster(file);
    std::ifstream input(argv[2], std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(input), {}};
    std::istringstream complete(bytes);
    d1::dx12::PatchLibrary patches(complete, raster);
    std::cout << patches.size() << " patch techniques verified\n";
    auto reject = [&](std::string data) {
        std::istringstream bad(data);
        try {
            d1::dx12::PatchLibrary broken(bad, raster);
        } catch (const std::exception&) {
            return;
        }
        throw std::runtime_error("accepted corrupt patch library");
    };
    reject(bytes.substr(0, bytes.size() - 1));
    reject(bytes + 'x');
    // Mislabel the first DXIL container and corrupt the last domain index.
    auto first = bytes;
    first.at(16 + offsetof(d1::dx12::ProgramHeader, stage)) = 4;
    reject(first);
    bytes.replace(bytes.size() - 12, 4, 4, '\0');
    reject(bytes);
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
