// The GPU device, its memory for buffers and images, and the renderer's start.
#include "renderer.h"

namespace d1::ng {

Renderer* g = nullptr;

bool Renderer::init(const Options& o) {
    opt = o;
    char err[512];
    int gpu = -1;
    if (const char* v = std::getenv("D1_GPU")) gpu = std::atoi(v);
    // window surface extensions when there is a window to present to
    WindowHandles wh;
    const char* inst_exts[3];
    uint32_t n_inst = 0;
    if (opt.window_handles && opt.window_handles(wh))
        n_inst = surface_instance_extensions(wh.type == WindowHandles::kWin32 ? WindowSystem::Win32 : WindowSystem::Xlib,
                                             inst_exts);
    else sc.failed = true;
    if (!sc.failed && !n_inst) {
        log("native renderer: the Vulkan loader has no window surface support; not presenting");
        sc.failed = true;
    }
    heap.init(ctx);
    images.init(ctx, heap, bindless);
    if (!create_context(ctx, gpu, inst_exts, n_inst, err, sizeof err)) {
        log("native renderer: %s", err);
        return false;
    }
    nb::DynamicState::has_depth_bounds = ctx.depth_bounds;
    log("native renderer: depth bounds test %s, unified image layouts %s", ctx.depth_bounds ? "yes" : "no (each shadow cascade covers the screen)", ctx.unified_layouts ? "yes" : "no");
    heap.video.init(ctx);
    nb::low_latency().open(ctx);
    if (const char* v = std::getenv("D1_NG_GPU_TIMING"); v && std::atoi(v)) {
        uint32_t n = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(ctx.gpu, &n, nullptr);
        std::vector<VkQueueFamilyProperties> families(n);
        vkGetPhysicalDeviceQueueFamilyProperties(ctx.gpu, &n, families.data());
        if (ctx.queue_family < n) timestamp_bits = families[ctx.queue_family].timestampValidBits;
        log("native renderer: GPU submission timestamp timing %s (%u bits, %.3f ns/tick)",
            timestamp_bits ? "enabled" : "unsupported", timestamp_bits, double(ctx.props.limits.timestampPeriod));
    }
    // command buffers: enough for a few frames of several submissions each
    subs.resize(256);  // ~30 submissions a frame, a few frames in flight
    for (uint32_t i = 0; i < subs.size(); ++i) {
        VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pci.queueFamilyIndex = ctx.queue_family;
        vkCreateCommandPool(ctx.device, &pci, nullptr, &subs[i].cpool);
        VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cai.commandPool = subs[i].cpool;
        cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cai.commandBufferCount = 1;
        vkAllocateCommandBuffers(ctx.device, &cai, &subs[i].cmd);
        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        vkCreateFence(ctx.device, &fci, nullptr, &subs[i].fence);
        idle_subs.push_back(uint32_t(subs.size() - 1 - i));
    }
    {
        VkSemaphoreTypeCreateInfo tci{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
        tci.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
        VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &tci};
        if (vkCreateSemaphore(ctx.device, &sci, nullptr, &timeline) != VK_SUCCESS) { log("native renderer: BLOCKER: no timeline semaphore"); return false; }
    }
    std::thread([this] { completion_loop(); }).detach();
    uint64_t ring_mb = 256;
    if (const char* v = std::getenv("D1_NG_RING_MB")) ring_mb = std::max<uint64_t>(64, std::strtoull(v, nullptr, 10));
    ring = make_buffer(ring_mb << 20, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                                          VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                                          VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, std::getenv("D1_NG_RING_SYSMEM") == nullptr);
    if (!ring.map) {
        log("native renderer: no host-visible memory for the %llu MiB upload ring", (unsigned long long)ring_mb);
        return false;
    }
    // placeholder textures for unbound slots (black, alpha 0) across all (TexDim, tex_kind) combinations
    begin_record();
    const VkFormat dummy_fmts[3] = {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_UINT, VK_FORMAT_R8G8B8A8_SINT};
    for (int k = 0; k < 4; ++k) {
        const auto dim = gcn::TexDim(k);
        for (int kind = 0; kind < 3; ++kind) {
            dummy[k][kind] = make_image(dummy_fmts[kind], 1, 1, 1, dim == gcn::TexDim::Cube ? 6 : 1, 1,
                                        dim == gcn::TexDim::Cube, dim == gcn::TexDim::Tex3D, false, false);
            if (!dummy[k][kind]) { log("native renderer: mandatory dummy image allocation failed"); return false; }
            VkClearColorValue zero{};
            VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, VK_REMAINING_ARRAY_LAYERS};
            vkCmdClearColorImage(rc().cmd, dummy[k][kind]->image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &r);
            VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vci.image = dummy[k][kind]->image;
            vci.viewType = view_type(dim);
            vci.format = dummy_fmts[kind];
            vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, dim == gcn::TexDim::Cube ? 6u : 1u};
            vkCreateImageView(ctx.device, &vci, nullptr, &dummy_views[k * 3 + kind]);
        }
    }
    submit_and_wait();
    VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    vkCreateSampler(ctx.device, &sci, nullptr, &dummy_sampler);
    // the bindless descriptor table (set 0: the backend's)
    if (!bindless.init(ctx, dummy_views, dummy_sampler)) return false;
    samplers.init(ctx, bindless);
    {
        const VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        // set 1: the draw's constant buffers, pushed with the draw (the vertex stage's API slots at bindings
        // 0-15, the pixel stage's at 16-31: recompile.h)
        VkDescriptorSetLayoutBinding cbb[32]{};
        for (uint32_t b = 0; b < 32; ++b)
            cbb[b] = {b, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, b < 16 ? VkShaderStageFlags(VK_SHADER_STAGE_VERTEX_BIT) : VkShaderStageFlags(VK_SHADER_STAGE_FRAGMENT_BIT), nullptr};
        VkDescriptorSetLayoutCreateInfo cbl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        cbl.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT;
        cbl.bindingCount = 32, cbl.pBindings = cbb;
        if (vkCreateDescriptorSetLayout(ctx.device, &cbl, nullptr, &cb_layout) != VK_SUCCESS) {
            log("native renderer: failed to create the constant-buffer descriptor set layout");
            return false;
        }
        // set 2: the colour attachments a draw reads in place (local reads), bound with the draw
        VkDescriptorSetLayoutBinding iab[gcn::kMaxLocalReadAttachments]{};
        for (uint32_t b = 0; b < gcn::kMaxLocalReadAttachments; ++b)
            iab[b] = {b, VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo ial{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        ial.bindingCount = gcn::kMaxLocalReadAttachments, ial.pBindings = iab;
        if (vkCreateDescriptorSetLayout(ctx.device, &ial, nullptr, &ia_layout) != VK_SUCCESS) {
            log("native renderer: failed to create the input-attachment descriptor set layout");
            return false;
        }
        const VkDescriptorSetLayout set_layouts[3] = {bindless.layout(), cb_layout, ia_layout};
        VkPushConstantRange pcr{stages, 0, gcn::kSlotWordsBytes};
        VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        plci.setLayoutCount = 3;
        plci.pSetLayouts = set_layouts;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (vkCreatePipelineLayout(ctx.device, &plci, nullptr, &pipe_layout) != VK_SUCCESS) {
            log("native renderer: failed to create bindless pipeline layout");
            return false;
        }
        // what an unbound constant buffer reads: zeros
        cb_zero = make_buffer(gcn::kConstBufferBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true, true);
        if (!cb_zero.map) {
            log("native renderer: no memory for the zero constant buffer");
            return false;
        }
        std::memset(cb_zero.map, 0, gcn::kConstBufferBytes);
        quad_ib = make_buffer(uint64_t(kQuadIndexQuads) * 6 * 4, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, true, true);
        if (!quad_ib.map) {
            log("native renderer: no memory for the quad index buffer");
            return false;
        }
        for (uint32_t q = 0; q < kQuadIndexQuads; ++q) {
            const uint32_t t[6] = {4 * q, 4 * q + 1, 4 * q + 2, 4 * q, 4 * q + 2, 4 * q + 3};
            std::memcpy(quad_ib.map + q * sizeof t, t, sizeof t);
        }
    }
    // pipeline cache from the last run (the driver checks it matches this GPU and driver)
    {
        std::vector<char> data;
        if (opt.pipeline_cache)
            if (FILE* f = std::fopen(opt.pipeline_cache, "rb")) {
                std::fseek(f, 0, SEEK_END);
                const long n = std::ftell(f);
                std::fseek(f, 0, SEEK_SET);
                if (n > 0) {
                    data.resize(size_t(n));
                    if (std::fread(data.data(), 1, data.size(), f) != data.size()) data.clear();
                }
                std::fclose(f);
            }
        VkPipelineCacheCreateInfo cci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
        cci.initialDataSize = data.size();
        cci.pInitialData = data.empty() ? nullptr : data.data();
        if (vkCreatePipelineCache(ctx.device, &cci, nullptr, &pcache) != VK_SUCCESS) {
            cci.initialDataSize = 0, cci.pInitialData = nullptr;
            vkCreatePipelineCache(ctx.device, &cci, nullptr, &pcache);
        }
        if (!data.empty()) log("native renderer: pipeline cache %.1f MiB from the last run", double(data.size()) / 1048576.0);
        load_pipeline_specs();
        shader_library.open(std::string(opt.pipeline_cache) + ".shaders");
        start_compile_threads();
    }

    opt.frames_in_flight = std::clamp(opt.frames_in_flight, 1u, 4u);
    log("native renderer: %s", ctx.pipeline_caps.c_str());
    log("native renderer: buffer reads past a binding return 0 (robustBufferAccess2; uniform ranges checked to %llu bytes)",
        (unsigned long long)ctx.robust_uniform_alignment);
    log("native renderer: %s, Vulkan %u.%u, %llu MiB upload ring (%s memory, type %u), %u frame%s in flight%s%s", ctx.name,
        VK_API_VERSION_MAJOR(ctx.api_version), VK_API_VERSION_MINOR(ctx.api_version), (unsigned long long)ring_mb,
        ring.type < ctx.memory.memoryTypeCount && (ctx.memory.memoryTypes[ring.type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
            ? "device-local" : "host",
        ring.type,
        opt.frames_in_flight, opt.frames_in_flight == 1 ? "" : "s", sc.failed ? "" : ", presenting to the window",
        opt.frames_dir ? ", writing frames" : "");
    // Command lists are recorded on the engine thread that closes them (record_list); the queue
    // thread submits them in the engine's order. Lists with memory writes (the GPU copy queue)
    // are still executed at submission.
    list_rec=true;
    log("native renderer: command lists recorded %s", list_rec ? "on the engine's threads as they end" : "at submission");
    start_loader();
    return true;
}

// The game's constant memory, imported so the GPU reads it in place (see cmem_base). A GPU without
// VK_EXT_external_memory_host, or one that refuses this memory, cannot run the game: 0 (a blocker).
uint64_t Renderer::constant_memory(void* base, uint64_t size) {
    std::lock_guard lk(m);
    if (cmem_size) return 0;
    auto refuse = [&](const char* why) {
        log("native renderer: BLOCKER: the GPU cannot read the game's constant memory in place: %s", why);
        return uint64_t(0);
    };
    if (!ctx.host_memory_import) return refuse("no VK_EXT_external_memory_host");
    const uint64_t a = std::max<uint64_t>(ctx.host_import_alignment, 1);
    if ((uint64_t(base) | size) & (a - 1)) return refuse("not aligned to the import alignment");
    VkMemoryHostPointerPropertiesEXT hp{VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT};
    if (vkGetMemoryHostPointerPropertiesEXT(ctx.device, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, base, &hp) != VK_SUCCESS)
        return refuse("vkGetMemoryHostPointerPropertiesEXT failed");
    VkExternalMemoryBufferCreateInfo ebi{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO};
    ebi.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &ebi};
    bci.size = size;
    bci.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(ctx.device, &bci, nullptr, &cmem_buf) != VK_SUCCESS) return refuse("vkCreateBuffer failed");
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(ctx.device, cmem_buf, &req);
    const uint32_t bits = req.memoryTypeBits & hp.memoryTypeBits;
    uint32_t type = heap.import_type(bits);  // (B0368)
    if (type == UINT32_MAX) {
        vkDestroyBuffer(ctx.device, cmem_buf, nullptr), cmem_buf = VK_NULL_HANDLE;
        return refuse("no host-coherent memory type for it");
    }
    VkImportMemoryHostPointerInfoEXT imp{VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT};
    imp.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
    imp.pHostPointer = base;
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &imp};
    mai.allocationSize = size;
    mai.memoryTypeIndex = type;
    if (vkAllocateMemory(ctx.device, &mai, nullptr, &cmem_mem) != VK_SUCCESS || vkBindBufferMemory(ctx.device, cmem_buf, cmem_mem, 0) != VK_SUCCESS) {
        if (cmem_mem) vkFreeMemory(ctx.device, cmem_mem, nullptr), cmem_mem = VK_NULL_HANDLE;
        vkDestroyBuffer(ctx.device, cmem_buf, nullptr), cmem_buf = VK_NULL_HANDLE;
        return refuse("importing it failed");
    }
    cmem_base = uint64_t(base), cmem_size = size;
    nb::camera_latch().open(ctx, heap, cmem_buf, cmem_base, size);
    log("native renderer: game constant memory at %p (%llu MiB) imported (memory type %u): draws read their constants in place",
        base, (unsigned long long)(size >> 20), type);
    return size;
}

