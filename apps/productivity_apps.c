#include "apex_types.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_font.h"
#include "apex_icon.h"
#include "apex_wallpaper.h"
#include "apex_cm.h"
#include "apex_apps.h"

static BOOLEAN pt_in(LONG px, LONG py, LONG x, LONG y, LONG w, LONG h) {
    return (BOOLEAN)(px >= x && px < x + w && py >= y && py < y + h);
}

static void draw_cursor_prod(LONG mx, LONG my, uint32_t accent) {
    static const uint8_t cur[10] = { 0x80,0xC0,0xE0,0xF0,0xF8,0xFC,0xF0,0xD8,0x8C,0x0C };
    for (LONG r = 0; r < 10; ++r) {
        for (LONG c = 0; c < 8; ++c) {
            if (cur[r] & (0x80U >> c)) {
                EngFillRect(mx + c + 1, my + r + 1, 1, 1, 0xFF000000U);
                EngFillRect(mx + c, my + r, 1, 1, (c == 0) ? accent : 0xFFFFFFFFU);
            }
        }
    }
}

static void int_to_str(int32_t v, char *out, size_t max_len) {
    char tmp[32];
    size_t i = 0, p = 0;
    if (v < 0) {
        if (p + 1 < max_len) out[p++] = '-';
        v = -v;
    }
    if (v == 0) tmp[i++] = '0';
    while (v > 0 && i < 31) {
        tmp[i++] = (char)('0' + (v % 10));
        v /= 10;
    }
    while (i > 0 && p + 1 < max_len) out[p++] = tmp[--i];
    out[p] = '\0';
}

/* =========================================================================
 * 1. NOTEPAD — Interactive Multi-Line Text Editor
 * ========================================================================= */
#define NP_MAX_LINES 14
#define NP_MAX_COLS  68

