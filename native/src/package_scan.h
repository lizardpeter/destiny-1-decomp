// Reading the game's packages directly: every shader in the game (first-launch shader compile).
#pragma once
#include <atomic>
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

// Every shader header with its program (in the same package or another). Needs the game image mapped (its decoder).
// `share`: several threads scanning together, each taking the next package.
Scan scan_shaders(const std::string& app0, const std::function<void(const ShaderEntry&)>& each,
                  const std::function<bool(uint32_t kind)>& wanted = nullptr, std::atomic<size_t>* share = nullptr);

// Before the game starts: every vertex and pixel shader in the packages converted into the renderer's shader
// library, on every core; `progress` gets a line for the window. Returns at once when the library is complete
// (one conversion per build of the recompiler).
void convert_all_shaders(const std::string& app0, const std::string& cache_dir, const std::function<void(const char*)>& progress);
// Then, in the background: the driver's code for each of them. Skipped when the pipeline cache already has it.
void start_shader_precompile(const std::string& app0, const std::string& cache_dir);

}  // namespace d1::pkg
