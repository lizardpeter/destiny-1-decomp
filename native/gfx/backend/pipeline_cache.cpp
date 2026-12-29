#include "pipeline_cache.h"

#include <cstdio>
#include <vector>

namespace d1::nb {
using namespace vk;

VkPipelineCache load_pipeline_cache(VkDevice device, const char* path, size_t& read) {
    std::vector<char> data;
    if (FILE* f = path ? std::fopen(path, "rb") : nullptr) {
        std::fseek(f, 0, SEEK_END);
        const long n = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (n > 0) data.resize(size_t(n));
        if (std::fread(data.data(), 1, data.size(), f) != data.size()) data.clear();
        std::fclose(f);
    }
    read = data.size();
    VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    ci.initialDataSize = data.size(), ci.pInitialData = data.empty() ? nullptr : data.data();
    VkPipelineCache cache = VK_NULL_HANDLE;
    if (vkCreatePipelineCache(device, &ci, nullptr, &cache) == VK_SUCCESS) return cache;
    ci.initialDataSize = 0, ci.pInitialData = nullptr;
    return vkCreatePipelineCache(device, &ci, nullptr, &cache) == VK_SUCCESS ? cache : VK_NULL_HANDLE;
}

void save_pipeline_cache(VkDevice device, VkPipelineCache cache, const std::string& path) {
    size_t n = 0;
    std::vector<char> data;
    if (vkGetPipelineCacheData(device, cache, &n, nullptr) != VK_SUCCESS || !n) return;
    data.resize(n);
    if (vkGetPipelineCacheData(device, cache, &n, data.data()) != VK_SUCCESS || !n) return;
    const std::string tmp = path + ".tmp";
    FILE* const f = std::fopen(tmp.c_str(), "wb");
    if (!f) return;
    const bool ok = std::fwrite(data.data(), 1, n, f) == n;
    std::fclose(f);
    if (ok) std::remove(path.c_str()), std::rename(tmp.c_str(), path.c_str());
}

}  // namespace d1::nb
