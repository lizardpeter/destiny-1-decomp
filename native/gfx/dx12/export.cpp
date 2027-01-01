// Offline conversion keeps the engine's variant keys. Input is read-only.
#include "../backend/engine_shaders.h"
#include <cctype>
#include "../backend/shader_library.h"
#include "shader.h"
#include "library.h"
#include <unordered_set>
#include <filesystem>
#include <fstream>
#include <atomic>
#include <thread>
#include <algorithm>
#include <stdexcept>

namespace d1 { void log(const char*, ...) {} }
// Check the compiled interface, since DXC can renumber sparse declarations.
// This contract applies to raster exports only, not control point shaders.
static void check_linkage(const d1::dx12::Program& program) {
    program.validate(); // bounds-check the DXBC part table and payloads
    const auto& code = program.code;
    auto word = [&](size_t offset) {
        uint32_t value;
        std::memcpy(&value, code.data() + offset, sizeof value);
        return value;
    };
    auto check = [&](const char* tag) {
        for (size_t i = 0; i < word(28); ++i) {
            const size_t part = word(32 + i * 4);
            if (std::memcmp(code.data() + part, tag, 4)) continue;
            const size_t size = word(part + 4), base = part + 8;
            if (size < 8 || word(base + 4) != 8 || word(base) > (size - 8) / 32)
                throw std::runtime_error("invalid DXIL signature table");
            for (size_t j = 0; j < word(base); ++j) {
                const size_t entry = base + 8 + j * 32;
                const size_t name = word(entry + 4);
                if (name >= size) throw std::runtime_error("invalid DXIL semantic offset");
                const auto* text = reinterpret_cast<const char*>(code.data() + base + name);
                const auto* end = static_cast<const char*>(std::memchr(text, 0, size - name));
                if (!end) throw std::runtime_error("unterminated DXIL semantic");
                std::string semantic(text, end);
                for (char& c : semantic) c = char(std::toupper(static_cast<unsigned char>(c)));
                const auto index = word(entry + 8), reg = word(entry + 20);
                if ((semantic == "TEXCOORD" && (index >= d1::nb::kSemanticCount || reg != index)) ||
                    (semantic == "SV_POSITION" && reg != d1::nb::kSemanticCount))
                    throw std::runtime_error("DXIL register mismatch for " + semantic + std::to_string(index)
                        + " in program " + std::to_string(program.header.key));
            }
            return;
        }
        throw std::runtime_error("missing DXIL raster signature");
    };
    if (program.header.stage != 1) check("ISG1");
    if (program.header.stage != 0) check("OSG1");
}

// Match the engine rect-list expansion. The two endpoints of the longest
// edge span the diagonal. Interpolate each exported float4 at the fourth
// corner, then emit the same strip order as the engine shader compiler.
static std::string rectangle(uint32_t mask) {
    std::string fields, values;
    for (unsigned i = 0; i < 32; ++i) if ((mask >> i) & 1u) {
        const auto n = std::to_string(i);
        fields += "float4 p" + n + " : TEXCOORD" + n + ";\n";
        values += "D.p" + n + "=A.p" + n + "+B.p" + n + "-C.p" + n + ";\n";
    }
    return "struct V {\n" + fields + R"(float4 pos : SV_Position;};
float dist2(float4 a, float4 b) { float2 d = a.xy-b.xy; return dot(d,d); }
[maxvertexcount(4)]
void main(triangle V v[3], inout TriangleStream<V> output) {
    float x=dist2(v[0].pos,v[1].pos), y=dist2(v[1].pos,v[2].pos), z=dist2(v[2].pos,v[0].pos);
    uint c = y>=x && y>=z ? 0 : z>=x ? 1 : 2;
    V A=v[c==0 ? 1 : 0], B=v[c==2 ? 1 : 2], C=v[c], D;
    D.pos=A.pos+B.pos-C.pos;
)" + values + R"(
    output.Append(A);
    output.Append(C);
    output.Append(D);
    output.Append(B);
    output.RestartStrip();
}
)";
}

