// Vulkan loader and device creation for the native renderer. See vk.h.
#include "vk.h"

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace d1::D1_VK_SPACE {

#define D1_VK_DEFINE(f) PFN_##f f = nullptr;
D1_VK_GLOBAL_FUNCS(D1_VK_DEFINE)
D1_VK_INSTANCE_FUNCS(D1_VK_DEFINE)
D1_VK_DEVICE_FUNCS(D1_VK_DEFINE)
D1_VK_OPTIONAL_DEVICE_FUNCS(D1_VK_DEFINE)
#undef D1_VK_DEFINE

namespace {

PFN_vkGetInstanceProcAddr g_gipa = nullptr;

bool open_loader() {
    if (g_gipa) return true;
#ifdef _WIN32
    HMODULE lib = LoadLibraryA("vulkan-1.dll");
    if (!lib) return false;
    g_gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(reinterpret_cast<void*>(GetProcAddress(lib, "vkGetInstanceProcAddr")));
#else
    void* lib = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!lib) lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return false;
    g_gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(lib, "vkGetInstanceProcAddr"));
#endif
    if (!g_gipa) return false;
#define D1_VK_LOAD(f) f = reinterpret_cast<PFN_##f>(g_gipa(VK_NULL_HANDLE, #f));
    D1_VK_GLOBAL_FUNCS(D1_VK_LOAD)
#undef D1_VK_LOAD
    return vkCreateInstance != nullptr;
}

bool has_extension(const std::vector<VkExtensionProperties>& list, const char* name) {
    for (auto& e : list)
        if (std::strcmp(e.extensionName, name) == 0) return true;
    return false;
}

}  // namespace

uint32_t find_memory_type(const Context& ctx, uint32_t type_bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < ctx.memory.memoryTypeCount; ++i)
        if ((type_bits >> i & 1) && (ctx.memory.memoryTypes[i].propertyFlags & want) == want) return i;
    return UINT32_MAX;
}

