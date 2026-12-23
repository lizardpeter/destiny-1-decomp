// d1-shadertool: development tool for d1-native's own shader translator.
//
//   d1-shadertool decode <file>...     decode GCN programs, report problems and statistics
//   d1-shadertool dis <file>           disassemble one program
//   d1-shadertool survey <dir>          the shape of every program in a D1_PKG_SCAN_DUMP folder (k<kind>_*.code):
//                                       control flow, exec-mask regions, constant reads, what does not decode;
//                                       the facts the ahead-of-time recompiler is designed from
//   d1-shadertool recompile <dir>      recompile every pixel and vertex program of a D1_PKG_SCAN_DUMP folder
//                                       (k8_* / k9_*: the engine's shader object .hdr and its program .code),
//                                       report what was not recompiled exactly and the shape of the result;
//                                       with D1_VK_VALIDATION=1 every module also passes the validation layer
//   d1-shadertool check <dir> [pixel|vertex|all|branchy] [n] every recompiled shader against its GCN program (gcn_interp.h)
//                                       on n sets of random inputs (shader_check.cpp); D1_CHECK_ONLY=<name>
//   d1-shadertool translate <obj>...    translate dumped shader objects (vs_*.obj / ps_*.obj with
//                                       their .code / .fetch next to them) to <obj>.spv and
//                                       report what was not translated exactly
//
// Input files are raw shader code (e.g. *.code / *.fetch written by
// D1_NATIVE_GFX=observe D1_NATIVE_GFX_DUMP=<dir>). Shader bytes are game data: keep dumps
// outside the repository.
#include <cstdio>
#include <filesystem>
#include <functional>
#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "../gcn.h"
#include "../recompile.h"
#include "../vk/vk.h"
#include "../formats.h"
#include "../tiling.h"

using namespace d1::gcn;
int shader_check(const char* dir, const char* which, int seeds);

