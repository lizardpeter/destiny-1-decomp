// The late latch on the engine's side (late_latch.h).
#include "late_latch.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include <immintrin.h>

#include "../../omaha/player_control/late_look.h"
#include "backend/latch_row.h"
#include "device_lists.h"
#include "pc_frontend.h"

namespace d1::engine::gfx::late_latch {
namespace {
constexpr int kTurns = 5;  // +yaw, -yaw, +pitch, -pitch, both; each by the most the camera may turn
constexpr int kViewBlock = 2, kLightBlock = 4, kShadowBlock = 6, kModelBlock = 14, kAirBlock = 0x44, kFlareBlock = 0x47;  // the machine's blocks that hold something of the camera
constexpr size_t kViewFloats = 0x2a0 / 4, kLightFloats = 0x120 / 4, kShadowFloats = 0x130 / 4, kModelFloats = 0x40 / 4, kAirFloats = 0xa0 / 4,
                 kFlareFloats = 0xd0 / 4;
constexpr size_t kViewCamera = 8;        // in the View block: world to camera
constexpr size_t kViewWorld = 0xa * 4;   // and back
constexpr size_t kViewClip = 0x12 * 4;   // world to clip space
// The Light block starts with the light to the camera (007f5260, 007f6cc0, 008b5d80), and has the light to the world.
constexpr size_t kLightWorld = 0xc * 4;
constexpr size_t kAirClip = 6 * 4;  // the block of the light in the air (0088d140): world to clip space, the view's
// The Shadow block's camera to shadow map (what the other two make), world to shadow map and camera to world (008a7a70).
constexpr size_t kCameraToShadow = 7 * 4, kWorldToShadow = 0xb * 4, kShadowWorld = 0xf * 4;

// The block of one picture of a flare (007fc800): where it is, in the camera's space with a depth of 1 (x, y, 1, 0).
constexpr size_t kFlarePlace = 2 * 4;

using Square = double[4][4];
void multiply(const Square& a, const Square& b, Square& out) {
    Square r;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) r[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + a[i][3] * b[3][j];
    std::memcpy(out, r, sizeof r);
}
bool invert(const Square& m, Square& out) {
    double a[4][8];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 8; ++j) a[i][j] = j < 4 ? m[i][j] : double(j - 4 == i);
    for (int c = 0; c < 4; ++c) {
        int p = c;
        for (int i = c + 1; i < 4; ++i)
            if (std::fabs(a[i][c]) > std::fabs(a[p][c])) p = i;
        if (!(std::fabs(a[p][c]) > 1e-30)) return false;
        std::swap(a[p], a[c]);
        const double d = 1.0 / a[c][c];
        for (double& v : a[c]) v *= d;
        for (int i = 0; i < 4; ++i) {
            if (i == c) continue;
            const double f = a[i][c];
            for (int j = 0; j < 8; ++j) a[i][j] -= f * a[c][j];
        }
    }
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) out[i][j] = a[i][j + 4];
    return true;
}
void load(const float* m, Square& out) {
    for (int i = 0; i < 16; ++i) out[i / 4][i % 4] = m[i];
}

// The View block for the scene's camera at one target size, and for the turned ones.
struct Blocks {
    alignas(16) float block[1 + kTurns][kViewFloats];
};
struct Scene {
    const void* renderer = nullptr;  // the frame's: consecutive frames may have the same camera, not the same turn
    alignas(16) ViewMatrices matrices[1 + kTurns];
    Square camera[kTurns];  // a point of the straight camera's space to the turned one's
    Square clip[kTurns];    // the same in clip space
    float most = 0;
    nb::LatchFrame frame{};
    std::once_flag begun;
    uint32_t slot = 0;  // the GPU's
    std::mutex m;
    std::vector<std::unique_ptr<Blocks>> blocks;
};
std::mutex g_mutex;
std::shared_ptr<Scene> g_scenes[4];  // (frames overlap)
std::atomic<uint32_t> g_made{0};

