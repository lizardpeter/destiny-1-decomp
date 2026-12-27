// Occlusion queries and the draws predicated on them.
#include "renderer.h"

namespace d1::ng {

// The game counts samples that pass the depth test with ZPASS_DONE dumps (8 DB counters,
// 16 bytes apart: begin at +0, end at +8 of a query's results) and either reads the counts or
// predicates draws on them (SET_PREDICATION: lens flares and light halos behind walls). One
// Vulkan occlusion query counts each stretch of draws between two dumps; at a dump the
// counter is the sum of the stretches so far. Predicates for conditional rendering are copied
// from the query between a begin and an end dump into a slot per query address.
void Renderer::q_begin() {
    if (!rc().q_on || rc().q_active >= 0 || !rc().in_pass) return;
    Sub& sb = subs[rc().cur];
    if (sb.q_used >= kQueries) return;
    vkCmdBeginQuery(rc().cmd, sb.qpool, sb.q_used, ctx.occlusion_precise ? VK_QUERY_CONTROL_PRECISE_BIT : 0);
    rc().q_active = int32_t(sb.q_used++);
}

void Renderer::q_end() {
    if (rc().q_active < 0) return;
    vkCmdEndQuery(rc().cmd, subs[rc().cur].qpool, uint32_t(rc().q_active));
    rc().q_active = -1;
}

void Renderer::zpass(uint64_t dest) {
    if (!rc().q_on) return;
    Sub& sb = subs[rc().cur];
    uint32_t boundary;
    if (rc().q_active >= 0) {
        q_end();
        boundary = sb.q_used;
        q_begin();
    } else {
        boundary = sb.q_used;
    }
    sb.zrecs.push_back({dest, boundary, guest_mapping_identity(dest, 7 * 16 + 8)});
    ++st.zpass_dumps;
}

uint32_t Renderer::pred_slot(uint64_t base, uint64_t mapping) {
    auto it = pred_slots.find(base);
    if (it != pred_slots.end()) {
        it->second.mapping = mapping;
        return it->second.slot;
    }
    if (pred_slots.size() >= kPredSlots) pred_slots.clear();  // (reused from the start)
    const uint32_t slot = uint32_t(pred_slots.size());
    pred_slots[base] = {slot, mapping};
    return slot;
}

bool Renderer::init_pred_reduce() {
    if (pred_reduce) return true;
    if (pred_reduce_failed) return false;
    pred_reduce_failed = true;
    auto fail = [&]() {
        if (pred_pool) vkDestroyDescriptorPool(ctx.device, pred_pool, nullptr);
        if (pred_layout) vkDestroyPipelineLayout(ctx.device, pred_layout, nullptr);
        if (pred_set_layout) vkDestroyDescriptorSetLayout(ctx.device, pred_set_layout, nullptr);
        pred_pool = VK_NULL_HANDLE;
        pred_layout = VK_NULL_HANDLE;
        pred_set_layout = VK_NULL_HANDLE;
        pred_set = VK_NULL_HANDLE;
        if (pred_scratch.buf) free_buffer(pred_scratch);
        log("native renderer: occlusion reduction initialization failed; multi-pass predicate unavailable");
        return false;
    };
    pred_scratch = make_buffer(uint64_t(kQueries) * 8,
        VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);
    if (!pred_scratch.buf) return fail();
    VkDescriptorSetLayoutBinding bindings[2] = {
        {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}
    };
    VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    sl.bindingCount = 2; sl.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(ctx.device, &sl, nullptr, &pred_set_layout) != VK_SUCCESS) return fail();
    VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, 12};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1; pl.pSetLayouts = &pred_set_layout;
    pl.pushConstantRangeCount = 1; pl.pPushConstantRanges = &range;
    if (vkCreatePipelineLayout(ctx.device, &pl, nullptr, &pred_layout) != VK_SUCCESS) return fail();
    VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets = 1; pool.poolSizeCount = 1; pool.pPoolSizes = &size;
    if (vkCreateDescriptorPool(ctx.device, &pool, nullptr, &pred_pool) != VK_SUCCESS) return fail();
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = pred_pool; ai.descriptorSetCount = 1; ai.pSetLayouts = &pred_set_layout;
    if (vkAllocateDescriptorSets(ctx.device, &ai, &pred_set) != VK_SUCCESS) return fail();
    const VkDescriptorBufferInfo infos[2] = {
        {pred_scratch.buf, 0, pred_scratch.size}, {pred_buf.buf, 0, pred_buf.size}
    };
    VkWriteDescriptorSet writes[2]{};
    for (uint32_t i = 0; i < 2; ++i) {
        writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        writes[i].dstSet = pred_set; writes[i].dstBinding = i;
        writes[i].descriptorCount = 1; writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[i].pBufferInfo = &infos[i];
    }
    vkUpdateDescriptorSets(ctx.device, 2, writes, 0, nullptr);
    const auto code = query_reduce_shader();
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = code.size() * sizeof(uint32_t); mi.pCode = code.data();
    VkShaderModule shader = VK_NULL_HANDLE;
    if (vkCreateShaderModule(ctx.device, &mi, nullptr, &shader) != VK_SUCCESS) return fail();
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT; ci.stage.module = shader; ci.stage.pName = "main";
    ci.layout = pred_layout;
    const VkResult result = vkCreateComputePipelines(ctx.device, VK_NULL_HANDLE, 1, &ci, nullptr, &pred_reduce);
    vkDestroyShaderModule(ctx.device, shader, nullptr);
    if (result != VK_SUCCESS) {
        if (pred_reduce) vkDestroyPipeline(ctx.device, pred_reduce, nullptr);
        pred_reduce = VK_NULL_HANDLE;
        return fail();
    }
    pred_reduce_failed = false;
    return true;
}

