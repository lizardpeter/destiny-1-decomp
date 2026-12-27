// A notice's picture: an icon, a small line and a larger one under it, on a dark card with a coloured edge.
#pragma once
#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>

#include "../gfx/backend/display_notice.h"
#include "os.h"
#include "picture.h"

namespace d1 {
// scale: the size the card is shown at (ng::notice_scale). edge: 0xRRGGBB.
inline std::shared_ptr<ng::Notice> notice_card(const std::optional<Picture>& icon, const std::string& small, const std::string& large, uint32_t edge,
                                               double scale) {
    const auto px = [&](double v) { return std::max(1, int(v * scale + 0.5)); };
    constexpr double kHeight = 104, kEdge = 5, kIcon = 80, kGap = 12;
    const os::TextPicture first = os::text_picture(small, px(19), false), second = os::text_picture(large, px(27), true);
    auto n = std::make_shared<ng::Notice>();
    const int texts = std::max(first.w, second.w);
    const int left = px(kEdge) + px(kGap) + (icon ? px(kIcon) + px(kGap) : 0);
    const int w = left + (texts ? texts + px(kGap + 8) : 0), h = px(kHeight);
    n->w = uint32_t(w / scale + 0.5), n->h = uint32_t(kHeight);
    n->pixels_w = uint32_t(w), n->pixels_h = uint32_t(h);
    n->rgba.resize(size_t(w) * size_t(h) * 4);
    const auto put = [&](int x, int y, const uint8_t* rgb, int alpha) {  // over what is there; 0..255
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        uint8_t* const to = &n->rgba[(size_t(y) * size_t(w) + size_t(x)) * 4];
        for (int c = 0; c < 3; ++c) to[c] = uint8_t((rgb[c] * alpha + to[c] * (255 - alpha) + 127) / 255);
        to[3] = 255;
    };
    constexpr uint8_t kBack[3] = {0x17, 0x1b, 0x21}, kSmall[3] = {0xa9, 0xb2, 0xbd}, kLarge[3] = {0xf4, 0xf6, 0xf8};
    const uint8_t side[3] = {uint8_t(edge >> 16), uint8_t(edge >> 8), uint8_t(edge)};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) put(x, y, x < px(kEdge) ? side : kBack, 255);
    if (icon) {
        // each pixel the mean of the icon's under it
        const int size = px(kIcon), x0 = px(kEdge) + px(kGap), y0 = (h - size) / 2;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x) {
                const uint32_t ax = uint32_t(x) * icon->w / size, bx = std::max(ax + 1, uint32_t(x + 1) * icon->w / size);
                const uint32_t ay = uint32_t(y) * icon->h / size, by = std::max(ay + 1, uint32_t(y + 1) * icon->h / size);
                uint32_t sum[3] = {}, alpha = 0;
                for (uint32_t v = ay; v < by; ++v)
                    for (uint32_t u = ax; u < bx; ++u) {
                        const uint8_t* const p = icon->at(u, v);
                        for (int c = 0; c < 3; ++c) sum[c] += uint32_t(p[c]) * p[3];
                        alpha += p[3];
                    }
                if (!alpha) continue;
                const uint8_t rgb[3] = {uint8_t(sum[0] / alpha), uint8_t(sum[1] / alpha), uint8_t(sum[2] / alpha)};
                put(x0 + x, y0 + y, rgb, int(alpha / ((by - ay) * (bx - ax))));
            }
    }
    const auto text = [&](const os::TextPicture& t, int y0, const uint8_t* rgb) {
        for (int y = 0; y < t.h; ++y)
            for (int x = 0; x < t.w; ++x) put(left + x, y0 + y, rgb, t.coverage[size_t(y) * size_t(t.w) + size_t(x)]);
    };
    const int top = (h - first.h - second.h) / 2;
    text(first, top, kSmall), text(second, top + first.h, kLarge);
    return n;
}
}  // namespace d1
