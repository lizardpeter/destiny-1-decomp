// GCN wave interpreter (see gcn_interp.h). Semantics from AMD's "Sea Islands Series Instruction Set
// Architecture" reference: one program counter, 64 lanes, EXEC-masked vector writes, compares writing 0
// for inactive lanes, branches on SCC / VCCZ / EXECZ.
#include "gcn_interp.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace d1::gcn::interp {

bool Memory::read(uint64_t addr, uint32_t& v) const {
    auto it = blocks.upper_bound(addr);
    if (it == blocks.begin()) return false;
    --it;
    const uint64_t off = addr - it->first;
    if (off % 4 || off / 4 >= it->second.size()) return false;
    v = it->second[size_t(off / 4)];
    return true;
}

namespace {

float f32(uint32_t u) { return std::bit_cast<float>(u); }
uint32_t u32(float f) { return std::bit_cast<uint32_t>(f); }
// Every program the game ships runs with FLOAT_MODE 0xC0 (RSRC1): fp32 denormals are flushed to zero, as
// operands and as results of float arithmetic. (Moves and integer operations keep the bits.)

// float -> half, round toward zero (v_cvt_pkrtz_f16_f32)
uint16_t half_rtz(float f) {
    const uint32_t x = u32(f);
    const uint32_t sign = (x >> 16) & 0x8000;
    const int32_t e = int32_t((x >> 23) & 0xFF);
    const uint32_t m = x & 0x7FFFFF;
    if (e == 0xFF) return uint16_t(sign | 0x7C00 | (m ? 0x200 : 0));
    const int32_t he = e - 127 + 15;
    if (he >= 31) return uint16_t(sign | 0x7BFF);  // toward zero: the largest finite half
    if (he <= 0) {
        if (he < -10) return uint16_t(sign);
        const uint32_t mm = m | 0x800000;
        return uint16_t(sign | (mm >> (14 - he)));
    }
    return uint16_t(sign | uint32_t(he) << 10 | (m >> 13));
}
float half_to_float(uint16_t h) {
    const uint32_t sign = uint32_t(h & 0x8000) << 16, e = (h >> 10) & 0x1F, m = h & 0x3FF;
    if (e == 0) return f32(sign) + (sign ? -1.0f : 1.0f) * std::ldexp(float(m), -24);
    if (e == 31) return f32(sign | 0x7F800000 | (m << 13));
    return f32(sign | (e + 112) << 23 | m << 13);
}

struct Wave {
    uint32_t s[128] = {};
    bool scc = false;
    uint32_t v[256][64] = {};
    uint64_t pair(uint32_t r) const { return uint64_t(s[r]) | uint64_t(s[r + 1]) << 32; }
    void set_pair(uint32_t r, uint64_t x) { s[r] = uint32_t(x), s[r + 1] = uint32_t(x >> 32); }
    uint64_t exec() const { return pair(126); }
    uint64_t vcc() const { return pair(106); }
};

class Interp {
public:
    Interp(const Env& env, Output& out) : env_(env), out_(out) {}
    void problem(const std::string& p) {
        if (std::find(out_.problems.begin(), out_.problems.end(), p) == out_.problems.end()) out_.problems.push_back(p);
    }
    Wave w;

    // ---------------------------------------------------------------- operands
    uint32_t scalar(const Operand& o, const Inst& in) {
        const uint16_t c = o.code;
        if (c < 128) return w.s[c];
        if (c >= 128 && c <= 208) return inline_constant(c);
        if (c >= 240 && c <= 247) return inline_constant(c);
        if (c == 251) return w.vcc() == 0;
        if (c == 252) return w.exec() == 0;
        if (c == 253) return w.scc;
        if (c == 255) return in.literal;
        problem("operand " + std::to_string(c));
        return 0;
    }
    uint64_t scalar64(const Operand& o, const Inst& in) {
        const uint16_t c = o.code;
        if (c < 127) return w.pair(c);
        if (c >= 128 && c <= 208) return uint64_t(int64_t(int32_t(inline_constant(c))));
        if (c >= 240 && c <= 247) return uint64_t(inline_constant(c)) << 32;  // (64-bit float constants: unused)
        if (c == 255) return in.literal;
        problem("64-bit operand " + std::to_string(c));
        return 0;
    }
    uint32_t lane_u(const Operand& o, const Inst& in, uint32_t l) {
        cur_lane_ = l;
        if (o.code >= 256) return w.v[o.code - 256][l];
        return scalar(o, in);
    }
    float lane_f(const Operand& o, const Inst& in, uint32_t l) {
        float f = denorm(f32(lane_u(o, in, l)));
        if (in.enc == Enc::VOP3) {
            if (o.abs) f = std::fabs(f);
            if (o.neg) f = -f;
        }
        return f;
    }

