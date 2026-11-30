#ifndef APEX_FONT_H
#define APEX_FONT_H

#include "apex_types.h"

#define APEX_FONT_FIRST_CHAR 0x20U
#define APEX_FONT_LAST_CHAR  0x7EU
#define APEX_FONT_NUM_GLYPHS (APEX_FONT_LAST_CHAR - APEX_FONT_FIRST_CHAR + 1U)

typedef enum _APEX_FONT_ID {
    ApexFontUiRegular = 0,
    ApexFontUiBold    = 1,
    ApexFontMono      = 2,
    ApexFontCount     = 3
} APEX_FONT_ID;

typedef struct _APEX_GLYPH_METRIC {
    uint8_t  Width;
    uint8_t  Height;
    int8_t   BearingX;
    int8_t   BearingY;
    uint16_t Advance;
    uint32_t AtlasOffset;
} APEX_GLYPH_METRIC;

typedef struct _APEX_FONT_FACE {
    PCSTR                    Name;
    uint32_t                 PixelSize;
    uint32_t                 Ascent;
    uint32_t                 LineHeight;
    const APEX_GLYPH_METRIC *Glyphs;
    const uint8_t           *Atlas;
} APEX_FONT_FACE;

void  EngDrawTextFont(LONG x, LONG y, PCSTR text, APEX_FONT_ID font_id, uint32_t fg_argb);
void  EngDrawTextFontBg(LONG x, LONG y, PCSTR text, APEX_FONT_ID font_id, uint32_t fg_argb, uint32_t bg_argb);
LONG  EngMeasureTextWidth(PCSTR text, APEX_FONT_ID font_id);
PCSTR EngGetFontName(APEX_FONT_ID font_id);

#endif /* APEX_FONT_H */
