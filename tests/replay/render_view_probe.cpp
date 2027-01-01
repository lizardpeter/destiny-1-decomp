// The probe for verify_render_view.py and verify_shader_constants.py: render_view_final (00812d70), view_matrices_from
// (00813310) and stage_bind (0082bd10) against the originals with recorders for their callees, and the late latch
// (P0147) with the engine's own camera functions: what the GPU makes of a row, against the same program run for a
// camera that really is turned.
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../../enhanced/evil/shared/engine/source/engine/gfx/late_latch.h"
#include "../../enhanced/evil/shared/engine/source/omaha/player_control/late_look.h"
#include "backend/latch_row.h"
#include "engine/gfx/render_view.h"
#include "engine/gfx/shader_constants.h"
#include "pc_frontend.h"

using namespace d1::engine::gfx;
namespace d1::engine::gfx {
D1_GAME_ABI bool stage_bind_enhanced(RenderContext*, uint32_t, const StageProgram*);
D1_GAME_ABI void render_view_final_enhanced(RenderView*, const uint8_t*, const uint8_t*, void*);
}

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
double real(double lo, double hi) { return lo + (hi - lo) * double(below(1u << 30)) / double(1u << 30); }

std::string g_log, g_report;
void note(const char* f, ...) {
    char b[300];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b;
}
uint32_t sum(const void* p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 16777619u;
    return h;
}
uint64_t fail(uint64_t c, const char* f, ...) {
    char b[400];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    return g_report = b, c + 1;
}

// ---- recorders
uint8_t* g_view;
alignas(64) float g_constants[64][4];
uint32_t g_mode;
#define R D1_GAME_ABI
R void r812e70(RenderView* v, const uint8_t* camera, const uint8_t* renderer) { note("begin %d %p %p;", int((uint8_t*)v - g_view), (const void*)camera, (const void*)renderer); }
R void r813320(ViewMatrices* out, const Matrix* camera) { note("matrices %d %d;", int((uint8_t*)out - g_view), int((const uint8_t*)camera - g_view)); }
R void r817980(uint8_t* stages, uint32_t what) { note("stages %d %u;", int(stages - g_view), what); }
R uint32_t r835420(uint32_t a, uint32_t b, uint32_t c) { note("mode %u %u %u;", a & 0xff, b & 0xff, c & 0xff); return g_mode; }
R void r8378b0(void* visibility, const Matrix* view, const Matrix* projection, const float* eye, const uint8_t* camera, const uint8_t* mode) {
    note("cull %p %d %08x %08x %p %u;", visibility, int((const uint8_t*)view - g_view), sum(projection, 64), sum(eye, 16), (const void*)camera, *mode);
}
R uint32_t r7e2c90(uint32_t stage) { note("hardware %u;", stage); return stage * 7 + 3; }
R void* r7df630(void* device, uint32_t stage, uint32_t slot, uint32_t bytes) { note("allocate %p %u %u %u;", device, stage, slot, bytes); return g_constants; }
R void r82be10(void* context, uint32_t stage, const void* program) { note("resources %p %u %p %08x;", context, stage, program, sum(g_constants, sizeof g_constants)); }
// The expression machine: a program that gives what of the camera's blocks the engine's own programs do.
bool g_machine, g_apart;
R void r829300(RenderContext* c, const TagArray* code, float* out, const uint8_t* samplers) {
    if (!g_machine) {
        // (the enhanced one works them out apart: the GPU's memory is only written, P0225)
        const auto* const p = reinterpret_cast<const StageProgram*>(reinterpret_cast<const uint8_t*>(code) - offsetof(StageProgram, code));
        note("run %p %p %d %p %08x;", (void*)c, (const void*)code, !out ? -1 : (out == g_constants[0]) != g_apart, (const void*)samplers, out ? sum(out, size_t(p->constants.count) * 16) : 0);
        if (out) out[0] += 1;
        return;
    }
    const float *const view = c->block[2], *const shadow = c->block[6], *const model = c->block[14], *const light = c->block[4], *const air = c->block[0x44], *const flare = c->block[0x47];
    std::memcpy(out, view + 2 * 4, 64);           // world to camera
    std::memcpy(out + 16, view + 0xa * 4, 64);    // camera to world
    std::memcpy(out + 32, view + 0x12 * 4, 64);   // world to clip
    std::memcpy(out + 48, shadow + 7 * 4, 64);    // camera to shadow map
    std::memcpy(out + 64, model, 64);             // model to clip
    for (int i = 0; i < 4; ++i) out[80 + i] = view[0x12 * 4 + i] * view[0xa * 4 + i];  // (a product of two)
    out[84] = 5, out[85] = view[0], out[86] = view[1], out[87] = 1;                    // (nothing that turns)
    std::memcpy(out + 88, light, 64);             // light to camera
    std::memcpy(out + 104, air + 6 * 4, 64);      // world to clip, the air's own
    std::memcpy(out + 120, flare + 2 * 4, 16);     // a flare's picture
}
R void* mem_copy(void* d, const void* s, size_t n) { return std::memcpy(d, s, n); }
uint64_t g_guard = 0x5151515151515151;