void AppRunNotepad(PCSTR initial_title, PCSTR initial_text) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) return;

    char lines[NP_MAX_LINES][NP_MAX_COLS];
    for (int r = 0; r < NP_MAX_LINES; ++r) lines[r][0] = '\0';

    int cur_line = 0, cur_col = 0;
    if (initial_text) {
        for (PCSTR p = initial_text; *p && cur_line < NP_MAX_LINES; ++p) {
            if (*p == '\n') {
                cur_line++;
                cur_col = 0;
            } else if (cur_col + 1 < NP_MAX_COLS) {
                lines[cur_line][cur_col++] = *p;
                lines[cur_line][cur_col] = '\0';
            }
        }
    }

    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn = in->MouseButtons;

    for (;;) {
        const APEX_THEME *th = ThemeGetActive();
        LONG sw = (LONG)vm->Width, sh = (LONG)vm->Height;
        WallpaperRenderBackground(sw, sh);

        LONG wx = 90, wy = 64, ww = 620, wh = 430;
        EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
        EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
        EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

        EngFillGradientH(wx + 2, wy + 2, ww - 4, 24, th->TitleActiveLeft, th->TitleActiveRight);
        EngDrawIcon16(wx + 8, wy + 6, ApexIconEditor);
        EngDrawTextFont(wx + 28, wy + 8, initial_title ? initial_title : "Notepad - Untitled.txt",
                        ApexFontUiBold, th->TitleText);

        LONG cx = wx + ww - 24, cy = wy + 5;
        EngFillRect(cx, cy, 18, 18, th->ButtonBg);
        EngDrawRect(cx, cy, 18, 18, th->WindowBorderDark);
        EngDrawTextFont(cx + 5, cy + 2, "X", ApexFontUiBold, th->ButtonText);

        /* Toolbar */
        EngFillRect(wx + 8, wy + 30, 80, 22, th->ButtonBg);
        EngDrawRect(wx + 8, wy + 30, 80, 22, th->WindowBorderLight);
        EngDrawTextFont(wx + 22, wy + 34, "Clear", ApexFontUiRegular, th->ButtonText);
        EngDrawTextFont(wx + 104, wy + 34, "Type with keyboard | Enter=Newline | Esc=Close",
                        ApexFontUiRegular, th->ClientText);

        /* Editor Canvas */
        LONG ex = wx + 8, ey = wy + 58, ew = ww - 16, eh = wh - 66;
        EngFillRect(ex, ey, ew, eh, th->ClientBg);
        EngDrawRect(ex, ey, ew, eh, th->WindowBorderDark);

        for (int r = 0; r < NP_MAX_LINES; ++r) {
            EngDrawTextFont(ex + 10, ey + 10 + r * 22, lines[r], ApexFontMono, th->ClientText);
        }
        /* Caret */
        LONG caret_x = ex + 10 + EngMeasureTextWidth(lines[cur_line], ApexFontMono);
        LONG caret_y = ey + 10 + cur_line * 22;
        EngFillRect(caret_x, caret_y, 2, 16, th->AccentColor);

        draw_cursor_prod(in->MouseX, in->MouseY, th->AccentColor);

        if (in->KeyPending) {
            char k = in->LastKeyAscii;
            in->KeyPending = FALSE;
            if (k == 27) break;
            if (k == '\b') {
                if (cur_col > 0) {
                    lines[cur_line][--cur_col] = '\0';
                } else if (cur_line > 0) {
                    cur_line--;
                    cur_col = 0;
                    while (lines[cur_line][cur_col] != '\0') cur_col++;
                }
            } else if (k == '\n' || k == '\r') {
                if (cur_line + 1 < NP_MAX_LINES) {
                    cur_line++;
                    cur_col = 0;
                }
            } else if (k >= 32 && k <= 126 && cur_col + 1 < NP_MAX_COLS) {
                lines[cur_line][cur_col++] = k;
                lines[cur_line][cur_col] = '\0';
            }
        }

        BOOLEAN ldown = (in->MouseButtons & 1U) != 0;
        BOOLEAN prev_ldown = (prev_btn & 1U) != 0;
        if (ldown && !prev_ldown) {
            if (pt_in(in->MouseX, in->MouseY, cx, cy, 18, 18)) break;
            if (pt_in(in->MouseX, in->MouseY, wx + 8, wy + 30, 80, 22)) {
                for (int r = 0; r < NP_MAX_LINES; ++r) lines[r][0] = '\0';
                cur_line = 0; cur_col = 0;
            }
        }
        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("hlt");
    }
}

/* =========================================================================
 * 2. CALCULATOR — Interactive 4-Function Arithmetic
 * ========================================================================= */