static std::vector<uint8_t> read_file(const char* path) {
    std::vector<uint8_t> d;
    if (FILE* f = std::fopen(path, "rb")) {
        uint8_t b[65536];
        size_t n;
        while ((n = std::fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + n);
        std::fclose(f);
    }
    return d;
}


// ---------------------------------------------------------------------------- survey
namespace {
struct Shape {
    bool decoded = false, branches = false, reducible = true, exec_writes = false, exec_balanced = true;
    uint32_t wqm = 0, cmpx = 0, other_exec = 0, kill = 0;
    uint32_t blocks = 1, loops = 0, exec_branches = 0, cb_imm = 0, cb_reg = 0, vbuf = 0, insts = 0, max_depth = 0;
};
bool writes_exec(const Inst& in) {
    if (in.op == Op::S_AND_SAVEEXEC_B64) return true;
    if ((in.enc == Enc::VOPC || (in.enc == Enc::VOP3 && in.opnum < 0x100)) && (in.opnum & 0x10)) return true;  // V_CMPX_* (0x10-0x1f of each 0x20)
    return in.dst.code == 126 && (in.enc == Enc::SOP1 || in.enc == Enc::SOP2);
}
Shape shape_of(const std::vector<uint8_t>& code) {
    Shape sh;
    Program p = decode(code.data(), uint32_t(code.size()));
    sh.decoded = p.problems.empty() && p.ended;
    sh.insts = uint32_t(p.insts.size());
    auto is_branch = [](Op o) {
        return o == Op::S_BRANCH || o == Op::S_CBRANCH_SCC0 || o == Op::S_CBRANCH_SCC1 || o == Op::S_CBRANCH_VCCZ ||
               o == Op::S_CBRANCH_VCCNZ || o == Op::S_CBRANCH_EXECZ || o == Op::S_CBRANCH_EXECNZ;
    };
    std::map<uint32_t, uint32_t> leader;  // pc -> block
    leader[0] = 0;
    for (const Inst& in : p.insts) {
        if (is_branch(in.op)) {
            sh.branches = true;
            if (in.op == Op::S_CBRANCH_EXECZ || in.op == Op::S_CBRANCH_EXECNZ) ++sh.exec_branches;
            leader[uint32_t(int64_t(in.pc) + 4 + int64_t(in.simm16) * 4)] = 0;
            leader[in.pc + in.size] = 0;
        }
        if (in.op == Op::S_BUFFER_LOAD_DWORD || in.op == Op::S_BUFFER_LOAD_DWORDX2 || in.op == Op::S_BUFFER_LOAD_DWORDX4 ||
            in.op == Op::S_BUFFER_LOAD_DWORDX8 || in.op == Op::S_BUFFER_LOAD_DWORDX16)
            (in.smrd_imm ? sh.cb_imm : sh.cb_reg)++;
        if (in.enc == Enc::MUBUF || in.enc == Enc::MTBUF) ++sh.vbuf;
    }
    // exec regions. A pixel shader's prologue copies exec and enters whole-quad mode (s_mov_b64 sX, exec;
    // s_wqm_b64 exec, exec) and its epilogue restores the copy: whole-quad execution is what a Vulkan
    // fragment shader's helper invocations already give, so that pair is no region. s_and_saveexec saves
    // into an SGPR pair and opens an if region; s_andn2_b64 exec flips it to its else; a write of exec
    // from a saved pair (s_mov_b64 / s_or_b64) closes the innermost one. V_CMPX masks lanes in place.
    std::vector<uint16_t> stack;
    std::vector<uint16_t> copies;  // SGPR pairs holding a copy of exec
    for (const Inst& in : p.insts) {
        if (in.op == Op::S_MOV_B64 && in.src[0].code == 126 && in.dst.code != 126) { copies.push_back(in.dst.code); continue; }
        if (!writes_exec(in)) continue;
        if (in.op == Op::S_WQM_B64) { ++sh.wqm; continue; }
        if (in.enc == Enc::VOPC || in.enc == Enc::VOP3) { ++sh.cmpx; sh.exec_writes = true; continue; }
        if (in.op == Op::S_MOV_B64 && std::find(copies.begin(), copies.end(), in.src[0].code) != copies.end() &&
            stack.empty()) continue;  // (back to a copy: the epilogue, or the end of a loop over lanes)
        if (in.op == Op::S_AND_B64 && (in.src[0].code == 126 || in.src[1].code == 126)) { ++sh.kill; sh.exec_writes = true; continue; }  // lanes discarded
        sh.exec_writes = true;
        if (in.op == Op::S_AND_SAVEEXEC_B64) {
            stack.push_back(in.dst.code);
            sh.max_depth = std::max<uint32_t>(sh.max_depth, uint32_t(stack.size()));
        } else if (in.op == Op::S_ANDN2_B64) {
            if (stack.empty()) sh.exec_balanced = false;
        } else if (in.op == Op::S_MOV_B64 || in.op == Op::S_OR_B64) {
            const uint16_t a = in.src[0].code, b = in.num_src > 1 ? in.src[1].code : 0xffff;
            if (!stack.empty() && (a == stack.back() || b == stack.back())) stack.pop_back();
            else sh.exec_balanced = false;
        } else {
            sh.exec_balanced = false;
            ++sh.other_exec;
        }
    }
    if (!stack.empty()) sh.exec_balanced = false;
    // control-flow graph over the blocks; reducible when every retreating edge (DFS) targets a dominator
    uint32_t nb = 0;
    for (auto& [pc, b] : leader) b = nb++;
    sh.blocks = nb;
    std::vector<std::vector<uint32_t>> succ(nb);
    auto block_at = [&](uint32_t pc) { auto it = leader.upper_bound(pc); --it; return it->second; };
    for (size_t k = 0; k < p.insts.size(); ++k) {
        const Inst& in = p.insts[k];
        const uint32_t b = block_at(in.pc);
        const bool last = k + 1 == p.insts.size() || leader.count(p.insts[k + 1].pc);
        if (is_branch(in.op)) {
            const uint32_t t = uint32_t(int64_t(in.pc) + 4 + int64_t(in.simm16) * 4);
            if (leader.count(t)) succ[b].push_back(leader[t]);
            if (in.op != Op::S_BRANCH && k + 1 < p.insts.size()) succ[b].push_back(block_at(p.insts[k + 1].pc));
        } else if (last && in.op != Op::S_ENDPGM && in.op != Op::S_SETPC_B64 && k + 1 < p.insts.size()) {
            succ[b].push_back(block_at(p.insts[k + 1].pc));
        }
    }
    // dominators (iterative, blocks in order are a good enough order for these small graphs)
    std::vector<std::vector<bool>> dom(nb, std::vector<bool>(nb, true));
    dom[0].assign(nb, false), dom[0][0] = true;
    std::vector<std::vector<uint32_t>> pred(nb);
    for (uint32_t b = 0; b < nb; ++b)
        for (uint32_t t : succ[b]) pred[t].push_back(b);
    for (bool changed = true; changed;) {
        changed = false;
        for (uint32_t b = 1; b < nb; ++b) {
            std::vector<bool> d(nb, !pred[b].empty());
            for (uint32_t q : pred[b])
                for (uint32_t i = 0; i < nb; ++i) d[i] = d[i] && dom[q][i];
            d[b] = true;
            if (d != dom[b]) dom[b] = d, changed = true;
        }
    }
    std::vector<uint8_t> state(nb, 0);  // 0 new, 1 on stack, 2 done
    std::function<void(uint32_t)> dfs = [&](uint32_t b) {
        state[b] = 1;
        for (uint32_t t : succ[b]) {
            if (state[t] == 1) { ++sh.loops; if (!dom[b][t]) sh.reducible = false; }
            else if (state[t] == 0) dfs(t);
        }
        state[b] = 2;
    };
    dfs(0);
    return sh;
}
int survey(const char* dir) {
    std::map<uint32_t, std::vector<Shape>> by_kind;
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        const std::string n = e.path().filename().string();
        if (n.size() < 7 || n[0] != 'k' || n.substr(n.size() - 5) != ".code") continue;
        const uint32_t kind = uint32_t(std::atoi(n.c_str() + 1));
        by_kind[kind].push_back(shape_of(read_file(e.path().string().c_str())));
    }
    for (auto& [kind, v] : by_kind) {
        uint64_t dec = 0, br = 0, irr = 0, loops = 0, ex = 0, exbal = 0, exbr = 0, cbi = 0, cbr = 0, vb = 0, deep = 0, ins = 0;
        uint64_t wqm = 0, cmpx = 0, other = 0, regions = 0, kill = 0;
        uint32_t maxb = 0, maxd = 0;
        for (const Shape& s : v) {
            dec += s.decoded, br += s.branches, irr += !s.reducible, loops += s.loops > 0, ex += s.exec_writes;
            exbal += s.exec_writes && s.exec_balanced, exbr += s.exec_branches > 0, cbi += s.cb_imm, cbr += s.cb_reg;
            vb += s.vbuf > 0, deep += s.max_depth > 2, ins += s.insts;
            wqm += s.wqm > 0, cmpx += s.cmpx > 0, other += s.other_exec > 0, regions += s.max_depth > 0, kill += s.kill > 0;
            maxb = std::max(maxb, s.blocks), maxd = std::max(maxd, s.max_depth);
        }
        std::printf("kind %u: %zu programs (%.0f instructions on average), %llu decode cleanly\n", kind, v.size(),
                    v.empty() ? 0.0 : double(ins) / double(v.size()), (unsigned long long)dec);
        std::printf("  control flow: %llu branch (%llu with a loop, %llu irreducible; at most %u blocks), %llu skip on an empty exec\n",
                    (unsigned long long)br, (unsigned long long)loops, (unsigned long long)irr, maxb, (unsigned long long)exbr);
        std::printf("  exec masks: %llu whole-quad prologues; %llu change exec otherwise: %llu with if/else regions, %llu with V_CMPX, "
                    "%llu discarding lanes (s_and_b64 exec, exec, ...), %llu with other exec writes; %llu only in nested if/else regions; "
                    "%llu nest deeper than 2 (max %u)\n",
                    (unsigned long long)wqm, (unsigned long long)ex, (unsigned long long)regions, (unsigned long long)cmpx,
                    (unsigned long long)kill, (unsigned long long)other, (unsigned long long)exbal, (unsigned long long)deep, maxd);
        std::printf("  constant reads: %llu at a fixed offset, %llu at a register offset | %llu programs read buffers per lane\n",
                    (unsigned long long)cbi, (unsigned long long)cbr, (unsigned long long)vb);
    }
    return 0;
}
}  // namespace