// ---- the native side
std::vector<d1::nb::LatchRow> g_rows;
std::vector<const float*> g_to;
d1::nb::LatchFrame g_frame;
uint32_t g_scenes;
bool g_gpu = true;
}  // namespace
namespace d1 {
nb::LatchRow* native_latch_rows(uint64_t, uint32_t scene, uint32_t n, const float* const* to) {
    if (scene != 5) return nullptr;
    g_rows.assign(n, {}), g_to.assign(to, to + n);
    return g_rows.data();
}
uint32_t native_latch_scene(const nb::LatchFrame& f) { return g_frame = f, ++g_scenes, 5; }
namespace render {
bool motion_blur() { return true; }
LateLatch late_latch() { return g_gpu ? LateLatch::Gpu : LateLatch::Camera; }
int64_t input_now() { return 1; }
bool pending_mouse_look(float&, float&) { return false; }
void mouse_totals(int32_t& x, int32_t& y) { x = y = 0; }
void mouse_turn(float& yaw, float& pitch) { yaw = pitch = 0; }
}  // namespace render
}  // namespace d1

namespace {
// A camera at `eye` that looks along yaw and pitch as the game's facing means them: down is a positive pitch (its third axis points back).
void camera_of(const double* eye, double yaw, double pitch, Matrix& m) {
    const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = -std::sin(pitch);
    const double axis[3][3] = {{sy, -cy, 0}, {-cy * sp, -sy * sp, cp}, {-cy * cp, -sy * cp, -sp}};
    for (int k = 0; k < 3; ++k) {
        for (int i = 0; i < 3; ++i) m[i][k] = float(axis[k][i]);
        m[3][k] = float(-(eye[0] * axis[k][0] + eye[1] * axis[k][1] + eye[2] * axis[k][2]));
    }
    m[0][3] = m[1][3] = m[2][3] = 0, m[3][3] = 1;
}
void times(const float* a, const float* b, float* out) {
    double r[16];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) r[i * 4 + j] = double(a[i * 4]) * b[j] + double(a[i * 4 + 1]) * b[4 + j] + double(a[i * 4 + 2]) * b[8 + j] + double(a[i * 4 + 3]) * b[12 + j];
    for (int i = 0; i < 16; ++i) out[i] = float(r[i]);
}
struct Blocks { alignas(16) float view[0xa8], shadow[0x4c], model[16], light[0x48], air[0x28], flare[0x34]; };
// Where 007fc800 puts a flare's picture: along the line from the light through the middle, each way as far as it is told.
void flare_of(const Matrix& camera, const float* light, const double* by, float* place) {
    double c[3];
    for (int j = 0; j < 3; ++j) c[j] = double(light[0]) * camera[0][j] + double(light[1]) * camera[1][j] + double(light[2]) * camera[2][j] + camera[3][j];
    place[0] = float(by[0] * c[0] / c[2]), place[1] = float(by[1] * c[1] / c[2]), place[2] = 1, place[3] = 0;
}
// What the engine's blocks are for a view: made by its own functions, but for the shadow map's, the model's and the light's
// (as large as the model, where it is) products.
void blocks_of(RenderView& v, uint16_t w, uint16_t h, const float* world_to_shadow, const float* model_to_world, Blocks& b) {
    std::memset(&b, 0, sizeof b);
    d1::game_function<R void(ViewMatrices*, const Matrix*)>(0x00813320)(&v.matrices, &v.world_to_camera);
    alignas(16) ViewMatrices m = v.matrices;
    d1::game_function<R void(ViewMatrices*, uint16_t, uint16_t)>(0x00813db0)(&m, w, h);
    d1::game_function<R void(const ViewMatrices*, float*)>(0x00831810)(&m, b.view);
    std::memcpy(b.shadow + 0xb * 4, world_to_shadow, 64);
    std::memcpy(b.shadow + 0xf * 4, b.view + 0xa * 4, 64);
    times(b.shadow + 0xf * 4, world_to_shadow, b.shadow + 7 * 4);
    float clip[16];
    times(&v.world_to_camera[0][0], &v.projection[0][0], clip);
    times(model_to_world, clip, b.model);
    std::memcpy(b.light + 0xc * 4, model_to_world, 64);
    times(model_to_world, &v.world_to_camera[0][0], b.light);
    std::memcpy(b.air + 6 * 4, b.view + 0x12 * 4, 64);
}
}  // namespace

