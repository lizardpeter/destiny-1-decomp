// Offline 01.33 triangle shader lowering. One patch is independent of
// every other patch. Specialize the addresses at patch ID zero and
// expose the two inter-stage arrays as control points and patch constants.
#include "../gcn.h"
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <set>

namespace {
using namespace d1::gcn;
using std::string;
using std::to_string;
void require(bool valid, const string& message) {
    if (!valid)
        throw std::runtime_error(message);
}
string reg(unsigned r) {
    return "r[" + to_string(r) + "]";
}
string v(unsigned n) {
    return reg(n + 256);
}
string bits(unsigned n) {
    return to_string(n) + "u";
}
struct Layout {
    unsigned input, output, vectors;
    unsigned point() const { return output ? output : input; }
    unsigned base() const { return 3 * (input + output); }
};
struct Emitter {
    Layout layout;
    bool hull;
    std::ostringstream out;
    std::array<int, 128> slot{}, texture{}, sampler{};
    std::array<int, 128> extended_cb{}, extended_image{}, extended_sampler{};
    std::array<int, 32> semantic{};
    std::array<uint16_t, 3> masks{};
    unsigned stores = 0, branches = 0;
    bool position = false;
    Emitter(Layout l, bool h, const std::vector<uint8_t>& header) : layout(l), hull(h) {
        slot.fill(-1);
        texture.fill(-1);
        sampler.fill(-1);
        semantic.fill(-1);
        const unsigned start = hull ? 64 : 60;
        require(header.size() >= start, "short patch header");
        const unsigned end = start + 4 * header[hull ? 3 : 23];
        require(end <= header.size(), "short patch resources");
        for (unsigned i = start; i < end; i += 4) {
            unsigned type = header[i], index = header[i + 1], base = header[i + 2];
            require(base < slot.size(), "bad patch descriptor register");
            if (type == 2)
                slot[base] = index;
            if (type == 0)
                texture[base] = index;
            if (type == 1)
                sampler[base] = index;
        }
        extended_cb = slot;
        extended_image = texture;
        extended_sampler = sampler;
        if (!hull) {
            require(header[56] == 0 && end + 2u * header[57] <= header.size(), "bad domain semantics");
            for (unsigned i = end; i < end + 2u * header[57]; i += 2) {
                require(header[i] >= 15 && header[i] < 23, "unknown domain semantic");
                semantic[header[i + 1] & 31] = header[i] - 15;
            }
        }
    }
    void emit(const Inst& i) {
        auto u = [&](int k) {
            const auto& a = i.src[k];
            if (a.is_literal())
                return bits(i.literal);
            if (a.is_inline_const())
                return bits(inline_constant(a.code));
            require(a.code < 128 || a.is_vgpr(), "unexpected patch operand");
            return reg(a.code);
        };
        auto f = [&](int k) {
            string x = "asfloat(" + u(k) + ")";
            if (i.src[k].abs)
                x = "abs(" + x + ")";
            return i.src[k].neg ? "(-" + x + ")" : x;
        };
        auto dst = reg(i.dst.code);
        auto write = [&](const string& x) { out << dst << "=" << x << ";\n"; };
        auto fp = [&](string x) {
            if (i.omod)
                x = "(" + x + ")*" + (i.omod == 1 ? "2.0" : i.omod == 2 ? "4.0" : "0.5");
            if (i.clamp)
                x = "saturate(" + x + ")";
            write("asuint(" + x + ")");
        };
        switch (i.op) {
        case Op::S_ENDPGM:
        case Op::S_WAITCNT:
        case Op::S_NOP:
            return;
        case Op::S_MOV_B32:
        case Op::V_MOV_B32:
            write(u(0));
            return;
        case Op::S_MOVK_I32:
            write(bits(i.simm16));
            return;
        case Op::S_LOAD_DWORDX4:
        case Op::S_LOAD_DWORDX8: {
            if (i.sbase == 0 && i.smrd_offset == 36 && hull)
                return; // factor ring
            const auto src = 16 + i.smrd_offset;
            require(i.smrd_imm && i.sbase == 2 && src < slot.size() && i.dst.code < slot.size(),
                    "bad extended descriptor");
            // Extended descriptors occupy the user data table after s15.
            slot[i.dst.code] = extended_cb[src];
            texture[i.dst.code] = extended_image[src];
            sampler[i.dst.code] = extended_sampler[src];
            return;
        }
        case Op::S_BUFFER_LOAD_DWORD:
        case Op::S_BUFFER_LOAD_DWORDX4: {
            const int index = slot.at(i.sbase);
            require(i.smrd_imm && (index == 19 || (index >= 0 && index < 16)), "unknown patch constant buffer");
            if (index != 19)
                masks[2] |= 1u << index;
            // A single patch occupies three input records, optionally three
            // output records, then a block of per-patch constants.
            const std::array<unsigned, 8> abi{
                layout.input,  layout.point(),     1, layout.output ? 3 * layout.input : 0, 16 * layout.vectors,
                layout.base(), 3 * layout.point(), 0};
            for (unsigned j = 0; j < (i.op == Op::S_BUFFER_LOAD_DWORD ? 1u : 4u); ++j) {
                unsigned word = i.smrd_offset + j;
                out << reg(i.dst.code + j) << "=";
                if (index == 19)
                    out << bits(abi.at(word));
                else
                    out << "cb" << index << "[" << word / 4 << "][" << word % 4 << "]";
                out << ";\n";
            }
            return;
        }
        case Op::V_ADD_I32:
            write(u(0) + "+" + u(1));
            return;
        case Op::V_MUL_I32_I24:
            write(u(0) + "*" + u(1));
            return; // byte offsets, all below 1024
        case Op::V_MAD_U32_U24:
            write(u(0) + "*" + u(1) + "+" + u(2));
            return;
        case Op::V_LSHLREV_B32:
            write(u(1) + "<<" + u(0));
            return;
        case Op::V_LSHRREV_B32:
            write(u(1) + ">>" + u(0));
            return;
        case Op::V_BFE_U32:
            write("(" + u(0) + ">>" + u(1) + ")&((1u<<" + u(2) + ")-1u)");
            return;
        case Op::V_ADD_F32:
            fp(f(0) + "+" + f(1));
            return;
        case Op::V_SUB_F32:
            fp(f(0) + "-" + f(1));
            return;
        case Op::V_SUBREV_F32:
            fp(f(1) + "-" + f(0));
            return;
        case Op::V_MUL_F32:
            fp(f(0) + "*" + f(1));
            return;
        case Op::V_MUL_LEGACY_F32:
            fp("legacy(" + f(0) + "," + f(1) + ")");
            return;
        case Op::V_MAC_LEGACY_F32:
            fp("legacy(" + f(0) + "," + f(1) + ")+asfloat(" + dst + ")");
            return;
        case Op::V_MAC_F32:
            fp(f(0) + "*" + f(1) + "+asfloat(" + dst + ")");
            return;
        case Op::V_MADMK_F32:
            fp(f(0) + "*asfloat(" + bits(i.literal) + ")+" + f(1));
            return;
        case Op::V_MAD_F32:
            fp(f(0) + "*" + f(1) + "+" + f(2));
            return;
        case Op::V_RCP_F32:
            fp("rcp(" + f(0) + ")");
            return;
        case Op::V_RSQ_CLAMP_F32:
            fp("min(rsqrt(" + f(0) + "),asfloat(0x7f7fffffu))");
            return;
        case Op::V_MIN_F32:
            fp("min(" + f(0) + "," + f(1) + ")");
            return;
        case Op::V_MAX_F32:
            fp("max(" + f(0) + "," + f(1) + ")");
            return;
        case Op::V_CMP_GT_F32:
            write(f(0) + ">" + f(1));
            return;
        case Op::V_CMP_GT_I32:
            write("asint(" + u(0) + ")>asint(" + u(1) + ")");
            return;
        case Op::V_CMP_EQ_F32:
            write(f(0) + "==" + f(1));
            return;
        case Op::V_CMP_NEQ_F32:
            write(f(0) + "!=" + f(1));
            return;
        case Op::V_CVT_F32_I32:
            fp("float(asint(" + u(0) + "))");
            return;
        case Op::V_CNDMASK_B32:
            write((i.enc == Enc::VOP2 ? reg(106) : u(2)) + "?" + u(1) + ":" + u(0));
            return;
        case Op::S_AND_B64:
            write(u(0) + "&" + u(1));
            return;
        case Op::S_AND_SAVEEXEC_B64:
            ++branches;
            out << "if (" << u(0) << ") {\n";
            return;
        case Op::S_CBRANCH_EXECZ:
            require(branches, "unstructured patch branch");
            return;
        case Op::S_ANDN2_B64:
            require(branches && i.dst.code == 126, "bad patch else");
            out << "} else {\n";
            return;
        case Op::S_MOV_B64:
            require(branches && i.dst.code == 126, "bad patch join");
            --branches;
            out << "}\n";
            return;
        case Op::DS_READ_B32:
        case Op::DS_READ2_B32:
        case Op::DS_WRITE_B32:
        case Op::DS_WRITE2_B32: {
            bool two = i.op == Op::DS_READ2_B32 || i.op == Op::DS_WRITE2_B32;
            bool read = i.op == Op::DS_READ2_B32 || i.op == Op::DS_READ_B32;
            require(two || !(i.ds_offset0 & 3), "unaligned patch access");
            out << "{uint a=" << u(0) << ">>2;\n";
            for (unsigned j = 0; j < (two ? 2u : 1u); ++j) {
                unsigned offset = two ? (j ? i.ds_offset1 : i.ds_offset0) : (i.ds_offset0 + 256u * i.ds_offset1) / 4;
                string mem = "m[a+" + to_string(offset) + "]";
                if (read)
                    out << reg(i.dst.code + j) << "=" << mem << ";\n";
                else
                    out << mem << "=" << u(1 + j) << ";\n";
            }
            out << "}\n";
            return;
        }
        case Op::BUFFER_STORE_DWORD:
            require(hull && i.offen && !i.idxen && !i.mem_offset, "bad tessellation factor store");
            out << "factors[" << v(i.vaddr) << ">>2]=asfloat(" << v(i.vdata) << ");\n";
            ++stores;
            return;
        case Op::IMAGE_SAMPLE_LZ:
        case Op::IMAGE_LOAD_MIP: {
            const int t = texture.at(i.srsrc);
            require(!hull && t >= 0 && t < 16, "bad domain texture");
            masks[0] |= 1u << t;
            out << "{float4 tex=images[slots[" << t / 4 << "][" << t % 4 << "]&16383u]";
            if (i.op == Op::IMAGE_LOAD_MIP) {
                out << ".Load(int3(" << v(i.vaddr) << "," << v(i.vaddr + 1) << "," << v(i.vaddr + 2) << "));\n";
            } else {
                int s = sampler.at(i.ssamp);
                require(s >= 0 && s < 16, "bad domain sampler");
                masks[1] |= 1u << s;
                out << ".SampleLevel(filters[(slots[" << s / 4 << "][" << s % 4 << "]>>16)&1023u],asfloat(uint2("
                    << v(i.vaddr) << "," << v(i.vaddr + 1) << ")),0);\n";
            }
            unsigned dest = i.vdata;
            for (unsigned c = 0; c < 4; ++c)
                if (i.dmask & (1u << c))
                    out << v(dest++) << "=asuint(tex[" << c << "]);\n";
            out << "}\n";
            return;
        }
        case Op::EXP: {
            require(!hull && !i.exp_compr && i.exp_en == 15, "bad domain export");
            if (i.exp_target == 12) {
                position = true;
                out << "o.pos";
            } else {
                int s = semantic.at(i.exp_target - 32);
                require(s >= 0, "unmapped domain export");
                out << "o.p" << s;
            }
            out << "=asfloat(uint4(" << v(i.exp_src[0]) << "," << v(i.exp_src[1]) << "," << v(i.exp_src[2]) << ","
                << v(i.exp_src[3]) << "));\n";
            return;
        }
        default:
            throw std::runtime_error("unsupported patch op " + disassemble(i));
        }
    }
};

string generate(std::array<uint16_t, 3>& masks, Layout l, bool hull, const std::vector<uint8_t>& h,
                const std::vector<uint8_t>& code) {
    Emitter e(l, hull, h);
    auto& out = e.out;
    auto word = [&](unsigned i) {
        uint32_t w;
        std::memcpy(&w, h.data() + i, 4);
        return w;
    };
    if (hull)
        require(word(24) == 0x49 && word(36) == 3 && word(40) == 3 && word(44) == l.vectors && word(48) == l.output &&
                    word(52) == (l.output ? 3u : 1u),
                "wrong hull layout");
    else
        require(word(16) == 2, "not a domain shader");
    const unsigned n = word(hull ? 0 : 20) & 0x7fffff;
    require(n && n <= code.size(), "invalid shader length");
    auto p = decode(code.data(), n);
    require(p.ended && p.problems.empty(), "bad patch instructions");
    out << "float legacy(float a,float b){return a==0 || b==0 ? 0 : a*b;}\n";
    for (unsigned i = 0; i < 16; ++i)
        out << "cbuffer B" << i << ":register(b" << i << "){uint4 cb" << i << "[4096];};\n";
    out << "cbuffer Slots:register(b0,space1){uint4 slots[8];};\n"
        << "Texture2D<float4> images[16384]:register(t0); SamplerState filters[1024]:register(s0);\n";
    auto point = [&](string name, unsigned stride) {
        out << "struct " << name << "{\n";
        for (unsigned i = 0; i < stride / 16; ++i)
            out << "float4 p" << i << ":TEXCOORD" << i << ";\n";
        out << "};\n";
    };
    point("Input", l.input);
    point("Point", l.point());
    out << "struct PatchData { float edge[3]:SV_TessFactor; float inner:SV_InsideTessFactor;\n";
    for (unsigned i = 4; i < l.vectors; ++i)
        out << "float4 c" << i << ":PATCH" << i << ";\n";
    out << "};\n";
    const unsigned stride = hull ? l.input : l.point();
    const unsigned start = hull || !l.output ? 0 : 3 * l.input / 4;
    auto init = [&] {
        out << "uint r[512]; uint m[" << l.base() / 4 + l.vectors * 4 << "];\n";
        for (unsigned j = 0; j < 3; ++j)
            for (unsigned i = 0; i < stride / 4; ++i)
                out << "m[" << start + j * stride / 4 + i << "]=asuint(points[" << j << "].p" << i / 4 << "[" << i % 4
                    << "]);\n";
    };
    auto load = [&](string name, string at) {
        out << name << "=asfloat(uint4(m[" << at << "],m[" << at << "+1],m[" << at << "+2],m[" << at << "+3]));\n";
    };
    if (hull) {
        out << "PatchData compute(InputPatch<Input,3> points){PatchData result;float factors[4];\n";
        init();
        out << "r[257]=0;\n";
    } else {
        out << "struct Vertex {\n";
        for (unsigned i = 0; i < 8; ++i)
            out << "float4 p" << i << ":TEXCOORD" << i << ";\n";
        out << "float4 pos:SV_Position;};\n[domain(\"tri\")] Vertex main(PatchData data,float3 uvw:SV_DomainLocation,const "
               "OutputPatch<Point,3> points){Vertex o=(Vertex)0;\n";
        init();
        for (unsigned i = 16; i < l.vectors * 4; ++i)
            out << "m[" << l.base() / 4 + i << "]=asuint(data.c" << i / 4 << "[" << i % 4 << "]);\n";
        out << "r[256]=asuint(uvw.x);r[257]=asuint(uvw.y);r[258]=0;\n";
    }
    unsigned barriers = 0;
    for (auto& i : p.insts) {
        if (i.op == Op::S_BARRIER) {
            ++barriers;
            continue;
        }
        e.emit(i);
    }
    masks = e.masks;
    if (!hull) {
        require(e.position && !barriers && !e.branches, "incomplete domain output");
        out << "return o;}\n";
        return out.str();
    }
    require(e.stores == 4 && barriers == unsigned(l.output != 0), "invalid patch factor path");
    // A final EXEC inversion can have an empty else before S_ENDPGM.
    for (unsigned i = 0; i < e.branches; ++i)
        out << "}\n";
    out << "result.edge[0]=factors[0];result.edge[1]=factors[1];result.edge[2]=factors[2];result.inner=factors[3];\n";
    for (unsigned i = 4; i < l.vectors; ++i)
        load("result.c" + to_string(i), to_string(l.base() / 4 + i * 4));
    out << "return result;}\n"
        << "[domain(\"tri\")][partitioning(\"fractional_odd\")][outputtopology(\"triangle_cw\")]"
           "[outputcontrolpoints(3)][patchconstantfunc(\"compute\")]\n"
           "Point main(InputPatch<Input,3> points,uint id:SV_OutputControlPointID){Point result;\n";
    if (!l.output) {
        for (unsigned i = 0; i < l.input / 16; ++i)
            out << "result.p" << i << "=points[id].p" << i << ";\n";
    } else {
        init();
        out << "r[257]=id<<8;\n";
        for (auto& i : p.insts) {
            if (i.op == Op::S_BARRIER)
                break;
            e.emit(i);
        }
        for (unsigned i = 0; i < l.output / 16; ++i)
            load("result.p" + to_string(i), to_string(3 * l.input / 4 + i * 4) + "+id*24");
    }
    out << "return result;}\n";
    return out.str();
}
void read_bytes(void* p, size_t n) {
    require(bool(std::cin.read(static_cast<char*>(p), n)), "truncated patch stream");
}
} // namespace
int main(int argc, char** argv) try {
    namespace fs = std::filesystem;
    require(argc == 2 && fs::create_directory(argv[1]), "expected new patch directory");
    std::set<string> names;
    for (;;) {
        uint32_t k[7];
        read_bytes(k, sizeof k);
        if (!k[1]) {
            require(!k[0] && !k[3] && !k[4] && !k[5] && !k[6] && k[2] == names.size() && k[2] && std::cin.peek() == EOF,
                    "bad patch footer");
            break;
        }
        require((k[1] == 9 || k[1] == 12) && k[2] <= 65536 && k[3] <= (16u << 20) && (k[4] == 80 || k[4] == 96) &&
                    (!k[5] || k[5] == 96) && (k[6] == 4 || k[6] == 11),
                "invalid patch record");
        std::vector<uint8_t> h(k[2]), b(k[3]);
        read_bytes(h.data(), h.size());
        read_bytes(b.data(), b.size());
        char name[64];
        std::snprintf(name, sizeof name, "%08x-%u-%u-%u.%s.hlsl", k[0], k[4], k[5], k[6], k[1] == 12 ? "hs" : "ds");
        require(names.insert(name).second, "duplicate patch variant");
        try {
            std::array<uint16_t, 3> masks{};
            const auto source = generate(masks, {k[4], k[5], k[6]}, k[1] == 12, h, b);
            std::ofstream file(fs::path(argv[1]) / name);
            file.exceptions(std::ios::badbit | std::ios::failbit);
            file << source;
            file.close();
            std::ofstream metadata((fs::path(argv[1]) / name).replace_extension(".meta"), std::ios::binary);
            metadata.exceptions(std::ios::failbit | std::ios::badbit);
            metadata.write(reinterpret_cast<const char*>(masks.data()), sizeof masks);
            metadata.close();
        } catch (...) {
            std::cerr << name << " ";
            throw;
        }
    }
    std::cout << names.size() << " patch variants converted\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
