// os::text_picture on Linux: a line of text with FreeType, in the font fontconfig gives for sans-serif. (os_posix.cpp has the
// one without text, for the programs that show none.)
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <mutex>

#include "os.h"

namespace d1::os {
namespace {
FT_Face face(bool bold) {
    static FT_Library library = nullptr;
    static FT_Face faces[2] = {};
    static bool tried = false;
    if (!tried) {
        tried = true;
        if (FT_Init_FreeType(&library)) return nullptr;
        for (int i = 0; i < 2; ++i) {
            FcPattern* const want = FcPatternCreate();
            FcPatternAddString(want, FC_FAMILY, reinterpret_cast<const FcChar8*>("sans-serif"));
            FcPatternAddInteger(want, FC_WEIGHT, i ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
            FcPatternAddBool(want, FC_SCALABLE, FcTrue);
            FcConfigSubstitute(nullptr, want, FcMatchPattern), FcDefaultSubstitute(want);
            FcResult r;
            if (FcPattern* const got = FcFontMatch(nullptr, want, &r)) {
                FcChar8* file = nullptr;
                int index = 0;
                FcPatternGetInteger(got, FC_INDEX, 0, &index);
                if (FcPatternGetString(got, FC_FILE, 0, &file) == FcResultMatch && FT_New_Face(library, reinterpret_cast<const char*>(file), index, &faces[i])) faces[i] = nullptr;
                FcPatternDestroy(got);
            }
            FcPatternDestroy(want);
        }
    }
    return faces[bold] ? faces[bold] : faces[0];
}
}  // namespace

TextPicture text_picture(const std::string& text, int pixels, bool bold) {
    static std::mutex m;
    std::lock_guard l(m);
    const FT_Face f = face(bold);
    TextPicture p;
    if (!f || text.empty() || pixels <= 0 || FT_Set_Pixel_Sizes(f, 0, FT_UInt(pixels))) return p;
    const int above = int(f->size->metrics.ascender >> 6), tall = above - int(f->size->metrics.descender >> 6);
    for (const bool draw : {false, true}) {
        int x = 0;
        for (size_t i = 0; i < text.size();) {
            uint32_t c = uint8_t(text[i++]);  // (UTF-8)
            const int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
            if (more) c &= 0x3Fu >> more;
            for (int k = 0; k < more && i < text.size(); ++k) c = c << 6 | (uint8_t(text[i++]) & 0x3F);
            if (FT_Load_Char(f, c, draw ? FT_LOAD_RENDER : FT_LOAD_DEFAULT)) continue;
            const FT_GlyphSlot g = f->glyph;
            if (draw)
                for (int v = 0; v < int(g->bitmap.rows); ++v)
                    for (int u = 0; u < int(g->bitmap.width); ++u) {
                        const int at_x = x + g->bitmap_left + u, at_y = above - g->bitmap_top + v;
                        if (at_x < 0 || at_y < 0 || at_x >= p.w || at_y >= p.h) continue;
                        uint8_t& to = p.coverage[size_t(at_y) * size_t(p.w) + size_t(at_x)];
                        to = std::max(to, g->bitmap.buffer[v * g->bitmap.pitch + u]);
                    }
            x += int(g->advance.x >> 6);
        }
        if (!draw) p.w = x, p.h = tall, p.coverage.assign(size_t(std::max(0, p.w)) * size_t(p.h), 0);
    }
    return p;
}
}  // namespace d1::os