void AppRunCalculator(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) return;

    int32_t acc = 0, cur = 0;
    char op = 0;
    BOOLEAN entering = TRUE;

    static const char *const kKeys[16] = {
        "7","8","9","/",
        "4","5","6","*",
        "1","2","3","-",
        "C","0","=","+"
    };

    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn = in->MouseButtons;

    for (;;) {
        const APEX_THEME *th = ThemeGetActive();
        LONG sw = (LONG)vm->Width, sh = (LONG)vm->Height;
        WallpaperRenderBackground(sw, sh);

        LONG wx = 260, wy = 110, ww = 280, wh = 340;
        EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
        EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
        EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

        EngFillGradientH(wx + 2, wy + 2, ww - 4, 24, th->TitleActiveLeft, th->TitleActiveRight);
        EngDrawIcon16(wx + 8, wy + 6, ApexIconCalculator);
        EngDrawTextFont(wx + 28, wy + 8, "Apex Calculator", ApexFontUiBold, th->TitleText);

        LONG cx = wx + ww - 24, cy = wy + 5;
        EngFillRect(cx, cy, 18, 18, th->ButtonBg);
        EngDrawRect(cx, cy, 18, 18, th->WindowBorderDark);
        EngDrawTextFont(cx + 5, cy + 2, "X", ApexFontUiBold, th->ButtonText);

        /* Display LCD */
        EngFillRect(wx + 14, wy + 38, ww - 28, 42, th->ClientBg);
        EngDrawRect(wx + 14, wy + 38, ww - 28, 42, th->AccentColor);
        char disp[32];
        int_to_str(entering ? cur : acc, disp, sizeof(disp));
        EngDrawTextFont(wx + 24, wy + 52, disp, ApexFontMono, th->ClientText);

        /* 4x4 Keypad */
        for (int i = 0; i < 16; ++i) {
            LONG bx = wx + 14 + (i % 4) * 64;
            LONG by = wy + 94 + (i / 4) * 58;
            EngFillRect(bx, by, 56, 48, th->ButtonBg);
            EngDrawRect(bx, by, 56, 48, th->WindowBorderLight);
            EngDrawTextFont(bx + 22, by + 16, kKeys[i], ApexFontUiBold, th->ButtonText);
        }

        draw_cursor_prod(in->MouseX, in->MouseY, th->AccentColor);

        char press = 0;
        if (in->KeyPending) {
            press = in->LastKeyAscii;
            in->KeyPending = FALSE;
            if (press == 27) break;
            if (press == '\r' || press == '\n') press = '=';
            if (press == 'c') press = 'C';
        }

        BOOLEAN ldown = (in->MouseButtons & 1U) != 0;
        BOOLEAN prev_ldown = (prev_btn & 1U) != 0;
        if (ldown && !prev_ldown) {
            if (pt_in(in->MouseX, in->MouseY, cx, cy, 18, 18)) break;
            for (int i = 0; i < 16; ++i) {
                LONG bx = wx + 14 + (i % 4) * 64;
                LONG by = wy + 94 + (i / 4) * 58;
                if (pt_in(in->MouseX, in->MouseY, bx, by, 56, 48)) {
                    press = kKeys[i][0];
                }
            }
        }

        if (press >= '0' && press <= '9') {
            if (!entering) { cur = 0; entering = TRUE; }
            if (cur < 99999999) cur = cur * 10 + (press - '0');
        } else if (press == 'C') {
            acc = 0; cur = 0; op = 0; entering = TRUE;
        } else if (press == '+' || press == '-' || press == '*' || press == '/' || press == '=') {
            if (op == 0) {
                acc = cur;
            } else if (op == '+') acc += cur;
            else if (op == '-')   acc -= cur;
            else if (op == '*')   acc *= cur;
            else if (op == '/' && cur != 0) acc /= cur;
            cur = 0;
            entering = FALSE;
            op = (press == '=') ? 0 : press;
        }

        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("hlt");
    }
}

/* =========================================================================
 * 3. REGEDIT — Live SYSTEM.HIV Registry Viewer
 * ========================================================================= */