    // ---------------------------------------------------------------- scalar ALU
    void sop(const Inst& in) {
        const uint32_t d = in.dst.code;
        auto a = [&] { return scalar(in.src[0], in); };
        auto b = [&] { return scalar(in.src[1], in); };
        auto a64 = [&] { return scalar64(in.src[0], in); };
        auto b64 = [&] { return scalar64(in.src[1], in); };
        auto put = [&](uint32_t x) { if (d < 128) w.s[d] = x; };
        auto put64 = [&](uint64_t x) { if (d < 127) w.set_pair(d, x); };
        switch (in.op) {
        case Op::S_MOV_B32: put(a()); return;
        case Op::S_MOV_B64: put64(a64()); return;
        case Op::S_MOVK_I32: put(uint32_t(int32_t(in.simm16))); return;
        case Op::S_ADDK_I32: {
            const int64_t r = int64_t(int32_t(w.s[d])) + in.simm16;
            w.scc = r != int64_t(int32_t(r));
            put(uint32_t(r));
            return;
        }
        case Op::S_ADD_U32: { const uint64_t r = uint64_t(a()) + b(); put(uint32_t(r)); w.scc = r >> 32; return; }
        case Op::S_ADD_I32: { const int64_t r = int64_t(int32_t(a())) + int32_t(b()); put(uint32_t(r)); w.scc = r != int64_t(int32_t(r)); return; }
        case Op::S_SUB_I32: { const int64_t r = int64_t(int32_t(a())) - int32_t(b()); put(uint32_t(r)); w.scc = r != int64_t(int32_t(r)); return; }
        case Op::S_MUL_I32: put(uint32_t(int32_t(a()) * int64_t(int32_t(b())))); return;
        case Op::S_AND_B32: { const uint32_t r = a() & b(); put(r); w.scc = r; return; }
        case Op::S_OR_B32: { const uint32_t r = a() | b(); put(r); w.scc = r; return; }
        case Op::S_LSHL_B32: { const uint32_t r = a() << (b() & 31); put(r); w.scc = r; return; }
        case Op::S_LSHR_B32: { const uint32_t r = a() >> (b() & 31); put(r); w.scc = r; return; }
        case Op::S_AND_B64: { const uint64_t r = a64() & b64(); put64(r); w.scc = r; return; }
        case Op::S_OR_B64: { const uint64_t r = a64() | b64(); put64(r); w.scc = r; return; }
        case Op::S_XOR_B64: { const uint64_t r = a64() ^ b64(); put64(r); w.scc = r; return; }
        case Op::S_ANDN2_B64: { const uint64_t r = a64() & ~b64(); put64(r); w.scc = r; return; }
        case Op::S_NAND_B64: { const uint64_t r = ~(a64() & b64()); put64(r); w.scc = r; return; }
        case Op::S_WQM_B64: {
            const uint64_t x = a64();
            uint64_t r = 0;
            for (uint32_t q = 0; q < 16; ++q)
                if (x >> (4 * q) & 0xF) r |= uint64_t(0xF) << (4 * q);
            put64(r);
            w.scc = r;
            return;
        }
        case Op::S_AND_SAVEEXEC_B64: {
            const uint64_t e = w.exec(), r = a64() & e;
            put64(e);
            w.set_pair(126, r);
            w.scc = r;
            return;
        }
        case Op::S_CMP_EQ_U32: case Op::S_CMP_EQ_I32: w.scc = a() == b(); return;
        case Op::S_CMP_LG_U32: case Op::S_CMP_LG_I32: w.scc = a() != b(); return;
        case Op::S_CMP_GT_I32: w.scc = int32_t(a()) > int32_t(b()); return;
        case Op::S_CMP_GE_I32: w.scc = int32_t(a()) >= int32_t(b()); return;
        case Op::S_CMP_LT_I32: w.scc = int32_t(a()) < int32_t(b()); return;
        case Op::S_CMP_LE_I32: w.scc = int32_t(a()) <= int32_t(b()); return;
        case Op::S_CMP_GT_U32: w.scc = a() > b(); return;
        case Op::S_CMP_GE_U32: w.scc = a() >= b(); return;
        case Op::S_CMP_LT_U32: w.scc = a() < b(); return;
        case Op::S_CMP_LE_U32: w.scc = a() <= b(); return;
        case Op::S_SWAPPC_B64: {  // the fetch shader: its results, as the harness gives them (Env::fetched)
            if (!vertex_) { problem("s_swappc outside a vertex program"); return; }
            for (const auto& [vg, vals] : env_.fetched)
                for (uint32_t l = 0; l < 64; ++l)
                    if (w.exec() >> l & 1) w.v[vg][l] = vals[l];
            return;
        }
        default: problem(std::string("scalar ") + op_name(in.op));
        }
    }

    // ---------------------------------------------------------------- scalar memory
    uint32_t load(uint64_t addr) {
        uint32_t v = 0;
        if (!env_.mem.read(addr, v)) {
            if (!unmapped_++) first_unmapped_ = addr;
        }
        return v;
    }
    void smrd(const Inst& in) {
        const uint32_t n = in.op == Op::S_LOAD_DWORD || in.op == Op::S_BUFFER_LOAD_DWORD ? 1
                         : in.op == Op::S_LOAD_DWORDX2 || in.op == Op::S_BUFFER_LOAD_DWORDX2 ? 2
                         : in.op == Op::S_LOAD_DWORDX4 || in.op == Op::S_BUFFER_LOAD_DWORDX4 ? 4
                         : in.op == Op::S_LOAD_DWORDX8 || in.op == Op::S_BUFFER_LOAD_DWORDX8 ? 8 : 16;
        const uint64_t off = in.smrd_imm ? uint64_t(in.smrd_offset) * 4 : (in.smrd_offset == 255 ? in.literal : w.s[in.smrd_offset]);
        uint64_t base;
        if (in.opnum < 8) base = w.pair(in.sbase) & 0xFFFFFFFFFFFFull;
        else {
            base = (uint64_t(w.s[in.sbase]) | uint64_t(w.s[in.sbase + 1] & 0xFFFF) << 32);  // V# base
            const uint32_t stride = (w.s[in.sbase + 1] >> 16) & 0x3FFF;  // (num_records counts elements when there is a stride)
            if (off >= (stride ? uint64_t(w.s[in.sbase + 2]) * stride : w.s[in.sbase + 2])) {  // past the V#'s size: the hardware returns 0 (the harness cannot compare that)
                problem("constant read outside its buffer");
                for (uint32_t i = 0; i < n; ++i)
                    if (in.dst.code + i < 104) w.s[in.dst.code + i] = 0;
                return;
            }
        }
        const uint64_t at = (base + off) & ~uint64_t(3);  // scalar loads ignore the address's low two bits
        for (uint32_t i = 0; i < n; ++i)
            if (in.dst.code + i < 104) w.s[in.dst.code + i] = load(at + 4 * i);
    }

