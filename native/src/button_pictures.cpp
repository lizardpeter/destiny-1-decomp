#include "button_pictures.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "device_lists.h"
#include "engine/tag/tag_object.h"
#include "host_memory.h"
#include "os.h"
#include "pc_frontend.h"

namespace d1::button_pictures {
namespace {

// What each picture is. The round buttons come in three layers: white (drawn over the others at a press) and grey with the symbol
// cut out of it, and grey with the symbol in its colour.
enum class Look : uint8_t { white, grey, symbol, stick, pad };
struct Picture {
    uint32_t handle;
    int16_t size;  // pixels, square
    Look look;
    uint16_t glyph;  // the button as the prompts' font has it (render::prompt_label)
    uint8_t lit;     // pad: the directions filled in, 1 up, 2 right, 4 down, 8 left
};
constexpr uint16_t kSquare = 0xE002, kTriangle = 0xE003, kLeftStick = 0xE012, kRightStick = 0xE010, kPadUp = 0xE013;
constexpr Picture kPictures[] = {
    {0x80aa22d3, 42, Look::white, kSquare, 0},      {0x80aa22d4, 42, Look::grey, kSquare, 0},
    {0x80aa22d5, 42, Look::symbol, kSquare, 0},     {0x80aa26d8, 42, Look::white, kTriangle, 0},
    {0x80aa26d9, 42, Look::grey, kTriangle, 0},     {0x80aa26da, 42, Look::symbol, kTriangle, 0},
    {0x80aa203d, 111, Look::stick, kLeftStick, 0},  {0x80aa203e, 111, Look::stick, kRightStick, 0},
    {0x80aa2e12, 63, Look::pad, kPadUp, 1 | 4},     {0x80aa2e69, 63, Look::pad, kPadUp, 0},
    {0x80aa2e6a, 63, Look::pad, kPadUp, 8},         {0x80aa2e6b, 63, Look::pad, kPadUp, 2},
};
constexpr int kCount = int(sizeof kPictures / sizeof kPictures[0]);

// As the package stores them: RGBA, rows of 8 x 8 blocks. In the engine's memory: the loaders take a texture from no other.
struct Loaded {
    uint8_t* original = nullptr;
    uint8_t* key = nullptr;  // null: could not be drawn (no font)
    bool loaded = false;
};
std::mutex g_mutex;
Loaded g_loaded[kCount];
bool g_keys;  // what the loaded ones show

const Picture* picture_of(uint32_t handle) {
    for (const Picture& p : kPictures)
        if (p.handle == handle) return &p;
    return nullptr;
}

// Pixels while they are drawn: colour and alpha, not premultiplied (as the interface's textures are).
struct Canvas {
    int size;
    std::vector<float> alpha, shade;  // shade: 0 to 1, grey
    explicit Canvas(int n) : size(n), alpha(size_t(n * n)), shade(size_t(n * n)) {}