bool Renderer::write_predicate(uint32_t slot, uint32_t first, uint32_t end, bool prepared) {
    Sub& sb = subs[rc().cur];
    if (first > end || end > sb.q_used) return false;
    if (!prepared) barrier(); // any prior conditional read must finish before slot reuse
    if (first == end) {
        vkCmdFillBuffer(rc().cmd, pred_buf.buf, uint64_t(slot) * 4, 4, 0);
    } else {
        if (!sb.qpool || !init_pred_reduce()) return false;
        // Order scratch reuse and any preceding conditional reads. All work
        // remains on the Vulkan queue; the CPU never waits for query values.
        if (!prepared) {
            vkCmdCopyQueryPoolResults(rc().cmd, sb.qpool, first, end - first,
                pred_scratch.buf, 0, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
            barrier();
        }
        const uint32_t constants[3] = {end - first, slot, prepared ? first : 0};
        vkCmdBindPipeline(rc().cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pred_reduce);
        vkCmdBindDescriptorSets(rc().cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
            pred_layout, 0, 1, &pred_set, 0, nullptr);
        vkCmdPushConstants(rc().cmd, pred_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof constants, constants);
        vkCmdDispatch(rc().cmd, 1, 1, 1);
    }
    if (!prepared) barrier();
    return true;
}

// Copies the predicate for the query at `base` (begin and end dumped in this submission) into
// its slot: zero when no draws ran, otherwise the OR of actual 64-bit query counts.
static bool query_span(const std::vector<Sub::ZRec>& zr, uint64_t base, uint32_t& b0, uint32_t& b1, uint64_t mapping = 0) {
    for (size_t i = zr.size(); i-- > 0;)
        if (zr[i].dest == base + 8 && (!mapping || zr[i].mapping == mapping)) {
            for (size_t j = i; j-- > 0;)
                if (zr[j].dest == base && zr[j].mapping == zr[i].mapping && zr[j].mapping) {
                    b0 = zr[j].boundary, b1 = zr[i].boundary;
                    return true;
                }
            return false;
        }
    return false;
}

void Renderer::predicate(uint64_t base, bool draw_if_visible) {
    rc().pred_cur = -1;
    if (!ctx.conditional_rendering) return;
    if (!pred_buf.buf) {
        pred_buf = make_buffer(kPredSlots * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_CONDITIONAL_RENDERING_BIT_EXT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);
        if (!pred_buf.buf) return;
    }
    Sub& sb = subs[rc().cur];
    uint32_t b0 = 0, b1 = 0;
    const uint64_t mapping = guest_mapping_identity(base, 8 * 16);
    if (!mapping) return;
    if (rc().q_on && query_span(sb.zrecs, base, b0, b1, mapping)) {
        const uint32_t slot = pred_slot(base, mapping);
        end_pass();  // (copies and compute run outside rendering)
        if (!write_predicate(slot, b0, b1)) {
            pred_slots[base].mapping = 0; // retain slot ownership even when unavailable
            return;
        }
        rc().pred_cur = int32_t(slot);
    } else if (auto it = pred_slots.find(base); it != pred_slots.end() && it->second.mapping == mapping) {
        rc().pred_cur = int32_t(it->second.slot);  // from an earlier submission
    } else {
        return;  // never counted: draw
    }
    rc().pred_invert = !draw_if_visible;
    static const bool log_q = std::getenv("D1_NG_LOG_QUERIES") != nullptr;
    static int n = 0;
    if (log_q && n++ < 400) log("ng predicate %llx: draw if %s", (unsigned long long)base, draw_if_visible ? "visible" : "hidden");
}

// At the end of a submission: predicates of the queries it completed, for later submissions.
void Renderer::store_query_predicates() {
    if (!ctx.conditional_rendering) return;
    Sub& sb = subs[rc().cur];
    if (!pred_buf.buf)
        pred_buf = make_buffer(kPredSlots * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_CONDITIONAL_RENDERING_BIT_EXT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);
    if (!pred_buf.buf) return;
    struct Job { uint64_t base, mapping; uint32_t first, end; };
    std::vector<Job> jobs;
    std::unordered_set<uint64_t> stored;
    for (const auto& z : sb.zrecs) {
        if ((z.dest & 15) != 0) continue;
        uint32_t b0, b1;
        const uint64_t mapping = guest_mapping_identity(z.dest, 8 * 16);
        if (!mapping || mapping != z.mapping || !stored.insert(z.dest).second ||
            !query_span(sb.zrecs, z.dest, b0, b1, mapping)) continue;
        if (b0 <= b1 && b1 <= sb.q_used) jobs.push_back({z.dest, mapping, b0, b1});
    }
    if (jobs.empty()) return;
    // Copy a query pool once, then write disjoint slots with no inter-job
    // barriers. Fall back to individually ordered writes if slot allocation
    // could wrap and reuse a slot within this batch.
    const bool has_counts = std::any_of(jobs.begin(), jobs.end(),
        [](const Job& j) { return j.first != j.end; });
    const bool batch = !rc().lr && pred_slots.size() + jobs.size() <= kPredSlots &&
        (!has_counts || (sb.qpool && init_pred_reduce()));
    if (batch) {
        barrier();
        if (has_counts) {
            vkCmdCopyQueryPoolResults(rc().cmd, sb.qpool, 0, sb.q_used, pred_scratch.buf,
                0, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
            barrier();
        }
    }
    for (const auto& j : jobs) {
        const uint32_t slot = pred_slot(j.base, j.mapping);
        if (!write_predicate(slot, j.first, j.end, batch)) pred_slots[j.base].mapping = 0;
    }
    if (batch) barrier();
}

// When the submission is done: every dump's counter into guest memory (DB 0 carries the count,
// DBs 1-7 zero; bit 63: valid), where the game reads them.
void Renderer::write_zpass_results(Sub& sb) {
    if (sb.zrecs.empty() && !sb.q_used) return;
    std::vector<uint64_t> res(sb.q_used, 0);
    if (sb.q_used) {
        // write_results runs only after the submission completed. WAIT here
        // would hide a missing query end and could deadlock the completion thread.
        const VkResult result = vkGetQueryPoolResults(ctx.device, sb.qpool, 0, sb.q_used,
            res.size() * 8, res.data(), 8, VK_QUERY_RESULT_64_BIT);
        if (result != VK_SUCCESS) {
            log("native renderer: completed submission has unavailable occlusion results (%d, %u queries)",
                int(result), sb.q_used);
            std::_Exit(1);
        }
    }
    std::vector<uint64_t> prefix(sb.q_used + 1, 0);
    for (uint32_t i = 0; i < sb.q_used; ++i) prefix[i + 1] = prefix[i] + res[i];
    for (const auto& z : sb.zrecs) {
        uint64_t v = (zcount_base + prefix[std::min<uint32_t>(z.boundary, sb.q_used)]) & 0x7FFFFFFFFFFFFFFFull;
        if (!guest_write_current_mapping(z.dest, 7 * 16 + 8, z.mapping,
                [](void* dest, void* opaque) {
                    auto* r = static_cast<volatile uint64_t*>(dest);
                    const uint64_t value = *static_cast<const uint64_t*>(opaque);
                    for (int k = 0; k < 8; ++k) r[k * 2] = (k == 0 ? value : 0) | 0x8000000000000000ull;
                }, &v))
            ++expired_gpu_results;
    }
    // D1_NG_LOG_QUERIES: (diagnostics) each query's sample count
    static const bool log_q = std::getenv("D1_NG_LOG_QUERIES") != nullptr;
    if (log_q) {
        static int n = 0;
        for (const auto& z : sb.zrecs) {
            uint32_t b0, b1;
            if ((z.dest & 15) || !query_span(sb.zrecs, z.dest, b0, b1) || n >= 400) continue;
            ++n;
            log("ng query %llx: %llu samples (%u stretches)", (unsigned long long)z.dest,
                (unsigned long long)(prefix[std::min(b1, sb.q_used)] - prefix[std::min(b0, sb.q_used)]), b1 - b0);
        }
    }
    zcount_base += prefix[sb.q_used];
    sb.q_used = 0;
    sb.zrecs.clear();
}

}  // namespace d1::ng