    // ---------------------------------------------------------------- vector ALU
    void write_v(uint32_t vgpr, uint32_t l, uint32_t x) { w.v[vgpr][l] = x; }
    // A denormal flushed, as FLOAT_MODE says (or kept: Env::keep_denormals).
    uint32_t cur_lane_ = 0;
    float denorm(float f) {
        if (env_.keep_denormals || std::fpclassify(f) != FP_SUBNORMAL) return f;
        return std::copysign(0.0f, f);
    }
    float out_mod(const Inst& in, float f) {
        f = denorm(f);
        if (in.enc != Enc::VOP3) return f;
        if (in.omod == 1) f *= 2.0f;
        else if (in.omod == 2) f *= 4.0f;
        else if (in.omod == 3) f *= 0.5f;
        if (in.clamp) f = std::isnan(f) ? 0.0f : std::clamp(f, 0.0f, 1.0f);
        return denorm(f);
    }
    static float legacy_mul(float a, float b) { return (a == 0.0f || b == 0.0f) ? 0.0f : a * b; }
    static float ieee_min(float a, float b) { return std::isnan(a) ? b : std::isnan(b) ? a : (a < b ? a : b); }
    static float ieee_max(float a, float b) { return std::isnan(a) ? b : std::isnan(b) ? a : (a > b ? a : b); }
    static bool cmp_f(Op op, float a, float b) {
        switch (op) {
        case Op::V_CMP_F_F32: return false;
        case Op::V_CMP_LT_F32: return a < b;
        case Op::V_CMP_EQ_F32: return a == b;
        case Op::V_CMP_LE_F32: return a <= b;
        case Op::V_CMP_GT_F32: return a > b;
        case Op::V_CMP_LG_F32: return a < b || a > b;
        case Op::V_CMP_GE_F32: return a >= b;
        case Op::V_CMP_O_F32: return !std::isnan(a) && !std::isnan(b);
        case Op::V_CMP_U_F32: return std::isnan(a) || std::isnan(b);
        case Op::V_CMP_NGE_F32: return !(a >= b);
        case Op::V_CMP_NLG_F32: return !(a < b || a > b);
        case Op::V_CMP_NGT_F32: return !(a > b);
        case Op::V_CMP_NLE_F32: return !(a <= b);
        case Op::V_CMP_NEQ_F32: return !(a == b);
        case Op::V_CMP_NLT_F32: return !(a < b);
        case Op::V_CMP_TRU_F32: return true;
        default: return false;
        }
    }
    static bool cmp_i(Op op, uint32_t a, uint32_t b) {
        const int32_t sa = int32_t(a), sb = int32_t(b);
        switch (op) {
        case Op::V_CMP_LT_I32: return sa < sb;
        case Op::V_CMP_EQ_I32: case Op::V_CMPX_EQ_I32: case Op::V_CMP_EQ_U32: return a == b;
        case Op::V_CMP_LE_I32: return sa <= sb;
        case Op::V_CMP_GT_I32: return sa > sb;
        case Op::V_CMP_NE_I32: case Op::V_CMP_NE_U32: return a != b;
        case Op::V_CMP_GE_I32: return sa >= sb;
        case Op::V_CMP_LT_U32: case Op::V_CMPX_LT_U32: return a < b;
        case Op::V_CMP_LE_U32: return a <= b;
        case Op::V_CMP_GT_U32: return a > b;
        case Op::V_CMP_GE_U32: return a >= b;
        default: return false;
        }
    }
    static bool cmp_class(float x, uint32_t mask) {
        const uint32_t u = u32(x);
        const bool neg = u >> 31;
        uint32_t cls;
        if (std::isnan(x)) cls = (u & 0x400000) ? 1 : 0;  // quiet / signaling
        else if (std::isinf(x)) cls = neg ? 2 : 9;
        else if (x == 0.0f) cls = neg ? 5 : 6;
        else if (std::fpclassify(x) == FP_SUBNORMAL) cls = neg ? 4 : 7;
        else cls = neg ? 3 : 8;
        return mask >> cls & 1;
    }
    void vop(const Inst& in) {
        const uint64_t exec = w.exec();
        const bool is_cmp = in.enc == Enc::VOPC || (in.enc == Enc::VOP3 && in.opnum < 0x100);
        if (is_cmp) {
            uint64_t r = 0;
            const bool f = in.op >= Op::V_CMP_F_F32 && in.op <= Op::V_CMP_TRU_F32;
            for (uint32_t l = 0; l < 64; ++l) {
                if (!(exec >> l & 1)) continue;
                bool c;
                if (in.op == Op::V_CMP_CLASS_F32) c = cmp_class(lane_f(in.src[0], in, l), lane_u(in.src[1], in, l));
                else if (f) c = cmp_f(in.op, lane_f(in.src[0], in, l), lane_f(in.src[1], in, l));
                else c = cmp_i(in.op, lane_u(in.src[0], in, l), lane_u(in.src[1], in, l));
                if (c) r |= uint64_t(1) << l;
            }
            if (in.op == Op::Unknown) problem("compare opcode " + std::to_string(in.opnum));
            const uint32_t d = in.enc == Enc::VOP3 ? in.dst.code : 106;
            if (d < 127) w.set_pair(d, r);
            if (in.op == Op::V_CMPX_EQ_I32 || in.op == Op::V_CMPX_LT_U32) w.set_pair(126, r);
            return;
        }
        const uint32_t dv = in.dst.code >= 256 ? in.dst.code - 256u : 0;
        switch (in.op) {
        case Op::V_READFIRSTLANE_B32: {
            const uint32_t l = exec ? uint32_t(std::countr_zero(exec)) : 0;
            if (in.dst.code - 256u < 104) w.s[in.dst.code - 256] = lane_u(in.src[0], in, l);
            return;
        }
        case Op::V_READLANE_B32: {
            const uint32_t l = scalar(in.src[1], in) & 63;
            if (in.dst.code < 104) w.s[in.dst.code] = lane_u(in.src[0], in, l);
            return;
        }
        case Op::V_WRITELANE_B32: {
            const uint32_t l = scalar(in.src[1], in) & 63;
            w.v[dv][l] = scalar(in.src[0], in);
            return;
        }
        case Op::V_ADD_I32: case Op::V_SUB_I32: {
            uint64_t carry = 0;
            for (uint32_t l = 0; l < 64; ++l) {
                if (!(exec >> l & 1)) continue;
                const uint64_t a = lane_u(in.src[0], in, l), b = lane_u(in.src[1], in, l);
                const uint64_t r = in.op == Op::V_ADD_I32 ? a + b : a - b;
                if (in.op == Op::V_ADD_I32 ? (r >> 32) != 0 : b > a) carry |= uint64_t(1) << l;
                w.v[dv][l] = uint32_t(r);
            }
            const uint32_t sd = in.enc == Enc::VOP3 ? in.sdst.code : 106;
            if (sd < 127) w.set_pair(sd, carry);
            return;
        }
        case Op::V_LSHL_B64: {
            for (uint32_t l = 0; l < 64; ++l) {
                if (!(exec >> l & 1)) continue;
                Operand h = in.src[0];
                h.code = uint16_t(h.code + 1);
                const uint64_t x = uint64_t(lane_u(in.src[0], in, l)) | uint64_t(lane_u(h, in, l)) << 32;
                const uint64_t r = x << (lane_u(in.src[1], in, l) & 63);
                w.v[dv][l] = uint32_t(r), w.v[dv + 1][l] = uint32_t(r >> 32);
            }
            return;
        }
        default: break;
        }
        for (uint32_t l = 0; l < 64; ++l) {
            if (!(exec >> l & 1)) continue;
            auto f = [&](int i) { return lane_f(in.src[i], in, l); };
            auto u = [&](int i) { return lane_u(in.src[i], in, l); };
            auto wf = [&](float x) { w.v[dv][l] = u32(out_mod(in, x)); };
            auto wu = [&](uint32_t x) { w.v[dv][l] = x; };
            // a transcendental result moved by what the Vulkan spec lets a driver differ (Env::ulp_nudge: the
            // direction): exp2 / log2 3 ulp, inversesqrt 2 ulp, sqrt and 1/x 3 ulp, sin / cos 2^-11 absolute
            auto tf = [&](float x, int ulps, float absolute = 0.0f) {
                if (absolute != 0.0f) x += float(env_.ulp_nudge) * absolute;
                for (int n = env_.ulp_nudge * ulps; n > 0; --n) x = std::nextafter(x, INFINITY);
                for (int n = env_.ulp_nudge * ulps; n < 0; ++n) x = std::nextafter(x, -INFINITY);
                wf(x);
            };
            const float D = f32(w.v[dv][l]);
            auto i24 = [](uint32_t x) { return int32_t(x << 8) >> 8; };
            switch (in.op) {
            case Op::V_MOV_B32: wu(u(0)); break;
            case Op::V_CNDMASK_B32: {
                const uint64_t m = in.enc == Enc::VOP3 ? scalar64(in.src[2], in) : w.vcc();
                wu((m >> l & 1) ? u(1) : u(0));
                break;
            }
            case Op::V_ADD_F32: wf(f(0) + f(1)); break;
            case Op::V_SUB_F32: wf(f(0) - f(1)); break;
            case Op::V_SUBREV_F32: wf(f(1) - f(0)); break;
            case Op::V_MUL_F32: wf(f(0) * f(1)); break;
            case Op::V_MUL_LEGACY_F32: wf(legacy_mul(f(0), f(1))); break;
            case Op::V_MAC_F32: wf(f(0) * f(1) + D); break;
            case Op::V_MAC_LEGACY_F32: wf(legacy_mul(f(0), f(1)) + D); break;
            case Op::V_MADMK_F32: wf(f(0) * f32(in.literal) + f(1)); break;
            case Op::V_MADAK_F32: wf(f(0) * f(1) + f32(in.literal)); break;
            case Op::V_MAD_F32: wf(f(0) * f(1) + f(2)); break;
            case Op::V_MAD_LEGACY_F32: wf(legacy_mul(f(0), f(1)) + f(2)); break;
            case Op::V_FMA_F32: wf(std::fma(f(0), f(1), f(2))); break;
            case Op::V_MIN_F32: wf(ieee_min(f(0), f(1))); break;
            case Op::V_MAX_F32: wf(ieee_max(f(0), f(1))); break;
            case Op::V_MIN_LEGACY_F32: wf(f(0) < f(1) ? f(0) : f(1)); break;
            case Op::V_MAX_LEGACY_F32: wf(f(0) >= f(1) ? f(0) : f(1)); break;
            case Op::V_MIN3_F32: wf(ieee_min(ieee_min(f(0), f(1)), f(2))); break;
            case Op::V_MAX3_F32: wf(ieee_max(ieee_max(f(0), f(1)), f(2))); break;
            case Op::V_MED3_F32: {
                const float a = f(0), b = f(1), c = f(2);
                wf(ieee_max(ieee_min(a, b), ieee_min(ieee_max(a, b), c)));
                break;
            }
            case Op::V_MIN_I32: wu(uint32_t(std::min(int32_t(u(0)), int32_t(u(1))))); break;
            case Op::V_MAX_I32: wu(uint32_t(std::max(int32_t(u(0)), int32_t(u(1))))); break;
            case Op::V_MUL_I32_I24: wu(uint32_t(i24(u(0)) * i24(u(1)))); break;
            case Op::V_MAD_I32_I24: wu(uint32_t(i24(u(0)) * i24(u(1)) + int32_t(u(2)))); break;
            case Op::V_MAD_U32_U24: wu((u(0) & 0xFFFFFF) * (u(1) & 0xFFFFFF) + u(2)); break;
            case Op::V_MUL_LO_U32: case Op::V_MUL_LO_I32: wu(u(0) * u(1)); break;
            case Op::V_MUL_HI_U32: wu(uint32_t((uint64_t(u(0)) * u(1)) >> 32)); break;
            case Op::V_LSHLREV_B32: wu(u(1) << (u(0) & 31)); break;
            case Op::V_LSHRREV_B32: wu(u(1) >> (u(0) & 31)); break;
            case Op::V_AND_B32: wu(u(0) & u(1)); break;
            case Op::V_OR_B32: wu(u(0) | u(1)); break;
            case Op::V_XOR_B32: wu(u(0) ^ u(1)); break;
            case Op::V_NOT_B32: wu(~u(0)); break;
            case Op::V_BFE_U32: {
                const uint32_t off = u(1) & 31, wd = u(2) & 31;
                wu(wd ? (u(0) >> off) & ((wd == 32 ? 0 : (1u << wd)) - 1u) : 0);
                break;
            }
            case Op::V_FRACT_F32: { const float x = f(0); wf(std::min(x - std::floor(x), f32(0x3F7FFFFF))); break; }
            case Op::V_TRUNC_F32: wf(std::trunc(f(0))); break;
            case Op::V_CEIL_F32: wf(std::ceil(f(0))); break;
            case Op::V_RNDNE_F32: wf(std::nearbyint(f(0))); break;
            case Op::V_FLOOR_F32: wf(std::floor(f(0))); break;
            case Op::V_EXP_F32: tf(std::exp2(f(0)), 3); break;
            case Op::V_LOG_F32: tf(std::log2(f(0)), 3); break;
            case Op::V_RCP_F32: tf(1.0f / f(0), 3); break;
            case Op::V_RSQ_F32: tf(1.0f / std::sqrt(f(0)), 2); break;
            case Op::V_RSQ_CLAMP_F32: {
                const float r = 1.0f / std::sqrt(f(0));
                tf(std::isinf(r) ? std::copysign(3.40282347e38f, r) : r, 2);
                break;
            }
            case Op::V_SQRT_F32: tf(std::sqrt(f(0)), 3); break;
            case Op::V_SIN_F32: tf(std::sin(f(0) * 6.28318530718f), 0, 1.0f / 2048.0f); break;
            case Op::V_COS_F32: tf(std::cos(f(0) * 6.28318530718f), 0, 1.0f / 2048.0f); break;
            case Op::V_CVT_F32_I32: wf(float(int32_t(u(0)))); break;
            case Op::V_CVT_F32_U32: wf(float(u(0))); break;
            case Op::V_CVT_I32_F32: {
                const float x = f(0);
                wu(std::isnan(x) ? 0 : x >= 2147483647.0f ? 0x7FFFFFFFu : x <= -2147483648.0f ? 0x80000000u : uint32_t(int32_t(x)));
                break;
            }
            case Op::V_CVT_U32_F32: {
                const float x = f(0);
                wu(!(x > 0.0f) ? 0 : x >= 4294967295.0f ? 0xFFFFFFFFu : uint32_t(x));
                break;
            }
            case Op::V_CVT_PKRTZ_F16_F32: wu(uint32_t(half_rtz(f(0))) | uint32_t(half_rtz(f(1))) << 16); break;
            case Op::V_CVT_PKNORM_U16_F32: {
                auto n = [](float x) { return uint32_t(std::nearbyint(std::clamp(std::isnan(x) ? 0.0f : x, 0.0f, 1.0f) * 65535.0f)); };
                wu(n(f(0)) | n(f(1)) << 16);
                break;
            }
            case Op::V_CUBEID_F32: case Op::V_CUBESC_F32: case Op::V_CUBETC_F32: case Op::V_CUBEMA_F32: {
                const float x = f(0), y = f(1), z = f(2);
                const float ax = std::fabs(x), ay = std::fabs(y), az = std::fabs(z);
                float id, sc, tc, ma;
                if (az >= ax && az >= ay) id = z < 0 ? 5 : 4, sc = z < 0 ? -x : x, tc = -y, ma = 2 * z;
                else if (ay >= ax) id = y < 0 ? 3 : 2, sc = x, tc = y < 0 ? -z : z, ma = 2 * y;
                else id = x < 0 ? 1 : 0, sc = x < 0 ? z : -z, tc = -y, ma = 2 * x;
                wf(in.op == Op::V_CUBEID_F32 ? id : in.op == Op::V_CUBESC_F32 ? sc : in.op == Op::V_CUBETC_F32 ? tc : std::fabs(ma));
                break;
            }
            default: problem(std::string("vector ") + op_name(in.op)); return;
            }
        }
    }