    // A rounded box, or only its edge `line` wide.
    void box(float x, float y, float w, float h, float radius, float value, float opacity, float line = 0) {
        for (int v = 0; v < size; ++v)
            for (int u = 0; u < size; ++u) {
                const float dx = std::fabs(float(u) + 0.5f - (x + w / 2)) - (w / 2 - radius), dy = std::fabs(float(v) + 0.5f - (y + h / 2)) - (h / 2 - radius);
                const float d = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - radius;
                float cover = std::clamp(0.5f - d, 0.0f, 1.0f);
                if (line > 0) cover *= std::clamp(d + line + 0.5f, 0.0f, 1.0f);
                put(u, v, value, cover * opacity);
            }
    }
    // An arrow's head in a box, pointing at `side` (0 up, 1 right, 2 down, 3 left).
    void arrow(float x, float y, float w, int side, float value, bool cut) {
        for (int v = 0; v < size; ++v)
            for (int u = 0; u < size; ++u) {
                float a = float(u) + 0.5f - (x + w / 2), b = float(v) + 0.5f - (y + w / 2);
                for (int k = 0; k < side; ++k) {  // (turned until it points up)
                    const float t = a;
                    a = b, b = -t;
                }
                const float r = w * 0.27f, d = std::max(b - r * 0.7f, (std::fabs(a) * 1.3f - (b + r)) / 1.64f);
                mark(u, v, std::clamp(0.5f - d, 0.0f, 1.0f), value, cut);
            }
    }
    // Text in the middle of a box, as large as fits, drawn on or cut out of what is there.
    bool text(const std::string& s, float x, float y, float w, float h, float value, bool cut) {
        for (int pixels = int(h); pixels >= 7; --pixels) {
            const os::TextPicture t = os::text_picture(s, pixels, true);
            int left = t.w, right = -1, top = t.h, bottom = -1;  // (the ink)
            for (int v = 0; v < t.h; ++v)
                for (int u = 0; u < t.w; ++u)
                    if (t.coverage[size_t(v * t.w + u)] > 24) left = std::min(left, u), right = std::max(right, u), top = std::min(top, v), bottom = std::max(bottom, v);
            if (right < 0) return false;
            const int tw = right - left + 1, th = bottom - top + 1;
            if (float(tw) > w || float(th) > h * 0.72f) continue;
            const int px = int(std::lround(x + (w - float(tw)) / 2)), py = int(std::lround(y + (h - float(th)) / 2));
            for (int v = 0; v < th; ++v)
                for (int u = 0; u < tw; ++u)
                    if (px + u >= 0 && px + u < size && py + v >= 0 && py + v < size)
                        mark(px + u, py + v, float(t.coverage[size_t((top + v) * t.w + left + u)]) / 255.0f, value, cut);
            return true;
        }
        return false;
    }

private:
    void put(int u, int v, float value, float cover) {
        const size_t i = size_t(v * size + u);
        const float a = cover + alpha[i] * (1 - cover);
        if (a > 0) shade[i] = (value * cover + shade[i] * alpha[i] * (1 - cover)) / a;
        alpha[i] = a;
    }
    void mark(int u, int v, float cover, float value, bool cut) {
        if (cut) alpha[size_t(v * size + u)] *= 1 - cover;
        else put(u, v, value, cover);
    }
};

std::string label(uint16_t glyph) {
    char16_t text[32];
    const int n = render::prompt_label(glyph, text, 32);
    std::string s;
    for (int i = 0; i < n; ++i) s += char(text[i]);
    return s;
}

constexpr float kGrey = 74 / 255.0f;  // (the buttons' own)

bool draw(const Picture& p, Canvas& c) {
    const float n = float(p.size);
    if (p.look == Look::pad) {  // the keys as they lie: one above three
        const float k = (n - 3) / 3;
        const struct { float x, y; } at[4] = {{k + 1.5f, n / 2 - k - 0.75f}, {2 * k + 3, n / 2 + 0.75f}, {k + 1.5f, n / 2 + 0.75f}, {0, n / 2 + 0.75f}};
        for (int i = 0; i < 4; ++i) {
            const bool lit = p.lit >> i & 1;
            c.box(at[i].x, at[i].y, k, k, 4, 1, lit ? 1.0f : 0.45f, lit ? 0.0f : 1.5f);
            const std::string name = label(uint16_t(kPadUp + i));
            static const char* const own[] = {"Up", "Right", "Down", "Left"};
            if (name == own[i]) c.arrow(at[i].x, at[i].y, k, i, 1, lit);
            else if (!c.text(name, at[i].x + 2, at[i].y + 2, k - 4, k - 4, 1, lit)) return false;
        }
        return true;
    }
    const std::string name = label(p.glyph);
    if (name.empty()) return false;
    if (p.look == Look::stick) {
        c.box(1, n * 0.27f, n - 2, n * 0.46f, 10, kGrey, 1);
        c.box(1, n * 0.27f, n - 2, n * 0.46f, 10, 0.75f, 1, 3);
        return c.text(name, 9, n * 0.27f + 4, n - 18, n * 0.46f - 8, 1, false);
    }
    c.box(1, 1, n - 2, n - 2, 9, p.look == Look::white ? 1 : kGrey, 1);
    return c.text(name, 5, 5, n - 10, n - 10, 1, p.look != Look::symbol);
}

// Where a pixel is in the package's layout: 8 x 8 blocks in rows, a block's pixels in bit-interleaved order.
size_t stored_at(int size, int x, int y) {
    const size_t row = size_t(size + 7) / 8;
    size_t in = 0;
    for (int b = 0; b < 3; ++b) in |= size_t(x >> b & 1) << (2 * b) | size_t(y >> b & 1) << (2 * b + 1);
    return ((size_t(y / 8) * row + size_t(x / 8)) * 64 + in) * 4;
}
size_t stored_bytes(int size) { return size_t(size + 7) / 8 * size_t(size + 7) / 8 * 256; }

std::vector<uint8_t> key_picture(const Picture& p) {
    Canvas c(p.size);
    if (!draw(p, c)) return {};
    std::vector<uint8_t> out(stored_bytes(p.size));
    for (int y = 0; y < p.size; ++y)
        for (int x = 0; x < p.size; ++x) {
            const size_t i = size_t(y * p.size + x);
            uint8_t* const at = out.data() + stored_at(p.size, x, y);
            at[0] = at[1] = at[2] = uint8_t(std::lround(c.shade[i] * 255)), at[3] = uint8_t(std::lround(std::clamp(c.alpha[i], 0.0f, 1.0f) * 255));
        }
    return out;
}

// Whether the tag is what the table takes it for: one level of plain RGBA in that layout, this large.
bool as_expected(const Picture& p, const uint8_t* object) {
    uint32_t w[5];
    std::memcpy(w, object, sizeof w);
    const uint32_t width = (w[2] & 0x3FFF) + 1, height = (w[2] >> 14 & 0x3FFF) + 1, levels = (w[3] >> 16 & 15) + 1;
    return (w[1] >> 20 & 63) == 10 && (w[3] >> 20 & 31) == 13 && levels == 1 && int(width) == p.size && int(height) == p.size &&
           int((w[4] >> 13 & 0x3FFF) + 1) == (p.size + 7) / 8 * 8;
}

uint64_t contents(const Loaded& l) { return uint64_t(g_keys && l.key ? l.key : l.original); }

}  // namespace

uint64_t bound(uint32_t handle, uint64_t address) {
    const Picture* const p = picture_of(handle);
    if (!p || !address) return address;
    const uint8_t* const object = engine::tag_object(handle);
    if (!object || !as_expected(*p, object)) return address;
    std::lock_guard lock(g_mutex);
    Loaded& l = g_loaded[p - kPictures];
    const size_t bytes = stored_bytes(p->size);
    if (!l.original) {  // (once: they are a few KiB each, and stay)
        const std::vector<uint8_t> key = key_picture(*p);
        l.original = static_cast<uint8_t*>(native_memory_alloc(bytes * 2, 256, "button pictures"));
        if (!l.original) return address;
        if (!key.empty()) l.key = l.original + bytes, std::memcpy(l.key, key.data(), bytes);
    }
    std::memcpy(l.original, reinterpret_cast<const void*>(address), bytes);
    l.loaded = true;
    return contents(l);
}

void released(uint32_t handle) {
    const Picture* const p = picture_of(handle);
    if (!p) return;
    std::lock_guard lock(g_mutex);
    g_loaded[p - kPictures].loaded = false;
}

void frame() {
    const bool keys = render::keyboard_prompts();
    std::lock_guard lock(g_mutex);
    if (keys == g_keys) return;
    g_keys = keys;
    for (int i = 0; i < kCount; ++i)
        if (g_loaded[i].loaded) native_texture_bound(engine::tag_object(kPictures[i].handle), kPictures[i].handle, contents(g_loaded[i]), false);
}

}  // namespace d1::button_pictures
