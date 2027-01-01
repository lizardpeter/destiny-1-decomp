// GCN (gfx7) -> SPIR-V recompiler. See recompile.h for the execution model.
#include "recompile.h"

#include "own_programs.h"

#include <algorithm>
#include <cmath>
#include <array>
#include <bitset>
#include <functional>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <type_traits>

#include "gcn.h"
#include "spirv.h"

namespace d1::gcn {
namespace {

using namespace spv;

// Where a scalar register's value came from (for resolving descriptors).
struct Origin {
    bool operator==(const Origin&) const = default;
    enum Kind : uint8_t { None, User, Table } kind = None;
    uint32_t reg = 0;      // User: user-data register index (0..15 SGPRs, 16+ extended user data)
    uint8_t table = 0;     // Table: usage type of the table pointer
    uint8_t table_api = 0; // Table: API slot of the table pointer
    uint32_t dword = 0;    // Table: dword index inside the table
};

struct ResRef {
    bool ok = false;
    uint8_t api = 0;
};

class Recompiler {
public:
    Recompiler(const ShaderDesc& d, Result& r, uint32_t stride = 0, bool fused = false) : point_stride_(stride), fused_(fused), d_(d), r_(r) {}
    void run();

private:
    // ---------------------------------------------------------------- setup
    void problem(const std::string& s) {
        if (problems_seen_.insert(s).second) r_.problems.push_back(s);
    }
    void types() {
        tvoid_ = m_.t_void(), tbool_ = m_.t_bool(), tu_ = m_.t_u32(), ti_ = m_.t_i32(), tf_ = m_.t_f32();
        tv2f_ = m_.t_vec(tf_, 2), tv3f_ = m_.t_vec(tf_, 3), tv4f_ = m_.t_vec(tf_, 4);
        tv2u_ = m_.t_vec(tu_, 2), tv3u_ = m_.t_vec(tu_, 3), tv4u_ = m_.t_vec(tu_, 4);
        tv2i_ = m_.t_vec(ti_, 2), tv3i_ = m_.t_vec(ti_, 3);
        tpu_ = m_.t_ptr(SCPrivate, tu_);
        tpuf_ = m_.t_ptr(SCFunction, tu_);
    }
    Id global(Id ptr_type, StorageClass sc, Id init = 0) {
        const Id v = m_.variable(ptr_type, sc, init);
        interface_.push_back(v);
        return v;
    }
    // Registers are function-local variables: the driver turns them into SSA values, so a register
    // written only with uniform values (every scalar register outside the lane masks) stays uniform.
    Id reg_var(const char* prefix, uint32_t i, uint32_t init) {
        const Id v = m_.function_variable(tpuf_, m_.c_u32(init));
        char b[16];
        std::snprintf(b, sizeof b, "%s%u", prefix, i);
        m_.name(v, b);
        return v;
    }
    Id sreg(uint32_t i) {
        auto& v = sregs_[i];
        if (!v) v = reg_var("s", i, i == 126 ? 1u : 0u);  // EXEC starts with this lane on
        return v;
    }
    Id indexed_vregs_ = 0;
    uint32_t finite_[256] = {};  // the block (counted from 1) in which v_rsq_clamp gave this register its value
    std::map<uint32_t, std::array<Id, 2>> halves_;  // what v_cvt_pkrtz packed into a register, before that
    bool packed_here(uint32_t vgpr, size_t index) const;
    Id vreg(uint32_t i) {
        if (indexed_vregs_) return m_.op_r(OpAccessChain, tpuf_, {indexed_vregs_, m_.c_u32(i)});
        auto& v = vregs_[i];
        if (!v) v = reg_var("v", i, 0);
        return v;
    }
    Id spill_var(uint32_t vgpr, uint32_t lane) {  // v_writelane / v_readlane: one lane of a VGPR used as SGPR spill space
        Id& v = spills_[vgpr * 64 + (lane & 63)];
        if (!v) v = reg_var("spill", vgpr * 64 + (lane & 63), 0);
        return v;
    }
    Id scc() {
        if (!scc_) {
            scc_ = m_.function_variable(m_.t_ptr(SCFunction, tbool_), m_.c_bool(false));
            m_.name(scc_, "scc");
        }
        return scc_;
    }

    // ---------------------------------------------------------------- value helpers
    Id ld(Id var, Id type) { return m_.op_r(OpLoad, type, {var}); }
    void st(Id var, Id val) { m_.op(OpStore, {var, val}); }
    Id u2f(Id u) { return m_.op_r(OpBitcast, tf_, {u}); }
    Id f2u(Id f) { return m_.op_r(OpBitcast, tu_, {f}); }
    Id u2i(Id u) { return m_.op_r(OpBitcast, ti_, {u}); }
    Id i2u(Id i) { return m_.op_r(OpBitcast, tu_, {i}); }
    Id bit0(Id u) {  // lane bit of a mask register value
        return m_.op_r(OpINotEqual, tbool_, {m_.op_r(OpBitwiseAnd, tu_, {u, m_.c_u32(1)}), m_.c_u32(0)});
    }
    Id b2u(Id b) { return m_.op_r(OpSelect, tu_, {b, m_.c_u32(1), m_.c_u32(0)}); }
    Id exec_bit() { return bit0(ld(sreg(126), tu_)); }

    // Raw 32-bit read of an operand.
    Id read_u(const Operand& o, const Inst& in) {
        const uint16_t c = o.code;
        if (c < 104 || c == 106 || c == 107 || c == 124 || c == 126 || c == 127) return ld(sreg(c), tu_);
        if (c >= 256) return ld(vreg(c - 256), tu_);
        if (o.is_inline_const()) return m_.c_u32(inline_constant(c));
        if (c == 255) return m_.c_u32(in.literal);
        if (c == 251) return b2u(m_.op_r(OpLogicalNot, tbool_, {bit0(ld(sreg(106), tu_))}));  // VCCZ
        if (c == 252) return b2u(m_.op_r(OpLogicalNot, tbool_, {exec_bit()}));               // EXECZ
        if (c == 253) return b2u(ld(scc(), tbool_));
        char b[64];
        std::snprintf(b, sizeof b, "unsupported operand %u", c);
        problem(b);
        return m_.c_u32(0);
    }
    Id read_f(const Operand& o, const Inst& in) {
        Id v = u2f(read_u(o, in));
        if (o.abs) v = m_.ext(tf_, GlslFAbs, {v});
        if (o.neg) v = m_.op_r(OpFNegate, tf_, {v});
        return v;
    }
    Id read_i(const Operand& o, const Inst& in) { return u2i(read_u(o, in)); }

    // Vector destination write. Vector instructions run inside a per-lane `if` on EXEC (Pred::Lane) or
    // where every lane is known active (Pred::All), so the write is a plain store; only instructions that
    // must run in uniform control flow (cross-lane and derivative operations) write through a select.
    void write_v(uint32_t vgpr, Id u) {
        finite_[vgpr & 255] = 0;
        if (mode_ == Pred::Select) {
            const Id old = ld(vreg(vgpr), tu_);
            u = m_.op_r(OpSelect, tu_, {exec_bit(), u, old});
        }
        st(vreg(vgpr), u);
    }
    void write_vf(const Inst& in, Id f) {
        if (in.enc == Enc::VOP3) {
            if (in.omod == 1) f = m_.op_r(OpFMul, tf_, {f, m_.c_f32(2.0f)});
            else if (in.omod == 2) f = m_.op_r(OpFMul, tf_, {f, m_.c_f32(4.0f)});
            else if (in.omod == 3) f = m_.op_r(OpFMul, tf_, {f, m_.c_f32(0.5f)});
            if (in.clamp) f = m_.ext(tf_, GlslNClamp, {f, m_.c_f32(0.0f), m_.c_f32(1.0f)});
        }
        write_v(uint32_t(in.dst.vgpr()), f2u(f));
    }
    void write_s(uint32_t s, Id u) {
        if (s < 104 || s == 106 || s == 107 || s == 124 || s == 126 || s == 127) st(sreg(s), u);
        else {
            char b[64];
            std::snprintf(b, sizeof b, "unsupported scalar destination %u", s);
            problem(b);
        }
    }
    // A lane-mask destination: lane bit in the low register, high = 0.
    void write_mask(uint32_t s, Id b) {
        write_s(s, b2u(b));
        write_s(s + 1, m_.c_u32(0));
    }
    // A mask written by a vector instruction (compare, carry): inactive lanes get 0. Inside a per-lane `if`
    // that is the `else` the run closes with (zero_masks_); in uniform control flow it is the EXEC term.
    void write_lane_mask(uint32_t s, Id b) {
        if (mode_ == Pred::Select) b = m_.op_r(OpLogicalAnd, tbool_, {b, exec_bit()});
        else if (mode_ == Pred::Lane) zero_masks_.insert(s);
        write_mask(s, b);
    }

    // ---------------------------------------------------------------- resources
    void analyse_origins(const Program& p);
    ResRef resolve(uint32_t first_sgpr, size_t inst_index, uint8_t want_type);
    // a constant buffer's dword (its uniform buffer); `known`: the index when it is a constant
    Id cb_read(uint8_t slot, Id dword_idx, int64_t known = -1);
    Id slot_word(uint8_t slot);              // a texture slot's view and sampler (push constants)
    Id tex_array_var(TexDim td, uint8_t tk);
    Id sampler_array_var();
    Id load_texture(uint8_t api);
    Id load_sampler(uint8_t api);
    void use_cb(uint8_t api);
    bool one_matrix_each();

    // ---------------------------------------------------------------- translation
    void prologue();
    void emit(const Inst& in, size_t index);
    void emit_vop(const Inst& in);
    void emit_cmp(const Inst& in);
    void emit_scalar(const Inst& in);
    void emit_smrd(const Inst& in, size_t index);
    void emit_mimg(const Inst& in, size_t index);
    void emit_exp(const Inst& in);
    void emit_interp(const Inst& in);
    void emit_fetch_call();
    void emit_buffer_load(const Inst& in, size_t index);
    bool own_pixel_read(const Inst& in, size_t index, Result::OwnPixel& out);
    TexDim texture_shape(const Inst& in, size_t index, bool& shared) const;
    uint8_t texture_format(const Inst& in, size_t index) const;
    void input_format(const VertexAttrib& a);
    Id input_attachment(uint32_t j);
    uint16_t own_seen_ = 0, own_bad_ = 0;  // texture slots with an image read at the own pixel / elsewhere
    // (own_pixel_read's view of the program, made once: its branches, the lowest pc a backward branch
    // reaches, and each VGPR's first write)
    bool own_ready_ = false;
    std::vector<std::pair<size_t, uint32_t>> own_branches_;
    std::vector<size_t> own_first_write_;
    Id input_vars_[kMaxLocalReadAttachments] = {};

