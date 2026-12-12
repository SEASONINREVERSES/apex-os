#include "apex_types.h"
#ifndef APEX_HOST_BUILD
#include "apex_win32k.h"
#endif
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

#ifndef APEX_HOST_BUILD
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
#endif /* !APEX_HOST_BUILD */

LONG EngGetFontLineHeight(APEX_FONT_ID font_id) {
    return (LONG)get_face(font_id)->LineHeight;
}

void EngDrawTextToBufferClipped(uint32_t *buf, LONG bw, LONG bh, BOOLEAN bottom_up,
                                LONG clip_x0, LONG clip_y0, LONG clip_x1, LONG clip_y1,
                                LONG x, LONG y, PCSTR text, APEX_FONT_ID font_id,
                                uint32_t fg_argb, uint32_t bg_argb) {
    if (!buf || !text || bw <= 0 || bh <= 0) return;
    if (clip_x0 < 0) clip_x0 = 0;
    if (clip_y0 < 0) clip_y0 = 0;
    if (clip_x1 > bw) clip_x1 = bw;
    if (clip_y1 > bh) clip_y1 = bh;
    if (clip_x1 <= clip_x0 || clip_y1 <= clip_y0) return;

    const APEX_FONT_FACE *face = get_face(font_id);
    if (bg_argb != 0U) {
        LONG tw = EngMeasureTextWidth(text, font_id);
        LONG th = (LONG)face->LineHeight;
        if (tw > 0 && th > 0) {
            LONG bx0 = (x < clip_x0) ? clip_x0 : x;
            LONG by0 = (y < clip_y0) ? clip_y0 : y;
            LONG bx1 = (x + tw > clip_x1) ? clip_x1 : (x + tw);
            LONG by1 = (y + th > clip_y1) ? clip_y1 : (y + th);
            uint32_t bg_op = bg_argb | 0xFF000000U;
            for (LONG py = by0; py < by1; ++py) {
                LONG row_i = bottom_up ? (bh - 1 - py) : py;
                uint32_t *dst_row = buf + ((size_t)row_i * (size_t)bw);
                for (LONG px = bx0; px < bx1; ++px) {
                    dst_row[px] = bg_op;
                }
            }
        }
    }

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
                if (py < clip_y0 || py >= clip_y1) continue;
                LONG row_i = bottom_up ? (bh - 1 - py) : py;
                uint32_t *dst_row = buf + ((size_t)row_i * (size_t)bw);
                const uint8_t *src_row = cov + (row * (LONG)g->Width);
                for (LONG col = 0; col < (LONG)g->Width; ++col) {
                    LONG px = gx + col;
                    if (px < clip_x0 || px >= clip_x1) continue;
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
