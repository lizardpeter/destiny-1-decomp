// Reading the game's packages directly: every shader in the game (first-launch shader compile).
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace d1::pkg {

struct ShaderEntry {
    uint32_t kind = 0;            // the header's subtype (32:<kind>, its payload 1:<kind>)
    uint16_t package = 0;
    uint32_t index = 0;           // header entry index in the package
    std::vector<uint8_t> header;  // the engine's shader object as stored (before the loader fixes it up)
    std::vector<uint8_t> code;    // the GCN program and its metadata
};

struct Scan {
    uint32_t packages = 0, bad_packages = 0, shaders = 0, external = 0, bad = 0;
    uint64_t bytes = 0;
    std::map<uint32_t, uint32_t> headers;  // per kind
};

// The newest patch of each package under <app0>/packages and <app0>/pkgcache ("<dir>/<name>_<patch>").
std::vector<std::string> package_names(const std::string& app0);

// Every shader header whose payload is in the same package. Needs the game image mapped (its decoder).
Scan scan_shaders(const std::string& app0, const std::function<void(const ShaderEntry&)>& each,
                  const std::function<bool(uint32_t kind)>& wanted = nullptr);

// The first-launch shader compile: every vertex and pixel shader in the packages translated and compiled
// into the renderer's caches, on background threads. Skipped when the caches already hold this build's.
void start_shader_precompile(const std::string& app0, const std::string& cache_dir);

}  // namespace d1::pkg
