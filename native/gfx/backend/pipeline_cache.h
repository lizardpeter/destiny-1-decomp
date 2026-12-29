// The driver's pipeline cache, kept on the disk between runs.
#pragma once
#include <string>

#include "vk/vk.h"

namespace d1::nb {
// From the file, if there is one (the driver checks that it is for this graphics card and driver). read: its size, 0 if none.
VkPipelineCache load_pipeline_cache(VkDevice device, const char* path, size_t& read);
// To the file: hundreds of MB. Any thread.
void save_pipeline_cache(VkDevice device, VkPipelineCache cache, const std::string& path);
}  // namespace d1::nb