// The world as the camera sees it, turned: yaw about the world's z through the eye, then pitch about the camera's x.
void turned(const Matrix& from, double yaw, double pitch, Matrix& out) {
    double r[4][3], t[4][3];
    for (int i = 0; i < 4; ++i)
        for (int k = 0; k < 3; ++k) r[i][k] = from[i][k];
    double eye[3];
    for (int i = 0; i < 3; ++i) eye[i] = -(r[3][0] * r[i][0] + r[3][1] * r[i][1] + r[3][2] * r[i][2]);
    const double c = std::cos(yaw), s = std::sin(yaw);
    for (int k = 0; k < 3; ++k) t[0][k] = c * r[0][k] - s * r[1][k], t[1][k] = s * r[0][k] + c * r[1][k], t[2][k] = r[2][k];
    for (int k = 0; k < 3; ++k) t[3][k] = -(eye[0] * t[0][k] + eye[1] * t[1][k] + eye[2] * t[2][k]);
    const double cp = std::cos(pitch), sp = std::sin(pitch);
    for (int i = 0; i < 4; ++i) {
        out[i][0] = float(t[i][0]), out[i][1] = float(cp * t[i][1] - sp * t[i][2]), out[i][2] = float(sp * t[i][1] + cp * t[i][2]);
        out[i][3] = from[i][3];
    }
}

// The scene a View block is of (null: none; most aren't). Asked for every stage bound, so a thread keeps its own list and
// takes the lock when a scene was made since.
Scene* scene_of(const void* renderer, const float* view_block) {
    thread_local std::shared_ptr<Scene> scenes[4];
    thread_local uint32_t made = 0;
    if (made != g_made.load(std::memory_order_acquire)) {
        std::lock_guard l(g_mutex);
        std::copy(std::begin(g_scenes), std::end(g_scenes), scenes), made = g_made.load(std::memory_order_relaxed);
    }
    for (uint32_t i = 1; i <= 4; ++i)  // (the newest first)
        if (const auto& s = scenes[(made - i) % 4]; s && s->renderer == renderer && !std::memcmp(view_block + kViewCamera, s->matrices[0].world_to_camera, sizeof(Matrix))) return s.get();
    return nullptr;
}
// The scene's blocks that go with this one; null if it isn't that camera's as 00831810 fills it. The low-resolution passes
// (the light in the air, half-size lights: 0088d140) take the scene's block and only write their own size at its start.
const Blocks* blocks_of(Scene& s, const float* view_block) {
    constexpr size_t kSize = 2;  // (width, height)
    const auto same = [&](const Blocks& b, size_t from) { return !std::memcmp(b.block[0] + from, view_block + from, (kViewFloats - from) * sizeof(float)); };
    std::lock_guard l(s.m);
    for (const auto& b : s.blocks)
        if (same(*b, 0)) return b.get();
    const auto made_for = [&](uint16_t w, uint16_t h) -> const Blocks* {
        for (const auto& b : s.blocks)
            if (b->block[0][0] == float(w) && b->block[0][1] == float(h)) return b.get();  // (a size's first is made for it)
        auto made = std::make_unique<Blocks>();
        for (int k = 0; k <= kTurns; ++k) {
            alignas(16) ViewMatrices m = s.matrices[k];
            if (m.width != w || m.height != h) game_function<D1_GAME_ABI void(ViewMatrices*, uint16_t, uint16_t)>(0x00813db0)(&m, w, h);
            std::memset(made->block[k], 0, sizeof made->block[k]);
            game_function<D1_GAME_ABI void(const ViewMatrices*, float*)>(0x00831810)(&m, made->block[k]);
        }
        return s.blocks.emplace_back(std::move(made)).get();
    };
    if (const Blocks* const b = made_for(uint16_t(view_block[0]), uint16_t(view_block[1])); same(*b, 0)) return b;
    const Blocks* const full = made_for(s.matrices[0].width, s.matrices[0].height);
    if (!same(*full, kSize)) return nullptr;
    auto made = std::make_unique<Blocks>(*full);
    for (auto& block : made->block) std::copy(view_block, view_block + kSize, block);
    return s.blocks.emplace_back(std::move(made)).get();
}

