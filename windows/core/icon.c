#include "apex_types.h"
#include "apex_win32k.h"
#include "apex_icon.h"
#include "apex_icons_data.h"

static inline uint32_t blend_argb(uint32_t dst_rgb, uint32_t src_argb) {
    uint32_t a = (src_argb >> 24) & 0xFFU;
    if (a == 0U) return dst_rgb;
    if (a == 255U) return 0xFF000000U | (src_argb & 0x00FFFFFFU);

    uint32_t inv = 255U - a;
    uint32_t sr = (src_argb >> 16) & 0xFFU;
    uint32_t sg = (src_argb >> 8)  & 0xFFU;
    uint32_t sb =  src_argb        & 0xFFU;

    uint32_t dr = (dst_rgb >> 16) & 0xFFU;
    uint32_t dg = (dst_rgb >> 8)  & 0xFFU;
    uint32_t db =  dst_rgb        & 0xFFU;

    uint32_t or_c = (sr * a + dr * inv) / 255U;
    uint32_t og_c = (sg * a + dg * inv) / 255U;
    uint32_t ob_c = (sb * a + db * inv) / 255U;
    return 0xFF000000U | (or_c << 16) | (og_c << 8) | ob_c;
}

static void draw_icon_square(LONG x, LONG y, LONG size, const uint32_t *pixels) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->Framebuffer || !pixels) return;

    for (LONG row = 0; row < size; ++row) {
        LONG py = y + row;
        if (py < 0 || py >= (LONG)vm->Height) continue;
        uint32_t *dst_row = vm->Framebuffer + (py * (LONG)vm->Width);
        const uint32_t *src_row = pixels + (row * size);
        for (LONG col = 0; col < size; ++col) {
            LONG px = x + col;
            if (px < 0 || px >= (LONG)vm->Width) continue;
            uint32_t src = src_row[col];
            if ((src >> 24) != 0U) {
                dst_row[px] = blend_argb(dst_row[px], src);
            }
        }
    }
}

void EngDrawIcon24(LONG x, LONG y, APEX_ICON_ID id) {
    if ((ULONG)id >= (ULONG)ApexIconCount) id = ApexIconComputer;
    draw_icon_square(x, y, 24, g_ApexIcons[id].Pixels24);
}

void EngDrawIcon16(LONG x, LONG y, APEX_ICON_ID id) {
    if ((ULONG)id >= (ULONG)ApexIconCount) id = ApexIconComputer;
    draw_icon_square(x, y, 16, g_ApexIcons[id].Pixels16);
}

PCSTR EngGetIconName(APEX_ICON_ID id) {
    if ((ULONG)id >= (ULONG)ApexIconCount) id = ApexIconComputer;
    return g_ApexIcons[id].Name;
}