void AppRunRegedit(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) return;

    static const char *const kKeys[4] = {
        "\\Registry\\Machine\\System\\CurrentControlSet\\Control",
        "\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Session Manager",
        "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\atapi",
        "\\Registry\\Machine\\System\\Setup"
    };
    static const char *const kValNames[4] = {
        "SystemStartOptions", "BootExecute", "ImagePath", "OsLoaderPath"
    };

    int sel = 0;
    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn = in->MouseButtons;

    for (;;) {
        const APEX_THEME *th = ThemeGetActive();
        LONG sw = (LONG)vm->Width, sh = (LONG)vm->Height;
        WallpaperRenderBackground(sw, sh);

        LONG wx = 60, wy = 68, ww = 680, wh = 420;
        EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
        EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
        EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

        EngFillGradientH(wx + 2, wy + 2, ww - 4, 24, th->TitleActiveLeft, th->TitleActiveRight);
        EngDrawIcon16(wx + 8, wy + 6, ApexIconRegedit);
        EngDrawTextFont(wx + 28, wy + 8, "Registry Editor - HKLM\\SYSTEM (APXH v1)", ApexFontUiBold, th->TitleText);

        LONG cx = wx + ww - 24, cy = wy + 5;
        EngFillRect(cx, cy, 18, 18, th->ButtonBg);
        EngDrawRect(cx, cy, 18, 18, th->WindowBorderDark);
        EngDrawTextFont(cx + 5, cy + 2, "X", ApexFontUiBold, th->ButtonText);

        EngFillRect(wx + 10, wy + 34, ww - 20, wh - 44, th->ClientBg);
        EngDrawRect(wx + 10, wy + 34, ww - 20, wh - 44, th->WindowBorderDark);

        for (int i = 0; i < 4; ++i) {
            LONG ry = wy + 46 + i * 36;
            BOOLEAN is_s = (i == sel);
            EngFillRect(wx + 18, ry, ww - 36, 28, is_s ? th->TitleActiveLeft : th->ButtonBg);
            EngDrawRect(wx + 18, ry, ww - 36, 28, is_s ? th->AccentColor : th->WindowBorderLight);
            EngDrawTextFont(wx + 26, ry + 7, kKeys[i], ApexFontMono, is_s ? th->TitleText : th->ButtonText);
        }

        char val_buf[128];
        val_buf[0] = '\0';
        ULONG vtype = 0, vlen = sizeof(val_buf) - 1U;
        if (!NT_SUCCESS(CmQueryValue(kKeys[sel], kValNames[sel], &vtype, val_buf, &vlen))) {
            const char *fb = "(Hive not mounted or value absent)";
            for (int j = 0; fb[j]; ++j) { val_buf[j] = fb[j]; val_buf[j + 1] = '\0'; }
        } else {
            val_buf[vlen] = '\0';
        }

        EngDrawTextFont(wx + 20, wy + 216, "Selected Value:", ApexFontUiBold, th->ClientText);
        EngDrawTextFont(wx + 20, wy + 240, kValNames[sel], ApexFontMono, th->AccentColor);
        EngDrawTextFont(wx + 20, wy + 264, val_buf, ApexFontMono, th->ClientText);

        draw_cursor_prod(in->MouseX, in->MouseY, th->AccentColor);

        if (in->KeyPending) {
            char k = in->LastKeyAscii;
            in->KeyPending = FALSE;
            if (k == 27) break;
        }
        BOOLEAN ldown = (in->MouseButtons & 1U) != 0;
        BOOLEAN prev_ldown = (prev_btn & 1U) != 0;
        if (ldown && !prev_ldown) {
            if (pt_in(in->MouseX, in->MouseY, cx, cy, 18, 18)) break;
            for (int i = 0; i < 4; ++i) {
                LONG ry = wy + 46 + i * 36;
                if (pt_in(in->MouseX, in->MouseY, wx + 18, ry, ww - 36, 28)) sel = i;
            }
        }
        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("hlt");
    }
}

/* =========================================================================
 * 4. PAINT — Mouse-Driven 32-Bit Canvas
 * ========================================================================= */
#define PAINT_W 280
#define PAINT_H 170
static uint32_t g_PaintCanvas[PAINT_W * PAINT_H];