// Which of the camera's blocks a program reads, a bit each. Its operations are a byte, with one or two after it.
enum : uint32_t { kReadsView = 1, kReadsShadow = 2, kReadsModel = 4, kReadsLight = 8, kReadsAir = 16, kReadsFlare = 32 };
uint32_t reads(const uint8_t* code, int64_t bytes) {
    uint32_t found = 0;
    for (int64_t i = 0; i < bytes;) {
        const uint8_t op = code[i];
        if (op < 0x3c || op > 0x40) {
            i += op == 0x22 || op >= 0x34 ? 2 : 1;
            continue;
        }
        const size_t from = size_t(code[i + 2]) * (op == 0x3c ? 1 : 4), to = from + (op == 0x3c ? 1 : op == 0x3d ? 4 : 16);  // (floats)
        if (op <= 0x3e) switch (code[i + 1]) {
            case kViewBlock: found |= kReadsView; break;
            case kShadowBlock: found |= kReadsShadow; break;
            case kModelBlock: found |= kReadsModel; break;
            case kLightBlock: found |= from < 16 ? kReadsLight : 0; break;
            case kAirBlock: found |= from < kAirClip + 16 && to > kAirClip ? kReadsAir : 0; break;
            case kFlareBlock: found |= from < kFlarePlace + 4 && to > kFlarePlace ? kReadsFlare : 0; break;
            default: break;
        }
        i += 3;
    }
    return found;
}
// The light whose flare this thread draws: where the camera sees it, as its pictures' places are given.
struct Flare {
    Matrix world_to_camera;
    double x, y;
    bool seen;
};
thread_local Flare t_flare{};
// A picture's place after a turn. It is the light's, each way as much farther from the middle as the picture has it.
void turned_place(const float* place, const Square& turn, float* out) {
    const double at[2] = {t_flare.x, t_flare.y};
    double now[3], by[2];
    for (int j = 0; j < 3; ++j) now[j] = at[0] * turn[0][j] + at[1] * turn[1][j] + turn[2][j];
    const int sure = std::fabs(at[0]) > std::fabs(at[1]) ? 0 : 1;  // (near the middle a ratio says nothing: the other's)
    by[sure] = std::fabs(at[sure]) > 1e-6 ? place[sure] / at[sure] : 1;
    by[1 - sure] = std::fabs(at[1 - sure]) > 1e-3 ? place[1 - sure] / at[1 - sure] : by[sure];
    for (int i = 0; i < 2; ++i) out[i] = float(by[i] * now[i] / now[2]);
}
// Whether a Light block's light is placed by this camera: its first matrix is the light to the world, then to the camera.
bool lights_camera(const float* light, const float* world_to_camera) {
    Square world, camera, both;
    load(light + kLightWorld, world), load(world_to_camera, camera), multiply(world, camera, both);
    for (int i = 0; i < 16; ++i)
        if (!(std::fabs(both[i / 4][i % 4] - light[i]) <= 1e-2 * std::max(1.0, std::fabs(double(light[i]))))) return false;
    return true;
}
}  // namespace

void flare(const Matrix& world_to_camera, const float* point) {
    double c[3];
    for (int j = 0; j < 3; ++j) c[j] = double(point[0]) * world_to_camera[0][j] + double(point[1]) * world_to_camera[1][j] + double(point[2]) * world_to_camera[2][j] + world_to_camera[3][j];
    std::memcpy(t_flare.world_to_camera, world_to_camera, sizeof(Matrix));
    t_flare.seen = c[2] < 0, t_flare.x = c[0] / c[2], t_flare.y = c[1] / c[2];
}

bool scene(const RenderView& view, const void* renderer, float& most) {
    if (view.kind != kSceneView || render::late_latch() != render::LateLatch::Gpu) return false;
    // (a camera looks along its third axis or against it: the projection's w says which)
    const float along = view.projection[2][3] < 0 ? -1.0f : 1.0f;
    const float forward[3] = {along * view.world_to_camera[0][2], along * view.world_to_camera[1][2], along * view.world_to_camera[2][2]};
    const omaha::late_look::Latch latch = omaha::late_look::latch_for(forward);
    if (!latch.live) return false;
    auto s = std::make_shared<Scene>();
    s->renderer = renderer, s->most = most = latch.most, s->frame.made = latch.made;
    for (int i = 0; i < 2; ++i) s->frame.counts[i] = latch.counts[i], s->frame.turn[i] = latch.turn[i], s->frame.low[i] = latch.low[i], s->frame.high[i] = latch.high[i];
    std::memcpy(static_cast<void*>(&s->matrices[0]), &view.matrices, sizeof(ViewMatrices));
    // (what the engine makes a view's matrices from: 0x100 bytes of the view from its camera on)
    constexpr size_t kCamera = 0x100;
    alignas(16) uint8_t camera[kCamera];
    static_assert(offsetof(RenderView, world_to_camera) + kCamera <= sizeof(RenderView));
    const double a[kTurns][2] = {{most, 0}, {-most, 0}, {0, most}, {0, -most}, {most, most}};
    Square world, projection, back;
    load(&view.matrices.camera_to_clip[0][0], projection);
    if (!invert(projection, back)) return false;
    load(&view.world_to_camera[0][0], world);
    for (int k = 0; k < kTurns; ++k) {
        std::memcpy(camera, view.world_to_camera, kCamera);
        turned(view.world_to_camera, a[k][0], a[k][1], *reinterpret_cast<Matrix*>(camera));
        s->matrices[1 + k] = s->matrices[0];
        game_function<D1_GAME_ABI void(ViewMatrices*, const uint8_t*)>(0x00813320)(&s->matrices[1 + k], camera);
        // between the two cameras there is only a rotation: straight's transposed, times the turned one
        Square t{}, now;
        load(reinterpret_cast<const float*>(camera), now);
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) t[i][j] = world[0][i] * now[0][j] + world[1][i] * now[1][j] + world[2][i] * now[2][j];
        t[3][3] = 1;
        std::memcpy(s->camera[k], t, sizeof t);
        multiply(back, t, s->clip[k]);
        multiply(s->clip[k], projection, s->clip[k]);
    }
    std::lock_guard l(g_mutex);
    g_scenes[g_made.load(std::memory_order_relaxed) % 4] = std::move(s);
    g_made.fetch_add(1, std::memory_order_release);
    return true;
}