extern "C" {
uint64_t probe_fn(int i) {
    const void* f[] = {(void*)&r812e70, (void*)&r813320, (void*)&r817980, (void*)&r835420, (void*)&r8378b0, (void*)&r7e2c90,
                       (void*)&r7df630, (void*)&r82be10, (void*)&r829300, (void*)&mem_copy, (void*)&g_guard};
    return uint64_t(f[i]);
}
const char* probe_report() { return g_report.c_str(); }

uint64_t probe_views(uint64_t original, uint64_t original_from, uint64_t seed, uint64_t cases) {
    static std::vector<uint8_t> view(0x2910 + 64), was, renderer(0x20000), camera(0x1000);
    g_seed = seed, g_view = reinterpret_cast<uint8_t*>((uintptr_t(view.data()) + 63) & ~uintptr_t(63));
    for (uint64_t c = 0; c < cases; ++c) {
        for (int i = 0; i < 0x2910; ++i) g_view[i] = uint8_t(next());
        RenderView& v = *reinterpret_cast<RenderView*>(g_view);
        v.kind = int32_t(below(8));
        renderer[0x191f4] = uint8_t(below(2)), renderer[0x191f5] = uint8_t(below(2)), renderer[0x1fc18] = uint8_t(below(4));
        d1::image_global<uint8_t>(0x02709890) = uint8_t(below(4)), g_mode = uint32_t(below(256));
        was.assign(g_view, g_view + 0x2910);
        const auto run = [&](auto fn) {
            std::memcpy(g_view, was.data(), was.size()), g_log.clear();
            fn(&v, renderer.data(), camera.data(), &c);
            return g_log + std::to_string(sum(g_view, 0x2910));
        };
        const std::string a = run(reinterpret_cast<R void (*)(RenderView*, const uint8_t*, const uint8_t*, void*)>(original)), b = run(render_view_final);
        if (a != b) return fail(c, "render_view_final: %.180s / %.180s", a.c_str(), b.c_str());
        const auto from = [&](auto fn) { g_log.clear(), fn(&v.matrices, c % 4 ? &v : nullptr); return g_log; };
        if (from(reinterpret_cast<R void (*)(ViewMatrices*, const RenderView*)>(original_from)) != from(view_matrices_from)) return fail(c, "view_matrices_from");
        // the culling's projection, wider: what was at the edge of a turned picture is inside
        Matrix p{};
        const float along = below(2) ? 1.0f : -1.0f;
        p[0][0] = float(real(0.6, 4)), p[1][1] = float(real(0.9, 6)) * (below(2) ? 1.0f : -1.0f), p[2][0] = float(real(-0.4, 0.4)), p[2][1] = float(real(-0.4, 0.4)), p[2][3] = along, p[3][2] = 0.1f;
        Matrix wide;
        std::memcpy(wide, p, sizeof p);
        const float most = float(real(0.0175, 0.21));
        late_latch::widen(wide, most);
        for (int i = 0; i < 2; ++i)
            for (const double side : {-1.0, 1.0}) {
                const double z = along, x = (side * z * p[2][3] - z * p[2][i]) / p[i][i];  // (on the edge, at depth 1)
                for (const double turn : {-1.0, 1.0}) {
                    const double angle = std::atan2(x, 1.0) + turn * most;
                    if (std::fabs(angle) > 1.45) continue;
                    const double at = (std::tan(angle) * wide[i][i] + z * wide[2][i]) / (z * wide[2][3]);
                    if (std::fabs(at) > 1.00001) return fail(c, "widen: %g at %g rad past the edge", at, double(most));
                }
            }
    }
    return 0;
}

uint64_t probe_stages(uint64_t original, uint64_t seed, uint64_t cases) {
    static RenderContext context;
    struct Tag { StageProgram program; float constants[64][4]; } tag;
    g_seed = seed, g_machine = false, context.device = reinterpret_cast<GfxDevice*>(&context);
    for (uint64_t c = 0; c < cases; ++c) {
        for (size_t i = 0; i < sizeof tag; ++i) reinterpret_cast<uint8_t*>(&tag)[i] = uint8_t(next());
        StageProgram& p = tag.program;
        p.constants.count = int64_t(below(65)), p.constants.offset = reinterpret_cast<uint8_t*>(tag.constants) - reinterpret_cast<uint8_t*>(&p.constants.offset) - 0x10;
        p.code.count = below(3) ? int64_t(below(100)) : 0;
        if (below(3) == 0) p.samplers_at = 0;
        const auto run = [&](auto fn) {
            std::memset(g_constants, 0x5a, sizeof g_constants), g_log.clear();
            const bool r = fn(&context, uint32_t(c % 6), &p);
            return g_log + std::to_string(r);
        };
        const std::string a = run(reinterpret_cast<R bool (*)(RenderContext*, uint32_t, const StageProgram*)>(original)), b = run(stage_bind);
        if (a != b) return fail(c, "stage_bind: %.180s / %.180s", a.c_str(), b.c_str());
        g_apart = true;
        const std::string e = run(stage_bind_enhanced);
        g_apart = false;
        if (e != a) return fail(c, "stage_bind, enhanced, with no camera");
    }
    return 0;
}

// worst: the largest error of a row for a turn, over the constant's size.
uint64_t probe_latch(uint64_t seed, uint64_t cases, double* worst) {
    constexpr int kConstants = 31;
    static RenderContext context, other;
    static RenderView views[3];  // (as it is, turned, another)
    struct Tag { StageProgram program; uint8_t code[3]; float constants[kConstants][4]; } tag{};
    StageProgram& p = tag.program;
    static const uint8_t code[] = {0x22, 0x3c, 0x3c, 2, 0, 0x3d, 6, 0, 0x3e, 14, 0, 0x3e, 4, 0, 0x3d, 0x44, 7, 0x3d, 0x47, 2};  // (an operation of two bytes, then the blocks)
    static uint8_t program_code[sizeof code];
    std::memcpy(program_code, code, sizeof code);
    p.constants.count = kConstants, p.constants.offset = reinterpret_cast<uint8_t*>(tag.constants) - reinterpret_cast<uint8_t*>(&p.constants.offset) - 0x10;
    p.code.count = sizeof code, p.code.offset = program_code - reinterpret_cast<uint8_t*>(&p.code.offset) - 0x10;
    g_seed = seed, g_machine = true;
    *worst = 0;
    for (uint64_t c = 0; c < cases; ++c) {
        RenderView& v = views[0];
        std::memset(static_cast<void*>(views), 0, sizeof views);
        const double eye[3] = {real(-900, 900), real(-900, 900), real(-50, 50)}, yaw = real(0, 6.28), pitch = real(-1.3, 1.3), most = real(0.0175, 0.12);
        camera_of(eye, yaw, pitch, v.world_to_camera);
        v.kind = kSceneView;
        v.projection[0][0] = float(real(1, 3)), v.projection[1][1] = v.projection[0][0] * 1.7777778f, v.projection[2][3] = -1, v.projection[3][2] = 0.15f;
        for (int i = 0; i < 3; ++i) v.eye[i] = float(eye[i]);
        v.eye[3] = 1;
        v.matrices.width = 1920, v.matrices.height = 1080;
        views[1] = v;
        float shadow[16]{}, model[16]{};
        for (int i = 0; i < 16; ++i) shadow[i] = i % 4 == 3 ? float(i == 15) : float(i < 12 ? real(-0.1, 0.1) : real(-60, 60));
        const double turn = real(0, 6.28);
        model[0] = model[5] = float(std::cos(turn)), model[1] = float(std::sin(turn)), model[4] = -model[1], model[10] = model[15] = 1;
        for (int i = 0; i < 3; ++i) model[12 + i] = float(eye[i] + real(-40, 40));
        const uint16_t w = below(2) ? 1920 : 960, h = uint16_t(w * 9 / 16);
        static Blocks straight, turned;
        // (every third: a low-resolution pass, with the full size's block but for the size itself)
        const bool low = c % 3 == 2;
        const auto low_size = [&](Blocks& b) { if (low) b.view[0] = b.view[1] = 32; };
        blocks_of(v, low ? 1920 : w, low ? 1080 : h, shadow, model, straight), low_size(straight);

        d1::omaha::late_look::Latch latch;
        latch.live = true, latch.most = float(most), latch.counts[0] = int32_t(c);
        latch.forward[0] = float(std::cos(yaw) * std::cos(pitch)), latch.forward[1] = float(std::sin(yaw) * std::cos(pitch)), latch.forward[2] = float(-std::sin(pitch));
        d1::omaha::late_look::set_latch(latch);
        float says = 0;
        if (!late_latch::scene(v, &context, says) || says != latch.most) return fail(c, "no scene");
        context.block[2] = straight.view, context.block[6] = straight.shadow, context.block[14] = straight.model, context.renderer = &context;
        // a light in front of it, and a picture of its flare: at the light, or across the middle from it
        float light[3];
        for (int i = 0; i < 3; ++i) light[i] = float(eye[i]);
        {
            const double x = real(-0.8, 0.8), y = real(-0.8, 0.8), far = real(2, 90);
            for (int i = 0; i < 3; ++i) light[i] += float(far * (x * v.world_to_camera[i][0] + y * v.world_to_camera[i][1] - v.world_to_camera[i][2]));
        }
        const double by_x = below(2) ? 1 : real(-1.5, 1.5), by[2] = {by_x, by_x};
        flare_of(v.world_to_camera, light, by, straight.flare + 2 * 4);
        late_latch::flare(v.world_to_camera, light);
        context.block[4] = straight.light, context.block[0x44] = straight.air, context.block[0x47] = straight.flare;
        const bool elsewhere = c % 8 == 7;  // (a light and an air of another camera's: they stay)
        if (elsewhere) straight.light[5] += 0.3f, straight.air[6 * 4 + 1] += 0.3f, late_latch::flare(views[2].world_to_camera, light);
        other = context, other.renderer = &other;
        g_rows.clear(), g_log.clear();
        const uint32_t scenes = g_scenes;
        stage_bind_enhanced(&other, 1, &p);
        if (!g_rows.empty()) return fail(c, "another frame's");
        g_gpu = false, stage_bind_enhanced(&context, 1, &p), g_gpu = true;
        if (!g_rows.empty() || g_scenes != scenes) return fail(c, "rows without the GPU's latch");
        stage_bind_enhanced(&context, 1, &p);
        if (g_rows.empty() || g_frame.counts[0] != int32_t(c)) return fail(c, "no rows");
        if (context.block[2] != straight.view || context.block[6] != straight.shadow || context.block[14] != straight.model || context.block[4] != straight.light ||
            context.block[0x44] != straight.air || context.block[0x47] != straight.flare) return fail(c, "the blocks weren't put back");
        float before[kConstants][4];
        std::memcpy(before, g_constants, sizeof before);

        const double ty = real(-most, most), tp = real(-most, most);
        camera_of(eye, yaw + ty, pitch + tp, views[1].world_to_camera);
        blocks_of(views[1], low ? 1920 : w, low ? 1080 : h, shadow, model, turned), low_size(turned);
        context.block[2] = turned.view, context.block[6] = turned.shadow, context.block[14] = turned.model;
        context.block[4] = elsewhere ? straight.light : turned.light, context.block[0x44] = elsewhere ? straight.air : turned.air;
        if (!elsewhere) flare_of(views[1].world_to_camera, light, by, turned.flare + 2 * 4);
        context.block[0x47] = elsewhere ? straight.flare : turned.flare;
        float want[kConstants][4];
        r829300(&context, &p.code, &want[0][0], nullptr);
        float have[kConstants][4];
        std::memcpy(have, before, sizeof have);
        for (size_t j = 0; j < g_rows.size(); ++j) {
            const size_t at = size_t(g_to[j] - &g_constants[0][0]) / 4;
            if (at == 21 || (elsewhere && at > 21)) return fail(c, "a row for a constant that doesn't turn (%zu)", at);
            const auto& r = g_rows[j].c;
            if (std::memcmp(r[0], before[at], 16)) return fail(c, "the straight one isn't exact");
            for (int k = 0; k < 4; ++k) have[at][k] = float(r[0][k] + ty * r[1][k] + tp * r[2][k] + ty * ty * r[3][k] + tp * tp * r[4][k] + ty * tp * r[5][k]);
        }
        for (int i = 0; i < kConstants; ++i) {
            double size = 1e-3, off = 0;
            // (the scale: the matrix the row is in, whose last row holds the eye)
            for (int k = 0; k < 4; ++k) size = std::max(size, std::fabs(double(want[i][k]))), off = std::max(off, std::fabs(double(want[i][k]) - have[i][k]));
            if ((i < 20 && i % 4 != 3) || (i > 21 && i % 4 != 1)) size = std::max(size, 0.02);
            if (i == 20 || i == 30) size = std::max(size, 1.0);
            if (off / size > *worst) *worst = off / size, fail(c, "constant %d: %g for %g, turn %g %g", i, off, size, ty, tp);
        }
    }
    return 0;
}
}
