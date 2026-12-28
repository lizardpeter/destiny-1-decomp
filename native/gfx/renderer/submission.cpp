// Command buffers: begun, handed to the GPU, and what may be reused once it is done with them.
#include "renderer.h"

namespace d1::ng {

std::atomic<uint64_t> g_queue_lock_wait_ns{0};  // (statistics: slow-frame report)

void Renderer::clean_slot(Sub& sb) {
    for (VkDescriptorPool p : sb.pools) vkResetDescriptorPool(ctx.device, p, 0);
    sb.pool = 0, sb.constant_sets.give_back(constant_sets);
    vkResetCommandPool(ctx.device, sb.cpool, 0);
    sb.clean = true;
}

void Renderer::begin_record() {
    if (rc().cur != UINT32_MAX) return;
    // (a list leaves the last slot to the upload list, which goes ahead of every recorded one)
    const size_t keep = rc().lr && &rc() != &up_rec ? 1 : 0;
    if (idle_subs.size() <= keep) retire_one();
    if (idle_subs.size() <= keep) return;  // (every submission slot recorded and not yet submitted)
    rc().cur = idle_subs.back();
    idle_subs.pop_back();
    Sub& sb = subs[rc().cur];
    sb.ring_begin = ring_head;
    sb.state = Sub::Recording;
    sb.completion_fence=sb.fence;
    sb.submit_no = rc().lr ? rc().submit_no : submit_seq.load();  // (the renderer's own work, a present or a latch, is no list: from now on)
    if (!sb.clean) clean_slot(sb);  // (one recorded and never submitted)
    sb.clean = false;
    vkResetFences(ctx.device, 1, &sb.fence);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(sb.cmd, &bi);
    if (timestamp_bits) {
        if (!sb.timepool) {
            VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
            qi.queryCount = 2;
            if (vkCreateQueryPool(ctx.device, &qi, nullptr, &sb.timepool) != VK_SUCCESS)
                sb.timepool = VK_NULL_HANDLE;
        }
        if (sb.timepool) {
            vkCmdResetQueryPool(sb.cmd, sb.timepool, 0, 2);
            vkCmdWriteTimestamp2(sb.cmd, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, sb.timepool, 0);
        }
        if (!sb.passpool) {
            VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
            qi.queryCount = 2 * kPassTimings;
            if (vkCreateQueryPool(ctx.device, &qi, nullptr, &sb.passpool) != VK_SUCCESS) sb.passpool = VK_NULL_HANDLE;
        }
        sb.passes.clear();
        if (sb.passpool) vkCmdResetQueryPool(sb.cmd, sb.passpool, 0, 2 * kPassTimings);
    }
    rc().dstate.valid = false;
    rc().cmd = sb.cmd;
    if (const VkDescriptorSet bs = bindless.set(); bs && pipe_layout)
        vkCmdBindDescriptorSets(sb.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_layout, 0, 1, &bs, 0, nullptr);
    rc().snaps.clear(), rc().fresh.clear(), rc().pass_live.clear(), rc().pass_written.clear();
    rc().pending_uploads.clear();
    barrier();  // earlier submissions' writes before anything here
}

void Renderer::submit(const VkSemaphoreSubmitInfo* wait, const VkSemaphoreSubmitInfo* signal) {
    if (rc().cur == UINT32_MAX) return;
    flush_uploads();
    Sub& sb = subs[rc().cur];
    if (sb.timepool) vkCmdWriteTimestamp2(sb.cmd, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, sb.timepool, 1);
    vkEndCommandBuffer(sb.cmd);
    if (&rc() == &up_rec && !up_tickets.empty()) submit_acquired(rc().cur);
    else submit_sub(rc().cur, wait, signal);
    rc().cur = UINT32_MAX;
    rc().cmd = VK_NULL_HANDLE;
}

void Renderer::submit_sub(uint32_t i, const VkSemaphoreSubmitInfo* wait, const VkSemaphoreSubmitInfo* signal, uint32_t waits) {
    Sub& sb = subs[i];
    VkCommandBufferSubmitInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cbi.commandBuffer = sb.cmd;
    VkLatencySubmissionPresentIdNV frame;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2, nb::low_latency().submission(frame)};
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &cbi;
    si.waitSemaphoreInfoCount = wait ? waits : 0;
    si.pWaitSemaphoreInfos = wait;
    // the timeline semaphore counts completed submissions (waited for without the lock)
    VkSemaphoreSubmitInfo sig[2]{};
    uint32_t nsig = 0;
    if (signal) sig[nsig++] = *signal;
    sig[nsig] = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    sig[nsig].semaphore = timeline, sig[nsig].value = serial_next, sig[nsig].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    ++nsig;
    si.signalSemaphoreInfoCount = nsig;
    si.pSignalSemaphoreInfos = sig;
    {
        std::lock_guard dl(done_m);
        done_subs.push_back({serial_next, i});
    }
    done_cv.notify_one();
    const uint64_t ts0 = now_ns();
    const VkResult r = vkQueueSubmit2(ctx.queue, 1, &si, sb.fence);
    st.t_submit += now_ns() - ts0;
    if (r != VK_SUCCESS) {
        static int logged = 0;
        if (logged++ < 5) log("native renderer: vkQueueSubmit2 failed (%d)%s", int(r),
                              r == VK_ERROR_DEVICE_LOST ? ": the GPU device was lost" : "");
        // A failed submit will never signal its fence or timeline value. Do not
        // enqueue a fictional in-flight submission and hang the render thread.
        log("native renderer: cannot continue after failed queue submission");
        std::_Exit(1);
    }
    sb.serial = serial_next++;
    sb.completion_fence=sb.fence;
    sb.state = Sub::Inflight;
    inflight.push_back(i);
}