void widen(Matrix& projection, float most) {
    const float along = projection[2][3] < 0 ? -1.0f : 1.0f;
    for (int i = 0; i < 2; ++i) {
        const float scale = std::fabs(projection[i][i]), off = projection[2][i] * along;  // (the picture's middle may be off the axis)
        float farthest = 1;
        for (const float side : {-1.0f, 1.0f}) {
            const float angle = std::atan((1.0f - side * off) / scale) + most;
            farthest = std::max(farthest, std::tan(std::min(angle, 1.5f)) * scale + side * off);
        }
        projection[i][i] /= farthest, projection[2][i] /= farthest;
    }
}

__attribute__((target("avx2"))) void constants(RenderContext* context, const StageProgram* program, const float* values, float* out) {
    const float* const view_block = context->block[kViewBlock];
    if (!view_block || !out) return;
    Scene* const s = scene_of(context->renderer, view_block);
    if (!s || render::late_latch() != render::LateLatch::Gpu) return;
    const uint32_t read = reads(program->code.data(), program->code.count);
    if (!read) return;
    const Blocks* const b = blocks_of(*s, view_block);
    if (!b) return;
    const size_t n = size_t(int32_t(program->constants.count));
    thread_local std::vector<float> room;
    room.resize(kTurns * n * 4 + 8);
    float* const results = reinterpret_cast<float*>((reinterpret_cast<uintptr_t>(room.data()) + 31) & ~uintptr_t(31));
    alignas(16) float shadow[kShadowFloats], model[kModelFloats], light[kLightFloats], air[kAirFloats], flare[kFlareFloats];
    const float *const shadow_was = context->block[kShadowBlock], *const model_was = context->block[kModelBlock];
    const float *const light_was = context->block[kLightBlock], *const air_was = context->block[kAirBlock], *const flare_was = context->block[kFlareBlock];
    // (a shadow seen from another camera than the scene's isn't this one's to turn)
    const bool shadows = (read & kReadsShadow) && shadow_was && !std::memcmp(shadow_was + kShadowWorld, view_block + kViewWorld, sizeof(Matrix));
    const bool models = (read & kReadsModel) && model_was;
    const bool lights = (read & kReadsLight) && light_was && lights_camera(light_was, view_block + kViewCamera);
    const bool airs = (read & kReadsAir) && air_was && !std::memcmp(air_was + kAirClip, view_block + kViewClip, sizeof(Matrix));
    const bool flares = (read & kReadsFlare) && flare_was && t_flare.seen && flare_was[kFlarePlace + 2] == 1 && flare_was[kFlarePlace + 3] == 0 &&
                        !std::memcmp(t_flare.world_to_camera, view_block + kViewCamera, sizeof(Matrix));
    if (!shadows && !models && !lights && !airs && !flares && !(read & kReadsView)) return;
    if (lights) std::memcpy(light, light_was, sizeof light), context->block[kLightBlock] = light;
    if (airs) std::memcpy(air, air_was, sizeof air), context->block[kAirBlock] = air;
    if (flares) std::memcpy(flare, flare_was, sizeof flare), context->block[kFlareBlock] = flare;
    for (int k = 0; k < kTurns; ++k) {
        context->block[kViewBlock] = b->block[1 + k];
        Square m;
        if (shadows) {
            std::memcpy(shadow, shadow_was, sizeof shadow);
            std::memcpy(shadow + kShadowWorld, b->block[1 + k] + kViewWorld, sizeof(Matrix));
            Square world;
            load(shadow + kShadowWorld, world), load(shadow + kWorldToShadow, m), multiply(world, m, m);
            for (int i = 0; i < 16; ++i) shadow[kCameraToShadow + size_t(i)] = float(m[i / 4][i % 4]);
            context->block[kShadowBlock] = shadow;
        }
        if (models) {
            load(model_was, m), multiply(m, s->clip[k], m);
            for (int i = 0; i < 16; ++i) model[i] = float(m[i / 4][i % 4]);
            context->block[kModelBlock] = model;
        }
        if (lights) {
            load(light_was, m), multiply(m, s->camera[k], m);
            for (int i = 0; i < 16; ++i) light[i] = float(m[i / 4][i % 4]);
        }
        if (flares) turned_place(flare_was + kFlarePlace, s->camera[k], flare + kFlarePlace);
        if (airs) std::memcpy(air + kAirClip, b->block[1 + k] + kViewClip, sizeof(Matrix));
        float* const r = results + size_t(k) * n * 4;
        std::memcpy(r, program->constants.data(), n * 16);
        run_program(context, program, r);
    }
    context->block[kViewBlock] = view_block, context->block[kShadowBlock] = shadow_was, context->block[kModelBlock] = model_was;
    context->block[kLightBlock] = light_was, context->block[kAirBlock] = air_was, context->block[kFlareBlock] = flare_was;

    // (four components at a time: this runs for every stage that sees the camera, some hundreds a frame)
    const float* which[256];
    uint32_t rows = 0;
    const __m128i exponent = _mm_set1_epi32(0x7f800000);
    for (size_t i = 0; i < n && rows < 256; ++i) {
        const __m128i was = _mm_loadu_si128(reinterpret_cast<const __m128i*>(values + i * 4));
        __m128i same = _mm_set1_epi32(-1), endless = _mm_cmpeq_epi32(_mm_and_si128(was, exponent), exponent);
        for (int k = 0; k < kTurns; ++k) {
            const __m128i r = _mm_loadu_si128(reinterpret_cast<const __m128i*>(results + (size_t(k) * n + i) * 4));
            same = _mm_and_si128(same, _mm_cmpeq_epi32(r, was));
            endless = _mm_or_si128(endless, _mm_cmpeq_epi32(_mm_and_si128(r, exponent), exponent));
        }
        if (_mm_movemask_epi8(same) != 0xffff && !_mm_movemask_epi8(endless)) which[rows++] = out + i * 4;
    }
    if (!rows) return;
    std::call_once(s->begun, [&] { s->slot = native_latch_scene(s->frame); });
    nb::LatchRow* const row = native_latch_rows(uint64_t(context->device), s->slot, rows, which);
    if (!row) return;
    const double h = s->most;
    const __m256d first = _mm256_set1_pd(1 / (2 * h)), second = _mm256_set1_pd(1 / (h * h)), half = _mm256_set1_pd(0.5), twice = _mm256_set1_pd(2 * (1 / (2 * h)));
    for (uint32_t j = 0; j < rows; ++j) {
        const size_t place = size_t(which[j] - out);
        const float* const at = results + place;
        const auto r = [&](int k) __attribute__((target("avx2"))) { return _mm256_cvtps_pd(_mm_loadu_ps(at + size_t(k) * n * 4)); };
        const __m256d f = _mm256_cvtps_pd(_mm_loadu_ps(values + place)), r0 = r(0), r1 = r(1), r2 = r(2), r3 = r(3);
        const __m256d yaw = _mm256_mul_pd(_mm256_sub_pd(r0, r1), first), pitch = _mm256_mul_pd(_mm256_sub_pd(r2, r3), first);
        const __m256d yaw2 = _mm256_mul_pd(_mm256_sub_pd(_mm256_mul_pd(_mm256_add_pd(r0, r1), half), f), second);
        const __m256d pitch2 = _mm256_mul_pd(_mm256_sub_pd(_mm256_mul_pd(_mm256_add_pd(r2, r3), half), f), second);
        const __m256d turns = _mm256_sub_pd(_mm256_mul_pd(_mm256_sub_pd(r(4), f), second), _mm256_mul_pd(_mm256_add_pd(yaw, pitch), twice));
        const __m256d all[6] = {f, yaw, pitch, yaw2, pitch2, _mm256_sub_pd(_mm256_sub_pd(turns, yaw2), pitch2)};
        for (int p = 0; p < 6; ++p) _mm_storeu_ps(row[j].c[p], _mm256_cvtpd_ps(all[p]));
    }
}

}  // namespace d1::engine::gfx::late_latch