    const uint32_t point_stride_;
    const bool fused_;  // (recompile())
    const ShaderDesc& d_;
    Result& r_;
    Module m_;
    Program prog_, fetch_;
    std::set<std::string> problems_seen_;
    Id tvoid_{}, tbool_{}, tu_{}, ti_{}, tf_{}, tv2f_{}, tv3f_{}, tv4f_{}, tv2u_{}, tv3u_{}, tv4u_{}, tv2i_{}, tv3i_{};
    Id tpu_{}, tpuf_{};
    Id sregs_[128] = {}, vregs_[256] = {}, scc_ = 0;
    std::vector<Id> interface_;
    // how vector instructions are predicated on EXEC at the instruction being emitted
    enum class Pred : uint8_t { All, Lane, Select } mode_ = Pred::All;
    bool exec_all_ = true;              // every lane known active (EXEC all-ones) at this instruction
    std::set<uint32_t> zero_masks_;     // masks the open per-lane `if` writes: its `else` zeroes them
    void build();                       // the structured program (see below)
    // origins of the SGPRs each memory instruction uses, by instruction index
    std::map<size_t, std::vector<Origin>> origins_;
    Id tex_array_vars_[kBindlessImageBindings] = {};
    Id samp_array_var_ = 0, push_var_ = 0;
    Id cb_vars_[16] = {};
    Id cb_block_ = 0;  // the constant buffers' block type, shared (array types are de-duplicated: decorated once)
    std::map<uint32_t, Id> ps_inputs_, ps_flat_inputs_, outputs_, vs_outputs_;
    Id vs_output(uint32_t loc) {  // a vertex parameter output by location
        Id& var = vs_outputs_[loc];
        if (!var) {
            var = global(m_.t_ptr(SCOutput, tv4f_), SCOutput);
            m_.decorate(var, DecLocation, {loc});
            r_.param_exports |= 1u << loc;
        }
        return var;
    }
    Id frag_coord_ = 0, front_facing_ = 0, position_out_ = 0, frag_depth_ = 0;
    Id vertex_index_ = 0, instance_index_ = 0;
    std::vector<Id> attrib_vars_;
    std::map<uint32_t, Id> spills_, scratch_;
};

// ---------------------------------------------------------------------------- origins
namespace {
bool is_branch(Op);
uint32_t branch_target(const Inst&);
}
void Recompiler::analyse_origins(const Program& p) {
    std::vector<Origin> cur(104);
    std::map<uint32_t, Origin> spilled;  // (VGPR * 64 + lane) -> origin of the spilled SGPR
    for (uint32_t i = 0; i < 16 && i < 104; ++i) cur[i] = {Origin::User, i, 0, 0, 0};
    // A branch arm can overwrite its own descriptor registers without
    // clobbering the next arm. At forward joins keep only agreed origins.
    struct State {
        std::vector<Origin> regs;
        std::map<uint32_t, Origin> lanes;
    };
    std::map<uint32_t, State> incoming;
    auto merge = [](auto& regs, auto& lanes, const State& other) {
        for (size_t i = 0; i < regs.size(); ++i)
            if (regs[i] != other.regs[i]) regs[i] = {};
        std::erase_if(lanes, [&](const auto& pair) {
            const auto it = other.lanes.find(pair.first);
            return it == other.lanes.end() || it->second != pair.second;
        });
    };
    bool fallthrough = true;
    auto slot_at = [&](uint32_t reg) -> const UsageSlot* {
        for (const auto& s : d_.slots)
            if (s.start_reg == reg) return &s;
        return nullptr;
    };
    for (size_t k = 0; k < p.insts.size(); ++k) {
        const Inst& in = p.insts[k];
        if (auto edge = incoming.extract(in.pc)) {
            if (fallthrough) merge(cur, spilled, edge.mapped());
            else {
                cur = std::move(edge.mapped().regs);
                spilled = std::move(edge.mapped().lanes);
            }
            fallthrough = true;
        }
        if (fallthrough && is_branch(in.op) && branch_target(in) > in.pc) {
            auto [it, fresh] = incoming.try_emplace(branch_target(in), State{cur, spilled});
            if (!fresh) merge(it->second.regs, it->second.lanes, State{cur, spilled});
            fallthrough = in.op != Op::S_BRANCH;
        }
        if (in.enc == Enc::MIMG || in.enc == Enc::MUBUF || in.enc == Enc::MTBUF ||
            (in.enc == Enc::SMRD && in.opnum >= 8))
            origins_[k] = cur;
        if (in.enc == Enc::SMRD && in.opnum < 8) {  // S_LOAD_DWORDxN through a pointer
            const uint32_t n = in.op == Op::S_LOAD_DWORD ? 1 : in.op == Op::S_LOAD_DWORDX2 ? 2
                             : in.op == Op::S_LOAD_DWORDX4 ? 4 : in.op == Op::S_LOAD_DWORDX8 ? 8 : 16;
            const Origin base = cur[in.sbase];
            // the offset in dwords: immediate, or a literal byte offset; through a register it is not known here
            const bool known = in.smrd_imm || in.smrd_offset == 255;
            const uint32_t off = in.smrd_imm ? in.smrd_offset : in.literal / 4;
            for (uint32_t i = 0; i < n && in.dst.code + i < 104; ++i) {
                Origin o{};
                if (base.kind == Origin::User && known) {
                    const UsageSlot* s = slot_at(base.reg);
                    if (s && s->type == kUsagePtrExtendedUserData) o = {Origin::User, 16 + off + i, 0, 0, 0};
                    else if (s) o = {Origin::Table, 0, s->type, s->api_slot, off + i};
                }
                cur[in.dst.code + i] = o;
            }
        } else if (in.op == Op::V_WRITELANE_B32 && in.src[0].code < 104 && in.src[1].is_inline_const()) {
            spilled[uint32_t(in.dst.vgpr()) * 64 + (inline_constant(in.src[1].code) & 63)] = cur[in.src[0].code];
        } else if (in.op == Op::V_READLANE_B32 && in.dst.code < 104) {
            const bool ok = in.src[1].is_inline_const() && in.src[0].is_vgpr();
            cur[in.dst.code] = ok ? spilled[uint32_t(in.src[0].vgpr()) * 64 + (inline_constant(in.src[1].code) & 63)] : Origin{};
        } else if (in.op == Op::S_MOV_B32 && in.dst.code < 104 && in.src[0].code < 104) {
            cur[in.dst.code] = cur[in.src[0].code];
        } else if (in.op == Op::S_MOV_B64 && in.dst.code < 103 && in.src[0].code < 103) {
            cur[in.dst.code] = cur[in.src[0].code];
            cur[in.dst.code + 1] = cur[in.src[0].code + 1];
        } else if (in.enc == Enc::SMRD) {
            const uint32_t nb = in.op == Op::S_BUFFER_LOAD_DWORD ? 1 : in.op == Op::S_BUFFER_LOAD_DWORDX2 ? 2
                              : in.op == Op::S_BUFFER_LOAD_DWORDX4 ? 4 : in.op == Op::S_BUFFER_LOAD_DWORDX8 ? 8 : 16;
            for (uint32_t i = 0; i < nb && in.dst.code + i < 104; ++i) cur[in.dst.code + i] = {};
        } else if ((in.enc == Enc::SOP1 || in.enc == Enc::SOP2 || in.enc == Enc::SOPK ||
                    (in.enc == Enc::VOP3 && in.opnum < 0x100) || in.op == Op::V_READFIRSTLANE_B32 ||
                    in.op == Op::V_READLANE_B32) &&
                   in.dst.code < 104) {
            cur[in.dst.code] = {};
            if (in.op == Op::S_MOV_B64 || in.enc == Enc::VOP3) cur[std::min<uint32_t>(in.dst.code + 1, 103)] = {};
        }
    }
}

ResRef Recompiler::resolve(uint32_t first_sgpr, size_t index, uint8_t want) {
    auto it = origins_.find(index);
    if (it == origins_.end() || first_sgpr >= 104) return {};
    const Origin& o = it->second[first_sgpr];
    if (o.kind == Origin::User) {
        for (const auto& s : d_.slots)
            if (s.start_reg == o.reg && s.type == want) return {true, s.api_slot};
    } else if (o.kind == Origin::Table) {
        // tables hold 8-dword T#s, or 4-dword S#s / V#s
        if (o.table == kUsagePtrResourceTable && want == kUsageImmResource) return {true, uint8_t(o.table_api + o.dword / 8)};
        if (o.table == kUsagePtrSamplerTable && want == kUsageImmSampler) return {true, uint8_t(o.table_api + o.dword / 4)};
        if (o.table == kUsagePtrConstBufferTable && want == kUsageImmConstBuffer)
            return {true, uint8_t(o.table_api + o.dword / 4)};
    }
    return {};
}

// A constant-buffer read: the API slot's uniform buffer, bound per draw (set 1).
Id Recompiler::cb_read(uint8_t slot, Id dword_idx, int64_t known) {
    Id& v = cb_vars_[slot & 15];
    if (!v) {
        if (!cb_block_) {
            // an array of uvec4 (16-byte stride): the layout every driver's constant-buffer path is built
            // for (std140); a dword is element i / 4, component i % 4
            const Id arr = m_.t_array(tv4u_, kConstBufferBytes / 16);
            m_.decorate(arr, DecArrayStride, {16});
            cb_block_ = m_.t_struct({arr});
            m_.decorate(cb_block_, DecBlock);
            m_.member_decorate(cb_block_, 0, DecOffset, {0});
        }
        v = global(m_.t_ptr(SCUniform, cb_block_), SCUniform);
        m_.decorate(v, DecDescriptorSet, {kConstBufferSet});
        m_.decorate(v, DecBinding, {(d_.stage == Stage::Vertex ? 0u : 16u) + (slot & 15u)});
        char b[16];
        std::snprintf(b, sizeof b, "cb%u", slot & 15u);
        m_.name(v, b);
    }
    Id vec, comp;
    if (known >= 0) {
        const uint32_t k = uint32_t(known) & (kConstBufferBytes / 4 - 1);
        vec = m_.c_u32(k >> 2), comp = m_.c_u32(k & 3);
        if (r_.reads_matrices && (slot & 15) == kMatrixSlot)
            vec = m_.op_r(OpIAdd, tu_, {m_.op_r(OpShiftLeftLogical, tu_, {i2u(ld(instance_index_, ti_)), m_.c_u32(2)}), vec});
    } else {
        vec = m_.op_r(OpShiftRightLogical, tu_, {dword_idx, m_.c_u32(2)});
        comp = m_.op_r(OpBitwiseAnd, tu_, {dword_idx, m_.c_u32(3)});
    }
    return ld(m_.op_r(OpAccessChain, m_.t_ptr(SCUniform, tu_), {v, m_.c_u32(0), vec, comp}), tu_);
}

// A texture slot's (view & 0xFFFF) | (sampler << 16), from the push constants.
Id Recompiler::slot_word(uint8_t slot) {
    if (!push_var_) {
        // HLSL packs cbuffer arrays on 16-byte boundaries. Eight uint4s
        // preserve the same contiguous 32 words on both backends.
        const Id arr = m_.t_array(tv4u_, kSlotWordsBytes / 16);
        m_.decorate(arr, DecArrayStride, {16});
        const Id pst = m_.t_struct({arr});
        m_.decorate(pst, DecBlock);
        m_.member_decorate(pst, 0, DecOffset, {0});
        push_var_ = global(m_.t_ptr(SCPushConstant, pst), SCPushConstant);
    }
    const uint32_t i = (d_.stage == Stage::Vertex ? 0u : 16u) + (slot & 15u);
    return ld(m_.op_r(OpAccessChain, m_.t_ptr(SCPushConstant, tu_), {push_var_, m_.c_u32(0), m_.c_u32(i / 4), m_.c_u32(i % 4)}), tu_);
}

Id Recompiler::tex_array_var(TexDim td, uint8_t tk) {
    const uint32_t b = uint32_t(td) * 3 + (tk < 3 ? tk : 0);
    auto& v = tex_array_vars_[b];
    if (!v) {
        m_.capability(CapSampledImageArrayDynamicIndexing);
        const Dim dim = td == TexDim::Tex3D ? Dim3D : td == TexDim::Cube ? DimCube : Dim2D;
        const Id sty = tk == 0 ? tf_ : tk == 1 ? tu_ : ti_;
        const Id img = m_.t_image(sty, dim, false, td == TexDim::Tex2DArray, false, 1);
        const Id arr = m_.t_array(img, kMaxBindlessViews);
        v = global(m_.t_ptr(SCUniformConstant, arr), SCUniformConstant);
        m_.decorate(v, DecDescriptorSet, {0});
        m_.decorate(v, DecBinding, {b});
    }
    return v;
}

Id Recompiler::sampler_array_var() {
    if (!samp_array_var_) {
        m_.capability(CapSampledImageArrayDynamicIndexing);
        const Id arr = m_.t_array(m_.t_sampler(), kMaxBindlessSamplers);
        samp_array_var_ = global(m_.t_ptr(SCUniformConstant, arr), SCUniformConstant);
        m_.decorate(samp_array_var_, DecDescriptorSet, {0});
        m_.decorate(samp_array_var_, DecBinding, {kBindlessSamplerBinding});
    }
    return samp_array_var_;
}

Id Recompiler::load_texture(uint8_t api) {
    const uint8_t slot = api & 15;
    if (!(r_.tex_mask >> slot & 1)) {
        r_.tex_mask |= uint16_t(1u << slot);
        r_.bindings.push_back({Binding::Texture, slot, slot});
    }
    const TexDim td = d_.tex_dims[slot];
    const uint8_t tk = d_.tex_kind[slot];
    const Dim dim = td == TexDim::Tex3D ? Dim3D : td == TexDim::Cube ? DimCube : Dim2D;
    const Id sty = tk == 0 ? tf_ : tk == 1 ? tu_ : ti_;
    const Id img_t = m_.t_image(sty, dim, false, td == TexDim::Tex2DArray, false, 1);
    const Id arr_var = tex_array_var(td, tk);
    const Id ts = slot_word(slot);
    const Id view_id = m_.op_r(OpBitwiseAnd, tu_, {ts, m_.c_u32(kMaxBindlessViews - 1)});
    const Id p_img = m_.op_r(OpAccessChain, m_.t_ptr(SCUniformConstant, img_t), {arr_var, view_id});
    return ld(p_img, img_t);
}

Id Recompiler::load_sampler(uint8_t api) {
    const uint8_t slot = api & 15;
    if (!(r_.samp_mask >> slot & 1)) {
        r_.samp_mask |= uint16_t(1u << slot);
        r_.bindings.push_back({Binding::Sampler, slot, 16u + slot});
    }
    const Id ts = slot_word(slot);
    const Id samp_id = m_.op_r(OpBitwiseAnd, tu_,
                               {m_.op_r(OpShiftRightLogical, tu_, {ts, m_.c_u32(16)}), m_.c_u32(kMaxBindlessSamplers - 1)});
    const Id p_smp = m_.op_r(OpAccessChain, m_.t_ptr(SCUniformConstant, m_.t_sampler()), {sampler_array_var(), samp_id});
    return ld(p_smp, m_.t_sampler());
}

void Recompiler::use_cb(uint8_t api) {
    const uint8_t slot = api & 15;
    if (!(r_.cb_mask >> slot & 1)) {
        r_.cb_mask |= uint16_t(1u << slot);
        r_.bindings.push_back({Binding::ConstBuffer, slot, 32u + slot});
    }
}

// ---------------------------------------------------------------------------- prologue
void Recompiler::prologue() {
    if (d_.stage == Stage::Pixel) {
        // input VGPRs in SPI_PS_INPUT_ADDR order
        static const uint8_t counts[16] = {2, 2, 2, 3, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1};
        uint32_t v = 0;
        for (uint32_t bit = 0; bit < 16; ++bit) {
            if (!(d_.ps_input_addr >> bit & 1)) continue;
            if (bit >= 8 && bit <= 11) {  // POS_X/Y/Z/W_FLOAT
                if (!frag_coord_) {
                    frag_coord_ = global(m_.t_ptr(SCInput, tv4f_), SCInput);
                    m_.decorate(frag_coord_, DecBuiltIn, {BuiltInFragCoord});
                }
                const Id fc = ld(frag_coord_, tv4f_);
                st(vreg(v), f2u(m_.op_r(OpCompositeExtract, tf_, {fc, bit - 8})));
            } else if (bit == 12) {  // FRONT_FACE
                front_facing_ = global(m_.t_ptr(SCInput, tbool_), SCInput);
                m_.decorate(front_facing_, DecBuiltIn, {BuiltInFrontFacing});
                st(vreg(v), b2u(ld(front_facing_, tbool_)));
            }
            v += counts[bit];
        }
    } else {
        // vertex: v0 = vertex index, v3 = instance index (relative id / primitive id are zero)
        vertex_index_ = global(m_.t_ptr(SCInput, ti_), SCInput);
        m_.decorate(vertex_index_, DecBuiltIn, {BuiltInVertexIndex});
        instance_index_ = global(m_.t_ptr(SCInput, ti_), SCInput);
        m_.decorate(instance_index_, DecBuiltIn, {BuiltInInstanceIndex});
        st(vreg(0), i2u(ld(vertex_index_, ti_)));
        st(vreg(3), i2u(ld(instance_index_, ti_)));
    }
}

// The fetch shader (vertex) loads each attribute with a typed buffer load into VGPRs; here
// each load becomes a vertex input attribute written into the same VGPRs.
void Recompiler::emit_fetch_call() {
    if (!d_.fetch) {
        problem("fetch shader call without a fetch shader");
        return;
    }
    fetch_ = decode(d_.fetch, d_.fetch_size);
    // the VB table pointer: usage slot PtrVertexBufferTable; loads through it give V#s
    std::vector<Origin> cur(104);
    uint8_t vb_reg = 0xFF;
    for (const auto& s : d_.slots)
        if (s.type == kUsagePtrVertexBufferTable) vb_reg = s.start_reg;
    uint32_t loc = 0;
    for (const Inst& in : fetch_.insts) {
        if (in.enc == Enc::SMRD && in.opnum < 8) {
            const uint32_t n = in.op == Op::S_LOAD_DWORDX4 ? 4 : in.op == Op::S_LOAD_DWORDX8 ? 8 : in.op == Op::S_LOAD_DWORDX16 ? 16 : 1;
            for (uint32_t i = 0; i < n && in.dst.code + i < 104; ++i)
                cur[in.dst.code + i] = in.sbase == vb_reg && (in.smrd_imm || in.smrd_offset == 255)
                                           ? Origin{Origin::Table, 0, kUsagePtrVertexBufferTable, 0,
                                                    (in.smrd_imm ? in.smrd_offset : in.literal / 4) + i}
                                                          : Origin{};
        } else if (in.enc == Enc::MTBUF || (in.enc == Enc::MUBUF && in.opnum <= 3)) {
            const Origin& o = cur[in.srsrc];
            VertexAttrib a{};
            a.location = loc++;
            a.vb_slot = o.kind == Origin::Table ? o.dword / 4 : 0;
            a.offset = in.mem_offset;
            a.dfmt = in.dfmt, a.nfmt = in.nfmt;
            a.components = uint8_t(in.enc == Enc::MTBUF ? in.opnum + 1 : in.opnum + 1);
            a.vgpr = in.vdata;
            a.index_vgpr = in.vaddr;
            if (o.kind != Origin::Table) problem("fetch shader load from an unknown vertex buffer");
            if (in.enc == Enc::MUBUF) a.dfmt = a.nfmt = 0xFF;  // format comes from the V# at draw time
            r_.attribs.push_back(a);
            if (a.dfmt == 0xFF && a.location < 32) input_format(a);
            // integer formats stay integers; everything else arrives as float
            // (MUBUF: the format, and so the type, comes from the V# at draw time)
            const bool mubuf = in.enc == Enc::MUBUF;
            const bool scaled = (d_.scaled_inputs >> a.location & 1) != 0;
            const bool is_sint = (mubuf || scaled) ? (d_.sint_inputs >> a.location & 1) != 0 : in.nfmt == 5;
            const bool is_int = is_sint || ((mubuf || scaled) ? (d_.uint_inputs >> a.location & 1) != 0 : in.nfmt == 4);
            const Id vt = is_sint ? m_.t_vec(ti_, 4) : is_int ? tv4u_ : tv4f_;
            const Id var = global(m_.t_ptr(SCInput, vt), SCInput);
            m_.decorate(var, DecLocation, {a.location});
            Id val = ld(var, vt);
            if (scaled && is_int) {  // integer fetch of a SCALED format: the value as float
                val = m_.op_r(is_sint ? OpConvertSToF : OpConvertUToF, tv4f_, {val});
                for (uint32_t c = 0; c < a.components; ++c)
                    st(vreg(a.vgpr + c), f2u(m_.op_r(OpCompositeExtract, tf_, {val, c})));
                continue;
            }
            if (is_sint) val = m_.op_r(OpBitcast, tv4u_, {val});
            for (uint32_t c = 0; c < a.components; ++c) {
                Id comp = m_.op_r(OpCompositeExtract, is_int ? tu_ : tf_, {val, c});
                st(vreg(a.vgpr + c), is_int ? comp : f2u(comp));
            }
        } else if (in.op == Op::S_SETPC_B64 || in.op == Op::S_WAITCNT || in.op == Op::S_MOV_B32 ||
                   in.op == Op::S_MOV_B64 || in.op == Op::S_NOP) {
        } else {
            problem(std::string("fetch shader instruction ") + op_name(in.op));
        }
    }
}

// ---------------------------------------------------------------------------- emission
void Recompiler::emit_scalar(const Inst& in) {
    auto s0 = [&] { return read_u(in.src[0], in); };
    auto s1 = [&] { return read_u(in.src[1], in); };
    auto hi = [&](const Operand& o) {
        Operand h = o;
        if (o.code < 104 || o.code == 106 || o.code == 126) h.code = uint16_t(o.code + 1);
        else if (o.is_inline_const() || o.is_literal()) return m_.c_u32(o.is_inline_const() && int32_t(inline_constant(o.code)) < 0 ? 0xFFFFFFFFu : 0u);
        return read_u(h, in);
    };
    const uint32_t dst = in.dst.code;
    switch (in.op) {
    case Op::S_MOV_B32: write_s(dst, s0()); return;
    case Op::S_MOV_B64: {
        const Id lo = s0(), h = hi(in.src[0]);
        write_s(dst, lo);
        write_s(dst + 1, h);
        return;
    }
    case Op::S_MOVK_I32: write_s(dst, m_.c_u32(uint32_t(int32_t(in.simm16)))); return;
    case Op::S_ADDK_I32: {
        const Id v = m_.op_r(OpIAdd, tu_, {ld(sreg(dst), tu_), m_.c_u32(uint32_t(int32_t(in.simm16)))});
        write_s(dst, v);
        return;
    }
    case Op::S_ADD_U32: case Op::S_ADD_I32: {
        const Id a = s0(), b = s1(), v = m_.op_r(OpIAdd, tu_, {a, b});
        write_s(dst, v);
        st(scc(), m_.op_r(OpULessThan, tbool_, {v, a}));  // carry (unsigned add)
        return;
    }
    case Op::S_SUB_I32: write_s(dst, m_.op_r(OpISub, tu_, {s0(), s1()})); return;
    case Op::S_MUL_I32: write_s(dst, m_.op_r(OpIMul, tu_, {s0(), s1()})); return;
    case Op::S_AND_B32: case Op::S_OR_B32: case Op::S_LSHL_B32: case Op::S_LSHR_B32: {
        Id v;
        if (in.op == Op::S_AND_B32) v = m_.op_r(OpBitwiseAnd, tu_, {s0(), s1()});
        else if (in.op == Op::S_OR_B32) v = m_.op_r(OpBitwiseOr, tu_, {s0(), s1()});
        else if (in.op == Op::S_LSHL_B32)
            v = m_.op_r(OpShiftLeftLogical, tu_, {s0(), m_.op_r(OpBitwiseAnd, tu_, {s1(), m_.c_u32(31)})});
        else v = m_.op_r(OpShiftRightLogical, tu_, {s0(), m_.op_r(OpBitwiseAnd, tu_, {s1(), m_.c_u32(31)})});
        write_s(dst, v);
        st(scc(), m_.op_r(OpINotEqual, tbool_, {v, m_.c_u32(0)}));
        return;
    }
    // 64-bit logic: lane-mask semantics on the low register's bit 0
    case Op::S_AND_B64: case Op::S_OR_B64: case Op::S_XOR_B64: case Op::S_ANDN2_B64: case Op::S_NAND_B64: {
        const Id a = bit0(s0()), b = bit0(s1());
        Id v;
        if (in.op == Op::S_AND_B64) v = m_.op_r(OpLogicalAnd, tbool_, {a, b});
        else if (in.op == Op::S_OR_B64) v = m_.op_r(OpLogicalOr, tbool_, {a, b});
        else if (in.op == Op::S_XOR_B64) v = m_.op_r(OpLogicalNotEqual, tbool_, {a, b});
        else if (in.op == Op::S_ANDN2_B64) v = m_.op_r(OpLogicalAnd, tbool_, {a, m_.op_r(OpLogicalNot, tbool_, {b})});
        else v = m_.op_r(OpLogicalNot, tbool_, {m_.op_r(OpLogicalAnd, tbool_, {a, b})});
        write_mask(dst, v);
        st(scc(), v);
        return;
    }
    case Op::S_WQM_B64: {
        Id v = bit0(s0());
        if (d_.stage == Stage::Pixel) {
            m_.capability(CapGroupNonUniform);
            m_.capability(CapGroupNonUniformQuad);
            const Id u = m_.op_r(OpSelect, tu_, {v, m_.c_u32(1), m_.c_u32(0)});
            Id any = m_.c_u32(0);
            for (uint32_t q = 0; q < 4; ++q)
                any = m_.op_r(OpBitwiseOr, tu_,
                              {any, m_.op_r(OpGroupNonUniformQuadBroadcast, tu_, {m_.c_u32(3 /*Subgroup*/), u, m_.c_u32(q)})});
            v = m_.op_r(OpINotEqual, tbool_, {any, m_.c_u32(0)});
        }
        write_mask(dst, v);
        st(scc(), v);
        return;
    }
    case Op::S_AND_SAVEEXEC_B64: {
        const Id old = ld(sreg(126), tu_);
        const Id v = m_.op_r(OpLogicalAnd, tbool_, {bit0(s0()), bit0(old)});
        write_s(dst, old);
        write_s(dst + 1, m_.c_u32(0));
        write_mask(126, v);
        st(scc(), v);
        return;
    }
    case Op::S_CMP_EQ_U32: case Op::S_CMP_EQ_I32: st(scc(), m_.op_r(OpIEqual, tbool_, {s0(), s1()})); return;
    case Op::S_CMP_LG_U32: case Op::S_CMP_LG_I32: st(scc(), m_.op_r(OpINotEqual, tbool_, {s0(), s1()})); return;
    case Op::S_CMP_GT_I32: st(scc(), m_.op_r(OpSGreaterThan, tbool_, {u2i(s0()), u2i(s1())})); return;
    case Op::S_CMP_GE_I32: st(scc(), m_.op_r(OpSGreaterThanEqual, tbool_, {u2i(s0()), u2i(s1())})); return;
    case Op::S_CMP_LT_I32: st(scc(), m_.op_r(OpSLessThan, tbool_, {u2i(s0()), u2i(s1())})); return;
    case Op::S_CMP_LE_I32: st(scc(), m_.op_r(OpSLessThanEqual, tbool_, {u2i(s0()), u2i(s1())})); return;
    case Op::S_CMP_GT_U32: st(scc(), m_.op_r(OpUGreaterThan, tbool_, {s0(), s1()})); return;
    case Op::S_CMP_GE_U32: st(scc(), m_.op_r(OpUGreaterThanEqual, tbool_, {s0(), s1()})); return;
    case Op::S_CMP_LT_U32: st(scc(), m_.op_r(OpULessThan, tbool_, {s0(), s1()})); return;
    case Op::S_CMP_LE_U32: st(scc(), m_.op_r(OpULessThanEqual, tbool_, {s0(), s1()})); return;
    default:
        problem(std::string("scalar instruction ") + op_name(in.op));
    }
}

void Recompiler::emit_smrd(const Inst& in, size_t index) {
    if (in.opnum < 8) return;  // descriptor loads through user-data pointers: resolved statically
    const uint32_t n = in.op == Op::S_BUFFER_LOAD_DWORD ? 1 : in.op == Op::S_BUFFER_LOAD_DWORDX2 ? 2
                     : in.op == Op::S_BUFFER_LOAD_DWORDX4 ? 4 : in.op == Op::S_BUFFER_LOAD_DWORDX8 ? 8 : 16;
    const ResRef cb = resolve(in.sbase, index, kUsageImmConstBuffer);
    if (!cb.ok) {
        problem("s_buffer_load from an unresolved constant buffer");
        for (uint32_t i = 0; i < n; ++i) write_s(in.dst.code + i, m_.c_u32(0));
        return;
    }
    use_cb(cb.api);
    // the dword index: a constant for an immediate or literal offset (most reads), so the driver sees a
    // fixed offset into the uniform buffer
    for (uint32_t i = 0; i < n; ++i) {
        if (in.smrd_imm || in.smrd_offset == 255) {
            const uint32_t k = (in.smrd_imm ? in.smrd_offset : in.literal / 4) + i;
            write_s(in.dst.code + i, cb_read(cb.api, 0, k));
            continue;
        }
        Operand o;
        o.code = uint16_t(in.smrd_offset);
        const Id idx = m_.op_r(OpIAdd, tu_, {m_.op_r(OpShiftRightLogical, tu_, {read_u(o, in), m_.c_u32(2)}), m_.c_u32(i)});
        write_s(in.dst.code + i, cb_read(cb.api, idx));
    }
}

void Recompiler::emit_cmp(const Inst& in) {
    const Id a = read_f(in.src[0], in), b = read_f(in.src[1], in);
    auto ia = [&] { return read_i(in.src[0], in); };
    auto ib = [&] { return read_i(in.src[1], in); };
    auto ua = [&] { return read_u(in.src[0], in); };
    auto ub = [&] { return read_u(in.src[1], in); };
    Id c = 0;
    switch (in.op) {
    case Op::V_CMP_F_F32: c = m_.c_bool(false); break;
    case Op::V_CMP_TRU_F32: c = m_.c_bool(true); break;
    case Op::V_CMP_LT_F32: c = m_.op_r(OpFOrdLessThan, tbool_, {a, b}); break;
    case Op::V_CMP_EQ_F32: c = m_.op_r(OpFOrdEqual, tbool_, {a, b}); break;
    case Op::V_CMP_LE_F32: c = m_.op_r(OpFOrdLessThanEqual, tbool_, {a, b}); break;
    case Op::V_CMP_GT_F32: c = m_.op_r(OpFOrdGreaterThan, tbool_, {a, b}); break;
    case Op::V_CMP_LG_F32: c = m_.op_r(OpFOrdNotEqual, tbool_, {a, b}); break;
    case Op::V_CMP_GE_F32: c = m_.op_r(OpFOrdGreaterThanEqual, tbool_, {a, b}); break;
    case Op::V_CMP_O_F32:
        c = m_.op_r(OpLogicalAnd, tbool_, {m_.op_r(OpLogicalNot, tbool_, {m_.op_r(OpIsNan, tbool_, {a})}),
                                           m_.op_r(OpLogicalNot, tbool_, {m_.op_r(OpIsNan, tbool_, {b})})});
        break;
    case Op::V_CMP_U_F32:
        c = m_.op_r(OpLogicalOr, tbool_, {m_.op_r(OpIsNan, tbool_, {a}), m_.op_r(OpIsNan, tbool_, {b})});
        break;
    case Op::V_CMP_NGE_F32: c = m_.op_r(OpFUnordLessThan, tbool_, {a, b}); break;
    case Op::V_CMP_NLG_F32: c = m_.op_r(OpFUnordEqual, tbool_, {a, b}); break;
    case Op::V_CMP_NGT_F32: c = m_.op_r(OpFUnordLessThanEqual, tbool_, {a, b}); break;
    case Op::V_CMP_NLE_F32: c = m_.op_r(OpFUnordGreaterThan, tbool_, {a, b}); break;
    case Op::V_CMP_NEQ_F32: c = m_.op_r(OpFUnordNotEqual, tbool_, {a, b}); break;
    case Op::V_CMP_NLT_F32: c = m_.op_r(OpFUnordGreaterThanEqual, tbool_, {a, b}); break;
    case Op::V_CMP_LT_I32: c = m_.op_r(OpSLessThan, tbool_, {ia(), ib()}); break;
    case Op::V_CMP_EQ_I32: case Op::V_CMPX_EQ_I32: case Op::V_CMP_EQ_U32: c = m_.op_r(OpIEqual, tbool_, {ua(), ub()}); break;
    case Op::V_CMP_LE_I32: c = m_.op_r(OpSLessThanEqual, tbool_, {ia(), ib()}); break;
    case Op::V_CMP_GT_I32: c = m_.op_r(OpSGreaterThan, tbool_, {ia(), ib()}); break;
    case Op::V_CMP_NE_I32: case Op::V_CMP_NE_U32: c = m_.op_r(OpINotEqual, tbool_, {ua(), ub()}); break;
    case Op::V_CMP_GE_I32: c = m_.op_r(OpSGreaterThanEqual, tbool_, {ia(), ib()}); break;
    case Op::V_CMP_LT_U32: case Op::V_CMPX_LT_U32: c = m_.op_r(OpULessThan, tbool_, {ua(), ub()}); break;
    case Op::V_CMP_LE_U32: c = m_.op_r(OpULessThanEqual, tbool_, {ua(), ub()}); break;
    case Op::V_CMP_GT_U32: c = m_.op_r(OpUGreaterThan, tbool_, {ua(), ub()}); break;
    case Op::V_CMP_GE_U32: c = m_.op_r(OpUGreaterThanEqual, tbool_, {ua(), ub()}); break;
    case Op::V_CMP_CLASS_F32: {
        const Id mask = ub();
        const Id x = u2f(ua());
        auto has = [&](uint32_t bit) {
            return m_.op_r(OpINotEqual, tbool_, {m_.op_r(OpBitwiseAnd, tu_, {mask, m_.c_u32(1u << bit)}), m_.c_u32(0)});
        };
        auto both = [&](Id p, Id q) { return m_.op_r(OpLogicalAnd, tbool_, {p, q}); };
        auto any = [&](Id p, Id q) { return m_.op_r(OpLogicalOr, tbool_, {p, q}); };
        const Id nan = m_.op_r(OpIsNan, tbool_, {x}), inf = m_.op_r(OpIsInf, tbool_, {x});
        const Id neg = m_.op_r(OpSLessThan, tbool_, {u2i(ua()), m_.c_i32(0)});
        const Id pos = m_.op_r(OpLogicalNot, tbool_, {neg});
        const Id ax = m_.ext(tf_, GlslFAbs, {x});
        const Id zero = m_.op_r(OpFOrdEqual, tbool_, {ax, m_.c_f32(0.0f)});
        const Id denorm = both(m_.op_r(OpFOrdLessThan, tbool_, {ax, m_.c_f32(1.17549435e-38f)}),
                               m_.op_r(OpLogicalNot, tbool_, {zero}));
        const Id normal = both(m_.op_r(OpLogicalNot, tbool_, {any(any(nan, inf), any(zero, denorm))}), m_.c_bool(true));
        Id r = both(nan, any(has(0), has(1)));
        r = any(r, both(both(inf, neg), has(2)));
        r = any(r, both(both(normal, neg), has(3)));
        r = any(r, both(both(denorm, neg), has(4)));
        r = any(r, both(both(zero, neg), has(5)));
        r = any(r, both(both(zero, pos), has(6)));
        r = any(r, both(both(denorm, pos), has(7)));
        r = any(r, both(both(normal, pos), has(8)));
        r = any(r, both(both(inf, pos), has(9)));
        c = r;
        break;
    }
    default:
        problem(std::string("compare ") + op_name(in.op));
        c = m_.c_bool(false);
    }
    const uint32_t dst = in.enc == Enc::VOP3 ? in.dst.code : 106;
    write_lane_mask(dst, c);
    if (in.op == Op::V_CMPX_EQ_I32 || in.op == Op::V_CMPX_LT_U32) write_mask(126, bit0(ld(sreg(dst), tu_)));  // (uniform control flow)
}

void Recompiler::emit_vop(const Inst& in) {
    auto f = [&](int i) { return read_f(in.src[i], in); };
    auto u = [&](int i) { return read_u(in.src[i], in); };
    auto si = [&](int i) { return read_i(in.src[i], in); };
    auto wf = [&](Id v) { write_vf(in, v); };
    auto wu = [&](Id v) { write_v(uint32_t(in.dst.vgpr()), v); };
    auto legacy_mul = [&](Id a, Id b) {  // 0 * anything = 0 (D3D9 rules)
        const Id z = m_.op_r(OpLogicalOr, tbool_, {m_.op_r(OpFOrdEqual, tbool_, {a, m_.c_f32(0.0f)}),
                                                     m_.op_r(OpFOrdEqual, tbool_, {b, m_.c_f32(0.0f)})});
        return m_.op_r(OpSelect, tf_, {z, m_.c_f32(0.0f), m_.op_r(OpFMul, tf_, {a, b})});
    };
    // ... which only a shader's guards need: the same operand twice, or one that is never infinite, multiply as usual. (A
    // GPU without this rule spends four instructions on it; nearly every normalize has six.)
    auto finite = [&](int i) { return in.src[i].is_vgpr() && finite_[in.src[i].vgpr()] == m_.blocks() + 1; };
    auto plain_mul = [&] {
        const Operand &a = in.src[0], &b = in.src[1];
        return (a.code == b.code && a.neg == b.neg && a.abs == b.abs) || (d_.stage == Stage::Pixel && (finite(0) || finite(1)));
    };
    auto legacy = [&] { return plain_mul() ? m_.op_r(OpFMul, tf_, {f(0), f(1)}) : legacy_mul(f(0), f(1)); };
    auto mad = [&](Id a, Id b, Id c) {
        return fused_ ? m_.ext(tf_, GlslFma, {a, b, c}) : m_.op_r(OpFAdd, tf_, {m_.op_r(OpFMul, tf_, {a, b}), c});
    };
    auto dstf = [&] { return u2f(ld(vreg(uint32_t(in.dst.vgpr())), tu_)); };
    auto i24 = [&](Id x) {  // sign-extend the low 24 bits
        return m_.op_r(OpShiftRightArithmetic, ti_, {m_.op_r(OpShiftLeftLogical, ti_, {x, m_.c_u32(8)}), m_.c_u32(8)});
    };
    auto u24 = [&](Id x) { return m_.op_r(OpBitwiseAnd, tu_, {x, m_.c_u32(0xFFFFFF)}); };
    switch (in.op) {
    case Op::V_MOV_B32: wu(u(0)); return;
    case Op::V_MOVRELS_B32: {
        if (!in.src[0].is_vgpr()) { problem("relative source is not a VGPR"); return; }
        const Id address = m_.op_r(OpIAdd, tu_, {ld(sreg(124), tu_), m_.c_u32(in.src[0].vgpr())});
        const Id index = m_.op_r(OpBitwiseAnd, tu_, {address, m_.c_u32(255)});
        wu(ld(m_.op_r(OpAccessChain, tpuf_, {indexed_vregs_, index}), tu_));
        return;
    }
    case Op::V_READFIRSTLANE_B32: {  // the value of the first active lane (uniform control flow: Pred::Select)
        if (d_.stage != Stage::Pixel) { write_s(in.dst.code - 256, u(0)); return; }  // (a wave of one lane: see one_lane)
        m_.capability(CapGroupNonUniform);
        m_.capability(CapGroupNonUniformBallot);
        m_.capability(CapGroupNonUniformShuffle);
        const Id ballot = m_.op_r(OpGroupNonUniformBallot, tv4u_, {m_.c_u32(3 /*Subgroup*/), exec_bit()});
        const Id first = m_.op_r(OpGroupNonUniformBallotFindLSB, tu_, {m_.c_u32(3), ballot});
        write_s(in.dst.code - 256, m_.op_r(OpGroupNonUniformShuffle, tu_, {m_.c_u32(3), u(0), first}));
        return;
    }
    case Op::V_ADD_F32: wf(m_.op_r(OpFAdd, tf_, {f(0), f(1)})); return;
    case Op::V_SUB_F32: wf(m_.op_r(OpFSub, tf_, {f(0), f(1)})); return;
    case Op::V_SUBREV_F32: wf(m_.op_r(OpFSub, tf_, {f(1), f(0)})); return;
    case Op::V_MUL_F32: wf(m_.op_r(OpFMul, tf_, {f(0), f(1)})); return;
    case Op::V_MUL_LEGACY_F32: wf(legacy()); return;
    case Op::V_MAC_F32: wf(mad(f(0), f(1), dstf())); return;
    case Op::V_MAC_LEGACY_F32: wf(plain_mul() ? mad(f(0), f(1), dstf()) : m_.op_r(OpFAdd, tf_, {legacy(), dstf()})); return;
    case Op::V_MAD_F32: wf(mad(f(0), f(1), f(2))); return;
    case Op::V_FMA_F32: wf(m_.ext(tf_, GlslFma, {f(0), f(1), f(2)})); return;
    case Op::V_MAD_LEGACY_F32: wf(plain_mul() ? mad(f(0), f(1), f(2)) : m_.op_r(OpFAdd, tf_, {legacy(), f(2)})); return;
    case Op::V_MADMK_F32:  // src0 * K + vsrc1
        wf(mad(f(0), u2f(m_.c_u32(in.literal)), f(1)));
        return;
    case Op::V_MADAK_F32:  // src0 * vsrc1 + K
        wf(mad(f(0), f(1), u2f(m_.c_u32(in.literal))));
        return;
    case Op::V_MIN_F32: case Op::V_MIN_LEGACY_F32: wf(m_.ext(tf_, GlslNMin, {f(0), f(1)})); return;
    case Op::V_MAX_F32: case Op::V_MAX_LEGACY_F32: wf(m_.ext(tf_, GlslNMax, {f(0), f(1)})); return;
    case Op::V_MIN3_F32: wf(m_.ext(tf_, GlslNMin, {m_.ext(tf_, GlslNMin, {f(0), f(1)}), f(2)})); return;
    case Op::V_MAX3_F32: wf(m_.ext(tf_, GlslNMax, {m_.ext(tf_, GlslNMax, {f(0), f(1)}), f(2)})); return;
    case Op::V_MED3_F32: {
        const Id a = f(0), b = f(1), c = f(2);
        wf(m_.ext(tf_, GlslNMax, {m_.ext(tf_, GlslNMin, {a, b}), m_.ext(tf_, GlslNMin, {m_.ext(tf_, GlslNMax, {a, b}), c})}));
        return;
    }
    case Op::V_MIN_I32: wu(i2u(m_.ext(ti_, GlslSMin, {si(0), si(1)}))); return;
    case Op::V_MAX_I32: wu(i2u(m_.ext(ti_, GlslSMax, {si(0), si(1)}))); return;
    case Op::V_FRACT_F32: {  // x - floor(x), below 1.0; NaN (also from an infinity) stays NaN, as on the hardware
        const Id x = f(0);
        const Id fr = m_.op_r(OpFSub, tf_, {x, m_.ext(tf_, GlslFloor, {x})});
        wf(m_.op_r(OpSelect, tf_, {m_.op_r(OpIsNan, tbool_, {fr}), fr, m_.ext(tf_, GlslNMin, {fr, u2f(m_.c_u32(0x3F7FFFFF))})}));
        return;
    }
    case Op::V_TRUNC_F32: wf(m_.ext(tf_, GlslTrunc, {f(0)})); return;
    case Op::V_CEIL_F32: wf(m_.ext(tf_, GlslCeil, {f(0)})); return;
    case Op::V_RNDNE_F32: wf(m_.ext(tf_, GlslRoundEven, {f(0)})); return;
    case Op::V_FLOOR_F32: wf(m_.ext(tf_, GlslFloor, {f(0)})); return;
    case Op::V_EXP_F32: wf(m_.ext(tf_, GlslExp2, {f(0)})); return;
    case Op::V_LOG_F32: wf(m_.ext(tf_, GlslLog2, {f(0)})); return;
    case Op::V_RCP_F32: wf(m_.op_r(OpFDiv, tf_, {m_.c_f32(1.0f), f(0)})); return;
    case Op::V_RSQ_F32: wf(m_.ext(tf_, GlslInverseSqrt, {f(0)})); return;
    case Op::V_RSQ_CLAMP_F32: {  // an infinite result becomes the largest float of its sign; NaN stays NaN
        const Id r = m_.ext(tf_, GlslInverseSqrt, {f(0)});
        const Id big = m_.op_r(OpSelect, tf_, {m_.op_r(OpFOrdGreaterThan, tbool_, {r, m_.c_f32(0.0f)}), m_.c_f32(3.40282347e38f), m_.c_f32(-3.40282347e38f)});
        wf(m_.op_r(OpSelect, tf_, {m_.op_r(OpIsInf, tbool_, {r}), big, r}));
        if (mode_ != Pred::Select && !in.omod) finite_[in.dst.vgpr() & 255] = m_.blocks() + 1;
        return;
    }
    case Op::V_SQRT_F32: wf(m_.ext(tf_, GlslSqrt, {f(0)})); return;
    case Op::V_SIN_F32: wf(m_.ext(tf_, GlslSin, {m_.op_r(OpFMul, tf_, {f(0), m_.c_f32(6.28318530718f)})})); return;
    case Op::V_COS_F32: wf(m_.ext(tf_, GlslCos, {m_.op_r(OpFMul, tf_, {f(0), m_.c_f32(6.28318530718f)})})); return;
    case Op::V_CVT_F32_I32: wf(m_.op_r(OpConvertSToF, tf_, {si(0)})); return;
    case Op::V_CVT_F32_U32: wf(m_.op_r(OpConvertUToF, tf_, {u(0)})); return;
    case Op::V_CVT_I32_F32: {
        const Id x = f(0);
        if (d_.stage == Stage::Pixel) return wu(i2u(m_.op_r(OpConvertFToS, ti_, {x})));  // (the GPU's own conversion does the same; it is most of a texture read's cost)
        const Id c = m_.ext(tf_, GlslNClamp, {x, m_.c_f32(-2147483648.0f), m_.c_f32(2147483520.0f)});
        wu(i2u(m_.op_r(OpSelect, ti_, {m_.op_r(OpIsNan, tbool_, {x}), m_.c_i32(0), m_.op_r(OpConvertFToS, ti_, {c})})));
        return;
    }
    case Op::V_CVT_U32_F32:
        wu(m_.op_r(OpConvertFToU, tu_, {m_.ext(tf_, GlslNClamp, {f(0), m_.c_f32(0.0f), m_.c_f32(4294967040.0f)})}));
        return;
    case Op::V_CVT_PKRTZ_F16_F32: {
        // two halves. The hardware rounds toward zero, so a value past the half range becomes +-65504 (an infinity in
        // an HDR target spreads as NaN: those too). In range, packHalf2x16 rounds to nearest: at most one half ulp from
        // the hardware's result.
        auto clamp_half = [&](Id x) {
            const Id big = m_.c_f32(65504.0f), neg_big = m_.c_f32(-65504.0f);
            const Id over = m_.op_r(OpFOrdGreaterThan, tbool_, {x, big}), under = m_.op_r(OpFOrdLessThan, tbool_, {x, neg_big});
            return m_.op_r(OpSelect, tf_, {over, big, m_.op_r(OpSelect, tf_, {under, neg_big, x})});  // (NaN stays NaN)
        };
        if (d_.stage == Stage::Pixel)  // (an export takes them as they are: packed_here)
            for (int i = 0; i < 2; ++i) {
                Id& half = halves_[in.dst.vgpr()][i];
                if (!half) half = m_.function_variable(m_.t_ptr(SCFunction, tf_), m_.c_f32(0.0f));
                st(half, clamp_half(f(i)));
            }
        wu(m_.ext(tu_, GlslPackHalf2x16, {m_.op_r(OpCompositeConstruct, tv2f_, {clamp_half(f(0)), clamp_half(f(1))})}));
        return;
    }
    case Op::V_CVT_PKNORM_U16_F32:
        wu(m_.ext(tu_, GlslPackUnorm2x16, {m_.op_r(OpCompositeConstruct, tv2f_, {f(0), f(1)})}));
        return;
    case Op::V_CNDMASK_B32: {
        const Id mask = in.enc == Enc::VOP3 ? bit0(u(2)) : bit0(ld(sreg(106), tu_));
        wu(m_.op_r(OpSelect, tu_, {mask, u(1), u(0)}));
        return;
    }
    case Op::V_ADD_I32: case Op::V_SUB_I32: {
        const Id a = u(0), b = u(1);
        const Id v = m_.op_r(in.op == Op::V_ADD_I32 ? OpIAdd : OpISub, tu_, {a, b});
        wu(v);
        const Id carry = in.op == Op::V_ADD_I32 ? m_.op_r(OpULessThan, tbool_, {v, a}) : m_.op_r(OpULessThan, tbool_, {a, b});
        write_lane_mask(in.enc == Enc::VOP3 ? in.sdst.code : 106, carry);
        return;
    }
    case Op::V_MUL_I32_I24: wu(i2u(m_.op_r(OpIMul, ti_, {i24(si(0)), i24(si(1))}))); return;
    case Op::V_MAD_I32_I24: wu(i2u(m_.op_r(OpIAdd, ti_, {m_.op_r(OpIMul, ti_, {i24(si(0)), i24(si(1))}), si(2)}))); return;
    case Op::V_MAD_U32_U24: wu(m_.op_r(OpIAdd, tu_, {m_.op_r(OpIMul, tu_, {u24(u(0)), u24(u(1))}), u(2)})); return;
    case Op::V_MUL_LO_U32: case Op::V_MUL_LO_I32: wu(m_.op_r(OpIMul, tu_, {u(0), u(1)})); return;
    case Op::V_MUL_HI_U32: {
        const Id st2 = m_.t_struct({tu_, tu_});
        const Id r = m_.op_r(OpUMulExtended, st2, {u(0), u(1)});
        wu(m_.op_r(OpCompositeExtract, tu_, {r, 1}));
        return;
    }
    case Op::V_LSHLREV_B32: wu(m_.op_r(OpShiftLeftLogical, tu_, {u(1), m_.op_r(OpBitwiseAnd, tu_, {u(0), m_.c_u32(31)})})); return;
    case Op::V_LSHRREV_B32: wu(m_.op_r(OpShiftRightLogical, tu_, {u(1), m_.op_r(OpBitwiseAnd, tu_, {u(0), m_.c_u32(31)})})); return;
    case Op::V_AND_B32: wu(m_.op_r(OpBitwiseAnd, tu_, {u(0), u(1)})); return;
    case Op::V_OR_B32: wu(m_.op_r(OpBitwiseOr, tu_, {u(0), u(1)})); return;
    case Op::V_XOR_B32: wu(m_.op_r(OpBitwiseXor, tu_, {u(0), u(1)})); return;
    case Op::V_NOT_B32: wu(m_.op_r(OpNot, tu_, {u(0)})); return;
    case Op::V_BFE_U32:
        wu(m_.op_r(OpBitFieldUExtract, tu_, {u(0), m_.op_r(OpBitwiseAnd, tu_, {u(1), m_.c_u32(31)}),
                                             m_.op_r(OpBitwiseAnd, tu_, {u(2), m_.c_u32(31)})}));
        return;
    case Op::V_LSHL_B64: {  // v[d:d+1] = v[s:s+1] << n (n < 64)
        const Id lo = u(0);
        Operand h = in.src[0];
        h.code = uint16_t(h.code + 1);
        const Id hiv = read_u(h, in);
        const Id n = m_.op_r(OpBitwiseAnd, tu_, {u(1), m_.c_u32(63)});
        const Id big = m_.op_r(OpUGreaterThanEqual, tbool_, {n, m_.c_u32(32)});
        const Id n32 = m_.op_r(OpBitwiseAnd, tu_, {n, m_.c_u32(31)});
        const Id lo_s = m_.op_r(OpShiftLeftLogical, tu_, {lo, n32});
        const Id carry = m_.op_r(OpSelect, tu_, {m_.op_r(OpIEqual, tbool_, {n32, m_.c_u32(0)}), m_.c_u32(0),
                                                 m_.op_r(OpShiftRightLogical, tu_, {lo, m_.op_r(OpISub, tu_, {m_.c_u32(32), n32})})});
        const Id hi_s = m_.op_r(OpBitwiseOr, tu_, {m_.op_r(OpShiftLeftLogical, tu_, {hiv, n32}), carry});
        write_v(uint32_t(in.dst.vgpr()), m_.op_r(OpSelect, tu_, {big, m_.c_u32(0), lo_s}));
        write_v(uint32_t(in.dst.vgpr()) + 1, m_.op_r(OpSelect, tu_, {big, lo_s, hi_s}));
        return;
    }
    case Op::V_CUBEID_F32: case Op::V_CUBESC_F32: case Op::V_CUBETC_F32: case Op::V_CUBEMA_F32: {
        const Id x = f(0), y = f(1), z = f(2);
        const Id ax = m_.ext(tf_, GlslFAbs, {x}), ay = m_.ext(tf_, GlslFAbs, {y}), az = m_.ext(tf_, GlslFAbs, {z});
        const Id zmaj = m_.op_r(OpLogicalAnd, tbool_, {m_.op_r(OpFOrdGreaterThanEqual, tbool_, {az, ax}),
                                                        m_.op_r(OpFOrdGreaterThanEqual, tbool_, {az, ay})});
        const Id ymaj = m_.op_r(OpLogicalAnd, tbool_, {m_.op_r(OpLogicalNot, tbool_, {zmaj}),
                                                        m_.op_r(OpFOrdGreaterThanEqual, tbool_, {ay, ax})});
        auto sel = [&](Id c, Id a, Id b) { return m_.op_r(OpSelect, tf_, {c, a, b}); };
        auto neg = [&](Id a) { return m_.op_r(OpFNegate, tf_, {a}); };
        auto lt0 = [&](Id a) { return m_.op_r(OpFOrdLessThan, tbool_, {a, m_.c_f32(0.0f)}); };
        Id r;
        if (in.op == Op::V_CUBEID_F32) {
            r = sel(zmaj, sel(lt0(z), m_.c_f32(5.0f), m_.c_f32(4.0f)),
                    sel(ymaj, sel(lt0(y), m_.c_f32(3.0f), m_.c_f32(2.0f)), sel(lt0(x), m_.c_f32(1.0f), m_.c_f32(0.0f))));
        } else if (in.op == Op::V_CUBESC_F32) {
            r = sel(zmaj, sel(lt0(z), neg(x), x), sel(ymaj, x, sel(lt0(x), z, neg(z))));
        } else if (in.op == Op::V_CUBETC_F32) {
            r = sel(zmaj, neg(y), sel(ymaj, sel(lt0(y), neg(z), z), neg(y)));
        } else {
            r = m_.op_r(OpFMul, tf_, {m_.c_f32(2.0f), sel(zmaj, z, sel(ymaj, y, x))});
            r = m_.ext(tf_, GlslFAbs, {r});
        }
        wf(r);
        return;
    }
    case Op::V_WRITELANE_B32: {
        if (!in.src[1].is_inline_const()) { problem("v_writelane with a register lane select"); return; }
        st(spill_var(uint32_t(in.dst.vgpr()), inline_constant(in.src[1].code)), u(0));
        return;
    }
    case Op::V_READLANE_B32: {
        if (!in.src[1].is_inline_const() || !in.src[0].is_vgpr()) { write_s(in.dst.code, u(0)); return; }
        write_s(in.dst.code, ld(spill_var(uint32_t(in.src[0].vgpr()), inline_constant(in.src[1].code)), tu_));
        return;
    }
    default:
        if (in.enc == Enc::VOPC || (in.enc == Enc::VOP3 && in.opnum < 0x100)) return emit_cmp(in);
        problem(std::string("vector instruction ") + op_name(in.op));
    }
}

void Recompiler::emit_interp(const Inst& in) {
    const uint32_t attr = in.attr, chan = in.chan;
    if (in.op == Op::V_INTERP_P1_F32) return;  // the second half (p2) produces the value
    const bool flat = in.op == Op::V_INTERP_MOV_F32;
    auto& map = flat ? ps_flat_inputs_ : ps_inputs_;
    const uint32_t loc = d_.remap_inputs ? d_.input_location[attr & 31] : attr;
    if (loc == 0xFF) {  // the vertex shader does not export this semantic
        write_v(uint32_t(in.dst.vgpr()), m_.c_u32(0));
        return;
    }
    Id& var = map[attr];
    if (!var) {
        var = global(m_.t_ptr(SCInput, tv4f_), SCInput);
        m_.decorate(var, DecLocation, {loc});
        if (flat) m_.decorate(var, DecFlat);
        (flat ? r_.ps_flat_inputs : r_.ps_inputs) |= 1u << attr;
        if ((r_.ps_flat_inputs & r_.ps_inputs) >> attr & 1) problem("attribute read both flat and interpolated");
    }
    const Id v = ld(var, tv4f_);
    write_v(uint32_t(in.dst.vgpr()), f2u(m_.op_r(OpCompositeExtract, tf_, {v, chan})));
}

// Whether v_cvt_pkrtz gave the register what it holds at this instruction, on every way there.
bool Recompiler::packed_here(uint32_t vgpr, size_t index) const {
    const auto& I = prog_.insts;
    for (size_t k = index; k-- > 0;) {
        for (const Inst& j : I)
            if (is_branch(j.op) && branch_target(j) == I[k + 1].pc) return false;
        const Inst& in = I[k];
        if (is_branch(in.op) || in.enc == Enc::MIMG || in.enc == Enc::MUBUF || in.enc == Enc::MTBUF || in.enc == Enc::DS) return false;
        if (in.enc != Enc::EXP && in.dst.is_vgpr() && in.dst.vgpr() == vgpr) return in.op == Op::V_CVT_PKRTZ_F16_F32 && halves_.count(vgpr);
    }
    return false;
}

void Recompiler::emit_exp(const Inst& in) {
    const uint32_t t = in.exp_target;
    auto src_f = [&](int k) { return u2f(ld(vreg(in.exp_src[k]), tu_)); };
    auto vec4 = [&]() {
        const uint32_t packing = d_.stage == Stage::Pixel && t < 8 ? d_.col_format >> (t * 4) & 15 : uint32_t(kExportFp16);
        if (in.exp_compr && (packing == kExportUnorm16 || packing == kExportSnorm16)) {  // 16-bit fractions
            const auto unpack = packing == kExportUnorm16 ? GlslUnpackUnorm2x16 : GlslUnpackSnorm2x16;
            const Id a = m_.ext(tv2f_, unpack, {ld(vreg(in.exp_src[0]), tu_)}), b = m_.ext(tv2f_, unpack, {ld(vreg(in.exp_src[1]), tu_)});
            return m_.op_r(OpVectorShuffle, tv4f_, {a, b, 0, 1, 2, 3});
        }
        if (in.exp_compr) {  // two packed half2 registers
            if (packing == 7 || packing == 8) problem("a compressed export of format " + std::to_string(packing));
            const size_t index = size_t(&in - prog_.insts.data());
            if (d_.stage == Stage::Pixel && packed_here(in.exp_src[0], index) && packed_here(in.exp_src[1], index)) {
                const auto &a = halves_[in.exp_src[0]], &b = halves_[in.exp_src[1]];  // (the target has its own rounding)
                return m_.op_r(OpCompositeConstruct, tv4f_, {ld(a[0], tf_), ld(a[1], tf_), ld(b[0], tf_), ld(b[1], tf_)});
            }
            const Id a = m_.op_r(OpExtInst, tv2f_, {m_.glsl(), 62 /*UnpackHalf2x16*/, ld(vreg(in.exp_src[0]), tu_)});
            const Id b = m_.op_r(OpExtInst, tv2f_, {m_.glsl(), 62, ld(vreg(in.exp_src[1]), tu_)});
            return m_.op_r(OpVectorShuffle, tv4f_, {a, b, 0, 1, 2, 3});
        }
        Id c[4];
        for (int k = 0; k < 4; ++k) c[k] = (in.exp_en >> k & 1) ? src_f(k) : m_.c_f32(0.0f);
        return m_.op_r(OpCompositeConstruct, tv4f_, {c[0], c[1], c[2], c[3]});
    };
    if (d_.stage == Stage::Vertex) {
        if (t == 12) {  // POS0
            if (!position_out_) {
                position_out_ = global(m_.t_ptr(SCOutput, tv4f_), SCOutput);
                m_.decorate(position_out_, DecBuiltIn, {BuiltInPosition});
                m_.decorate(position_out_, DecInvariant);
            }
            st(position_out_, vec4());
        } else if (t >= 32 && t < 64) {
            const uint32_t loc = d_.export_location[t - 32] != 0xFF ? d_.export_location[t - 32] : t - 32;
            if (loc == 0xFE) return;  // no semantic: no pixel shader can read it
            st(vs_output(loc), vec4());
        } else if (t >= 13 && t <= 15) {
            // POS1..3 (point size, clip distances): not used by the native pipelines yet
        } else problem("vertex export target " + std::to_string(t));
        return;
    }
    // pixel
    if (in.exp_done && !exec_all_) {
        const Id l_kill = m_.label(), l_cont = m_.label();
        const Id alive = exec_bit();
        m_.op(OpSelectionMerge, {l_cont, 0});
        m_.op(OpBranchConditional, {alive, l_cont, l_kill});
        m_.place_label(l_kill);
        m_.op(OpDemoteToHelperInvocation, {});
        m_.op(OpBranch, {l_cont});
        m_.place_label(l_cont);
        r_.discards = true;
        m_.capability(CapDemoteToHelperInvocation);
    }
    static const struct Probe { uint64_t id = 0; uint32_t v[4] = {}; } probe = [] {
        Probe p;
        if (const char* e = std::getenv("D1_NG_PROBE"))
            std::sscanf(e, "%llx:%u,%u,%u,%u", reinterpret_cast<unsigned long long*>(&p.id), &p.v[0], &p.v[1], &p.v[2], &p.v[3]);
        return p;
    }();
    static const bool id_map = std::getenv("D1_NG_ID_MAP") != nullptr;
    if (t == 0 && id_map && d_.stage == Stage::Pixel && outputs_[1]) {
        Id& var = outputs_[0];
        if (!var) {
            var = global(m_.t_ptr(SCOutput, tv4f_), SCOutput);
            m_.decorate(var, DecLocation, {0u});
            r_.color_outputs |= 1u;
        }
        auto lin = [](uint32_t b) {
            const double c = b / 255.0;
            return float(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4));
        };
        const Id idc = m_.op_r(OpCompositeConstruct, tv4f_, {m_.c_f32(lin(uint32_t(d_.id >> 4) & 255)), m_.c_f32(lin(uint32_t(d_.id >> 12) & 255)),
                                                             m_.c_f32(lin(uint32_t(d_.id >> 20) & 255)), m_.c_f32(1.0f)});
        const Id orig = vec4();
        Id sum = m_.c_f32(0.0f);
        for (uint32_t k = 0; k < 3; ++k)
            sum = m_.op_r(OpFAdd, tf_, {sum, m_.ext(tf_, GlslFAbs, {m_.op_r(OpCompositeExtract, tf_, {orig, k})})});
        const Id dark = m_.op_r(OpLogicalNot, tbool_, {m_.op_r(OpFOrdGreaterThan, tbool_, {sum, m_.c_f32(1e-4f)})});
        const Id darkv = m_.op_r(OpCompositeConstruct, m_.t_vec(tbool_, 4), {dark, dark, dark, dark});
        st(var, m_.op_r(OpSelect, tv4f_, {darkv, idc, orig}));
        return;
    }
    if (t == 0 && probe.id && probe.id == d_.id) {
        Id& var = outputs_[0];
        if (!var) {
            var = global(m_.t_ptr(SCOutput, tv4f_), SCOutput);
            m_.decorate(var, DecLocation, {0u});
            r_.color_outputs |= 1u;
        }
        Id c[4];
        for (int k = 0; k < 4; ++k) c[k] = u2f(ld(vreg(probe.v[k]), tu_));
        st(var, m_.op_r(OpCompositeConstruct, tv4f_, {c[0], c[1], c[2], c[3]}));
        return;
    }
    if (t < 8) {
        Id& var = outputs_[t];
        if (!var) {
            var = global(m_.t_ptr(SCOutput, tv4f_), SCOutput);
            m_.decorate(var, DecLocation, {t});
            r_.color_outputs |= 1u << t;
        }
        st(var, vec4());
    } else if (t == 8) {  // MRTZ: depth in x
        if (!frag_depth_) {
            frag_depth_ = global(m_.t_ptr(SCOutput, tf_), SCOutput);
            m_.decorate(frag_depth_, DecBuiltIn, {BuiltInFragDepth});
            r_.writes_depth = true;
        }
        if (in.exp_en & 1) st(frag_depth_, src_f(0));
    } else if (t == 9) {  // NULL export
    } else problem("pixel export target " + std::to_string(t));
}

void Recompiler::emit_mimg(const Inst& in, size_t index) {
    const ResRef tex = resolve(in.srsrc, index, kUsageImmResource);
    const bool sampling = in.op != Op::IMAGE_LOAD && in.op != Op::IMAGE_LOAD_MIP && in.op != Op::IMAGE_GET_RESINFO;
    ResRef smp{};
    if (sampling) smp = resolve(in.ssamp, index, kUsageImmSampler);
    if (!tex.ok || (sampling && !smp.ok)) {
        char at[32];
        std::snprintf(at, sizeof at, getenv("D1_TRANSLATE_VERBOSE") ? " (at %#x)" : "", in.pc);
        problem(std::string(op_name(in.op)) + " with an unresolved " + (!tex.ok ? "T#" : "S#") + at);
        return;
    }
    if (sampling && smp.api < 16 && tex.api < 16) r_.sampler_textures[smp.api] |= uint16_t(1u << tex.api);
    if (tex.api < 16) {
        // (every read of a slot is of the one texture in it: a cube or a 3D texture shows in some read)
        bool shared = false;
        const TexDim shape = texture_shape(in, index, shared);
        r_.tex_shapes[tex.api] = std::max(r_.tex_shapes[tex.api], uint8_t(shape));
        r_.tex_formats[tex.api] = std::max(r_.tex_formats[tex.api], texture_format(in, index));
        if (shared && shape == TexDim::Tex3D) r_.tex_maybe_2d |= uint16_t(1u << tex.api);
        Result::OwnPixel op{};
        const uint16_t bit = uint16_t(1u << tex.api);
        if (own_pixel_read(in, index, op) && (!(own_seen_ & bit) || std::memcmp(&op, &r_.own_pixel[tex.api], sizeof op) == 0))
            own_seen_ |= bit, r_.own_pixel[tex.api] = op;
        else own_bad_ |= bit;
    }
    if (tex.api < 16 && d_.tex_kind[tex.api] >= 3) {  // the colour attachment, read in place at this fragment
        const uint32_t j = d_.tex_kind[tex.api] - 3u;
        if (j >= kMaxLocalReadAttachments || !(r_.own_pixel_mask | own_seen_) || (own_bad_ >> tex.api & 1)) {
            problem("a local read of a slot not read at its own pixel");
            return;
        }
        if (!(r_.tex_mask >> tex.api & 1)) r_.tex_mask |= uint16_t(1u << tex.api);
        const Id v = m_.op_r(OpImageRead, tv4f_, {input_attachment(j), m_.op_r(OpCompositeConstruct, tv2i_, {m_.c_i32(0), m_.c_i32(0)})});
        const uint32_t mask = in.dmask;
        uint32_t outr = in.vdata;
        for (uint32_t c = 0; c < 4; ++c)
            if (mask >> c & 1) write_v(outr++, f2u(m_.op_r(OpCompositeExtract, tf_, {v, c})));
        return;
    }
    const TexDim td = tex.api < 16 ? d_.tex_dims[tex.api] : TexDim::Tex2D;
    const uint32_t ncoord = td == TexDim::Tex2D ? 2 : 3;  // 2D array / 3D / cube: 3 address VGPRs
    const Dim dim = td == TexDim::Tex3D ? Dim3D : td == TexDim::Cube ? DimCube : Dim2D;
    const uint8_t tk = tex.api < 16 ? d_.tex_kind[tex.api] : 0;
    const Id sty = tk == 0 ? tf_ : tk == 1 ? tu_ : ti_;
    const Id rt = tk == 0 ? tv4f_ : m_.t_vec(sty, 4);
    const Id img_t = m_.t_image(sty, dim, false, td == TexDim::Tex2DArray, false, 1);
    const Id image = load_texture(tex.api);
    uint32_t a = in.vaddr;
    auto af = [&](uint32_t k) { return u2f(ld(vreg(k), tu_)); };
    auto au = [&](uint32_t k) { return ld(vreg(k), tu_); };
    // address order: {offset}{bias}{z-compare}{derivatives}{coords}{lod}
    Id offset = 0, bias = 0, dref = 0;
    if (in.op == Op::IMAGE_SAMPLE_LZ_O || in.op == Op::IMAGE_GATHER4_LZ_O) {
        const Id packed = au(a++);
        auto field6 = [&](uint32_t shift) {
            return m_.op_r(OpBitFieldSExtract, ti_, {u2i(packed), m_.c_u32(shift), m_.c_u32(6)});
        };
        offset = m_.op_r(OpCompositeConstruct, tv2i_, {field6(0), field6(8)});
        m_.capability(CapImageGatherExtended);
    }
    if (in.op == Op::IMAGE_SAMPLE_B) bias = af(a++);
    if (in.op == Op::IMAGE_SAMPLE_C || in.op == Op::IMAGE_SAMPLE_C_LZ) dref = af(a++);
    Id ddx = 0, ddy = 0;
    if (in.op == Op::IMAGE_SAMPLE_D) {
        const uint32_t nd = td == TexDim::Tex3D || td == TexDim::Cube ? 3 : 2;
        Id dx[3], dy[3];
        for (uint32_t k = 0; k < nd; ++k) dx[k] = af(a++);
        for (uint32_t k = 0; k < nd; ++k) dy[k] = af(a++);
        ddx = nd == 2 ? m_.op_r(OpCompositeConstruct, tv2f_, {dx[0], dx[1]}) : m_.op_r(OpCompositeConstruct, tv3f_, {dx[0], dx[1], dx[2]});
        ddy = nd == 2 ? m_.op_r(OpCompositeConstruct, tv2f_, {dy[0], dy[1]}) : m_.op_r(OpCompositeConstruct, tv3f_, {dy[0], dy[1], dy[2]});
    }
    auto write_result = [&](Id vec4, bool is_uint) {
        uint32_t out = in.vdata;
        const uint32_t mask = (in.op == Op::IMAGE_GATHER4_LZ || in.op == Op::IMAGE_GATHER4_LZ_O) ? 0xF : in.dmask;
        for (uint32_t c = 0; c < 4; ++c) {
            if (!(mask >> c & 1)) continue;
            const Id comp = m_.op_r(OpCompositeExtract, is_uint ? tu_ : tf_, {vec4, c});
            write_v(out++, is_uint ? comp : f2u(comp));
        }
    };
    if (in.op == Op::IMAGE_GET_RESINFO) {
        m_.capability(CapImageQuery);
        const Id lod = u2i(au(a));
        const Id sz = m_.op_r(OpImageQuerySizeLod, td == TexDim::Tex2D ? tv2i_ : tv3i_, {image, lod});
        const Id levels = m_.op_r(OpImageQueryLevels, ti_, {image});
        Id w = m_.op_r(OpCompositeExtract, ti_, {sz, 0}), h = m_.op_r(OpCompositeExtract, ti_, {sz, 1});
        Id dd = td == TexDim::Tex2D ? m_.c_i32(1) : m_.op_r(OpCompositeExtract, ti_, {sz, 2});
        const Id v = m_.op_r(OpCompositeConstruct, tv4u_, {i2u(w), i2u(h), i2u(dd), i2u(levels)});
        write_result(v, true);
        return;
    }
    if (in.op == Op::IMAGE_LOAD || in.op == Op::IMAGE_LOAD_MIP) {
        Id c[3];
        for (uint32_t k = 0; k < ncoord; ++k) c[k] = u2i(au(a++));
        const Id coord = ncoord == 2 ? m_.op_r(OpCompositeConstruct, tv2i_, {c[0], c[1]}) : m_.op_r(OpCompositeConstruct, tv3i_, {c[0], c[1], c[2]});
        const Id lod = in.op == Op::IMAGE_LOAD_MIP ? u2i(au(a++)) : m_.c_i32(0);
        const Id v = m_.op_rv(OpImageFetch, rt, {image, coord, 2 /*Lod*/, lod});
        if (tk) write_result(tk == 2 ? m_.op_r(OpBitcast, tv4u_, {v}) : v, true);
        else write_result(v, false);
        return;
    }
    Id c[3];
    for (uint32_t k = 0; k < ncoord; ++k) c[k] = af(a++);
    if (in.unorm) problem("unnormalized texture coordinates");
    if (td == TexDim::Cube) {
        const Id x = m_.op_r(OpFMul, tf_, {m_.op_r(OpFSub, tf_, {c[0], m_.c_f32(1.5f)}), m_.c_f32(2.0f)});
        const Id y = m_.op_r(OpFMul, tf_, {m_.op_r(OpFSub, tf_, {c[1], m_.c_f32(1.5f)}), m_.c_f32(2.0f)});
        const Id nx = m_.op_r(OpFNegate, tf_, {x}), ny = m_.op_r(OpFNegate, tf_, {y});
        const Id one = m_.c_f32(1.0f), mone = m_.c_f32(-1.0f);
        const Id face = m_.op_r(OpConvertFToU, tu_, {m_.ext(tf_, GlslRoundEven, {c[2]})});
        const Id faces[6][3] = {{one, ny, nx}, {mone, ny, x}, {x, one, y}, {x, mone, ny}, {x, ny, one}, {nx, ny, mone}};
        Id dir[3];
        for (int k = 0; k < 3; ++k) {
            Id v = faces[5][k];
            for (int f = 4; f >= 0; --f)
                v = m_.op_r(OpSelect, tf_, {m_.op_r(OpIEqual, tbool_, {face, m_.c_u32(uint32_t(f))}), faces[f][k], v});
            dir[k] = v;
        }
        c[0] = dir[0], c[1] = dir[1], c[2] = dir[2];
    }
    const Id coord = ncoord == 2 ? m_.op_r(OpCompositeConstruct, tv2f_, {c[0], c[1]}) : m_.op_r(OpCompositeConstruct, tv3f_, {c[0], c[1], c[2]});
    const Id sampler = load_sampler(smp.api);
    const Id si = m_.op_r(OpSampledImage, m_.t_sampled_image(img_t), {image, sampler});
    Id v = 0;
    switch (in.op) {
    case Op::IMAGE_SAMPLE:
        v = d_.stage == Stage::Pixel ? m_.op_r(OpImageSampleImplicitLod, rt, {si, coord})
                                     : m_.op_rv(OpImageSampleExplicitLod, rt, {si, coord, 2, m_.c_f32(0.0f)});
        break;
    case Op::IMAGE_SAMPLE_B:
        v = d_.stage == Stage::Pixel ? m_.op_rv(OpImageSampleImplicitLod, rt, {si, coord, 1 /*Bias*/, bias})
                                     : m_.op_rv(OpImageSampleExplicitLod, rt, {si, coord, 2, m_.c_f32(0.0f)});
        break;
    case Op::IMAGE_SAMPLE_L: v = m_.op_rv(OpImageSampleExplicitLod, rt, {si, coord, 2, af(a)}); break;
    case Op::IMAGE_SAMPLE_LZ: v = m_.op_rv(OpImageSampleExplicitLod, rt, {si, coord, 2, m_.c_f32(0.0f)}); break;
    case Op::IMAGE_SAMPLE_LZ_O: {
        m_.capability(CapImageQuery);
        const Id size = m_.op_r(OpImageQuerySizeLod, td == TexDim::Tex2D ? tv2i_ : tv3i_, {image, m_.c_i32(0)});
        const Id sx = m_.op_r(OpConvertSToF, tf_, {m_.op_r(OpCompositeExtract, ti_, {size, 0})});
        const Id sy = m_.op_r(OpConvertSToF, tf_, {m_.op_r(OpCompositeExtract, ti_, {size, 1})});
        const Id ox = m_.op_r(OpConvertSToF, tf_, {m_.op_r(OpCompositeExtract, ti_, {offset, 0})});
        const Id oy = m_.op_r(OpConvertSToF, tf_, {m_.op_r(OpCompositeExtract, ti_, {offset, 1})});
        Id cc[3] = {m_.op_r(OpFAdd, tf_, {c[0], m_.op_r(OpFDiv, tf_, {ox, sx})}),
                    m_.op_r(OpFAdd, tf_, {c[1], m_.op_r(OpFDiv, tf_, {oy, sy})}), ncoord > 2 ? c[2] : 0};
        const Id oc = ncoord == 2 ? m_.op_r(OpCompositeConstruct, tv2f_, {cc[0], cc[1]})
                                  : m_.op_r(OpCompositeConstruct, tv3f_, {cc[0], cc[1], cc[2]});
        v = m_.op_rv(OpImageSampleExplicitLod, rt, {si, oc, 2, m_.c_f32(0.0f)});
        break;
    }
    case Op::IMAGE_SAMPLE_D: v = m_.op_rv(OpImageSampleExplicitLod, rt, {si, coord, 4 /*Grad*/, ddx, ddy}); break;
    case Op::IMAGE_SAMPLE_C: case Op::IMAGE_SAMPLE_C_LZ: {
        const Id s = m_.op_rv(OpImageSampleExplicitLod, tv4f_, {si, coord, 2, m_.c_f32(0.0f)});
        const Id d = m_.op_r(OpCompositeExtract, tf_, {s, 0});
        const Id r = m_.op_r(OpSelect, tf_, {m_.op_r(OpFOrdLessThanEqual, tbool_, {dref, d}), m_.c_f32(1.0f), m_.c_f32(0.0f)});
        v = m_.op_r(OpCompositeConstruct, tv4f_, {r, r, r, r});
        problem("depth-compare sampling done as a point comparison");
        break;
    }
    case Op::IMAGE_GATHER4_LZ: case Op::IMAGE_GATHER4_LZ_O: {
        uint32_t comp = 0;
        while (comp < 3 && !(in.dmask >> comp & 1)) ++comp;
        if (offset) v = m_.op_rv(OpImageGather, rt, {si, coord, m_.c_u32(comp), 0x10, offset});
        else v = m_.op_r(OpImageGather, rt, {si, coord, m_.c_u32(comp)});
        break;
    }
    case Op::IMAGE_GET_LOD: {
        m_.capability(CapImageQuery);
        static const bool lod0 = std::getenv("D1_NG_GETLOD0") != nullptr;
        const Id l = lod0 ? m_.op_r(OpCompositeConstruct, tv2f_, {m_.c_f32(0.0f), m_.c_f32(0.0f)})
                          : m_.op_r(OpImageQueryLod, tv2f_, {si, coord});
        v = m_.op_r(OpVectorShuffle, tv4f_, {l, l, 0, 1, 0, 1});
        break;
    }
    default:
        problem(std::string("image instruction ") + op_name(in.op));
        return;
    }
    const bool int_result = tk && in.op != Op::IMAGE_SAMPLE_C && in.op != Op::IMAGE_SAMPLE_C_LZ && in.op != Op::IMAGE_GET_LOD;
    if (int_result) write_result(tk == 2 ? m_.op_r(OpBitcast, tv4u_, {v}) : v, true);
    else write_result(v, false);
}

// Typed / untyped buffer loads outside the fetch shader (skinning matrices and the like): the
// engine binds these as constant buffers (V# stride 16), so they read the same storage buffer.
void Recompiler::emit_buffer_load(const Inst& in, size_t index) {
    // The internal resource table's first descriptor is the compiler's
    // private scratch ring. Only accept fixed, aligned per-lane spills
    // with the wave offset copied from the ABI register. External stores
    // still require explicit GPU resources and synchronisation.
    if (in.enc == Enc::MUBUF && (in.op == Op::BUFFER_STORE_DWORD || in.op == Op::BUFFER_LOAD_DWORD)
        && !in.idxen && !in.offen && !in.addr64 && !in.lds && !in.tfe && !(in.mem_offset & 3)
        && in.srsrc <= 100 && in.soffset.code < 104) {
        const auto& regs = origins_.at(index);
        bool scratch = regs[in.soffset.code] == Origin{Origin::User, 15};
        for (uint32_t i = 0; i < 4; ++i)
            scratch &= regs[in.srsrc + i] == Origin{Origin::Table, 0, kUsagePtrInternalResourceTable, 0, i};
        if (scratch) {
            Id& slot = scratch_[in.mem_offset];
            if (!slot) slot = reg_var("scratch", in.mem_offset, 0);
            if (in.op == Op::BUFFER_STORE_DWORD) st(slot, ld(vreg(in.vdata), tu_));
            else write_v(in.vdata, ld(slot, tu_));
            return;
        }
    }
    const ResRef cb = resolve(in.srsrc, index, kUsageImmConstBuffer);
    if (!cb.ok) {
        problem(std::string(op_name(in.op)) + " from an unresolved buffer");
        return;
    }
    uint32_t n = 0;
    if (in.enc == Enc::MTBUF) {
        static const uint8_t dwords[16] = {0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 2, 0, 3, 4, 0};
        if (!dwords[in.dfmt] || (in.nfmt != 4 && in.nfmt != 5 && in.nfmt != 7)) {
            problem("typed buffer load format " + std::to_string(in.dfmt) + "/" + std::to_string(in.nfmt));
            return;
        }
        n = std::min<uint32_t>(dwords[in.dfmt], in.opnum + 1);
    } else if (in.op == Op::BUFFER_LOAD_DWORD) {
        n = 1;
    } else {
        // (buffer stores land here and are not translated: the renderer's synchronisation relies on
        // graphics shaders writing nothing but their attachments - nrender.cpp, recording_sync. Translating
        // stores means giving them their own barriers at the engine's sync points first.)
        problem(std::string(op_name(in.op)) + " outside a fetch shader");
        return;
    }
    Id addr = m_.c_u32(in.mem_offset);
    uint32_t va = in.vaddr;
    if (in.idxen) addr = m_.op_r(OpIAdd, tu_, {addr, m_.op_r(OpIMul, tu_, {ld(vreg(va++), tu_), m_.c_u32(16)})});
    if (in.offen) addr = m_.op_r(OpIAdd, tu_, {addr, ld(vreg(va++), tu_)});
    addr = m_.op_r(OpIAdd, tu_, {addr, read_u(in.soffset, in)});
    const Id base = m_.op_r(OpShiftRightLogical, tu_, {addr, m_.c_u32(2)});
    use_cb(cb.api);
    for (uint32_t i = 0; i < n; ++i) {
        const Id idx = i ? m_.op_r(OpIAdd, tu_, {base, m_.c_u32(i)}) : base;
        write_v(in.vdata + i, cb_read(cb.api, idx));
    }
}

void Recompiler::emit(const Inst& in, size_t index) {
    switch (in.enc) {
    case Enc::SOP1: case Enc::SOP2: case Enc::SOPK: case Enc::SOPC:
        if (in.op == Op::S_SWAPPC_B64) return emit_fetch_call();
        return emit_scalar(in);
    case Enc::SOPP: return;
    case Enc::SMRD: return emit_smrd(in, index);
    case Enc::VOP1: case Enc::VOP2: case Enc::VOPC: case Enc::VOP3: return emit_vop(in);
    case Enc::VINTRP: return emit_interp(in);
    case Enc::MIMG: return emit_mimg(in, index);
    case Enc::EXP: return emit_exp(in);
    case Enc::MTBUF: case Enc::MUBUF: return emit_buffer_load(in, index);
    case Enc::DS:
        if (point_stride_ && in.op == Op::DS_WRITE2_B32) {
            // Local v1 addresses this invocation's own control point. The
            // two offsets are independent dword indices, not a vector pair.
            if (in.src[0].code != 257 || in.ds_offset0 >= point_stride_ / 4 || in.ds_offset1 >= point_stride_ / 4) {
                problem("invalid local shader output address");
                return;
            }
            auto store = [&](uint32_t word, const Operand& src) {
                const Id dst = m_.op_r(OpAccessChain, m_.t_ptr(SCOutput, tf_),
                                      {vs_output(word / 4), m_.c_u32(word % 4)});
                st(dst, u2f(ld(vreg(src.vgpr()), tu_)));
            };
            store(in.ds_offset0, in.src[1]);
            store(in.ds_offset1, in.src[2]);
            return;
        }
        if (in.op == Op::DS_SWIZZLE_B32) {
            const uint32_t off = uint32_t(in.ds_offset1) << 8 | in.ds_offset0;
            const uint32_t sel = off & 3;
            const bool uniform = ((off >> 2) & 3) == sel && ((off >> 4) & 3) == sel && ((off >> 6) & 3) == sel;
            if ((off & 0x8000) && uniform && d_.stage != Stage::Pixel) {
                // a wave of one lane (see one_lane): lane 0 of its quad; another lane's register is undefined
                if (sel != 0) { problem("ds_swizzle from another lane outside a pixel shader"); return; }
                write_v(uint32_t(in.dst.vgpr()), ld(vreg(uint32_t(in.src[0].vgpr())), tu_));
                return;
            }
            if ((off & 0x8000) && uniform) {
                m_.capability(CapGroupNonUniform);
                m_.capability(CapGroupNonUniformQuad);
                const Id v = m_.op_r(OpGroupNonUniformQuadBroadcast, tu_,
                                     {m_.c_u32(3 /*Subgroup*/), ld(vreg(uint32_t(in.src[0].vgpr())), tu_), m_.c_u32(sel)});
                write_v(uint32_t(in.dst.vgpr()), v);
                return;
            }
            problem("ds_swizzle pattern " + std::to_string(off));
            return;
        }
        problem(std::string("instruction ") + op_name(in.op));
        return;
    default:
        problem(std::string("instruction ") + op_name(in.op));
    }
}

// ---------------------------------------------------------------------------- structure
//
// GCN has one program counter per wave, so every branch is a decision of the whole wave: s_cbranch_scc*
// on a scalar condition, s_cbranch_vcc* / exec* on whether any lane's bit is set. They become SPIR-V
// selections and loops on subgroup-uniform conditions (a uniform SCC directly, a lane mask through
// OpGroupNonUniformAny). Divergence between lanes lives only in EXEC: the vector instructions between
// two EXEC changes are one per-lane `if (exec)` (a run), and where EXEC is known to be all lanes - most
// of every program, after the whole-quad prologue - there is no `if` at all.
//
// one_lane: outside the pixel stage each invocation is a wave of one lane. The hardware groups
// vertices into waves as it likes, down to a single live lane (the end of a draw), so a correct
// program gives every vertex the same result in any grouping, a one-lane wave included: a branch's
// "any lane" is the lane's own bit, readfirstlane its own value. Subgroup operations are then needed
// only where the stage has them by definition (pixel quads), as Vulkan permits them only in the
// stages a device lists (subgroupSupportedStages: lavapipe's has no vertex stage).
namespace {

bool is_branch(Op o) {
    return o == Op::S_BRANCH || o == Op::S_CBRANCH_SCC0 || o == Op::S_CBRANCH_SCC1 || o == Op::S_CBRANCH_VCCZ ||
           o == Op::S_CBRANCH_VCCNZ || o == Op::S_CBRANCH_EXECZ || o == Op::S_CBRANCH_EXECNZ;
}
uint32_t branch_target(const Inst& in) { return uint32_t(int64_t(in.pc) + 4 + int64_t(in.simm16) * 4); }

using Regs = std::bitset<128>;  // SGPRs 0..103, VCC 106/107, M0 124, EXEC 126/127

bool is_b64(Op o) {
    return o == Op::S_MOV_B64 || o == Op::S_AND_B64 || o == Op::S_OR_B64 || o == Op::S_XOR_B64 || o == Op::S_ANDN2_B64 ||
           o == Op::S_NAND_B64 || o == Op::S_WQM_B64 || o == Op::S_AND_SAVEEXEC_B64 || o == Op::S_SWAPPC_B64 ||
           o == Op::S_SETPC_B64;
}
uint32_t smrd_dwords(Op o) {
    switch (o) {
    case Op::S_LOAD_DWORDX2: case Op::S_BUFFER_LOAD_DWORDX2: return 2;
    case Op::S_LOAD_DWORDX4: case Op::S_BUFFER_LOAD_DWORDX4: return 4;
    case Op::S_LOAD_DWORDX8: case Op::S_BUFFER_LOAD_DWORDX8: return 8;
    case Op::S_LOAD_DWORDX16: case Op::S_BUFFER_LOAD_DWORDX16: return 16;
    default: return 1;
    }
}
bool is_compare(const Inst& in) { return in.enc == Enc::VOPC || (in.enc == Enc::VOP3 && in.opnum < 0x100); }

// The SGPRs an instruction reads and writes, over-approximated (they only decide whether a scalar
// instruction may move ahead of a run of vector instructions).
void sgpr_use(const Inst& in, Regs& rd, Regs& wr) {
    auto add = [](Regs& r, uint32_t code, uint32_t n) {
        for (uint32_t i = 0; i < n; ++i)
            if (code + i < 128) r.set(code + i);
    };
    const bool b64 = is_b64(in.op);
    switch (in.enc) {
    case Enc::SOP1: case Enc::SOP2: case Enc::SOPC: case Enc::SOPK:
        for (uint32_t i = 0; i < in.num_src; ++i) add(rd, in.src[i].code, b64 ? 2 : 1);
        if (in.enc == Enc::SOPK) add(rd, in.dst.code, 1);
        if (in.enc != Enc::SOPC) add(wr, in.dst.code, b64 ? 2 : 1);
        if (in.op == Op::S_AND_SAVEEXEC_B64) add(rd, 126, 2), add(wr, 126, 2);
        return;
    case Enc::SMRD:
        add(rd, in.sbase, 2);
        if (!in.smrd_imm) add(rd, in.smrd_offset, 1);
        add(wr, in.dst.code, smrd_dwords(in.op));
        return;
    case Enc::VOP1: case Enc::VOP2: case Enc::VOPC: case Enc::VOP3:
        add(rd, 126, 2);
        if (in.op == Op::V_MOVRELS_B32) add(rd, 124, 1);
        for (uint32_t i = 0; i < in.num_src; ++i) add(rd, in.src[i].code, 2);  // (a mask source is a pair)
        if (in.op == Op::V_CNDMASK_B32 && in.enc == Enc::VOP2) add(rd, 106, 2);
        if (in.enc == Enc::VOPC) add(wr, 106, 2);
        else if (is_compare(in)) add(wr, in.dst.code, 2);
        if (in.op == Op::V_ADD_I32 || in.op == Op::V_SUB_I32) add(wr, in.enc == Enc::VOP3 ? in.sdst.code : 106, 2);
        if (in.op == Op::V_READFIRSTLANE_B32) add(wr, in.dst.code - 256u, 1);
        if (in.op == Op::V_READLANE_B32) add(wr, in.dst.code, 1);
        if (in.op == Op::V_CMPX_EQ_I32 || in.op == Op::V_CMPX_LT_U32) add(wr, 126, 2);
        return;
    case Enc::VINTRP: case Enc::DS: add(rd, 124, 1), add(rd, 126, 2); return;
    case Enc::MIMG: add(rd, in.srsrc, 8), add(rd, in.ssamp, 4), add(rd, 126, 2); return;
    case Enc::MUBUF: case Enc::MTBUF: add(rd, in.srsrc, 4), add(rd, in.soffset.code, 1), add(rd, 126, 2); return;
    default: add(rd, 126, 2); return;
    }
}

enum class Cls : uint8_t {
    Skip,     // s_waitcnt, s_nop, branches (the structure carries those)
    Scalar,   // runs once per wave: a uniform value, or a lane mask computed from masks
    Vector,   // per lane, under EXEC
    Mask,     // per lane, and writes a lane mask (compares, carries): inactive lanes get 0
    Uniform,  // per lane but reads other lanes (derivatives, swizzles, first lane), or lane-independent
              // (v_writelane, the fetch shader): in uniform control flow, vector results through a select
    Exec,     // changes EXEC
    Done,     // the pixel shader's last export (lanes outside EXEC are discarded there)
};
Cls classify(const Inst& in, Stage stage) {
    switch (in.enc) {
    case Enc::SOPP: return Cls::Skip;
    case Enc::SOP1: case Enc::SOP2: case Enc::SOPC: case Enc::SOPK:
        if (in.op == Op::S_SWAPPC_B64) return Cls::Uniform;
        if (in.op == Op::S_AND_SAVEEXEC_B64 || (in.enc != Enc::SOPC && (in.dst.code == 126 || in.dst.code == 127))) return Cls::Exec;
        return Cls::Scalar;
    case Enc::SMRD: return Cls::Scalar;
    case Enc::VOPC: case Enc::VOP3: case Enc::VOP1: case Enc::VOP2:
        if (in.op == Op::V_CMPX_EQ_I32 || in.op == Op::V_CMPX_LT_U32) return Cls::Exec;
        if (is_compare(in) || in.op == Op::V_ADD_I32 || in.op == Op::V_SUB_I32) return Cls::Mask;
        if (in.op == Op::V_READFIRSTLANE_B32 || in.op == Op::V_READLANE_B32 || in.op == Op::V_WRITELANE_B32) return Cls::Uniform;
        return Cls::Vector;
    case Enc::MIMG:
        if (stage == Stage::Pixel && (in.op == Op::IMAGE_SAMPLE || in.op == Op::IMAGE_SAMPLE_B || in.op == Op::IMAGE_GET_LOD))
            return Cls::Uniform;  // implicit derivatives: the quad's coordinates, active or not (as on GCN)
        return Cls::Vector;
    case Enc::DS: return in.op == Op::DS_SWIZZLE_B32 ? Cls::Uniform : Cls::Vector;
    case Enc::EXP: return stage == Stage::Pixel && in.exp_done ? Cls::Done : Cls::Vector;
    default: return Cls::Vector;
    }
}

// What is known about EXEC and SCC before an instruction: EXEC all lanes, which SGPR pairs hold an
// all-lanes mask (saved copies of an all-lanes EXEC), whether SCC is a uniform scalar condition.
struct Flow {
    bool known = false, exec_all = true, scc_uniform = true;
    Regs all;
    void meet(const Flow& o) {
        if (!o.known) return;
        if (!known) { *this = o; return; }
        exec_all = exec_all && o.exec_all, scc_uniform = scc_uniform && o.scc_uniform, all &= o.all;
    }
    bool operator==(const Flow& o) const {
        return known == o.known && exec_all == o.exec_all && scc_uniform == o.scc_uniform && all == o.all;
    }
};
void step(Flow& f, const Inst& in) {
    Regs rd, wr;
    sgpr_use(in, rd, wr);
    auto all_of = [&](const Operand& o) {
        if (o.code == 126) return f.exec_all;
        if (o.code == 193) return true;  // inline -1
        return o.code < 126 && f.all[o.code];
    };
    const uint32_t d = in.dst.code;
    bool res = false, pair = true;
    switch (in.op) {
    case Op::S_MOV_B64: case Op::S_WQM_B64: res = all_of(in.src[0]); break;
    case Op::S_AND_B64: res = all_of(in.src[0]) && all_of(in.src[1]); break;
    case Op::S_OR_B64: res = all_of(in.src[0]) || all_of(in.src[1]); break;
    case Op::S_AND_SAVEEXEC_B64: {
        const bool e = f.exec_all;
        f.exec_all = e && all_of(in.src[0]);
        for (uint32_t r = 0; r < 126; ++r)
            if (wr[r] || wr[r + 1]) f.all[r] = false;
        if (d < 126) f.all[d] = e;
        f.scc_uniform = false;
        return;
    }
    default: pair = false;
    }
    for (uint32_t r = 0; r < 126; ++r)
        if (wr[r] || wr[r + 1]) f.all[r] = false;
    if (wr[126] || wr[127]) f.exec_all = false;
    if (pair) {
        if (d == 126) f.exec_all = res;
        else if (d < 126) f.all[d] = res;
    }
    if (in.enc == Enc::SOPC || (in.enc == Enc::SOP2 && !is_b64(in.op))) f.scc_uniform = true;
    else if ((in.enc == Enc::SOP1 || in.enc == Enc::SOP2) && is_b64(in.op) && in.op != Op::S_MOV_B64 &&
             in.op != Op::S_SWAPPC_B64 && in.op != Op::S_SETPC_B64)
        f.scc_uniform = false;
}

struct Block {
    size_t first = 0, end = 0;  // instructions [first, end), the terminator included
    int taken = -1, next = -1;  // successors: branch target, fall-through (-1 none, -2 the end of the program)
    bool cond = false, ret = false;
};

}  // namespace

// The VGPRs an instruction may write, over-approximated (an encoding not listed writes any).
static bool may_write_vgpr(const Inst& in, uint32_t v) {
    auto in_range = [&](int first, uint32_t n) { return first >= 0 && v >= uint32_t(first) && v < uint32_t(first) + n; };
    switch (in.enc) {
    case Enc::SOP1: case Enc::SOP2: case Enc::SOPC: case Enc::SOPK: case Enc::SOPP: case Enc::SMRD: case Enc::EXP:
        return false;
    case Enc::VOPC: return false;
    case Enc::VOP1: case Enc::VOP2: case Enc::VOP3: {
        if (is_compare(in) || in.op == Op::V_READFIRSTLANE_B32 || in.op == Op::V_READLANE_B32) return false;
        const char* name = op_name(in.op);  // (a 64-bit result: two VGPRs)
        return in.dst.is_vgpr() ? in_range(in.dst.vgpr(), std::strstr(name, "64") ? 2 : 1) : false;
    }
    case Enc::VINTRP: return in.dst.is_vgpr() ? in_range(in.dst.vgpr(), 1) : true;
    case Enc::MIMG: {  // one VGPR per dmask component (a gather writes four), one more with tfe
        const bool gather = in.op == Op::IMAGE_GATHER4_LZ || in.op == Op::IMAGE_GATHER4_LZ_O;
        return in_range(in.vdata, (gather ? 4u : uint32_t(__builtin_popcount(in.dmask))) + (in.tfe ? 1u : 0u));
    }
    case Enc::MUBUF: case Enc::MTBUF: return in_range(in.vdata, 5);
    case Enc::DS:  // (stores write no VGPR; a read2 writes two)
        if (in.op == Op::DS_WRITE_B32 || in.op == Op::DS_WRITE2_B32) return false;
        return in.dst.is_vgpr() ? in_range(in.dst.vgpr(), in.op == Op::DS_READ2_B32 ? 2 : 1) : true;
    default: return true;
    }
}

// Whether an instruction reads VGPR v, over-approximated; an image read's address counts as a 2D one's.
static uint32_t address_count_2d(const Inst& in) {
    uint32_t n = in.da ? 3 : 2;
    switch (in.op) {
    case Op::IMAGE_SAMPLE_LZ_O: case Op::IMAGE_GATHER4_LZ_O: case Op::IMAGE_SAMPLE_B: case Op::IMAGE_SAMPLE_C:
    case Op::IMAGE_SAMPLE_C_LZ: case Op::IMAGE_SAMPLE_L: case Op::IMAGE_LOAD_MIP: return n + 1;
    case Op::IMAGE_SAMPLE_D: return n + 4;
    case Op::IMAGE_GET_RESINFO: return 1;
    default: return n;
    }
}
static bool may_read_vgpr(const Inst& in, uint32_t v) {
    auto in_range = [&](uint32_t first, uint32_t n) { return v >= first && v < first + n; };
    switch (in.enc) {
    case Enc::SOP1: case Enc::SOP2: case Enc::SOPC: case Enc::SOPK: case Enc::SOPP: case Enc::SMRD: return false;
    case Enc::VINTRP: return in.op == Op::V_INTERP_P2_F32 && in.dst.is_vgpr() && in_range(uint32_t(in.dst.vgpr()), 1);  // (adds to what P1 wrote)
    case Enc::VOP1: case Enc::VOP2: case Enc::VOP3: case Enc::VOPC: {
        const uint32_t wide = std::strstr(op_name(in.op), "64") ? 2 : 1;
        for (uint32_t i = 0; i < in.num_src; ++i)
            if (in.src[i].is_vgpr() && in_range(uint32_t(in.src[i].vgpr()), wide)) return true;
        // (a multiply-accumulate, an interpolation or a lane write also reads what it writes)
        return in.dst.is_vgpr() && in_range(uint32_t(in.dst.vgpr()), 1) &&
               (std::strstr(op_name(in.op), "MAC") || in.op == Op::V_WRITELANE_B32);
    }
    case Enc::MIMG: return in_range(in.vaddr, address_count_2d(in));
    case Enc::EXP:
        for (uint8_t e : in.exp_src) if (e == v) return true;
        return false;
    default: return true;  // (buffers, data share, relative moves: not told apart)
    }
}

// The shape of the texture an image read is of, by the code alone (Result::tex_shapes). A cube: its last
// coordinate is the face, V_CUBEID's result (these programs do not set the declared-array bit for one). The
// declared-array bit: an array. Otherwise 2D or 3D: the instruction is the same, but a 3D read's address has one
// VGPR more. A value computed there that no other instruction reads was made for this read: 3D. Checked against
// the textures bound in Earth patrol (docs/native-shaders.md).
TexDim Recompiler::texture_shape(const Inst& use, size_t ui, bool& shared) const {
    const auto& I = prog_.insts;
    auto last_write = [&](uint32_t v, size_t before) -> long {
        for (size_t k = before; k-- > 0;)
            if (may_write_vgpr(I[k], v)) return long(k);
        return -1;
    };
    if (use.op == Op::IMAGE_GET_RESINFO) return TexDim::Tex2D;
    const uint32_t n2d = address_count_2d(use), after = use.op == Op::IMAGE_SAMPLE_L || use.op == Op::IMAGE_LOAD_MIP;
    if (use.op != Op::IMAGE_SAMPLE_D) {
        long k = last_write(use.vaddr + n2d - (use.da ? 1 : 0) - after, ui);  // (the coordinate after two, before a level)
        for (int copies = 0; k >= 0 && copies < 4 && I[size_t(k)].op == Op::V_MOV_B32 && I[size_t(k)].src[0].is_vgpr(); ++copies)
            k = last_write(uint32_t(I[size_t(k)].src[0].vgpr()), size_t(k));
        if (k >= 0 && I[size_t(k)].op == Op::V_CUBEID_F32) return TexDim::Cube;
    }
    if (use.da) return TexDim::Tex2DArray;
    if (use.op == Op::IMAGE_GATHER4_LZ || use.op == Op::IMAGE_GATHER4_LZ_O || use.op == Op::IMAGE_SAMPLE_C || use.op == Op::IMAGE_SAMPLE_C_LZ)
        return TexDim::Tex2D;  // (3D textures have neither)
    const uint32_t extra = use.vaddr + n2d;
    const long k = last_write(extra, ui);
    if (k < 0 || I[size_t(k)].enc == Enc::MIMG) return TexDim::Tex2D;  // (nothing there, or an unused component of an earlier read)
    bool one_path = true;  // no branch since the write: a later write ends the value
    for (size_t j = size_t(k) + 1; j < I.size(); ++j) {
        if (may_read_vgpr(I[j], extra)) return TexDim::Tex2D;
        if (j != ui && I[j].enc == Enc::MIMG && !I[j].da && I[j].vaddr + address_count_2d(I[j]) == extra) shared = true;
        if (one_path && j >= ui && may_write_vgpr(I[j], extra)) return TexDim::Tex3D;
        if (is_branch(I[j].op)) {
            if (branch_target(I[j]) <= I[j].pc) return TexDim::Tex2D;  // (a loop: an earlier instruction may read it)
            one_path = false;
        }
    }
    return TexDim::Tex3D;
}

// The number format of the texture an image read is of: an integer one's value goes into a conversion to float
// (the compiler's only use of one here), where a float one's is used as it is.
uint8_t Recompiler::texture_format(const Inst& use, size_t ui) const {
    if (use.op != Op::IMAGE_LOAD && use.op != Op::IMAGE_LOAD_MIP) return 0;
    const auto& I = prog_.insts;
    for (size_t j = ui + 1; j < I.size(); ++j) {
        if (may_read_vgpr(I[j], use.vdata)) return I[j].op == Op::V_CVT_F32_U32 ? 1 : I[j].op == Op::V_CVT_F32_I32 ? 2 : 0;
        if (may_write_vgpr(I[j], use.vdata)) return 0;
    }
    return 0;
}

// The number format of a vertex input, by the first instruction that uses it: an integer one is converted to
// float, shifted or multiplied as an integer.
void Recompiler::input_format(const VertexAttrib& a) {
    for (const Inst& in : prog_.insts) {
        bool used = false;
        for (uint32_t c = 0; c < a.components && !used; ++c) used = may_read_vgpr(in, uint32_t(a.vgpr) + c);
        if (!used) continue;
        switch (in.op) {
        case Op::V_CVT_F32_I32: case Op::V_MAX_I32: case Op::V_MIN_I32: r_.sint_reads |= 1u << a.location; return;
        case Op::V_CVT_F32_U32: case Op::V_LSHLREV_B32: case Op::V_LSHRREV_B32: case Op::V_AND_B32: case Op::V_OR_B32:
        case Op::V_BFE_U32: case Op::V_MUL_LO_U32: case Op::V_MUL_LO_I32: case Op::V_MUL_I32_I24: case Op::V_MAD_I32_I24:
        case Op::V_MAD_U32_U24: case Op::V_ADD_I32: case Op::V_SUB_I32: r_.uint_reads |= 1u << a.location; return;
        default: return;
        }
    }
}

// Whether an image read's coordinates are this fragment's own pixel (Result::own_pixel_mask): the
// coordinate registers' last writes before it, with no branch target, branch or EXEC change in between,
// are the position inputs themselves (integer reads, through a conversion) or the position times a
// constant loaded from a constant buffer. Anything else, or anything not proven, is not.
bool Recompiler::own_pixel_read(const Inst& use, size_t ui, Result::OwnPixel& out) {
    if (d_.stage != Stage::Pixel) return false;
    const bool load = use.op == Op::IMAGE_LOAD || use.op == Op::IMAGE_LOAD_MIP;
    if (!load && use.op != Op::IMAGE_SAMPLE && use.op != Op::IMAGE_SAMPLE_LZ) return false;
    // the position inputs' VGPRs (SPI_PS_INPUT_ADDR order, as the prologue lays them out)
    static const uint8_t counts[16] = {2, 2, 2, 3, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    int pos[2] = {-1, -1};
    for (uint32_t bit = 0, v = 0; bit < 16; ++bit) {
        if (!(d_.ps_input_addr >> bit & 1)) continue;
        if (bit == 8) pos[0] = int(v);
        if (bit == 9) pos[1] = int(v);
        v += counts[bit];
    }
    if (pos[0] < 0 || pos[1] < 0) return false;
    const auto& I = prog_.insts;
    if (!own_ready_) {
        own_ready_ = true;
        own_first_write_.assign(256, SIZE_MAX);
        for (size_t k = 0; k < I.size(); ++k) {
            if (is_branch(I[k].op)) {
                const uint32_t t = branch_target(I[k]);
                own_branches_.push_back({k, t});
            }
            for (uint32_t v = 0; v < 256; ++v)
                if (own_first_write_[v] == SIZE_MAX && may_write_vgpr(I[k], v)) own_first_write_[v] = k;
            // (may_write_vgpr is cheap enough: this runs once per pixel shader that reads an image)
        }
    }
    // a path into (from, to] that does not pass through from: a branch from outside landing inside, or a
    // loop around the reading instruction (it may then read what a later instruction of the loop wrote;
    // a loop inside the stretch writes nothing to the register, or that write would be the last one)
    auto entered = [&](size_t from, size_t to) {
        for (const auto& [k, t] : own_branches_) {
            if (t > I[from].pc && t <= I[to].pc && !(k >= from && k < to)) return true;
            if (t <= I[to].pc && I[k].pc >= I[to].pc) return true;
        }
        return false;
    };
    auto never_written = [&](uint32_t v, size_t at) { return v >= 256 || own_first_write_[v] >= at; };
    auto def_v = [&](uint32_t v, size_t at) -> long {  // the last write of VGPR v before instruction at, EXEC unchanged since
        for (size_t k = at; k-- > 0;) {
            if (may_write_vgpr(I[k], v)) return entered(k, at) ? -1 : long(k);
            if (classify(I[k], d_.stage) == Cls::Exec) return -1;
        }
        return -2;  // (never written: the input)
    };
    auto def_s = [&](uint32_t s, size_t at) -> long {
        for (size_t k = at; k-- > 0;) {
            Regs rd, wr;
            sgpr_use(I[k], rd, wr);
            if (s < 128 && wr[s]) return entered(k, at) ? -1 : long(k);
        }
        return -1;
    };
    auto plain = [](const Inst& in) {
        if (in.enc == Enc::VOP3 && (in.clamp || in.omod)) return false;
        for (uint32_t i = 0; i < in.num_src; ++i)
            if (in.src[i].neg || in.src[i].abs) return false;
        return true;
    };
    // a constant: the SGPR's last write is a constant-buffer load at a known dword
    auto constant = [&](uint32_t s, size_t at, uint8_t& cb, uint16_t& dword) {
        const long k = def_s(s, at);
        if (k < 0) return false;
        const Inst& L = I[size_t(k)];
        if (L.enc != Enc::SMRD || !L.smrd_imm) return false;
        if (L.op != Op::S_BUFFER_LOAD_DWORD && L.op != Op::S_BUFFER_LOAD_DWORDX2 && L.op != Op::S_BUFFER_LOAD_DWORDX4 &&
            L.op != Op::S_BUFFER_LOAD_DWORDX8 && L.op != Op::S_BUFFER_LOAD_DWORDX16)
            return false;
        const ResRef r = resolve(L.sbase, size_t(k), kUsageImmConstBuffer);
        if (!r.ok || s < L.dst.code) return false;
        cb = r.api, dword = uint16_t(L.smrd_offset + (s - L.dst.code));
        return true;
    };
    // p * constant, p the position input c: its constant
    auto scaled = [&](const Inst& M, size_t mk, int c, uint8_t& cb, uint16_t& dword) {
        if (M.op != Op::V_MUL_F32 || M.num_src < 2 || !plain(M)) return false;  // (VOP3 has a third, unused, source)
        for (int a = 0; a < 2; ++a) {
            const Operand& p = M.src[a], &k = M.src[1 - a];
            if (p.is_vgpr() && p.vgpr() == pos[c] && k.is_sgpr() && never_written(uint32_t(pos[c]), mk))
                return constant(k.code, mk, cb, dword);
        }
        return false;
    };
    Result::OwnPixel o{};
    o.want = load ? 0 : 1;
    for (int c = 0; c < 2; ++c) {
        const long dk = def_v(uint32_t(use.vaddr + c), ui);
        if (dk == -1) return false;
        uint8_t cb = 0;
        uint16_t dw = 0;
        if (!load) {  // float coordinates: the position times 1/size
            if (dk < 0 || !scaled(I[size_t(dk)], size_t(dk), c, cb, dw)) return false;
        } else {      // integer coordinates: the position converted, or the position times 1.0 converted
            if (dk < 0) return false;
            const Inst& C = I[size_t(dk)];
            if ((C.op != Op::V_CVT_I32_F32 && C.op != Op::V_CVT_U32_F32) || !plain(C) || !C.src[0].is_vgpr()) return false;
            const uint32_t q = uint32_t(C.src[0].vgpr());
            if (int(q) == pos[c] && never_written(q, size_t(dk))) {
                if (o.want == 2) return false;
                continue;
            }
            const long qk = def_v(q, size_t(dk));
            if (qk < 0 || !scaled(I[size_t(qk)], size_t(qk), c, cb, dw)) return false;
            if (c == 1 && o.want == 0) return false;
            o.want = 2;
        }
        if (c == 1 && (cb != o.cb)) return false;
        o.cb = cb, o.dword[c] = dw;
    }
    if (use.op == Op::IMAGE_LOAD_MIP) {  // the level: an inline 0
        const long lk = def_v(uint32_t(use.vaddr + 2), ui);
        if (lk < 0) return false;
        const Inst& Z = I[size_t(lk)];
        if (Z.op != Op::V_MOV_B32 || Z.src[0].code != 128) return false;
    }
    out = o;
    return true;
}

// Result::reads_matrices. The instance's number is in v3 when the program begins, and in the vertex inputs that go by it.
bool Recompiler::one_matrix_each() {
    if (d_.stage != Stage::Vertex || point_stride_) return false;
    const auto& I = prog_.insts;
    bool reads = false;
    bool number = true, sure = true;  // v3 may still hold it; every write so far is one that always happens
    for (size_t k = 0; k < I.size(); ++k) {
        const Inst& in = I[k];
        if (in.enc == Enc::SMRD && in.opnum >= 8) {
            const ResRef cb = resolve(in.sbase, k, kUsageImmConstBuffer);
            if (!cb.ok) return false;
            if ((cb.api & 15) != kMatrixSlot) continue;
            if (!in.smrd_imm && in.smrd_offset != 255) return false;
            if ((in.smrd_imm ? in.smrd_offset : in.literal / 4) + smrd_dwords(in.op) > 16) return false;
            reads = true;
        } else if (in.enc == Enc::MUBUF || in.enc == Enc::MTBUF) {
            const ResRef cb = resolve(in.srsrc, k, kUsageImmConstBuffer);
            if (!cb.ok || (cb.api & 15) == kMatrixSlot) return false;
        }
        if (!number) continue;
        if (may_read_vgpr(in, 3)) return false;
        if (is_branch(in.op) || classify(in, d_.stage) == Cls::Exec) sure = false;
        if (sure && may_write_vgpr(in, 3)) number = false;
    }
    if (!reads || !d_.fetch) return false;
    const Program fetch = decode(d_.fetch, d_.fetch_size);
    for (const Inst& in : fetch.insts)
        if ((in.enc == Enc::MTBUF || in.enc == Enc::MUBUF) && in.vaddr != 0) return false;
    return true;
}

Id Recompiler::input_attachment(uint32_t j) {
    Id& v = input_vars_[j];
    if (!v) {
        m_.capability(CapInputAttachment);
        const Id t = m_.t_image(tf_, DimSubpassData, false, false, false, 2);
        v = global(m_.t_ptr(SCUniformConstant, t), SCUniformConstant);
        m_.decorate(v, DecDescriptorSet, {kInputAttachmentSet});
        m_.decorate(v, DecBinding, {j});
        m_.decorate(v, DecInputAttachmentIndex, {j});
    }
    return ld(v, m_.t_image(tf_, DimSubpassData, false, false, false, 2));
}

void Recompiler::run() {
    types();
    prog_ = decode(d_.code, d_.code_size);
    for (auto& p : prog_.problems) problem("decode: " + p);
    if (!prog_.ended) problem("program has no end");
    analyse_origins(prog_);
    r_.reads_matrices = one_matrix_each();

    m_.capability(CapShader);
    const Id fn = m_.begin_function(tvoid_, m_.t_func(tvoid_));
    // Only relative addressing needs an indexable register file.
    if (std::any_of(prog_.insts.begin(), prog_.insts.end(), [](const Inst& i) { return i.op == Op::V_MOVRELS_B32; })) {
        const Id array = m_.t_array(tu_, 256);
        indexed_vregs_ = m_.function_variable(m_.t_ptr(SCFunction, array), m_.c_null(array));
    }
    prologue();
    if (d_.stage == Stage::Vertex)  // parameters this shader does not export read as 0 (exports overwrite)
        for (uint32_t m = d_.zero_outputs; m; m &= m - 1)
            st(vs_output(uint32_t(__builtin_ctz(m))), m_.op_r(OpCompositeConstruct, tv4f_, {m_.c_f32(0.0f), m_.c_f32(0.0f), m_.c_f32(0.0f), m_.c_f32(0.0f)}));
    build();
    r_.own_pixel_mask = uint16_t(own_seen_ & ~own_bad_);
    m_.end_function();
    std::vector<Id> iface = interface_;
    if (d_.stage == Stage::Pixel) {
        m_.entry_point(ExecFragment, fn, "main", iface);
        m_.execution_mode(fn, ModeOriginUpperLeft);
        if (r_.writes_depth) m_.execution_mode(fn, ModeDepthReplacing);
    } else {
        m_.entry_point(ExecVertex, fn, "main", iface);
    }
    // Infinities, NaN and signed zeros mean what they mean on the console. Without this a driver may take it that there
    // are none: a normalised null vector, or a pixel kept because its value is no number, comes out wrong (B0371).
    if (g_keeps_special_floats) {
        m_.capability(CapSignedZeroInfNanPreserve);
        m_.execution_mode(fn, ModeSignedZeroInfNanPreserve, {32});
    }
    r_.spirv = m_.binary();
}

void Recompiler::build() {
    const auto& I = prog_.insts;
    const size_t n = I.size();
    // ---- blocks
    std::map<uint32_t, int> leader{{0u, 0}};
    for (const Inst& in : I)
        if (is_branch(in.op)) leader[branch_target(in)] = 0, leader[in.pc + in.size] = 0;
    std::vector<Block> B;
    std::map<uint32_t, int> block_at;
    for (size_t k = 0; k < n; ++k)
        if (leader.count(I[k].pc)) {
            if (!B.empty()) B.back().end = k;
            block_at[I[k].pc] = int(B.size());
            B.push_back({k, n});
        }
    const int nb = int(B.size());
    auto target = [&](uint32_t pc) { auto it = block_at.find(pc); return it == block_at.end() ? -2 : it->second; };
    for (int b = 0; b < nb; ++b) {
        Block& bl = B[size_t(b)];
        const Inst& last = I[bl.end - 1];
        const int fall = bl.end < n ? target(I[bl.end].pc) : -2;
        if (last.op == Op::S_ENDPGM) bl.ret = true;
        else if (last.op == Op::S_BRANCH) bl.taken = target(branch_target(last));
        else if (is_branch(last.op)) bl.taken = target(branch_target(last)), bl.next = fall, bl.cond = true;
        else bl.next = fall;
    }
    r_.uses_branches = nb > 1;
    auto succs = [&](int b) {
        std::vector<int> v;
        const Block& bl = B[size_t(b)];
        if (bl.taken >= 0) v.push_back(bl.taken);
        if (bl.next >= 0 && bl.next != bl.taken) v.push_back(bl.next);
        return v;
    };
    // ---- what is known about EXEC and SCC at each instruction
    std::vector<Flow> in_flow(static_cast<size_t>(nb));
    in_flow[0].known = true;
    std::vector<uint8_t> exec_all_at(n, 1), scc_uniform_at(n, 1);
    for (bool changed = true; changed;) {
        changed = false;
        for (int b = 0; b < nb; ++b) {
            Flow f = in_flow[size_t(b)];
            if (!f.known) continue;
            for (size_t k = B[size_t(b)].first; k < B[size_t(b)].end; ++k) {
                exec_all_at[k] = f.exec_all, scc_uniform_at[k] = f.scc_uniform;
                step(f, I[k]);
            }
            for (int t : succs(b)) {
                Flow m = in_flow[size_t(t)];
                m.meet(f);
                if (!(m == in_flow[size_t(t)])) in_flow[size_t(t)] = m, changed = true;
            }
        }
    }
    // ---- dominators and loops (every graph in the game is reducible: docs/native-shaders.md)
    std::vector<std::vector<int>> pred(static_cast<size_t>(nb));
    for (int b = 0; b < nb; ++b)
        for (int t : succs(b)) pred[size_t(t)].push_back(b);
    std::vector<std::vector<bool>> dom(size_t(nb), std::vector<bool>(size_t(nb), true));
    dom[0].assign(size_t(nb), false), dom[0][0] = true;
    for (bool changed = true; changed;) {
        changed = false;
        for (int b = 1; b < nb; ++b) {
            std::vector<bool> d(size_t(nb), !pred[size_t(b)].empty());
            for (int q : pred[size_t(b)])
                for (int i = 0; i < nb; ++i) d[size_t(i)] = d[size_t(i)] && dom[size_t(q)][size_t(i)];
            d[size_t(b)] = true;
            if (d != dom[size_t(b)]) dom[size_t(b)] = d, changed = true;
        }
    }
    struct Loop { std::vector<bool> body; std::set<int> exits; };
    std::map<int, Loop> loops;  // by header
    for (int b = 0; b < nb; ++b)
        for (int h : succs(b)) {
            if (!dom[size_t(b)][size_t(h)]) continue;  // not a back edge
            Loop& L = loops[h];
            if (L.body.empty()) L.body.assign(size_t(nb), false);
            std::vector<int> work{b};
            L.body[size_t(h)] = true;
            while (!work.empty()) {
                const int x = work.back();
                work.pop_back();
                if (L.body[size_t(x)]) continue;
                L.body[size_t(x)] = true;
                for (int p : pred[size_t(x)]) work.push_back(p);
            }
        }
    for (auto& [h, L] : loops) {
        for (int b = 0; b < nb; ++b)
            if (L.body[size_t(b)])
                for (int t : succs(b))
                    if (!L.body[size_t(t)]) L.exits.insert(t);
        for (int b = 0; b < nb; ++b)
            if (L.body[size_t(b)] && B[size_t(b)].ret) L.exits.insert(-2);
        if (L.exits.size() > 1) problem("loop with more than one exit");
    }
    for (const Block& bl : B)
        if (bl.taken < 0 && bl.next < 0 && !bl.ret) problem("block without a successor");
    for (int b = 0; b < nb; ++b)
        for (int t : succs(b))
            if (t <= b && !dom[size_t(b)][size_t(t)]) problem("irreducible control flow");
    // ---- the merge of a selection: its immediate post-dominator inside the enclosing loop (or the
    // program). Edges back to the loop's header, out of the loop and to the end of the program all go to
    // one sink; -1 when that sink is the merge (every path continues, breaks or returns).
    std::map<int, std::vector<std::vector<bool>>> pdom_cache;
    auto pdoms = [&](int loop) -> const std::vector<std::vector<bool>>& {
        auto it = pdom_cache.find(loop);
        if (it != pdom_cache.end()) return it->second;
        const std::vector<bool>* body = loop >= 0 ? &loops[loop].body : nullptr;
        auto inside = [&](int b) { return b >= 0 && (!body || (*body)[size_t(b)]) && b != loop; };
        const int sink = nb;
        std::vector<std::vector<int>> out(static_cast<size_t>(nb));
        for (int b = 0; b < nb; ++b) {
            if (!inside(b) && b != loop) continue;
            for (int t : succs(b)) out[size_t(b)].push_back(inside(t) ? t : sink);
            if (B[size_t(b)].ret || B[size_t(b)].taken == -2 || B[size_t(b)].next == -2) out[size_t(b)].push_back(sink);
        }
        std::vector<std::vector<bool>> pd(size_t(nb) + 1, std::vector<bool>(size_t(nb) + 1, true));
        pd[size_t(sink)].assign(size_t(nb) + 1, false), pd[size_t(sink)][size_t(sink)] = true;
        for (bool changed = true; changed;) {
            changed = false;
            for (int b = nb - 1; b >= 0; --b) {
                if (out[size_t(b)].empty()) continue;
                std::vector<bool> d(size_t(nb) + 1, true);
                for (int t : out[size_t(b)])
                    for (int i = 0; i <= nb; ++i) d[size_t(i)] = d[size_t(i)] && pd[size_t(t)][size_t(i)];
                d[size_t(b)] = true;
                if (d != pd[size_t(b)]) pd[size_t(b)] = d, changed = true;
            }
        }
        return pdom_cache[loop] = pd;
    };
    auto merge_of = [&](int b, int loop) {
        const auto& pd = pdoms(loop);
        // the immediate post-dominator: the strict post-dominator every other strict post-dominator post-dominates
        for (int c = 0; c <= nb; ++c) {
            if (c == b || !pd[size_t(b)][size_t(c)]) continue;
            bool imm = true;
            for (int o = 0; o <= nb && imm; ++o)
                if (o != b && o != c && pd[size_t(b)][size_t(o)] && !pd[size_t(c)][size_t(o)]) imm = false;
            if (imm) return c == nb ? -1 : c;
        }
        return -1;
    };

    // ---- block contents: runs of vector instructions under one per-lane `if`
    auto emit_block = [&](int b) {
        const Block& bl = B[size_t(b)];
        const size_t body_end = (bl.ret || is_branch(I[bl.end - 1].op)) ? bl.end - 1 : bl.end;
        struct Item { bool run = false; size_t k = 0; std::vector<size_t> pre, body; };
        std::vector<Item> items;
        Item* run = nullptr;
        Regs run_reads, run_masks;
        for (size_t k = bl.first; k < body_end; ++k) {
            const Inst& in = I[k];
            const Cls c = classify(in, d_.stage);
            if (c == Cls::Skip) continue;
            Regs rd, wr;
            sgpr_use(in, rd, wr);
            if ((c == Cls::Vector || c == Cls::Mask) && !exec_all_at[k]) {
                if (!run) items.push_back({true}), run = &items.back(), run_reads.reset(), run_masks.reset();
                run->body.push_back(k);
                run_reads |= rd;
                if (c == Cls::Mask) run_masks |= wr;
                continue;
            }
            if (c == Cls::Scalar && run && (wr & run_reads).none() && ((rd | wr) & run_masks).none()) {
                run->pre.push_back(k);  // a scalar instruction the run does not depend on: ahead of its `if`
                continue;
            }
            run = nullptr;
            items.push_back({false, k});
        }
        for (const Item& it : items) {
            if (!it.run) {
                exec_all_ = exec_all_at[it.k] != 0;
                mode_ = exec_all_ ? Pred::All : Pred::Select;
                if (classify(I[it.k], d_.stage) == Cls::Done) mode_ = Pred::All;  // (lanes outside EXEC are demoted)
                emit(I[it.k], it.k);
                continue;
            }
            exec_all_ = true, mode_ = Pred::All;
            for (size_t k : it.pre) emit(I[k], k);
            const Id l_then = m_.label(), l_else = m_.label(), l_merge = m_.label();
            const Id cond = exec_bit();
            m_.op(OpSelectionMerge, {l_merge, 0});
            m_.op(OpBranchConditional, {cond, l_then, l_else});
            m_.place_label(l_then);
            exec_all_ = false, mode_ = Pred::Lane;
            zero_masks_.clear();
            for (size_t k : it.body) emit(I[k], k);
            m_.op(OpBranch, {l_merge});
            m_.place_label(l_else);
            for (uint32_t s : zero_masks_) write_mask(s, m_.c_bool(false));  // inactive lanes' compare bits
            m_.op(OpBranch, {l_merge});
            m_.place_label(l_merge);
        }
        exec_all_ = true, mode_ = Pred::All;
    };
    // the condition of a block's branch, uniform across the subgroup
    auto any = [&](Id lane) {
        if (d_.stage != Stage::Pixel) return lane;  // (a wave of one lane: see one_lane)
        m_.capability(CapGroupNonUniform);
        m_.capability(CapGroupNonUniformVote);
        return m_.op_r(OpGroupNonUniformAny, tbool_, {m_.c_u32(3 /*Subgroup*/), lane});
    };
    auto branch_cond = [&](const Inst& in, size_t k) -> Id {
        switch (in.op) {
        case Op::S_CBRANCH_SCC0: case Op::S_CBRANCH_SCC1: {
            const Id scc_v = ld(scc(), tbool_);
            const Id c = scc_uniform_at[k] ? scc_v : any(scc_v);
            return in.op == Op::S_CBRANCH_SCC1 ? c : m_.op_r(OpLogicalNot, tbool_, {c});
        }
        case Op::S_CBRANCH_VCCZ: case Op::S_CBRANCH_VCCNZ: {
            const Id c = any(bit0(ld(sreg(106), tu_)));
            return in.op == Op::S_CBRANCH_VCCNZ ? c : m_.op_r(OpLogicalNot, tbool_, {c});
        }
        default: {
            const Id c = any(exec_bit());
            return in.op == Op::S_CBRANCH_EXECNZ ? c : m_.op_r(OpLogicalNot, tbool_, {c});
        }
        }
    };

    // ---- the structure
    struct Ctx {
        int stop = -1;  // the merge this walk ends at
        Id stop_label = 0;
        int loop = -1;  // innermost loop header
        Id brk = 0, cont = 0;
        int exit = -1;
    };
    size_t emitted = 0;
    std::function<void(int, const Ctx&, bool)> walk = [&](int b, const Ctx& c, bool entering) {
        for (;;) {
            if (++emitted > size_t(nb) * 64) {  // (only an irreducible graph gets here)
                problem("control flow does not structure");
                m_.op(OpReturn, {});
                return;
            }
            if (b == -2) { m_.op(OpReturn, {}); return; }
            if (b == c.stop && c.stop >= 0) { m_.op(OpBranch, {c.stop_label}); return; }
            if (c.loop >= 0 && !entering) {
                if (b == c.loop) { m_.op(OpBranch, {c.cont}); return; }
                if (b == c.exit) { m_.op(OpBranch, {c.brk}); return; }
                if (!loops[c.loop].body[size_t(b)]) {
                    problem("branch out of a loop other than to its exit");
                    m_.op(OpBranch, {c.brk});
                    return;
                }
            }
            if (!entering && loops.count(b)) {
                const Loop& L = loops[b];
                const int e = L.exits.empty() ? -1 : *L.exits.rbegin();
                const Id l_head = m_.label(), l_body = m_.label(), l_cont = m_.label(), l_merge = m_.label();
                m_.op(OpBranch, {l_head});
                m_.place_label(l_head);
                m_.op(OpLoopMerge, {l_merge, l_cont, 0});
                m_.op(OpBranch, {l_body});
                m_.place_label(l_body);
                Ctx lc;
                lc.loop = b, lc.brk = l_merge, lc.cont = l_cont, lc.exit = e;
                walk(b, lc, true);
                m_.place_label(l_cont);
                m_.op(OpBranch, {l_head});
                m_.place_label(l_merge);
                if (e == -1) { m_.op(OpUnreachable, {}); return; }
                b = e;
                continue;
            }
            entering = false;
            emit_block(b);
            const Block& bl = B[size_t(b)];
            if (bl.ret) { m_.op(OpReturn, {}); return; }
            if (!bl.cond) { b = bl.taken >= 0 || bl.taken == -2 ? bl.taken : bl.next; continue; }
            const size_t k = bl.end - 1;
            const Inst& br = I[k];
            if (br.op == Op::S_CBRANCH_EXECZ && exec_all_at[k]) { b = bl.next; continue; }  // never taken
            if (br.op == Op::S_CBRANCH_EXECNZ && exec_all_at[k]) { b = bl.taken; continue; }  // always taken
            if (bl.taken == bl.next) { b = bl.next; continue; }
            const Id cond = branch_cond(br, k);
            const int m = merge_of(b, c.loop);
            const Id l_t = m_.label(), l_f = m_.label(), l_m = m_.label();
            m_.op(OpSelectionMerge, {l_m, 0});
            m_.op(OpBranchConditional, {cond, l_t, l_f});
            Ctx ic = c;
            ic.stop = m, ic.stop_label = l_m;
            m_.place_label(l_t);
            walk(bl.taken, ic, false);
            m_.place_label(l_f);
            walk(bl.next, ic, false);
            m_.place_label(l_m);
            if (m < 0) { m_.op(OpUnreachable, {}); return; }
            b = m;
        }
    };
    walk(0, Ctx{}, false);
}

}  // namespace

std::string recompiler_build_id() {
    return g_keeps_special_floats ? D1_RECOMPILER_HASH : D1_RECOMPILER_HASH "-loose";  // content hash of the translator sources (CMakeLists.txt)
}

Result recompile_control_point(const ShaderDesc& d, uint32_t stride) {
    Result r;
    if (d.stage != Stage::Vertex || (stride != 80 && stride != 96)) {
        r.problems.push_back("invalid control point layout");
        return r;
    }
    Recompiler t(d, r, stride);
    t.run();
    if (!r.param_exports) r.problems.push_back("missing control point outputs");
    return r;
}

// A pixel shader's v_mad is one step of the GPU, rounded once. Not in one that cuts holes or writes depth (known when it is
// done), and never in a vertex shader: what they compute must come out the same, to the last bit, in every pass that draws
// the same surface, whichever way each of its shaders writes the sum.
Result recompile(const ShaderDesc& d) {
    const bool pixel = d.stage == Stage::Pixel;
    Result r;
    Recompiler(d, r, 0, pixel).run();
    if (pixel && (r.discards || r.writes_depth)) {
        r = {};
        Recompiler(d, r).run();
    }
    if (const auto own = own_program(d); !own.empty()) r.spirv.assign(own.begin(), own.end());  // (what it reads stays the game's)
    return r;
}

}  // namespace d1::gcn