    // ---------------------------------------------------------------- interpolation, LDS, export
    void interp(const Inst& in) {
        const uint64_t exec = w.exec();
        const uint32_t dv = in.dst.code - 256u;
        for (uint32_t l = 0; l < 64; ++l) {
            if (!(exec >> l & 1)) continue;
            if (in.op == Op::V_INTERP_P1_F32) w.v[dv][l] = 0;  // (the interpolated value comes with p2)
            else if (in.op == Op::V_INTERP_P2_F32) w.v[dv][l] = u32(env_.attribute(l, in.attr, in.chan));
            else w.v[dv][l] = (in.src[0].code - 256u) == 2 ? u32(env_.flat(l, in.attr, in.chan)) : 0;  // P0; P10/P20 are 0 for flat data
        }
    }
    void ds(const Inst& in) {
        if (in.op != Op::DS_SWIZZLE_B32) { problem(std::string("LDS ") + op_name(in.op)); return; }
        const uint32_t off = uint32_t(in.ds_offset1) << 8 | in.ds_offset0;
        if (!(off & 0x8000)) { problem("ds_swizzle bit mode"); return; }
        const uint64_t exec = w.exec();
        const uint32_t src = in.src[0].code - 256u, dv = in.dst.code - 256u;
        uint32_t r[64];
        for (uint32_t l = 0; l < 64; ++l) r[l] = w.v[src][(l & ~3u) | ((off >> (2 * (l & 3))) & 3)];
        for (uint32_t l = 0; l < 64; ++l)
            if (exec >> l & 1) w.v[dv][l] = r[l];
    }
    void exp(const Inst& in) {
        const uint64_t exec = w.exec();
        const uint32_t t = in.exp_target;
        for (uint32_t l = 0; l < 64; ++l) {
            if (!(exec >> l & 1)) continue;
            float c[4] = {};
            if (in.exp_compr) {
                const uint32_t a = w.v[in.exp_src[0]][l], b = w.v[in.exp_src[1]][l];
                const uint32_t packing = !vertex_ && t < 8 ? env_.col_format >> (t * 4) & 15 : 4u;
                const uint16_t v[4] = {uint16_t(a), uint16_t(a >> 16), uint16_t(b), uint16_t(b >> 16)};
                for (int k = 0; k < 4; ++k)
                    c[k] = packing == 5 ? float(v[k]) / 65535.0f : packing == 6 ? std::max(float(int16_t(v[k])) / 32767.0f, -1.0f) : half_to_float(v[k]);
            } else {
                for (int k = 0; k < 4; ++k) c[k] = (in.exp_en >> k & 1) ? f32(w.v[in.exp_src[k]][l]) : 0.0f;
            }
            if (vertex_) {
                if (t == 12) std::memcpy(out_.pos[l], c, sizeof c);
                else if (t >= 32 && t < 64) std::memcpy(out_.param[t - 32][l], c, sizeof c);
                continue;
            }
            if (t < 8) std::memcpy(out_.mrt[t][l], c, sizeof c);
            else if (t == 8) out_.depth[l] = c[0];
        }
        if (vertex_) {
            if (t == 12) out_.pos_written = true;
            else if (t >= 32 && t < 64) out_.params_written |= 1u << (t - 32);
            if (in.exp_done) out_.alive = exec, done_ = true, out_.vgprs_at_done.assign(&w.v[0][0], &w.v[0][0] + 256 * 64);
            return;
        }
        if (t < 8) out_.mrt_written |= uint8_t(1u << t), out_.mrt_compressed[t] = in.exp_compr;
        if (in.exp_done) {
            out_.alive = exec, done_ = true;
            out_.vgprs_at_done.assign(&w.v[0][0], &w.v[0][0] + 256 * 64);
        }
    }