int main(int argc, char** argv) try {
    const bool pack = argc == 4 && std::string(argv[3]) == "--pack";
    if (!pack && argc != 3) throw std::runtime_error("usage: dx12-export library output-directory");
    namespace fs = std::filesystem;
    const fs::path dir(argv[2]);
    if (!pack && !fs::create_directory(dir)) throw std::runtime_error("shader output directory already exists");
    using namespace d1::dx12;
    std::ofstream out;
    std::unordered_set<uint64_t> seen;
    std::unordered_set<uint32_t> masks;
    uint32_t count = 0;
    if (pack) {
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.open(dir / "shaders.tmp", std::ios::binary);
        out.write(package_id.data(), package_id.size());
        out.write(reinterpret_cast<const char*>(&count), sizeof count);
    }
    size_t converted = 0, failed = 0;
    // Bound live SPIR-V memory and keep the binary pack pass deterministic.
    struct Job { fs::path path; d1::gcn::Result program; };
    std::vector<Job> jobs;
    size_t batch_bytes = 0;
    auto flush = [&] {
        if (jobs.empty()) return;
        std::atomic<size_t> next{}, errors{};
        auto worker = [&] {
            for (;;) {
                const size_t index = next.fetch_add(1);
                if (index >= jobs.size()) return;
                const auto& job = jobs[index];
                try {
                    const auto source = d1::dx12::hlsl(job.program);
                    std::ofstream output(job.path);
                    output.exceptions(std::ios::failbit | std::ios::badbit);
                    output << source;
                    output.close();
                } catch (const std::exception& e) {
                    std::fprintf(stderr, "%s: %s\n", job.path.filename().string().c_str(), e.what());
                    ++errors;
                }
            }
        };
        {
            std::vector<std::jthread> threads;
            auto n = std::min<size_t>({jobs.size(), std::thread::hardware_concurrency(), 8});
            for (size_t i = 1; i < n; ++i) threads.emplace_back(worker);
            worker();
        }
        failed += errors.load();
        converted += jobs.size() - errors.load();
        jobs.clear();
        batch_bytes = 0;
    };
    bool valid = d1::nb::ShaderLibrary::visit_file(argv[1], [&](uint64_t key, bool vs, const d1::gcn::Result& program) {
        // Multiple workers can append the same content-addressed variant.
        if (!seen.insert(key).second) return;
        if (vs) masks.insert(program.param_exports);
        char name[48];
        std::snprintf(name, sizeof name, "%016llx.%s.hlsl", (unsigned long long)key, vs ? "vs" : "ps");
        if (pack) {
            auto path = (dir / name).replace_extension(".dxil");
            const auto size = fs::file_size(path);
            if (size > 64u * 1024 * 1024 || program.attribs.size() > 32) throw std::runtime_error("oversized program");
            Program p;
            p.header = {key, uint32_t(size), program.tex_mask, program.samp_mask, program.cb_mask,
                        uint8_t(vs), uint8_t(program.attribs.size()), vs ? program.param_exports | (program.reads_matrices ? kReadsMatrices : 0) : program.color_outputs};
            for (const auto& a : program.attribs)
                p.inputs.push_back({a.location, a.vb_slot, a.offset, a.dfmt, a.nfmt, a.components, a.index_vgpr});
            p.code.resize(size);
            std::ifstream input(path, std::ios::binary);
            if (!input.read(reinterpret_cast<char*>(p.code.data()), size)) throw std::runtime_error("DXIL read failed");
            check_linkage(p);
            p.write(out);
            ++count;
            return;
        }
        jobs.push_back({dir / name, program});
        batch_bytes += program.spirv.size() * sizeof(uint32_t);
        if (jobs.size() >= 256 || batch_bytes >= (32u << 20)) flush();
    });
    flush();
    if (!valid) throw std::runtime_error("empty, invalid or truncated shader library");
    for (auto mask : masks) {
        auto stem = "rect-" + std::to_string(mask) + ".gs";
        if (pack) {
            const auto path = dir / (stem + ".dxil");
            const auto n = fs::file_size(path);
            if (!n || n > 64u * 1024 * 1024) throw std::runtime_error("invalid rect program size");
            Program p;
            p.header = {mask, uint32_t(n), 0, 0, 0, 2, 0, mask};
            p.code.resize(n);
            std::ifstream input(path, std::ios::binary);
            if (!input.read(reinterpret_cast<char*>(p.code.data()), n)) throw std::runtime_error("rect program read failed");
            check_linkage(p);
            p.write(out);
            ++count;
        } else {
            std::ofstream output(dir / (stem + ".hlsl"));
            output.exceptions(std::ios::failbit | std::ios::badbit);
            output << rectangle(mask);
            output.close();
        }
    }
    if (pack) {
        out.seekp(package_id.size());
        out.write(reinterpret_cast<const char*>(&count), sizeof count);
        out.close();
        fs::rename(dir / "shaders.tmp", dir / "shaders.d1dx");
        std::printf("%u DXIL variants packed\n", count);
        return 0;
    }
    std::printf("%zu shaders converted, %zu failed\n", converted, failed);
    return failed ? 1 : 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 2;
}