Buffer Renderer::make_native_buffer(uint64_t size, VkBufferUsageFlags usage, VkMemoryPropertyFlags required,
                                   VkMemoryPropertyFlags preferred, bool mapped) {
    if (!size) return {};
    Buffer b;
    b.size=size;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size=size;
    bci.usage=usage;
    if(vkCreateBuffer(ctx.device,&bci,nullptr,&b.buf)!=VK_SUCCESS) return {};
    VkMemoryDedicatedRequirements dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
    VkMemoryRequirements2 req{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2,&dedicated};
    VkBufferMemoryRequirementsInfo2 info{VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2};
    info.buffer=b.buf;
    vkGetBufferMemoryRequirements2(ctx.device,&info,&req);
    VkMemoryDedicatedAllocateInfo dai{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
    dai.buffer=b.buf;
    // All these VkBuffers own their allocation, so dedicated allocation is
    // compatible with both required and preferred dedicated requirements.
    b.mem=heap.allocate(req.memoryRequirements,required,preferred,
                dedicated.requiresDedicatedAllocation||dedicated.prefersDedicatedAllocation ? &dai : nullptr,&b.type);
    if(!b.mem||vkBindBufferMemory(ctx.device,b.buf,b.mem,0)!=VK_SUCCESS) {
        free_buffer(b);
        return {};
    }
    if(mapped) {
        void* p=nullptr;
        if(vkMapMemory(ctx.device,b.mem,0,VK_WHOLE_SIZE,0,&p)!=VK_SUCCESS||!p) {
            free_buffer(b);
            return {};
        }
        b.map=static_cast<uint8_t*>(p);
    }
    return b;
}

Buffer Renderer::make_buffer(uint64_t size,VkBufferUsageFlags usage,bool host,bool prefer_device) {
    const VkMemoryPropertyFlags hv=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    return make_native_buffer(size,usage,host?hv:0,
                              (!host||prefer_device)?VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT:0,host);
}

void Renderer::destroy_image(Image* img) {
    if (!img) return;
    images.destroy(*img);
}

void Renderer::free_buffer(Buffer& b) {
    if (b.map && b.mem) vkUnmapMemory(ctx.device, b.mem);
    if (b.buf) vkDestroyBuffer(ctx.device, b.buf, nullptr);
    if (b.mem) vkFreeMemory(ctx.device, b.mem, nullptr);
    b = Buffer{};
}

std::unique_ptr<Image> Renderer::make_image(VkFormat f, uint32_t w, uint32_t h, uint32_t d, uint32_t layers,
                                            uint32_t levels, bool cube, bool is3d, bool depth, bool stencil) {
    auto img = std::make_unique<Image>();
    nb::ImageTimes t;
    const bool ok = images.create(*img, {f, w, h, d, layers, levels, cube, is3d, depth, stencil}, rc().cmd, t);
    st.t_vkimg += t.create, st.t_heap += t.memory, st.t_bind += t.bind;
    return ok ? std::move(img) : nullptr;
}

ViewHandle Renderer::view(Image* img, VkImageViewType type, VkComponentMapping comp, uint32_t base_level,
                          bool depth_aspect, bool stencil_aspect) {
    return images.sampled_view(*img, type, comp, base_level, depth_aspect, stencil_aspect);
}

}  // namespace d1::ng