    // ---------------------------------------------------------------- images and buffers
    // A T# (Sea Islands): base address (256-byte units) in dword 0 and dword 1 [7:0], width-1 in dword 2
    // [13:0], height-1 in dword 2 [27:14].
    const Texture* texture(uint32_t r) {
        const uint64_t base = uint64_t(w.s[r]) | uint64_t(w.s[r + 1] & 0xFF) << 32;
        if (base == 0 || base > env_.textures.size()) { problem("T# that is no texture"); return nullptr; }
        return &env_.textures[size_t(base - 1)];
    }
    static void texel(const Texture& t, int32_t x, int32_t y, float out[4]) {
        x = ((x % int32_t(t.w)) + int32_t(t.w)) % int32_t(t.w), y = ((y % int32_t(t.h)) + int32_t(t.h)) % int32_t(t.h);
        std::memcpy(out, &t.rgba[(size_t(y) * t.w + size_t(x)) * 4], 16);
    }
    static void nearest(const Texture& t, float u, float v, float out[4]) {
        texel(t, int32_t(std::floor(u * float(t.w))), int32_t(std::floor(v * float(t.h))), out);
    }
    void mimg(const Inst& in) {
        const Texture* t = texture(in.srsrc);
        if (!t) return;
        const uint64_t exec = w.exec();
        if (in.op == Op::IMAGE_GET_LOD) {
            // the level of detail from the quad's derivatives (every lane of the quad, active or not, as the
            // hardware takes them), by the Vulkan spec's isotropic formula; the harness's sampler has one
            // level and a maximum LOD of 0, so the clamped LOD (x) is 0 and the unclamped one (y) is lambda
            float lod[64];
            for (uint32_t l = 0; l < 64; ++l) {
                const uint32_t q = l & ~3u, a = in.vaddr;
                const float u0 = f32(w.v[a][q]), v0 = f32(w.v[a + 1][q]);
                const float dudx = (f32(w.v[a][q + 1]) - u0) * float(t->w), dvdx = (f32(w.v[a + 1][q + 1]) - v0) * float(t->h);
                const float dudy = (f32(w.v[a][q + 2]) - u0) * float(t->w), dvdy = (f32(w.v[a + 1][q + 2]) - v0) * float(t->h);
                const float rho = std::max(std::sqrt(dudx * dudx + dvdx * dvdx), std::sqrt(dudy * dudy + dvdy * dvdy));
                lod[l] = std::log2(rho);
            }
            for (uint32_t l = 0; l < 64; ++l) {
                if (!(exec >> l & 1)) continue;
                const float r[4] = {0.0f, lod[l], 0.0f, lod[l]};
                uint32_t o = in.vdata;
                for (uint32_t k = 0; k < 4; ++k)
                    if (in.dmask >> k & 1) w.v[o++][l] = u32(r[k]);
            }
            return;
        }
        for (uint32_t l = 0; l < 64; ++l) {
            if (!(exec >> l & 1)) continue;
            uint32_t a = in.vaddr;
            auto af = [&] { return f32(w.v[a++][l]); };
            auto au = [&] { return w.v[a++][l]; };
            float c[4] = {};
            int32_t ox = 0, oy = 0;
            if (in.op == Op::IMAGE_SAMPLE_LZ_O || in.op == Op::IMAGE_GATHER4_LZ_O) {
                const uint32_t o = au();
                ox = int32_t(o << 26) >> 26, oy = int32_t((o >> 8) << 26) >> 26;
            }
            if (in.op == Op::IMAGE_SAMPLE_B) a++;                                 // bias (one mip level)
            float dref = 0;
            if (in.op == Op::IMAGE_SAMPLE_C || in.op == Op::IMAGE_SAMPLE_C_LZ) dref = af();
            if (in.op == Op::IMAGE_SAMPLE_D) a += 4;                              // derivatives (2D)
            bool is_int = false;
            switch (in.op) {
            case Op::IMAGE_GET_RESINFO: {
                const uint32_t r[4] = {t->w, t->h, 1, 1};
                uint32_t o = in.vdata;
                for (uint32_t k = 0; k < 4; ++k)
                    if (in.dmask >> k & 1) w.v[o++][l] = r[k];
                continue;
            }
            case Op::IMAGE_LOAD: case Op::IMAGE_LOAD_MIP: {
                const int32_t x = int32_t(au()), y = int32_t(au());
                if (x >= 0 && y >= 0 && uint32_t(x) < t->w && uint32_t(y) < t->h) texel(*t, x, y, c);
                break;
            }
            case Op::IMAGE_GATHER4_LZ: case Op::IMAGE_GATHER4_LZ_O: {
                const float u = af(), v = af();
                const int32_t x0 = int32_t(std::floor(u * float(t->w) - 0.5f)) + ox, y0 = int32_t(std::floor(v * float(t->h) - 0.5f)) + oy;
                uint32_t comp = 0;
                while (comp < 3 && !(in.dmask >> comp & 1)) ++comp;
                const int32_t q[4][2] = {{x0, y0 + 1}, {x0 + 1, y0 + 1}, {x0 + 1, y0}, {x0, y0}};
                for (int k = 0; k < 4; ++k) {
                    float tx[4];
                    texel(*t, q[k][0], q[k][1], tx);
                    c[k] = tx[comp];
                }
                uint32_t o = in.vdata;
                for (uint32_t k = 0; k < 4; ++k) w.v[o++][l] = u32(c[k]);
                continue;
            }
            default: {
                const float u = af(), v = af();
                if (in.op == Op::IMAGE_SAMPLE_LZ_O)
                    texel(*t, int32_t(std::floor(u * float(t->w))) + ox, int32_t(std::floor(v * float(t->h))) + oy, c);
                else nearest(*t, u, v, c);
                if (in.op == Op::IMAGE_SAMPLE_C || in.op == Op::IMAGE_SAMPLE_C_LZ) {
                    const float r = dref <= c[0] ? 1.0f : 0.0f;  // the harness's S#: compare LESS_EQUAL
                    c[0] = c[1] = c[2] = c[3] = r;
                }
            }
            }
            uint32_t o = in.vdata;
            for (uint32_t k = 0; k < 4; ++k)
                if (in.dmask >> k & 1) w.v[o++][l] = is_int ? uint32_t(c[k]) : u32(c[k]);
        }
    }
    void buffer(const Inst& in) {
        // a V#: base address dword 0 and dword 1 [15:0], stride dword 1 [29:16]
        const uint64_t base = uint64_t(w.s[in.srsrc]) | uint64_t(w.s[in.srsrc + 1] & 0xFFFF) << 32;
        const uint32_t stride = (w.s[in.srsrc + 1] >> 16) & 0x3FFF;
        uint32_t n = 0;
        if (in.op == Op::BUFFER_LOAD_DWORD) n = 1;
        else if (in.enc == Enc::MTBUF) {
            static const uint8_t dwords[16] = {0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 2, 0, 3, 4, 0};
            n = std::min<uint32_t>(dwords[in.dfmt], in.opnum + 1u);
            if (!dwords[in.dfmt]) problem("typed buffer load format " + std::to_string(in.dfmt));
        } else { problem(std::string("buffer ") + op_name(in.op)); return; }
        const uint64_t exec = w.exec();
        for (uint32_t l = 0; l < 64; ++l) {
            if (!(exec >> l & 1)) continue;
            uint32_t va = in.vaddr;
            uint64_t addr = base + in.mem_offset + scalar(in.soffset, in);
            if (in.idxen) addr += uint64_t(w.v[va++][l]) * stride;
            if (in.offen) addr += w.v[va++][l];
            const uint64_t range = stride ? uint64_t(w.s[in.srsrc + 2]) * stride : w.s[in.srsrc + 2];
            for (uint32_t i = 0; i < n; ++i) {
                // past the V#'s range the hardware returns 0; a Vulkan buffer read there is only bounded
                // (robustBufferAccess), so the lane's results are not compared
                if (addr + 4 * i - base >= range) { w.v[in.vdata + i][l] = 0, out_.oob_lanes |= 1ull << l; continue; }
                w.v[in.vdata + i][l] = load(addr + 4 * i);
            }
        }
    }