// Consolidate independent command-buffer submissions into one driver
// call without changing their queue order, barriers or logical serials.
// Only an already-recorded list group is eligible; never delay a live
// submission/EOP boundary to collect unrelated future work.
void Renderer::submit_recorded_group(const uint32_t* slots,size_t count){
    if(!count)return;
    if(count==1){submit_sub(slots[0]);return;}
    constexpr size_t cap=32;
    if(count>cap)std::abort();
    std::array<VkCommandBufferSubmitInfo,cap> commands{};
    std::array<VkSemaphoreSubmitInfo,cap> signals{};
    std::array<VkSubmitInfo2,cap> infos{};
    VkLatencySubmissionPresentIdNV frame;
    const void* const named=nb::low_latency().submission(frame);
    const auto fence=subs[slots[count-1]].fence;
    {
        std::lock_guard dl(done_m);
        for(size_t j=0;j<count;++j){
            const auto i=slots[j];
            auto& sb=subs[i];
            const uint64_t serial=serial_next+j;
            commands[j]={VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
            commands[j].commandBuffer=sb.cmd;
            infos[j]={VK_STRUCTURE_TYPE_SUBMIT_INFO_2,named};
            infos[j].commandBufferInfoCount=1;
            infos[j].pCommandBufferInfos=&commands[j];
            signals[j]={VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
            signals[j].semaphore=timeline;signals[j].value=serial;
            signals[j].stageMask=VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            infos[j].signalSemaphoreInfoCount=1;
            infos[j].pSignalSemaphoreInfos=&signals[j];
            done_subs.push_back({serial,i});
        }
    }
    done_cv.notify_one();
    const uint64_t start=now_ns();
    const auto result=vkQueueSubmit2(ctx.queue,uint32_t(count),infos.data(),fence);
    st.t_submit+=now_ns()-start;
    if(result!=VK_SUCCESS){
        log("native renderer: grouped queue submission failed (%d)",int(result));
        std::_Exit(1);
    }
    for(size_t j=0;j<count;++j){
        auto& sb=subs[slots[j]];
        sb.serial=serial_next++;sb.completion_fence=fence;sb.state=Sub::Inflight;
        inflight.push_back(slots[j]);
    }
    // The owner of the shared fence is last in FIFO retirement order.
    // It cannot be reset until every earlier member has retired.
    ++grouped_submissions;queue_calls_saved+=count-1;
}

void Renderer::retire_one(bool known_complete,bool reclaim) {
    if (inflight.empty()) return;
    const uint32_t i = inflight.front();
    inflight.pop_front();
    Sub& sb = subs[i];
    if(!known_complete){
        const uint64_t tw=now_ns();
        const VkResult waited=vkWaitForFences(ctx.device,1,&sb.completion_fence,VK_TRUE,UINT64_MAX);
        st.t_wait+=now_ns()-tw;
        if(waited!=VK_SUCCESS){
            log("native renderer: completion fence failed (%d); refusing to publish unfinished GPU results",int(waited));
            std::_Exit(1);
        }
    }
    if (sb.timepool) {
        uint64_t ticks[2]{};
        // The submission fence has completed: never add a query wait to the frame.
        if (vkGetQueryPoolResults(ctx.device, sb.timepool, 0, 2, sizeof(ticks), ticks,
                                  sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            const uint64_t mask = timestamp_bits >= 64 ? UINT64_MAX : (uint64_t(1) << timestamp_bits) - 1;
            const double ns = double((ticks[1] - ticks[0]) & mask) * ctx.props.limits.timestampPeriod;
            st.gpu_span_ns += ns;
            st.gpu_span_max_ns = std::max(st.gpu_span_max_ns, ns);
            ++st.gpu_span_count;
        }
    }
    if (sb.passpool && !sb.passes.empty()) {
        std::vector<uint64_t> t(2 * sb.passes.size());
        if (vkGetQueryPoolResults(ctx.device, sb.passpool, 0, uint32_t(t.size()), t.size() * 8, t.data(), 8,
                                  VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            const uint64_t mask = timestamp_bits >= 64 ? UINT64_MAX : (uint64_t(1) << timestamp_bits) - 1;
            std::lock_guard lk(pass_timing_m);
            for (size_t k = 0; k < sb.passes.size(); ++k) {
                const Sub::PassMeta& m = sb.passes[k];
                if (!m.ended) continue;
                const double ns = double((t[2 * k + 1] - t[2 * k]) & mask) * ctx.props.limits.timestampPeriod;
                PassTiming& e = pass_timing[{m.w, m.h, uint32_t(m.f0), m.ncolor, m.depth}];
                e.ns += ns, ++e.passes, e.draws += m.draws, e.branchy += m.branchy;
                pass_timing_total_ns += ns;
            }
        }
        sb.passes.clear();
    }
    // (its results are written and its memory emptied by the completion thread, which a slot in use waits for)
    for (uint64_t v; (v = cleaned.load(std::memory_order_acquire)) < sb.serial;) cleaned.wait(v, std::memory_order_acquire);
    for (auto& b : sb.staging) free_buffer(b);
    sb.staging.clear();
    serial_done = std::max(serial_done, sb.serial);
    if (lt_on) { std::lock_guard l(lt_m); sb.lt_refs.clear(); }
    sb.state = Sub::Idle;
    idle_subs.push_back(i);
    if(reclaim)reap();
    publish_records_floor();
}

// The oldest recording any submission slot in use (recording, recorded or in flight) made:
// what was dropped before it can be freed.
uint64_t Renderer::min_live_submit() const {
    uint64_t m = UINT64_MAX;
    for (const Sub& sb : subs)
        if (sb.state != Sub::Idle) m = std::min(m, sb.submit_no);
    return m;
}

uint64_t Renderer::oldest_ring() const {
    uint64_t m = ring_head;
    for (const Sub& sb : subs)
        if (sb.state != Sub::Idle) m = std::min(m, sb.ring_begin);
    return m;
}

void Renderer::bury(std::unique_ptr<Image> img) {
    if (!img) return;
    std::lock_guard lk(grave_m);
    grave.push_back({submit_seq.load(), std::move(img), {}});
}

void Renderer::reap() {
    std::vector<Dead> now;
    {
        std::lock_guard lk(grave_m);
        if(grave.empty())return;
        const uint64_t live=min_live_submit();
        auto keep = std::stable_partition(grave.begin(), grave.end(), [&](const Dead& d) { return d.tag >= live; });
        std::move(keep, grave.end(), std::back_inserter(now));
        grave.erase(keep, grave.end());
    }
    for (Dead& d : now) {
        if (d.img) destroy_image(d.img.get());
        else geo_free_now(int(d.geo[0]), d.geo[1], d.geo[2]);
    }
}

void Renderer::retire_completed() {
    VkFence completed=VK_NULL_HANDLE;
    bool retired=false;
    while(!inflight.empty()){
        const auto fence=subs[inflight.front()].completion_fence;
        if(fence!=completed){
            const auto status=vkGetFenceStatus(ctx.device,fence);
            if(status==VK_NOT_READY)break;
            if(status!=VK_SUCCESS){
                log("native renderer: completion fence status failed (%d)",int(status));std::_Exit(1);
            }
            completed=fence;
        }
        // (its results not written or its memory not emptied yet: retired at the next look. Waiting here would hold the renderer's lock, and every
        // recording thread, for as long as the driver takes to give them)
        if(cleaned.load(std::memory_order_acquire)<subs[inflight.front()].serial)break;
        retire_one(true,false);retired=true;
    }
    if(retired)reap();
    publish_records_floor();
}

// (under the lock) every recording below the floor has completed on the GPU
void Renderer::publish_records_floor() {
    const uint64_t floor = min_live_submit();
    records_floor.store(floor == UINT64_MAX ? submit_seq.load() + 1 : floor, std::memory_order_release);
}

void Renderer::wait_serial(uint64_t serial) {
    while (serial_done < serial && !inflight.empty()) retire_one();
}

constinit thread_local Renderer::Recorder* Renderer::tr = nullptr;

// The recorded lists of one submission, after the shared upload slot.
void Renderer::submit_recorded(const std::vector<uint32_t>& handles) {
    const uint64_t t0 = now_ns();
    struct Account { Renderer* g; uint64_t t0; ~Account() { g->lr_sub_ns += now_ns() - t0; } } account{this, t0};
    record_buffer_copies();
    if (up_rec.cur != UINT32_MAX) {
        Recorder* const prev_tr = tr;
        tr = &up_rec;
        submit();
        tr = prev_tr;
    }
    if (nb::camera_latch().due(handles)) begin_record(), nb::camera_latch().record(rc().cmd, handles), submit();
    // Preserve logical per-list serials and completion results while
    // avoiding one host/driver crossing for each already-recorded list.
    std::array<uint32_t,32> group;
    size_t n=0;
    for(uint32_t h:handles){
        if(h>=subs.size()||subs[h].state!=Sub::Recorded)continue;
        if(std::find(group.begin(),group.begin()+n,h)!=group.begin()+n)continue;
        group[n++]=h;
        if(n==group.size()){submit_recorded_group(group.data(),n);n=0;}
    }
    submit_recorded_group(group.data(),n);
    if (testing(Test::OneAtATime)) wait_serial(serial_next - 1);
    retire_completed();
    submitted.notify_all();
}

void Renderer::discard_recorded(uint32_t h) {
    if (h >= subs.size() || subs[h].state != Sub::Recorded) return;
    nb::camera_latch().dropped(h);
    Sub& sb = subs[h];
    sb.zrecs.clear(), sb.q_used = 0;
    for (auto& b : sb.staging) free_buffer(b);
    sb.staging.clear();
    if (lt_on) { std::lock_guard l(lt_m); sb.lt_refs.clear(); }
    sb.state = Sub::Idle;
    idle_subs.push_back(h);
    reap();
}

void after_gpu(std::function<void()> fn) {
    if (!g) return fn();
    uint64_t serial;
    {
        std::lock_guard lk(g->m);
        serial = g->serial_next - 1;
        g->retire_completed();
    }
    std::unique_lock dl(g->done_m);
    if (g->done_q.empty() && g->results_done.load(std::memory_order_acquire) >= serial) {
        dl.unlock();
        return fn();  // (nothing pending: as a GPU that is already idle)
    }
    g->done_q.push_back({serial, std::move(fn)});
    g->done_cv.notify_one();
}

// The GPU's results where the game reads them (occlusion counts, targets read back), once per submission and in
// order, and the end-of-pipe work of each: without the renderer's lock, so recording goes on.
void Renderer::completion_loop() {
    uint64_t finished = 0;  // (the timeline's value, as last seen)
    std::pair<uint64_t, uint32_t> used{0, 0};  // the submission whose slot is still to be emptied (serial, slot)
    std::unique_lock dl(done_m);
    for (;;) {
        if (!used.first) done_cv.wait(dl, [&] { return !done_subs.empty() || !done_q.empty(); });
        if (!done_q.empty() && done_q.front().serial <= results_done.load(std::memory_order_relaxed)) {
            const auto fn = std::move(done_q.front().fn);
            dl.unlock();
            fn();
            dl.lock();
            done_q.pop_front();  // (only now: after_gpu runs nothing ahead of it)
            continue;
        }
        if (used.first) {  // (after the work that waited for it, before the next submission)
            dl.unlock();
            clean_slot(subs[used.second]);
            cleaned.store(used.first, std::memory_order_release);
            cleaned.notify_all();
            used.first = 0;
            dl.lock();
            continue;
        }
        const auto [serial, slot] = done_subs.front();  // (work that waits for a submission comes after it)
        done_subs.pop_front();
        dl.unlock();
        if (finished < serial) {
            VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
            wi.semaphoreCount = 1, wi.pSemaphores = &timeline, wi.pValues = &serial;
            VkResult r = vkWaitSemaphores(ctx.device, &wi, UINT64_MAX);
            if (r == VK_SUCCESS) r = vkGetSemaphoreCounterValue(ctx.device, timeline, &finished);
            if (r != VK_SUCCESS) {
                log("native renderer: GPU completion timeline wait failed (%d)", int(r));
                std::_Exit(1);
            }
        }
        write_zpass_results(subs[slot]);
        write_read_backs(subs[slot]);
        results_done.store(serial, std::memory_order_release);
        results_done.notify_all();
        used = {serial, slot};
        dl.lock();
    }
}

}  // namespace d1::ng
