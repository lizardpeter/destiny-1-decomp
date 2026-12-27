// Shaders: taken from the library of converted ones, ahead of the draws that use them.
#include "renderer.h"

namespace d1::ng {

void Pipeline::read_shaders() {
    for (int s = 0; s < 2; ++s)
        if (const Shader* const sh = s ? ps : vs) {
            cb_read |= uint32_t(sh->res.cb_mask) << (s * 16), words_read |= uint32_t(sh->res.tex_mask | sh->res.samp_mask) << (s * 16);
            std::copy_n(sh->res.sampler_textures, 16, sampler_textures + s * 16);
        }
    for (const auto& a : vs->res.attribs) vertex_slots |= uint16_t(1u << (a.vb_slot & 15));
    branchy = ps && ps->res.uses_branches;
}

uint64_t Renderer::shader_code_hash(const uint8_t* obj, bool vs, uint64_t res) {
    if (!obj || uint64_t(obj) < 0x10000) return 0;
    const uint64_t ok = shader_object_key(obj, vs, res);
    auto it = obj_code_hash.find(ok);
    if (it != obj_code_hash.end()) {
        if (res) hash_to_obj[mix(it->second, vs)] = {obj, res};
        return it->second;
    }
    const GnmShader& g = engine_shader_desc(obj, vs);
    if (!g.code || !g.code_size) return 0;
    const uint64_t h = nb::shader_content(g);
    obj_code_hash[ok] = h;
    if (res) hash_to_obj[mix(h, vs)] = {obj, res};
    return h;
}

uint64_t Renderer::shader_tex_mask64(const uint8_t* obj, bool vs, uint64_t res) const {
    if (!obj) return 0;
    const uint64_t ok = shader_object_key(obj, vs, res);
    // Avoid contending on a shared mutex twice per draw. Only cache published
    // masks; a missing entry may become known during shader translation.
    struct Entry { const Renderer* owner = nullptr; uint64_t key = 0, epoch = 0, mask = 0; };
    static thread_local std::array<Entry, 1024> local{};  // (a patrol frame draws with some hundred shaders)
    Entry& e = local[ok * 0x9E3779B97F4A7C15ull >> 54];
    const uint64_t epoch = shader_mask_epoch.load(std::memory_order_acquire);
    if (e.owner == this && e.key == ok && e.epoch == epoch) return e.mask;
    std::shared_lock lk(shader_mask_m);
    auto it = obj_tex_mask64.find(ok);
    if (it == obj_tex_mask64.end()) return ~0ull;
    e = {this, ok, shader_mask_epoch.load(std::memory_order_relaxed), it->second};
    return e.mask;
}

void Renderer::publish_shader_mask(uint64_t key, uint16_t mask) {
    uint64_t m4 = 0;
    for (int i = 0; i < 16; ++i) if (mask >> i & 1) m4 |= 0xFull << (i * 4);
    std::unique_lock lk(shader_mask_m);
    auto [it, inserted] = obj_tex_mask64.try_emplace(key, m4);
    if (inserted || it->second != m4) {
        it->second = m4;
        shader_mask_epoch.fetch_add(1, std::memory_order_release);
    }
}

void Renderer::warm_shader_specs(const uint8_t* obj, bool vs, uint64_t res) {
    if (!obj || uint64_t(obj) < 0x10000 || warm_specs_by_shader.empty()) return;
    std::vector<size_t> candidates;
    {
        std::lock_guard lk(pipe_m);
        if (engine_shader_key(obj, vs) != res) return;
        const uint64_t ch = shader_code_hash(obj, vs, res);
        if (!ch) return;
        auto it = warm_specs_by_shader.find(mix(ch, vs));
        if (it == warm_specs_by_shader.end()) return;
        candidates = it->second;
    }
    auto live = [&](const ShaderRef& ref, bool v) { return ref.obj && ref.res && engine_shader_key(ref.obj, v) == ref.res; };
    for (size_t i : candidates) {
        // Do not monopolize the pipeline lock across an entire material's
        // warmup batch. Foreground misses can acquire it between builds.
        std::this_thread::yield();
        std::lock_guard lk(pipe_m);
        if (spec_warmed[i]) continue;
        const DiskPipeSpec sp = pipe_specs[i];
        auto vit = hash_to_obj.find(mix(sp.vs_hash, true));
        if (vit == hash_to_obj.end() || !live(vit->second, true)) continue;
        const ShaderRef vref = vit->second;
        ShaderRef pref{};
        if (sp.ps_hash) {
            auto pit = hash_to_obj.find(mix(sp.ps_hash, false));
            if (pit == hash_to_obj.end() || !live(pit->second, false)) continue;
            pref = pit->second;
        }
        spec_warmed[i] = 1;
        Bound d{};
        d.vs = vref.obj;
        d.ps = pref.obj;
        d.shader_res[0] = vref.res;
        d.shader_res[1] = pref.res;
        d.prim = sp.state.prim;
        d.state = render_state(sp.state);
        d.vb_sig = sp.vb_sig;
        d.tex_sig[0] = sp.tex_sig[0];
        d.tex_sig[1] = sp.tex_sig[1];
        for (int s = 0; s < 2; ++s) {
            d.tex_mask[s] = 0xFFFF;
            for (int k = 0; k < 16; ++k) d.tex_dk[s][k] = sp.tex_dk[s][k];
        }
        for (int k = 0; k < 16; ++k) {
            d.vb[k].stride = sp.vb_stride[k];
            d.vb[k].dfmt = sp.vb_format[k] & 15, d.vb[k].nfmt = sp.vb_format[k] >> 4;
        }
        Image c_imgs[8]{}, d_img{};
        Image* c_ptrs[8]{};
        for (int k = 0; k < 8; ++k) {
            if (sp.color_fmt[k]) {
                c_imgs[k].format = VkFormat(sp.color_fmt[k]);
                c_ptrs[k] = &c_imgs[k];
            }
        }
        Image* d_ptr = nullptr;
        if (sp.depth_fmt) {
            d_img.format = VkFormat(sp.depth_fmt);
            d_img.depth = true;
            d_img.stencil = sp.depth_stencil != 0;
            d_ptr = &d_img;
        }
        Pipeline* p = pipeline_resolve(d, c_ptrs, d_ptr);
        if (!p) spec_warmed[i] = 0;
        if (p) {
            const uint64_t pk = pipe_key(d, c_ptrs, d_ptr);
            std::lock_guard mk(memo_m);
            const size_t mask = pipe_memo.size() - 1;
            for (size_t pr = 0; pr < 4; ++pr) {
                PipeMemo& me = pipe_memo[(pk + pr) & mask];
                if (!me.p || me.key == pk) { me = {pk, 1, p}; break; }
            }
        }
    }
}

Shader* Renderer::shader(const Bound& dr, bool vs, const gcn::TexDim* dims, const uint8_t* kinds, uint32_t uint_in,
                         uint32_t sint_in, uint32_t scaled_in) {
    const uint8_t* obj = vs ? dr.vs : dr.ps;
    const uint64_t res = dr.shader_res[vs ? 0 : 1];
    const uint64_t object_key = shader_object_key(obj, vs, res);
    const uint64_t content = shader_code_hash(obj, vs, res);
    const uint64_t id = content ? content : object_key;
    const GnmShader& g = engine_shader_desc(obj, vs);
    // parameter locations: fixed by semantic (no dependence on the other stage), or, for a shader outside the
    // game's semantics, the pixel shader follows its vertex shader's export indices
    const GnmShader* vertex = !vs && dr.vs ? &engine_shader_desc(dr.vs, true) : nullptr;
    const bool fixed = fixed_semantics(g) && (!vertex || fixed_semantics(*vertex));
    uint64_t link = 0;
    bool named = content != 0;
    if (!vs && !fixed) {
        link = shader_code_hash(dr.vs, true, dr.shader_res[0]);
        if (!link) named = false, link = shader_object_key(dr.vs, true, dr.shader_res[0]);
    }
    // the variant: only the texture slots the code reads count (known from the library, or once converted)
    ShaderVariant v;
    std::copy_n(dims, 16, v.dims.begin()), std::copy_n(kinds, 16, v.kinds.begin());
    v.uint_in = uint_in, v.sint_in = sint_in, v.scaled_in = scaled_in;
    uint16_t slots = 0;
    const bool program_known = shader_library.slots(id, vs, slots);
    if (!program_known) {
        const uint64_t m64 = shader_tex_mask64(obj, vs, res);
        for (int i = 0; i < 16; ++i) slots |= uint16_t((m64 >> (i * 4) & 0xF ? 1 : 0) << i);
    }
    uint64_t key = nb::shader_key(id, vs, v.for_slots(slots), fixed, link);
    if (const auto it = shaders.find(key); it != shaders.end()) {
        if (it->second->ok) publish_shader_mask(object_key, it->second->res.tex_mask);
        return it->second.get();
    }
    auto sh = std::make_unique<Shader>();
    if (g.code && g.code_size) {
        const auto t0 = std::chrono::steady_clock::now();
        if (named && shader_library.find(key, sh->res)) ++shaders_from_library;
        else {
            const gcn::ShaderDesc d = nb::shader_desc(g, vs, v.for_slots(slots), fixed, vertex);
            // (the caller holds pipe_m: let it go while converting, so draws and the other compile
            // threads are not held up by this shader; the maps are only touched again after relocking)
            pipe_m.unlock();
            sh->res = gcn::recompile(d);
            pipe_m.lock();
            ++(!named ? made_unnamed : program_known ? made_variant : made_program);
            slots = sh->res.tex_mask;
            const ShaderVariant used = v.for_slots(slots);
            key = nb::shader_key(id, vs, used, fixed, link);
            if (named && !sh->res.spirv.empty() && opt.pipeline_cache && !shader_library.has(key)) shaders_made.add(key, id, vs, sh->res);
            static int logged = 0;
            if (logged++ < 200) {
                std::string what;
                for (size_t i = 0; i < 16; ++i)
                    if (used.dims[i] != gcn::TexDim::Tex2D || used.kinds[i])
                        what += " t" + std::to_string(i) + ":" + std::to_string(int(used.dims[i])) + "/" + std::to_string(used.kinds[i]) +
                                " (read as " + std::to_string(sh->res.tex_shapes[i]) + ")";
                log("native renderer: converted while playing: %s shader %016llx, %s;%s inputs %x %x %x", vs ? "vertex" : "pixel",
                    (unsigned long long)id, !named ? "no name" : program_known ? "a new variant" : "a new program", what.c_str(), uint_in, sint_in, scaled_in);
            }
        }
        VkShaderModuleCreateInfo mci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mci.codeSize = sh->res.spirv.size() * 4;
        mci.pCode = sh->res.spirv.data();
        sh->ok = !sh->res.spirv.empty() && vkCreateShaderModule(ctx.device, &mci, nullptr, &sh->module) == VK_SUCCESS;
        st.t_translate += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
        if (!sh->res.problems.empty() && sh->ok) {
            static int logged = 0;
            if (logged++ < 20)
                log("native renderer: %s shader %p: %s", vs ? "vertex" : "pixel", (const void*)obj,
                    sh->res.problems[0].c_str());
        }
    }
    ++st.shaders;
    if (!sh->ok) ++st.bad_shaders;
    else publish_shader_mask(object_key, sh->res.tex_mask);  // (a failure must not publish an empty usage mask)
    sh->key = key;
    const VkShaderModule module = sh->module;
    auto [cit, inserted] = shaders.try_emplace(key, std::move(sh));
    if (!inserted && module) vkDestroyShaderModule(ctx.device, module, nullptr);  // (another thread made it meanwhile)
    return cit->second.get();
}

// Ahead of time (first launch): the driver's code for a converted shader, in the pipeline cache. Nothing of the
// ~26,000 shaders stays in memory: a draw that needs it later builds it again from the caches, quickly.
void Renderer::precompile_shader(bool vs, const gcn::Result& r) {
    VkShaderModuleCreateInfo mci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mci.codeSize = r.spirv.size() * 4, mci.pCode = r.spirv.data();
    VkShaderModule module = VK_NULL_HANDLE;
    if (r.spirv.empty() || vkCreateShaderModule(ctx.device, &mci, nullptr, &module) != VK_SUCCESS) return;
    const uint64_t lkey = vs ? mix(mix(0x5052, uint64_t(module)), 0) : mix(0x4653, uint64_t(module));
    if (vs) vertex_library(module, VK_NULL_HANDLE);
    else fragment_library(module);
    std::unique_ptr<Lib> lib;
    {
        std::lock_guard lk(libs_m);
        if (auto it = libs.find(lkey); it != libs.end()) lib = std::move(it->second), libs.erase(it);
    }
    if (lib && lib->p) vkDestroyPipeline(ctx.device, lib->p, nullptr);
    vkDestroyShaderModule(ctx.device, module, nullptr);
    ++precompiled;
}

// Shaders and textures are prepared when the engine binds or moves them, on two threads: a shader is
// translated, a texture detiled without the renderer's lock and committed (image, staging copy in the shared
// upload slot) under it. A job whose resource changed again before it was done is dropped. (A buffer needs
// neither: engine_buffer_bind makes it.)
void Renderer::start_loader() {
    load_on=true;
    loader = std::thread([this] {
        for (;;) {
            LoadJob j;
            {
                std::unique_lock lk(load_m);
                load_cv.wait(lk,[&]{return !load_q.empty();});
                j=std::move(load_q.front());load_q.pop_front();
            }
            const uint64_t t0 = now_ns();
            if (engine_shader_key(reinterpret_cast<const uint8_t*>(j.obj), j.vs) != j.res) ++ld_stale;
            else load_shader(j);
            ld_ns += now_ns() - t0;
            {
                std::lock_guard lk(load_m);
                load_pending.erase(load_key(j));
            }
        }
    });
    loader.detach();
    log("native renderer: engine resources are prepared on the native asset loader when the engine loads or moves them");
    ntex_on = true;
    std::thread([this] {
        for (;;) {
            NativeTextureJob j;
            {
                std::unique_lock lk(ntex_qm);
                ntex_cv.wait(lk, [&] { return !ntex_q.empty(); });
                j = std::move(ntex_q.front()), ntex_q.pop_front();
            }
            if (j.tex) {
                const uint64_t t0 = now_ns();
                std::unique_ptr<Image> replaced;
                native_texture_load(j, replaced);  // (publishes the texture's new view)
                ntex_ns += now_ns() - t0;
                if (replaced) { std::lock_guard lk(m); bury(std::move(replaced)); }
            }
        }
    }).detach();
    log("native renderer: engine textures are native textures: the engine object carries the id, built from the engine's bind and mip events");
}

void Renderer::load_shader(const LoadJob& j) {
    if (j.obj < 0x10000) return;
    const bool vs = j.vs;
    const uint8_t* obj = reinterpret_cast<const uint8_t*>(j.obj);
    if (!j.res || engine_shader_key(obj, vs) != j.res) { ++ld_stale; return; }
    if (vs) {
        std::lock_guard lk(pipe_m);
        if (engine_shader_key(obj, vs) != j.res) { ++ld_stale; return; }
        gcn::TexDim dims[16];
        uint8_t kinds[16] = {};
        for (int i = 0; i < 16; ++i) dims[i] = gcn::TexDim::Tex2D;
        Bound dummy{};
        dummy.vs = obj;
        dummy.shader_res[0] = j.res;
        shader(dummy, true, dims, kinds);
    }
    // Pre-build any persisted pipeline specs that use this VS or PS so second runs have 0 misses
    warm_shader_specs(obj, vs, j.res);
}

}  // namespace d1::ng