    // ---------------------------------------------------------------- the program
    void run(const Program& p) {
        std::map<uint32_t, size_t> at;
        for (size_t k = 0; k < p.insts.size(); ++k) at[p.insts[k].pc] = k;
        size_t k = 0;
        while (k < p.insts.size()) {
            if (++out_.steps > 200000) { problem("does not end"); return; }
            const Inst& in = p.insts[k];
            size_t next = k + 1;
            auto jump = [&] {
                auto it = at.find(uint32_t(int64_t(in.pc) + 4 + int64_t(in.simm16) * 4));
                next = it == at.end() ? p.insts.size() : it->second;
            };
            switch (in.enc) {
            case Enc::SOPP:
                switch (in.op) {
                case Op::S_ENDPGM: return;
                case Op::S_BRANCH: jump(); break;
                case Op::S_CBRANCH_SCC0: if (!w.scc) jump(); break;
                case Op::S_CBRANCH_SCC1: if (w.scc) jump(); break;
                case Op::S_CBRANCH_VCCZ: if (w.vcc() == 0) jump(); break;
                case Op::S_CBRANCH_VCCNZ: if (w.vcc() != 0) jump(); break;
                case Op::S_CBRANCH_EXECZ: if (w.exec() == 0) jump(); break;
                case Op::S_CBRANCH_EXECNZ: if (w.exec() != 0) jump(); break;
                default: break;  // s_waitcnt, s_nop, s_barrier, s_sendmsg
                }
                break;
            case Enc::SOP1: case Enc::SOP2: case Enc::SOPC: case Enc::SOPK: sop(in); break;
            case Enc::SMRD: smrd(in); break;
            case Enc::VOP1: case Enc::VOP2: case Enc::VOPC: case Enc::VOP3: vop(in); break;
            case Enc::VINTRP: interp(in); break;
            case Enc::DS: ds(in); break;
            case Enc::EXP: exp(in); break;
            case Enc::MIMG: mimg(in); break;
            case Enc::MUBUF: case Enc::MTBUF: buffer(in); break;
            }
            k = next;
        }
    }
    bool done_ = false, vertex_ = false;
    uint64_t unmapped_ = 0, first_unmapped_ = 0;

private:
    const Env& env_;
    Output& out_;
};

}  // namespace