namespace d1::gcn {
std::vector<uint32_t> rect_list_gs(uint32_t param_exports) {
    using namespace d1::spv;
    Module m;
    m.capability(CapShader);
    m.capability(Capability(2));  // Geometry
    const Id tvoid = m.t_void(), tf = m.t_f32(), tv4 = m.t_vec(tf, 4), tu = m.t_u32();
    const Id arr = m.t_array(tv4, 3);
    const Id p_in = m.t_ptr(SCInput, arr), p_in_v = m.t_ptr(SCInput, tv4), p_out = m.t_ptr(SCOutput, tv4);
    (void)tu;
    std::vector<Id> iface;
    struct Var { Id in, out; };
    std::vector<Var> vars;
    {
        Var v{m.variable(p_in, SCInput), m.variable(p_out, SCOutput)};
        m.decorate(v.in, DecBuiltIn, {BuiltInPosition});
        m.decorate(v.out, DecBuiltIn, {BuiltInPosition});
        m.decorate(v.out, DecInvariant);
        vars.push_back(v);
    }
    for (uint32_t l = 0; l < 32; ++l)
        if (param_exports >> l & 1) {
            Var v{m.variable(p_in, SCInput), m.variable(p_out, SCOutput)};
            m.decorate(v.in, DecLocation, {l});
            m.decorate(v.out, DecLocation, {l});
            vars.push_back(v);
        }
    for (auto& v : vars) iface.push_back(v.in), iface.push_back(v.out);
    const Id fn = m.begin_function(tvoid, m.t_func(tvoid));
    const Id tb = m.t_bool(), tv2 = m.t_vec(tf, 2);
    std::vector<std::array<Id, 3>> in;
    for (auto& v : vars) {
        std::array<Id, 3> x{};
        for (uint32_t k = 0; k < 3; ++k)
            x[k] = m.op_r(OpLoad, tv4, {m.op_r(OpAccessChain, p_in_v, {v.in, m.c_u32(k)})});
        in.push_back(x);
    }
    auto xy = [&](Id v) { return m.op_r(OpVectorShuffle, tv2, {v, v, 0, 1}); };
    auto d2 = [&](Id a, Id b) {
        const Id d = m.op_r(OpFSub, tv2, {xy(a), xy(b)});
        return m.op_r(OpFAdd, tf, {m.op_r(OpFMul, tf, {m.op_r(OpCompositeExtract, tf, {d, 0}), m.op_r(OpCompositeExtract, tf, {d, 0})}),
                                    m.op_r(OpFMul, tf, {m.op_r(OpCompositeExtract, tf, {d, 1}), m.op_r(OpCompositeExtract, tf, {d, 1})})});
    };
    const Id d01 = d2(in[0][0], in[0][1]), d12 = d2(in[0][1], in[0][2]), d20 = d2(in[0][2], in[0][0]);
    const Id c0 = m.op_r(OpLogicalAnd, tb, {m.op_r(OpFOrdGreaterThanEqual, tb, {d12, d01}), m.op_r(OpFOrdGreaterThanEqual, tb, {d12, d20})});
    const Id c1 = m.op_r(OpLogicalAnd, tb, {m.op_r(OpLogicalNot, tb, {c0}), m.op_r(OpFOrdGreaterThanEqual, tb, {d20, d01})});
    auto pick = [&](Id if0, Id if1, Id if2) {
        return m.op_r(OpSelect, tv4, {c0, if0, m.op_r(OpSelect, tv4, {c1, if1, if2})});
    };
    std::vector<std::array<Id, 4>> vals;
    for (auto& x : in) {
        const Id C = pick(x[0], x[1], x[2]);
        const Id A = pick(x[1], x[0], x[0]);
        const Id B = pick(x[2], x[2], x[1]);
        const Id D = m.op_r(OpFSub, tv4, {m.op_r(OpFAdd, tv4, {A, B}), C});
        vals.push_back({A, C, D, B});
    }
    for (uint32_t k = 0; k < 4; ++k) {
        for (size_t i = 0; i < vars.size(); ++i) m.op(OpStore, {vars[i].out, vals[i][k]});
        m.op(Opcode(218), {});  // OpEmitVertex
    }
    m.op(Opcode(219), {});  // OpEndPrimitive
    m.op(OpReturn, {});
    m.end_function();
    m.entry_point(ExecutionModel(3), fn, "main", iface);  // Geometry
    m.execution_mode(fn, ExecutionMode(22));               // Triangles
    m.execution_mode(fn, ExecutionMode(29));               // OutputTriangleStrip
    m.execution_mode(fn, ExecutionMode(26), {4});          // OutputVertices
    m.execution_mode(fn, ExecutionMode(0), {1});           // Invocations
    return m.binary();
}

namespace {
struct Out {
    std::vector<uint8_t> b;
    template <class T> void pod(const T& v) {
        const auto* p = reinterpret_cast<const uint8_t*>(&v);
        b.insert(b.end(), p, p + sizeof v);
    }
    template <class T> void vec(const std::vector<T>& v) {
        pod(uint32_t(v.size()));
        const auto* p = reinterpret_cast<const uint8_t*>(v.data());
        b.insert(b.end(), p, p + v.size() * sizeof(T));
    }
};
struct In {
    const uint8_t* p;
    size_t n;
    bool ok = true;
    template <class T> void pod(T& v) {
        if (!ok || n < sizeof v) { ok = false; return; }
        std::memcpy(&v, p, sizeof v), p += sizeof v, n -= sizeof v;
    }
    template <class T> void vec(std::vector<T>& v) {
        uint32_t c = 0;
        pod(c);
        if (!ok || c > n / sizeof(T)) { ok = false; return; }
        v.resize(c);
        std::memcpy(v.data(), p, c * sizeof(T)), p += c * sizeof(T), n -= c * sizeof(T);
    }
};
static_assert(std::is_trivially_copyable_v<Binding> && std::is_trivially_copyable_v<VertexAttrib>);
static_assert(std::is_trivially_copyable_v<Result::OwnPixel>);
constexpr uint32_t kResultFormat = 4;  // bump when Result changes
}  // namespace

std::vector<uint8_t> write_result(const Result& r) {
    Out o;
    o.pod(kResultFormat);
    o.vec(r.spirv), o.vec(r.bindings), o.vec(r.attribs);
    o.pod(r.tex_mask), o.pod(r.samp_mask), o.pod(r.cb_mask), o.pod(r.param_exports), o.pod(r.ps_inputs);
    o.pod(r.ps_flat_inputs), o.pod(r.color_outputs);
    o.pod(uint8_t(r.writes_depth | r.discards << 1 | r.uses_branches << 2 | r.reads_matrices << 3));
    o.pod(r.sampler_textures);
    o.pod(r.own_pixel_mask), o.pod(r.own_pixel), o.pod(r.tex_shapes), o.pod(r.tex_formats), o.pod(r.tex_maybe_2d), o.pod(r.uint_reads), o.pod(r.sint_reads);
    o.pod(uint32_t(r.problems.size()));
    for (const auto& pr : r.problems) o.vec(std::vector<char>(pr.begin(), pr.end()));
    return std::move(o.b);
}

bool read_result(const uint8_t* p, size_t n, Result& r) {
    In in{p, n};
    uint32_t fmt = 0;
    in.pod(fmt);
    if (fmt != kResultFormat) return false;
    in.vec(r.spirv), in.vec(r.bindings), in.vec(r.attribs);
    in.pod(r.tex_mask), in.pod(r.samp_mask), in.pod(r.cb_mask), in.pod(r.param_exports), in.pod(r.ps_inputs);
    in.pod(r.ps_flat_inputs), in.pod(r.color_outputs);
    uint8_t flags = 0;
    in.pod(flags);
    r.writes_depth = flags & 1, r.discards = flags & 2, r.uses_branches = flags & 4, r.reads_matrices = flags & 8;
    in.pod(r.sampler_textures);
    in.pod(r.own_pixel_mask), in.pod(r.own_pixel), in.pod(r.tex_shapes), in.pod(r.tex_formats), in.pod(r.tex_maybe_2d), in.pod(r.uint_reads), in.pod(r.sint_reads);
    uint32_t np = 0;
    in.pod(np);
    if (!in.ok || np > 1024) return false;
    r.problems.clear();
    for (uint32_t i = 0; i < np && in.ok; ++i) {
        std::vector<char> c;
        in.vec(c);
        r.problems.emplace_back(c.begin(), c.end());
    }
    return in.ok && in.n == 0;
}
}  // namespace d1::gcn