bool create_context(Context& ctx, int gpu_index, const char** inst_exts, uint32_t num_inst_exts, char* err,
                    size_t err_size) {
    auto fail = [&](const char* fmt, auto... args) {
        std::snprintf(err, err_size, fmt, args...);
        return false;
    };
    if (!open_loader()) return fail("no Vulkan loader (vulkan-1.dll / libvulkan.so.1)");
    uint32_t loader_version = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion) vkEnumerateInstanceVersion(&loader_version);
    // An older loader still passes a 1.4 request through to a 1.4 driver; what matters is
    // the device's version, checked below.
    (void)loader_version;

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Destiny (d1-native)";
    app.pEngineName = "d1-native";
    app.apiVersion = VK_API_VERSION_1_4;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    ici.enabledExtensionCount = num_inst_exts;
    ici.ppEnabledExtensionNames = inst_exts;
    const char* validation = "VK_LAYER_KHRONOS_validation";
    // D1_VK_VALIDATION=sync: synchronisation validation only (hazards between commands), core checks off.
    std::vector<const char*> inst_ext_list(inst_exts, inst_exts + num_inst_exts);
    VkValidationFeatureEnableEXT sync_enable = VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
    VkValidationFeatureDisableEXT core_disable = VK_VALIDATION_FEATURE_DISABLE_CORE_CHECKS_EXT;
    VkValidationFeaturesEXT features{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT};
    if (const char* v = std::getenv("D1_VK_VALIDATION")) {
        ici.enabledLayerCount = 1;
        ici.ppEnabledLayerNames = &validation;
        if (std::strcmp(v, "sync") == 0) {
            features.enabledValidationFeatureCount = 1;
            features.pEnabledValidationFeatures = &sync_enable;
            features.disabledValidationFeatureCount = 1;
            features.pDisabledValidationFeatures = &core_disable;
            inst_ext_list.push_back(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
            ici.pNext = &features;
            ici.enabledExtensionCount = uint32_t(inst_ext_list.size());
            ici.ppEnabledExtensionNames = inst_ext_list.data();
        }
    }
    if (vkCreateInstance(&ici, nullptr, &ctx.instance) != VK_SUCCESS) return fail("vkCreateInstance failed");
#define D1_VK_LOAD(f) f = reinterpret_cast<PFN_##f>(g_gipa(ctx.instance, #f));
    D1_VK_INSTANCE_FUNCS(D1_VK_LOAD)
#undef D1_VK_LOAD

    uint32_t n = 0;
    vkEnumeratePhysicalDevices(ctx.instance, &n, nullptr);
    std::vector<VkPhysicalDevice> gpus(n);
    vkEnumeratePhysicalDevices(ctx.instance, &n, gpus.data());
    if (gpus.empty()) return fail("no Vulkan GPU");
    VkPhysicalDevice pick = VK_NULL_HANDLE;
    if (gpu_index >= 0 && uint32_t(gpu_index) < gpus.size()) pick = gpus[size_t(gpu_index)];
    for (VkPhysicalDeviceType want : {VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU,
                                      VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU, VK_PHYSICAL_DEVICE_TYPE_CPU})
        for (auto g : gpus) {
            if (pick) break;
            VkPhysicalDeviceProperties2 p{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
            vkGetPhysicalDeviceProperties2(g, &p);
            if (p.properties.deviceType == want && p.properties.apiVersion >= VK_API_VERSION_1_4) pick = g;
        }
    if (!pick) return fail("no GPU with Vulkan 1.4 (update the graphics driver)");
    ctx.gpu = pick;

    VkPhysicalDeviceSubgroupProperties subgroup{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
    VkPhysicalDeviceFloatControlsProperties floats{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FLOAT_CONTROLS_PROPERTIES};
    subgroup.pNext = &floats;
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &subgroup};
    vkGetPhysicalDeviceProperties2(pick, &props);
    ctx.props = props.properties;
    ctx.api_version = props.properties.apiVersion;
    ctx.special_floats = floats.shaderSignedZeroInfNanPreserveFloat32;
    std::snprintf(ctx.name, sizeof ctx.name, "%s", props.properties.deviceName);
    vkGetPhysicalDeviceMemoryProperties(pick, &ctx.memory);
    if (props.properties.apiVersion < VK_API_VERSION_1_4) return fail("%s supports only Vulkan %u.%u", ctx.name,
                                                                      VK_API_VERSION_MAJOR(ctx.api_version),
                                                                      VK_API_VERSION_MINOR(ctx.api_version));
    if (!(subgroup.supportedOperations & VK_SUBGROUP_FEATURE_QUAD_BIT) ||
        !(subgroup.supportedStages & VK_SHADER_STAGE_FRAGMENT_BIT))
        return fail("%s lacks quad subgroup operations in fragment shaders", ctx.name);

    // features
    VkPhysicalDeviceVulkan14Features f14{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES};
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &f14};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13};
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f12};
    VkPhysicalDeviceConditionalRenderingFeaturesEXT fcr{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CONDITIONAL_RENDERING_FEATURES_EXT};
    VkPhysicalDeviceRobustness2FeaturesEXT frb{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT};
    fcr.pNext = &frb;
    f14.pNext = &fcr;
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f11};
    vkGetPhysicalDeviceFeatures2(pick, &f);
    const char* missing = nullptr;
    if (!f13.dynamicRendering) missing = "dynamicRendering";
    else if (!f13.synchronization2) missing = "synchronization2";
    else if (!f13.shaderDemoteToHelperInvocation) missing = "shaderDemoteToHelperInvocation";
    else if (!f13.maintenance4) missing = "maintenance4";
    else if (!f12.timelineSemaphore) missing = "timelineSemaphore";
    else if (!f12.descriptorIndexing) missing = "descriptorIndexing";
    else if (!f12.descriptorBindingPartiallyBound) missing = "descriptorBindingPartiallyBound";
    else if (!f12.descriptorBindingSampledImageUpdateAfterBind) missing = "descriptorBindingSampledImageUpdateAfterBind";
    else if (!f12.descriptorBindingUpdateUnusedWhilePending) missing = "descriptorBindingUpdateUnusedWhilePending";
    else if (!f14.maintenance5) missing = "maintenance5";
    else if (!f14.dynamicRenderingLocalRead) missing = "dynamicRenderingLocalRead";  // attachments read in place (Vulkan 1.4 requires it)
    else if (!f.features.shaderImageGatherExtended) missing = "shaderImageGatherExtended";
    else if (!f.features.shaderSampledImageArrayDynamicIndexing) missing = "shaderSampledImageArrayDynamicIndexing";
    // GCN buffer reads are bounds-checked against the V#: past its end a load returns 0, and the game's
    // shaders rely on it (constant reads past a constant buffer). robustBufferAccess alone lets such a
    // read return any data in the buffer; the constant buffers are ranges of the game's constant memory,
    // so a GPU that does that (most do; lavapipe returns 0) reads the neighbouring constants instead.
    else if (!f.features.robustBufferAccess) missing = "robustBufferAccess";
    else if (!frb.robustBufferAccess2) missing = "robustBufferAccess2 (VK_EXT_robustness2)";
    if (missing) return fail("%s lacks the Vulkan feature %s", ctx.name, missing);
    ctx.host_image_copy = f14.hostImageCopy;
    ctx.max_anisotropy = f.features.samplerAnisotropy ? ctx.props.limits.maxSamplerAnisotropy : 0.0f;

    // enable exactly what we use
    VkPhysicalDeviceVulkan14Features e14{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES};
    e14.maintenance5 = VK_TRUE;
    e14.maintenance6 = f14.maintenance6;
    e14.hostImageCopy = f14.hostImageCopy;
    e14.dynamicRenderingLocalRead = f14.dynamicRenderingLocalRead;
    VkPhysicalDeviceVulkan13Features e13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &e14};
    e13.dynamicRendering = VK_TRUE;
    e13.synchronization2 = VK_TRUE;
    e13.shaderDemoteToHelperInvocation = VK_TRUE;
    e13.maintenance4 = VK_TRUE;
    VkPhysicalDeviceVulkan12Features e12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &e13};
    e12.timelineSemaphore = VK_TRUE;
    e12.scalarBlockLayout = f12.scalarBlockLayout;
    e12.descriptorIndexing = VK_TRUE;
    e12.shaderSampledImageArrayNonUniformIndexing = f12.shaderSampledImageArrayNonUniformIndexing;
    e12.runtimeDescriptorArray = f12.runtimeDescriptorArray;
    e12.descriptorBindingPartiallyBound = VK_TRUE;
    e12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
    e12.descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
    VkPhysicalDeviceVulkan11Features e11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &e12};
    VkPhysicalDeviceFeatures2 ef{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &e11};
    ef.features.shaderImageGatherExtended = VK_TRUE;
    ef.features.shaderSampledImageArrayDynamicIndexing = VK_TRUE;
    ef.features.independentBlend = f.features.independentBlend;
    ef.features.samplerAnisotropy = f.features.samplerAnisotropy;
    ef.features.depthClamp = f.features.depthClamp;
    ef.features.geometryShader = f.features.geometryShader;  // GCN rect lists
    ef.features.robustBufferAccess = f.features.robustBufferAccess;  // GCN buffer reads are bounds-checked too
    ef.features.depthBiasClamp = f.features.depthBiasClamp;
    ef.features.depthBounds = ctx.depth_bounds = f.features.depthBounds;  // (the shadow cascades')
    ef.features.fillModeNonSolid = f.features.fillModeNonSolid;
    ef.features.textureCompressionBC = f.features.textureCompressionBC;
    ef.features.fragmentStoresAndAtomics = f.features.fragmentStoresAndAtomics;
    ef.features.vertexPipelineStoresAndAtomics = f.features.vertexPipelineStoresAndAtomics;
    ef.features.multiDrawIndirect = f.features.multiDrawIndirect;
    ctx.multi_draw_indirect = f.features.multiDrawIndirect;
    ef.features.occlusionQueryPrecise = f.features.occlusionQueryPrecise;
    ctx.occlusion_precise = f.features.occlusionQueryPrecise;

    // device extensions
    vkEnumerateDeviceExtensionProperties(pick, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> exts(n);
    vkEnumerateDeviceExtensionProperties(pick, nullptr, &n, exts.data());
    std::vector<const char*> dev_exts;
    {
        // Logged only: whether pipelines can be built in parts (shader stages compiled once, linked per
        // state) and how much render state can be dynamic. Measured on each GPU before it is designed for.
        VkPhysicalDeviceGraphicsPipelineLibraryFeaturesEXT gpl{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_FEATURES_EXT};
        VkPhysicalDeviceExtendedDynamicState3FeaturesEXT eds3{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT, &gpl};
        VkPhysicalDeviceExtendedDynamicState2FeaturesEXT eds2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_2_FEATURES_EXT, &eds3};
        VkPhysicalDeviceFeatures2 q{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &eds2};
        vkGetPhysicalDeviceFeatures2(pick, &q);
        VkPhysicalDeviceGraphicsPipelineLibraryPropertiesEXT gplp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_PROPERTIES_EXT};
        VkPhysicalDeviceDriverProperties drv{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES, &gplp};
        VkPhysicalDeviceProperties2 pp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &drv};
        vkGetPhysicalDeviceProperties2(pick, &pp);
        auto yn = [&](const char* e) { return has_extension(exts, e) ? "yes" : "no"; };
        char b[1024];
        std::snprintf(b, sizeof b,
                      "driver %s %s | graphics pipeline library %s (fast linking %u, independent interpolation %u), "
                      "shader object %s, extended dynamic state 3 %s (blend enable %u, blend equation %u, write mask %u, "
                      "polygon mode %u, depth clamp %u, logic op %u), extended dynamic state 2 logic op %u, "
                      "patch control points %u, pipeline creation cache control %s",
                      drv.driverName, drv.driverInfo, yn(VK_EXT_GRAPHICS_PIPELINE_LIBRARY_EXTENSION_NAME),
                      gplp.graphicsPipelineLibraryFastLinking, gplp.graphicsPipelineLibraryIndependentInterpolationDecoration,
                      yn("VK_EXT_shader_object"), yn(VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME),
                      eds3.extendedDynamicState3ColorBlendEnable, eds3.extendedDynamicState3ColorBlendEquation,
                      eds3.extendedDynamicState3ColorWriteMask, eds3.extendedDynamicState3PolygonMode,
                      eds3.extendedDynamicState3DepthClampEnable, eds3.extendedDynamicState3LogicOpEnable,
                      eds2.extendedDynamicState2LogicOp, eds2.extendedDynamicState2PatchControlPoints,
                      yn(VK_EXT_PIPELINE_CREATION_CACHE_CONTROL_EXTENSION_NAME));
        ctx.pipeline_caps = b;
    }
    if (num_inst_exts && has_extension(exts, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) dev_exts.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    if (std::any_of(inst_exts, inst_exts + num_inst_exts, [](const char* e) { return !std::strcmp(e, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME); }) &&
        has_extension(exts, "VK_EXT_full_screen_exclusive"))
        dev_exts.push_back("VK_EXT_full_screen_exclusive"), ctx.exclusive_fullscreen = true;
    // Out-of-bounds buffer reads return 0, as on GCN (see the check above).
    VkPhysicalDeviceRobustness2FeaturesEXT erb{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT};
    // (Vulkan 1.4's own: a layer older than that, e.g. Wine's, only has it by its extension's name, and only if that is enabled)
    if (has_extension(exts, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME)) dev_exts.push_back(VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME);
    if (!has_extension(exts, VK_EXT_ROBUSTNESS_2_EXTENSION_NAME)) return fail("%s lacks VK_EXT_robustness2", ctx.name);
    dev_exts.push_back(VK_EXT_ROBUSTNESS_2_EXTENSION_NAME);
    erb.robustBufferAccess2 = VK_TRUE;
    erb.robustImageAccess2 = frb.robustImageAccess2;  // (image loads past an image's edge return 0, as on GCN)
    {
        VkPhysicalDeviceRobustness2PropertiesEXT rp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_PROPERTIES_EXT};
        VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &rp};
        vkGetPhysicalDeviceProperties2(pick, &p2);
        ctx.robust_uniform_alignment = rp.robustUniformBufferAccessSizeAlignment;
    }
    VkPhysicalDeviceConditionalRenderingFeaturesEXT ecr{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CONDITIONAL_RENDERING_FEATURES_EXT};
    if (fcr.conditionalRendering && has_extension(exts, VK_EXT_CONDITIONAL_RENDERING_EXTENSION_NAME)) {
        dev_exts.push_back(VK_EXT_CONDITIONAL_RENDERING_EXTENSION_NAME);
        ecr.conditionalRendering = VK_TRUE;
        e14.pNext = &ecr;
        ctx.conditional_rendering = true;
    }
    erb.pNext = e14.pNext;
    e14.pNext = &erb;

    // Images stay in the GENERAL layout where a driver promises with this extension that it costs nothing (compression, fast clears).
    VkPhysicalDeviceUnifiedImageLayoutsFeaturesKHR layouts{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_UNIFIED_IMAGE_LAYOUTS_FEATURES_KHR};
    if (has_extension(exts, VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME)) {
        VkPhysicalDeviceFeatures2 q{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &layouts};
        vkGetPhysicalDeviceFeatures2(pick, &q);
        layouts.unifiedImageLayoutsVideo = VK_FALSE;
    }
    if (layouts.unifiedImageLayouts) {
        dev_exts.push_back(VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME);
        layouts.pNext = e14.pNext, e14.pNext = &layouts, ctx.unified_layouts = true;
    }
    // A pass may go without a target its pipelines were made for (passes.cpp: one its draws sample).
    VkPhysicalDeviceDynamicRenderingUnusedAttachmentsFeaturesEXT unused{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_UNUSED_ATTACHMENTS_FEATURES_EXT};
    if (has_extension(exts, VK_EXT_DYNAMIC_RENDERING_UNUSED_ATTACHMENTS_EXTENSION_NAME)) {
        VkPhysicalDeviceFeatures2 q{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &unused};
        vkGetPhysicalDeviceFeatures2(pick, &q);
    }
    if (unused.dynamicRenderingUnusedAttachments) {
        dev_exts.push_back(VK_EXT_DYNAMIC_RENDERING_UNUSED_ATTACHMENTS_EXTENSION_NAME);
        unused.pNext = e14.pNext, e14.pNext = &unused, ctx.unused_attachments = true;
    }

    // The vendors' low latency modes (backend/low_latency.h).
    VkPhysicalDevicePresentIdFeaturesKHR present_id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
    VkPhysicalDeviceAntiLagFeaturesAMD anti_lag{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ANTI_LAG_FEATURES_AMD};
    if (num_inst_exts) {
        const auto asked = [&](void* feature) {
            VkPhysicalDeviceFeatures2 q{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, feature};
            vkGetPhysicalDeviceFeatures2(pick, &q);
        };
        if (has_extension(exts, VK_NV_LOW_LATENCY_2_EXTENSION_NAME) && has_extension(exts, VK_KHR_PRESENT_ID_EXTENSION_NAME)) asked(&present_id);
        if (has_extension(exts, VK_AMD_ANTI_LAG_EXTENSION_NAME)) asked(&anti_lag);
    }
    if (present_id.presentId) {
        dev_exts.push_back(VK_NV_LOW_LATENCY_2_EXTENSION_NAME), dev_exts.push_back(VK_KHR_PRESENT_ID_EXTENSION_NAME);
        present_id.pNext = e14.pNext, e14.pNext = &present_id, ctx.reflex = true;
    }
    if (anti_lag.antiLag) {
        dev_exts.push_back(VK_AMD_ANTI_LAG_EXTENSION_NAME);
        anti_lag.pNext = e14.pNext, e14.pNext = &anti_lag, ctx.anti_lag = true;
    }

    if (has_extension(exts, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)) dev_exts.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME), ctx.memory_budget = true;

    // Pipelines are built in parts: each shader stage is compiled once into a library and the parts are
    // linked per state (fast), with the optimised pipeline built in the background.
    VkPhysicalDeviceGraphicsPipelineLibraryFeaturesEXT gpl_q{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_FEATURES_EXT};
    {
        VkPhysicalDeviceFeatures2 q{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &gpl_q};
        vkGetPhysicalDeviceFeatures2(pick, &q);
    }
    if (!gpl_q.graphicsPipelineLibrary || !has_extension(exts, VK_EXT_GRAPHICS_PIPELINE_LIBRARY_EXTENSION_NAME) ||
        !has_extension(exts, VK_KHR_PIPELINE_LIBRARY_EXTENSION_NAME))
        return fail("%s lacks the Vulkan extension VK_EXT_graphics_pipeline_library", ctx.name);
    dev_exts.push_back(VK_KHR_PIPELINE_LIBRARY_EXTENSION_NAME);
    dev_exts.push_back(VK_EXT_GRAPHICS_PIPELINE_LIBRARY_EXTENSION_NAME);
    VkPhysicalDeviceGraphicsPipelineLibraryFeaturesEXT gpl_e{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_FEATURES_EXT};
    gpl_e.graphicsPipelineLibrary = VK_TRUE;
    gpl_e.pNext = e14.pNext;
    e14.pNext = &gpl_e;

    // one graphics + compute queue
    vkGetPhysicalDeviceQueueFamilyProperties(pick, &n, nullptr);
    std::vector<VkQueueFamilyProperties> fams(n);
    vkGetPhysicalDeviceQueueFamilyProperties(pick, &n, fams.data());
    ctx.queue_family = UINT32_MAX;
    for (uint32_t i = 0; i < n; ++i)
        if ((fams[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) {
            ctx.queue_family = i;
            break;
        }
    if (ctx.queue_family == UINT32_MAX) return fail("%s has no graphics queue", ctx.name);
    const float prio = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = ctx.queue_family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &ef};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = uint32_t(dev_exts.size());
    dci.ppEnabledExtensionNames = dev_exts.data();
    if (vkCreateDevice(pick, &dci, nullptr, &ctx.device) != VK_SUCCESS) return fail("vkCreateDevice failed on %s", ctx.name);
    // core names first, then the extension names they were promoted from (older loaders and
    // layers, e.g. Wine's, only know those)
    auto device_fn = [&](const char* name) {
        PFN_vkVoidFunction f = vkGetDeviceProcAddr(ctx.device, name);
        for (const char* suffix : {"KHR", "EXT"}) {
            if (f) break;
            char alt[128];
            std::snprintf(alt, sizeof alt, "%s%s", name, suffix);
            f = vkGetDeviceProcAddr(ctx.device, alt);
        }
        return f;
    };
    std::string missing_fns;
#define D1_VK_LOAD(f)                                            \
    f = reinterpret_cast<PFN_##f>(device_fn(#f));                \
    if (!f && std::strstr(#f, "Swapchain") == nullptr && std::strcmp(#f, "vkAcquireNextImageKHR") != 0 && \
        std::strcmp(#f, "vkQueuePresentKHR") != 0)               \
        missing_fns += std::string(missing_fns.empty() ? "" : ", ") + #f;
    D1_VK_DEVICE_FUNCS(D1_VK_LOAD)
#undef D1_VK_LOAD
#define D1_VK_LOAD_OPT(f) f = reinterpret_cast<PFN_##f>(vkGetDeviceProcAddr(ctx.device, #f));
    D1_VK_OPTIONAL_DEVICE_FUNCS(D1_VK_LOAD_OPT)
#undef D1_VK_LOAD_OPT
    if (!vkCmdBeginConditionalRenderingEXT || !vkCmdEndConditionalRenderingEXT) ctx.conditional_rendering = false;
    if (!vkAcquireFullScreenExclusiveModeEXT || !vkReleaseFullScreenExclusiveModeEXT) ctx.exclusive_fullscreen = false;
    if (!vkSetLatencySleepModeNV || !vkLatencySleepNV || !vkSetLatencyMarkerNV) ctx.reflex = false;
    if (!vkAntiLagUpdateAMD) ctx.anti_lag = false;
    if (!missing_fns.empty()) return fail("%s: the driver lacks %s", ctx.name, missing_fns.c_str());
    vkGetDeviceQueue(ctx.device, ctx.queue_family, 0, &ctx.queue);
    return true;
}

uint32_t surface_instance_extensions(WindowSystem ws, const char** out) {
    if (ws == WindowSystem::Headless || !open_loader()) return 0;
    uint32_t n = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> exts(n);
    vkEnumerateInstanceExtensionProperties(nullptr, &n, exts.data());
    const char* platform = ws == WindowSystem::Win32 ? "VK_KHR_win32_surface" : "VK_KHR_xlib_surface";
    if (!has_extension(exts, VK_KHR_SURFACE_EXTENSION_NAME) || !has_extension(exts, platform)) return 0;
    out[0] = VK_KHR_SURFACE_EXTENSION_NAME;
    out[1] = platform;
    n = 2;
    if (has_extension(exts, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME)) out[n++] = VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME;
    if (ws == WindowSystem::Win32 && has_extension(exts, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME))
        out[n++] = VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME;
    return n;
}

// (values of vulkan_win32.h, which needs windows.h)
ExclusiveRequest::ExclusiveRequest(uint64_t monitor)
    : win32_{VkStructureType(1000255001) /* SURFACE_FULL_SCREEN_EXCLUSIVE_WIN32_INFO_EXT */, nullptr, reinterpret_cast<void*>(uintptr_t(monitor))},
      info_{VkStructureType(1000255000) /* SURFACE_FULL_SCREEN_EXCLUSIVE_INFO_EXT */, &win32_, monitor ? 3 /* APPLICATION_CONTROLLED */ : 2 /* DISALLOWED */} {}
bool exclusive_supported(const Context& ctx, VkSurfaceKHR surface, uint64_t monitor) {
    if (!ctx.exclusive_fullscreen) return false;
    struct Supported {
        VkStructureType sType;
        void* pNext;
        VkBool32 yes;
    } supported{VkStructureType(1000255002) /* SURFACE_CAPABILITIES_FULL_SCREEN_EXCLUSIVE_EXT */, nullptr, VK_FALSE};
    const auto ask = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR>(g_gipa(ctx.instance, "vkGetPhysicalDeviceSurfaceCapabilities2KHR"));
    ExclusiveRequest request(monitor);
    VkPhysicalDeviceSurfaceInfo2KHR info{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR, request.chain(), surface};
    VkSurfaceCapabilities2KHR caps{VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR, &supported};
    return ask && ask(ctx.gpu, &info, &caps) == VK_SUCCESS && supported.yes;
}

bool create_surface(const Context& ctx, WindowSystem ws, void* display, uint64_t window, VkSurfaceKHR* out) {
    // The platform create-info structs, declared here so no window-system header is needed
    // (layouts as in vulkan_win32.h / vulkan_xlib.h).
    struct Win32Info {
        VkStructureType sType;
        const void* pNext;
        VkFlags flags;
        void* hinstance;
        void* hwnd;
    };
    struct XlibInfo {
        VkStructureType sType;
        const void* pNext;
        VkFlags flags;
        void* dpy;
        unsigned long window;
    };
    using CreateFn = VkResult(VKAPI_PTR*)(VkInstance, const void*, const VkAllocationCallbacks*, VkSurfaceKHR*);
    if (ws == WindowSystem::Win32) {
        auto fn = reinterpret_cast<CreateFn>(g_gipa(ctx.instance, "vkCreateWin32SurfaceKHR"));
        Win32Info ci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR, nullptr, 0, display,
                     reinterpret_cast<void*>(uintptr_t(window))};
        return fn && fn(ctx.instance, &ci, nullptr, out) == VK_SUCCESS;
    }
    if (ws == WindowSystem::Xlib) {
        auto fn = reinterpret_cast<CreateFn>(g_gipa(ctx.instance, "vkCreateXlibSurfaceKHR"));
        XlibInfo ci{VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR, nullptr, 0, display, (unsigned long)window};
        return fn && fn(ctx.instance, &ci, nullptr, out) == VK_SUCCESS;
    }
    return false;
}

void destroy_context(Context& ctx) {
    if (ctx.device) vkDestroyDevice(ctx.device, nullptr);
    if (ctx.instance) vkDestroyInstance(ctx.instance, nullptr);
    ctx = Context{};
}

}  // namespace d1::D1_VK_SPACE