namespace {
// A shader description from a stored shader object, as the renderer makes it from the object the engine
// binds (the stage's Gnm shader: usage slots, user SGPRs, the pixel shader's input VGPR layout).
bool desc_from_object(const std::vector<uint8_t>& obj, bool vs, ShaderDesc& d) {
    const size_t g = vs ? 0x14 : 0;
    const size_t regs = vs ? 0x1C : 0x30;
    if (obj.size() < g + 8 + regs + 4) return false;
    auto u32 = [&](size_t off) { uint32_t v; std::memcpy(&v, obj.data() + off, 4); return v; };
    d.stage = vs ? Stage::Vertex : Stage::Pixel;
    const uint32_t nslots = u32(g) >> 24;
    if (obj.size() < g + 8 + regs + 4 + 4 * nslots) return false;
    d.user_sgprs = (u32(g + 8 + 12) >> 1) & 0x1F;
    if (!vs) d.ps_input_addr = u32(g + 8 + 0x1C);
    for (uint32_t k = 0; k < nslots; ++k) {
        const uint8_t* b = obj.data() + g + 8 + regs + 4 + 4 * k;
        d.slots.push_back({b[0], b[1], b[2], b[3]});
    }
    return true;
}
int recompile_dir(const char* dir) {
    d1::vk::Context ctx;
    const bool validate = std::getenv("D1_VK_VALIDATION") != nullptr;
    if (validate) {
        char err[256] = {};
        if (!d1::vk::create_context(ctx, -1, nullptr, 0, err, sizeof err)) {
            std::printf("Vulkan: %s\n", err);
            return 1;
        }
    }
    struct Count { uint64_t programs = 0, clean = 0, branchy = 0, lane_ifs = 0, selects = 0, loops = 0, selections = 0, any = 0, invalid = 0, spirv_words = 0; };
    std::map<uint32_t, Count> by_kind;
    std::map<std::string, uint64_t> problems;
    uint64_t shapes[4] = {}, integers = 0;  // texture slots by what the code reads there
    std::vector<std::string> names;
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        const std::string n = e.path().filename().string();
        if ((n.rfind("k8_", 0) == 0 || n.rfind("k9_", 0) == 0) && n.size() > 5 && n.substr(n.size() - 5) == ".code") names.push_back(n);
    }
    std::sort(names.begin(), names.end());
    const char* only = std::getenv("D1_RECOMPILE_ONLY");  // one program (file name), for debugging
    for (const std::string& n : names) {
        if (only && n.find(only) == std::string::npos) continue;
        const bool vs = n[1] == '9';
        const std::string base = std::string(dir) + "/" + n.substr(0, n.size() - 5);
        const auto code = read_file((base + ".code").c_str());
        const auto hdr = read_file((base + ".hdr").c_str());
        ShaderDesc d;
        if (!desc_from_object(hdr, vs, d)) continue;
        d.code = code.data(), d.code_size = uint32_t(code.size());
        if (vs) {  // the fetch shader is stored after the program (the loader points the object at it)
            uint32_t fetch_off = 0;
            std::memcpy(&fetch_off, hdr.data() + 4, 4);
            if (fetch_off < code.size()) d.fetch = code.data() + fetch_off, d.fetch_size = uint32_t(code.size() - fetch_off);
        }
        // as the shader library converts it: first everything 2D and float, then as the code reads it
        Result r = recompile(d);
        bool other = false;
        for (int i = 0; i < 16; ++i) {
            d.tex_dims[i] = TexDim(r.tex_shapes[i]), d.tex_kind[i] = r.tex_formats[i];
            other |= r.tex_shapes[i] || r.tex_formats[i];
        }
        d.uint_inputs = r.uint_reads, d.sint_inputs = r.sint_reads;
        if (other || d.uint_inputs || d.sint_inputs) r = recompile(d);
        Count& c = by_kind[vs ? 9 : 8];
        ++c.programs;
        c.clean += r.problems.empty();
        c.branchy += r.uses_branches;
        c.spirv_words += r.spirv.size();
        // the shape of the result: per-lane ifs (selections on the EXEC bit are not told apart from the
        // others in the binary: counted as all selections), selects, loops, subgroup votes
        for (size_t w = 5; w < r.spirv.size();) {
            const uint32_t op = r.spirv[w] & 0xFFFF, len = r.spirv[w] >> 16;
            if (op == 247) ++c.selections;
            if (op == 246) ++c.loops;
            if (op == 169) ++c.selects;
            if (op == 335) ++c.any;
            if (!len) break;
            w += len;
        }
        for (auto& p : r.problems) ++problems[p];
        for (int i = 0; i < 16; ++i) if (r.tex_mask >> i & 1) ++shapes[r.tex_shapes[i] & 3], integers += r.tex_formats[i] != 0;
        if (only) {
            std::printf("%s: %zu words, %zu problems\n", n.c_str(), r.spirv.size(), r.problems.size());
            if (FILE* f = std::fopen((n + ".spv").c_str(), "wb")) std::fwrite(r.spirv.data(), 4, r.spirv.size(), f), std::fclose(f);
        }
        if (validate) {
            VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            ci.codeSize = r.spirv.size() * 4, ci.pCode = r.spirv.data();
            VkShaderModule m = VK_NULL_HANDLE;
            std::fflush(stdout);
            if (d1::vk::vkCreateShaderModule(ctx.device, &ci, nullptr, &m) != VK_SUCCESS) {
                ++c.invalid;
                std::printf("  invalid: %s\n", n.c_str());
            } else {
                d1::vk::vkDestroyShaderModule(ctx.device, m, nullptr);
            }
        }
    }
    for (auto& [k, c] : by_kind)
        std::printf("kind %u: %llu programs, %llu without remarks, %llu branch | %llu selections, %llu loops, %llu selects, "
                    "%llu subgroup votes | %.0f SPIR-V words on average%s\n",
                    k, (unsigned long long)c.programs, (unsigned long long)c.clean, (unsigned long long)c.branchy,
                    (unsigned long long)c.selections, (unsigned long long)c.loops, (unsigned long long)c.selects,
                    (unsigned long long)c.any, c.programs ? double(c.spirv_words) / double(c.programs) : 0.0,
                    validate ? (" | " + std::to_string(c.invalid) + " rejected by validation").c_str() : "");
    std::printf("texture slots: %llu 2D, %llu array, %llu 3D, %llu cube; %llu of them integers\n", (unsigned long long)shapes[0],
                (unsigned long long)shapes[1], (unsigned long long)shapes[2], (unsigned long long)shapes[3], (unsigned long long)integers);
    std::vector<std::pair<uint64_t, std::string>> top;
    for (auto& [p, c] : problems) top.push_back({c, p});
    std::sort(top.rbegin(), top.rend());
    for (size_t i = 0; i < top.size() && i < 30; ++i) std::printf("%8llu  %s\n", (unsigned long long)top[i].first, top[i].second.c_str());
    if (validate) d1::vk::destroy_context(ctx);
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 3 && !(argc == 2 && std::string(argv[1]) == "vkinfo")) {
        std::fprintf(stderr, "usage: %s decode|dis <file>...\n", argv[0]);
        return 2;
    }
    const std::string cmd = argv[1];
    if (cmd == "survey") return survey(argv[2]);
    if (cmd == "recompile") return recompile_dir(argv[2]);
    if (cmd == "check") return shader_check(argv[2], argc > 3 ? argv[3] : "all", argc > 4 ? std::atoi(argv[4]) : 3);
    if (cmd == "dis") {
        auto d = read_file(argv[2]);
        Program p = decode(d.data(), uint32_t(d.size()));
        for (auto& in : p.insts) std::printf("%5x: %s\n", in.pc, disassemble(in).c_str());
        for (auto& e : p.problems) std::printf("PROBLEM: %s\n", e.c_str());
        return p.problems.empty() && p.ended ? 0 : 1;
    }
    if (cmd == "vkinfo") {  // create the native renderer's Vulkan 1.4 context
        d1::vk::Context ctx;
        char err[256] = {};
        if (!d1::vk::create_context(ctx, -1, nullptr, 0, err, sizeof err)) {
            std::printf("Vulkan: %s\n", err);
            return 1;
        }
        std::printf("Vulkan %u.%u.%u on %s (host image copy %s)\n",
                    VK_API_VERSION_MAJOR(ctx.api_version), VK_API_VERSION_MINOR(ctx.api_version),
                    VK_API_VERSION_PATCH(ctx.api_version), ctx.name, ctx.host_image_copy ? "yes" : "no");
        d1::vk::destroy_context(ctx);
        return 0;
    }
    if (cmd == "detile") {  // detile dumped textures (tex_*.tsharp + .mem) to <name>.ppm (mip 0, slice 0)
        for (int i = 2; i < argc; ++i) {
            const std::string tpath = argv[i], base = tpath.substr(0, tpath.size() - 7);
            auto tb = read_file(tpath.c_str());
            auto mem = read_file((base + ".mem").c_str());
            if (tb.size() < 32) continue;
            uint32_t t[8];
            std::memcpy(t, tb.data(), 32);
            const auto ts = d1::fmt::decode_tsharp(t);
            const auto fi = d1::fmt::data_format(ts.dfmt);
            d1::tiling::Surface s;
            s.tile_mode = ts.tiling, s.bpp = fi.bpp, s.block = fi.block, s.pow2 = ts.pow2;
            s.width = ts.width, s.height = ts.height, s.pitch = ts.pitch;
            s.depth = ts.type == 10 ? ts.depth : 1;
            s.layers = (ts.type == 13 || ts.type == 11) ? ts.last_array + 1 : 1;
            s.levels = ts.last_level + 1;
            if (fi.bpp == 0 || fi.bpp == 96) {
                std::printf("%s: format %u unsupported\n", tpath.c_str(), ts.dfmt);
                continue;
            }
            d1::tiling::layout(s);
            std::printf("%s: %ux%u pitch %u fmt %u/%u type %u tile %s levels %u layers %u: %llu bytes (dump %zu)\n",
                        tpath.c_str(), ts.width, ts.height, ts.pitch, ts.dfmt, ts.nfmt, ts.type,
                        d1::tiling::tile_mode_name(ts.tiling), s.levels, s.layers,
                        (unsigned long long)s.total_size, mem.size());
            if (mem.size() < s.mips[0].offset + s.mips[0].size) continue;
            const uint32_t bw = fi.block ? (ts.width + 3) / 4 : ts.width, bh = fi.block ? (ts.height + 3) / 4 : ts.height;
            std::vector<uint8_t> lin(size_t(bw) * bh * s.layers * std::max(1u, s.depth) * (fi.bpp / 8));
            d1::tiling::detile(s, 0, mem.data(), lin.data());
            // preview as RGB
            std::vector<uint8_t> rgb(size_t(ts.width) * ts.height * 3);
            auto put = [&](uint32_t x, uint32_t y, uint8_t r, uint8_t g, uint8_t b) {
                if (x < ts.width && y < ts.height) { auto* p = &rgb[(size_t(y) * ts.width + x) * 3]; p[0] = r, p[1] = g, p[2] = b; }
            };
            auto c565 = [](uint16_t c, uint8_t o[3]) { o[0] = uint8_t((c >> 11) * 255 / 31); o[1] = uint8_t(((c >> 5) & 63) * 255 / 63); o[2] = uint8_t((c & 31) * 255 / 31); };
            if (ts.dfmt == 10) {
                for (uint32_t y = 0; y < bh; ++y) for (uint32_t x = 0; x < bw; ++x) { const uint8_t* p = &lin[(size_t(y) * bw + x) * 4]; put(x, y, p[0], p[1], p[2]); }
            } else if (ts.dfmt == 1 || ts.dfmt == 3) {
                const uint32_t b = ts.dfmt == 1 ? 1 : 2;
                for (uint32_t y = 0; y < bh; ++y) for (uint32_t x = 0; x < bw; ++x) { const uint8_t* p = &lin[(size_t(y) * bw + x) * b]; put(x, y, p[0], b > 1 ? p[1] : p[0], p[0]); }
            } else if (ts.dfmt == 35 || ts.dfmt == 36 || ts.dfmt == 37) {
                const uint32_t bs = fi.bpp / 8, coff = ts.dfmt == 35 ? 0 : 8;
                for (uint32_t by = 0; by < bh; ++by) for (uint32_t bx = 0; bx < bw; ++bx) {
                    const uint8_t* blk = &lin[(size_t(by) * bw + bx) * bs] + coff;
                    uint16_t c0, c1; uint32_t idx; std::memcpy(&c0, blk, 2); std::memcpy(&c1, blk + 2, 2); std::memcpy(&idx, blk + 4, 4);
                    uint8_t c[4][3]; c565(c0, c[0]); c565(c1, c[1]);
                    for (int k = 0; k < 3; ++k) {
                        if (c0 > c1 || coff) { c[2][k] = uint8_t((2 * c[0][k] + c[1][k]) / 3); c[3][k] = uint8_t((c[0][k] + 2 * c[1][k]) / 3); }
                        else { c[2][k] = uint8_t((c[0][k] + c[1][k]) / 2); c[3][k] = 0; }
                    }
                    for (uint32_t py = 0; py < 4; ++py) for (uint32_t px = 0; px < 4; ++px) {
                        const uint32_t s2 = (idx >> (2 * (py * 4 + px))) & 3;
                        put(bx * 4 + px, by * 4 + py, c[s2][0], c[s2][1], c[s2][2]);
                    }
                }
            } else if (ts.dfmt == 38 || ts.dfmt == 39) {
                const uint32_t bs = fi.bpp / 8;
                for (uint32_t by = 0; by < bh; ++by) for (uint32_t bx = 0; bx < bw; ++bx) {
                    const uint8_t* blk = &lin[(size_t(by) * bw + bx) * bs];
                    uint8_t a0 = blk[0], a1 = blk[1]; uint64_t bits = 0; std::memcpy(&bits, blk + 2, 6);
                    uint8_t pal[8] = {a0, a1};
                    for (int k = 2; k < 8; ++k) pal[k] = a0 > a1 ? uint8_t(((8 - k) * a0 + (k - 1) * a1) / 7) : (k < 6 ? uint8_t(((6 - k) * a0 + (k - 1) * a1) / 5) : (k == 6 ? 0 : 255));
                    for (uint32_t pz = 0; pz < 16; ++pz) { const uint8_t v = pal[(bits >> (3 * pz)) & 7]; put(bx * 4 + pz % 4, by * 4 + pz / 4, v, v, v); }
                }
            } else {
                std::printf("  (no preview for format %u)\n", ts.dfmt);
                continue;
            }
            if (FILE* f = std::fopen((base + ".ppm").c_str(), "wb")) {
                std::fprintf(f, "P6 %u %u 255\n", ts.width, ts.height);
                std::fwrite(rgb.data(), 1, rgb.size(), f);
                std::fclose(f);
            }
        }
        return 0;
    }
    if (cmd == "translate") {
        size_t ok = 0, total = 0;
        std::map<std::string, size_t> problems;
        for (int i = 2; i < argc; ++i) {
            const std::string obj_path = argv[i];
            const std::string base = obj_path.substr(0, obj_path.size() - 4);
            const bool vs = obj_path.find("vs_") != std::string::npos;
            auto obj = read_file(obj_path.c_str());
            auto code = read_file((base + ".code").c_str());
            auto fetch = read_file((base + ".fetch").c_str());
            if (obj.size() < 0x80 || code.empty()) continue;
            ++total;
            d1::gcn::ShaderDesc d;
            d.stage = vs ? d1::gcn::Stage::Vertex : d1::gcn::Stage::Pixel;
            const size_t g = vs ? 0x14 : 0;  // Gnm shader inside the object
            auto u32 = [&](size_t off) { uint32_t v; std::memcpy(&v, obj.data() + off, 4); return v; };
            const uint32_t common = u32(g), nslots = common >> 24;
            const size_t regs = vs ? 0x1C : 0x30;
            d.user_sgprs = (u32(g + 8 + 12) >> 1) & 0x1F;
            if (!vs) d.ps_input_addr = u32(g + 8 + 0x1C);
            for (uint32_t k = 0; k < nslots; ++k) {
                const uint8_t* b = obj.data() + g + 8 + regs + 4 + 4 * k;
                d.slots.push_back({b[0], b[1], b[2], b[3]});
            }
            d.code = code.data(), d.code_size = uint32_t(code.size());
            if (!fetch.empty()) d.fetch = fetch.data(), d.fetch_size = uint32_t(fetch.size());
            auto r = d1::gcn::recompile(d);
            if (FILE* f = std::fopen((base + ".spv").c_str(), "wb")) {
                std::fwrite(r.spirv.data(), 4, r.spirv.size(), f);
                std::fclose(f);
            }
            if (r.problems.empty()) ++ok;
            for (auto& p : r.problems) ++problems[p];
        }
        std::printf("%zu shaders, %zu translated without remarks\n", total, ok);
        for (auto& [p, c] : problems) std::printf("%6zu  %s\n", c, p.c_str());
        return 0;
    }
    std::map<std::string, size_t> ops;
    size_t files = 0, clean = 0, insts = 0;
    for (int i = 2; i < argc; ++i) {
        auto d = read_file(argv[i]);
        Program p = decode(d.data(), uint32_t(d.size()));
        ++files;
        insts += p.insts.size();
        for (auto& in : p.insts) ++ops[op_name(in.op)];
        if (p.problems.empty() && p.ended) ++clean;
        else {
            std::printf("%s:", argv[i]);
            for (auto& e : p.problems) std::printf(" [%s]", e.c_str());
            if (!p.ended) std::printf(" [no end]");
            std::printf("\n");
        }
    }
    std::printf("%zu programs, %zu clean, %zu instructions, %zu distinct opcodes\n", files, clean, insts, ops.size());
    return clean == files ? 0 : 1;
}