void AppRunPaint(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) return;

    for (int i = 0; i < PAINT_W * PAINT_H; ++i) g_PaintCanvas[i] = 0xFFFFFFFFU;

    static const uint32_t kPalette[8] = {
        0xFF111827U, 0xFFDC2626U, 0xFF16A34AU, 0xFF2563EBU,
        0xFFEAB308U, 0xFF9333EAU, 0xFF06B6D4U, 0xFFFFFFFFU
    };
    uint32_t cur_color = kPalette[0];
    int brush_sz = 3;

    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn = in->MouseButtons;

    for (;;) {
        const APEX_THEME *th = ThemeGetActive();
        LONG sw = (LONG)vm->Width, sh = (LONG)vm->Height;
        WallpaperRenderBackground(sw, sh);

        LONG wx = 100, wy = 60, ww = 600, wh = 440;
        EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
        EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
        EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

        EngFillGradientH(wx + 2, wy + 2, ww - 4, 24, th->TitleActiveLeft, th->TitleActiveRight);
        EngDrawIcon16(wx + 8, wy + 6, ApexIconPaint);
        EngDrawTextFont(wx + 28, wy + 8, "Apex Paint - Canvas", ApexFontUiBold, th->TitleText);

        LONG cx = wx + ww - 24, cy = wy + 5;
        EngFillRect(cx, cy, 18, 18, th->ButtonBg);
        EngDrawRect(cx, cy, 18, 18, th->WindowBorderDark);
        EngDrawTextFont(cx + 5, cy + 2, "X", ApexFontUiBold, th->ButtonText);

        /* Palette swatches + Clear button */
        for (int i = 0; i < 8; ++i) {
            LONG sx = wx + 14 + i * 32;
            EngFillRect(sx, wy + 34, 26, 22, kPalette[i]);
            EngDrawRect(sx, wy + 34, 26, 22, (cur_color == kPalette[i]) ? th->AccentColor : th->WindowBorderDark);
        }
        EngFillRect(wx + 290, wy + 34, 72, 22, th->ButtonBg);
        EngDrawRect(wx + 290, wy + 34, 72, 22, th->WindowBorderLight);
        EngDrawTextFont(wx + 308, wy + 38, "Clear", ApexFontUiRegular, th->ButtonText);

        /* Blit 2x scaled canvas */
        LONG can_x = wx + 20, can_y = wy + 68;
        for (int py = 0; py < PAINT_H; ++py) {
            for (int px = 0; px < PAINT_W; ++px) {
                EngFillRect(can_x + px * 2, can_y + py * 2, 2, 2, g_PaintCanvas[py * PAINT_W + px]);
            }
        }
        EngDrawRect(can_x - 1, can_y - 1, PAINT_W * 2 + 2, PAINT_H * 2 + 2, th->WindowBorderDark);

        draw_cursor_prod(in->MouseX, in->MouseY, th->AccentColor);

        if (in->KeyPending) {
            char k = in->LastKeyAscii;
            in->KeyPending = FALSE;
            if (k == 27) break;
        }

        BOOLEAN ldown = (in->MouseButtons & 1U) != 0;
        BOOLEAN prev_ldown = (prev_btn & 1U) != 0;
        if (ldown) {
            if (!prev_ldown && pt_in(in->MouseX, in->MouseY, cx, cy, 18, 18)) break;
            if (!prev_ldown) {
                for (int i = 0; i < 8; ++i) {
                    if (pt_in(in->MouseX, in->MouseY, wx + 14 + i * 32, wy + 34, 26, 22)) {
                        cur_color = kPalette[i];
                    }
                }
                if (pt_in(in->MouseX, in->MouseY, wx + 290, wy + 34, 72, 22)) {
                    for (int i = 0; i < PAINT_W * PAINT_H; ++i) g_PaintCanvas[i] = 0xFFFFFFFFU;
                }
            }
            if (pt_in(in->MouseX, in->MouseY, can_x, can_y, PAINT_W * 2, PAINT_H * 2)) {
                int gx = (int)((in->MouseX - can_x) / 2);
                int gy = (int)((in->MouseY - can_y) / 2);
                for (int dy = -brush_sz; dy <= brush_sz; ++dy) {
                    for (int dx = -brush_sz; dx <= brush_sz; ++dx) {
                        int nx = gx + dx, ny = gy + dy;
                        if (nx >= 0 && nx < PAINT_W && ny >= 0 && ny < PAINT_H) {
                            g_PaintCanvas[ny * PAINT_W + nx] = cur_color;
                        }
                    }
                }
            }
        }
        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("hlt");
    }
}