Output run_pixel(const Program& p, const Env& env, uint32_t ps_input_addr, uint64_t live) {
    Output out;
    Interp it(env, out);
    for (uint32_t i = 0; i < 16; ++i) it.w.s[i] = env.user_sgpr[i];
    // the hardware starts a pixel wave with EXEC = the covered lanes; input VGPRs in SPI_PS_INPUT_ADDR order
    it.w.set_pair(126, live);
    static const uint8_t counts[16] = {2, 2, 2, 3, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    uint32_t v = 0;
    for (uint32_t bit = 0; bit < 16; ++bit) {
        if (!(ps_input_addr >> bit & 1)) continue;
        for (uint32_t l = 0; l < 64; ++l) {
            if (bit >= 8 && bit <= 11) it.w.v[v][l] = u32(env.frag_coord[l][bit - 8]);
            else if (bit == 12) it.w.v[v][l] = env.front_facing ? 1 : 0;
            else for (uint32_t c = 0; c < counts[bit]; ++c) it.w.v[v + c][l] = u32(0.25f);  // barycentrics (interpolation is the harness's)
        }
        v += counts[bit];
    }
    it.run(p);
    if (!it.done_) out.alive = 0;
    if (it.unmapped_) {
        char b[96];
        std::snprintf(b, sizeof b, "reads unmapped memory (first at %#llx)", (unsigned long long)it.first_unmapped_);
        out.problems.push_back(std::getenv("D1_CHECK_VERBOSE") ? b : "reads unmapped memory");
    }
    return out;
}

Output run_vertex(const Program& p, const Env& env) {
    Output out;
    Interp it(env, out);
    it.vertex_ = true;
    for (uint32_t i = 0; i < 16; ++i) it.w.s[i] = env.user_sgpr[i];
    it.w.set_pair(126, ~0ull);
    for (uint32_t l = 0; l < 64; ++l) it.w.v[0][l] = l, it.w.v[3][l] = 0;  // vertex index, instance index
    it.run(p);
    if (!it.done_) out.alive = 0;
    if (it.unmapped_) out.problems.push_back("reads unmapped memory");
    return out;
}

}  // namespace d1::gcn::interp
