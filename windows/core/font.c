#include "apex_types.h"
#include "apex_win32k.h"
#include "apex_font.h"
#include "apex_fonts_data.h"

static inline uint32_t alpha_blend_pixel(uint32_t dst_rgb, uint32_t fg_rgb, uint8_t alpha) {
    if (alpha == 0U) return dst_rgb;
    if (alpha == 255U) return fg_rgb;

    uint32_t inv = 255U - (uint32_t)alpha;
    uint32_t sr = (fg_rgb >> 16) & 0xFFU;
    uint32_t sg = (fg_rgb >> 8)  & 0xFFU;
    uint32_t sb =  fg_rgb        & 0xFFU;

    uint32_t dr = (dst_rgb >> 16) & 0xFFU;
    uint32_t dg = (dst_rgb >> 8)  & 0xFFU;
    uint32_t db =  dst_rgb        & 0xFFU;

    uint32_t or_c = (sr * alpha + dr * inv) / 255U;
    uint32_t og_c = (sg * alpha + dg * inv) / 255U;
    uint32_t ob_c = (sb * alpha + db * inv) / 255U;
    return 0xFF000000U | (or_c << 16) | (og_c << 8) | ob_c;
}

static const APEX_FONT_FACE *get_face(APEX_FONT_ID font_id) {
    if ((ULONG)font_id >= (ULONG)ApexFontCount) {
        return &g_ApexFontFaces[ApexFontUiRegular];
    }
    return &g_ApexFontFaces[font_id];
}

PCSTR EngGetFontName(APEX_FONT_ID font_id) {
    return get_face(font_id)->Name;
}

LONG EngMeasureTextWidth(PCSTR text, APEX_FONT_ID font_id) {
    if (!text) return 0;
    const APEX_FONT_FACE *face = get_face(font_id);
    LONG width = 0;
    while (*text) {
        uint8_t c = (uint8_t)(*text++);
        if (c < APEX_FONT_FIRST_CHAR || c > APEX_FONT_LAST_CHAR) c = '?';
        width += (LONG)face->Glyphs[c - APEX_FONT_FIRST_CHAR].Advance;
    }
    return width;
}

void EngDrawTextFont(LONG x, LONG y, PCSTR text, APEX_FONT_ID font_id, uint32_t fg_argb) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->Framebuffer || !text) return;

    const APEX_FONT_FACE *face = get_face(font_id);
    LONG pen_x = x;

    while (*text) {
        uint8_t c = (uint8_t)(*text++);
        if (c < APEX_FONT_FIRST_CHAR || c > APEX_FONT_LAST_CHAR) c = '?';
        const APEX_GLYPH_METRIC *g = &face->Glyphs[c - APEX_FONT_FIRST_CHAR];

        if (g->Width > 0U && g->Height > 0U) {
            const uint8_t *cov = face->Atlas + g->AtlasOffset;
            LONG gx = pen_x + (LONG)g->BearingX;
            LONG gy = y + (LONG)g->BearingY;

            for (LONG row = 0; row < (LONG)g->Height; ++row) {
                LONG py = gy + row;
                if (py < 0 || py >= (LONG)vm->Height) continue;
                uint32_t *dst_row = vm->Framebuffer + (py * (LONG)vm->Width);
                const uint8_t *src_row = cov + (row * (LONG)g->Width);

                for (LONG col = 0; col < (LONG)g->Width; ++col) {
                    LONG px = gx + col;
                    if (px < 0 || px >= (LONG)vm->Width) continue;
                    uint8_t alpha = src_row[col];
                    if (alpha > 0U) {
                        dst_row[px] = alpha_blend_pixel(dst_row[px], fg_argb, alpha);
                    }
                }
            }
        }
        pen_x += (LONG)g->Advance;
    }
}

void EngDrawTextFontBg(LONG x, LONG y, PCSTR text, APEX_FONT_ID font_id,
                       uint32_t fg_argb, uint32_t bg_argb) {
    if (!text) return;
    if (bg_argb != 0U) {
        const APEX_FONT_FACE *face = get_face(font_id);
        LONG w = EngMeasureTextWidth(text, font_id);
        if (w > 0) {
            EngFillRect(x, y, w, (LONG)face->LineHeight, bg_argb);
        }
    }
    EngDrawTextFont(x, y, text, font_id, fg_argb);
}
