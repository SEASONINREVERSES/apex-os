#include "apex_types.h"
#include "apex_ke.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_font.h"
#include "apex_icon.h"
#include "apex_wallpaper.h"
#include "apex_apps.h"

static inline void outb_spk(uint16_t port, uint8_t val) {
    __asm__ __volatile__ ("outb %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint8_t inb_spk(uint16_t port) {
    uint8_t val;
    __asm__ __volatile__ ("inb %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static void speaker_set_freq(uint32_t hz) {
    if (hz < 40U || hz > 8000U) {
        uint8_t tmp = inb_spk(0x61U);
        outb_spk(0x61U, (uint8_t)(tmp & 0xFCU));
        return;
    }
    uint32_t div = 1193182U / hz;
    outb_spk(0x43U, 0xB6U);
    outb_spk(0x42U, (uint8_t)(div & 0xFFU));
    outb_spk(0x42U, (uint8_t)((div >> 8) & 0xFFU));
    uint8_t tmp = inb_spk(0x61U);
    if ((tmp & 3U) != 3U) {
        outb_spk(0x61U, (uint8_t)(tmp | 3U));
    }
}

static void speaker_mute(void) {
    uint8_t tmp = inb_spk(0x61U);
    outb_spk(0x61U, (uint8_t)(tmp & 0xFCU));
}

static BOOLEAN pt_in(LONG px, LONG py, LONG x, LONG y, LONG w, LONG h) {
    return (BOOLEAN)(px >= x && px < x + w && py >= y && py < y + h);
}

typedef struct _APEX_AUDIO_TRACK {
    PCSTR    Title;
    PCSTR    Artist;
    uint32_t Notes[16];
} APEX_AUDIO_TRACK;

static const APEX_AUDIO_TRACK g_Tracks[3] = {
    {
        "Apex Preview Theme", "PC Speaker Demo",
        { 262, 330, 392, 523, 392, 330, 294, 349, 440, 587, 440, 349, 330, 392, 494, 659 }
    },
    {
        "Classic Chime Suite", "System Startup Audio",
        { 330, 392, 494, 659, 587, 494, 440, 523, 659, 784, 659, 523, 440, 392, 330, 0 }
    },
    {
        "Retro Arcade Pulse", "8-Bit PIT Sequencer",
        { 440, 440, 523, 587, 659, 587, 523, 494, 440, 392, 440, 523, 659, 523, 440, 0 }
    }
};

void AppRunMediaPlayer(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) return;

    int track_idx = 0;
    BOOLEAN playing = TRUE;
    BOOLEAN muted   = FALSE;
    ULONG step = 0;
    ULONGLONG last_tick = KeQuerySystemTicks();

    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn = in->MouseButtons;
    LONG prev_mx = -1, prev_my = -1;
    BOOLEAN dirty = TRUE;

    for (;;) {
        const APEX_THEME *th = ThemeGetActive();
        LONG wx = 120, wy = 76, ww = 560, wh = 400;
        LONG cx = wx + ww - 24, cy = wy + 5;
        LONG by = wy + 248;

        /* Advance sequencer every 22 ticks */
        ULONGLONG now = KeQuerySystemTicks();
        if (playing && (now - last_tick >= 22ULL)) {
            last_tick = now;
            step = (step + 1U) & 15U;
            dirty = TRUE;
        }

        uint32_t cur_hz = playing ? g_Tracks[track_idx].Notes[step] : 0U;
        if (playing && !muted && cur_hz > 0U) {
            speaker_set_freq(cur_hz);
        } else {
            speaker_mute();
        }

        LONG cur_mx = in->MouseX, cur_my = in->MouseY;
        if (dirty) {
            LONG sw = (LONG)vm->Width, sh = (LONG)vm->Height;
            uint32_t *hw_fb = EngBeginFrame();
            WallpaperRenderBackground(sw, sh);
        EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
        EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
        EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

        EngFillGradientH(wx + 2, wy + 2, ww - 4, 24, th->TitleActiveLeft, th->TitleActiveRight);
        EngDrawIcon16(wx + 8, wy + 6, ApexIconMedia);
        EngDrawTextFont(wx + 28, wy + 8, "Apex Media Player - PIT Synth", ApexFontUiBold, th->TitleText);

        EngFillRect(cx, cy, 18, 18, th->ButtonBg);
        EngDrawRect(cx, cy, 18, 18, th->WindowBorderDark);
        EngDrawTextFont(cx + 5, cy + 2, "X", ApexFontUiBold, th->ButtonText);

        /* Spectrum Visualizer Pane */
        LONG vx = wx + 14, vy = wy + 38, vw = ww - 28, vh = 136;
        EngFillRect(vx, vy, vw, vh, 0xFF0A0F1AU);
        EngDrawRect(vx, vy, vw, vh, th->AccentColor);

        for (int b = 0; b < 16; ++b) {
            ULONG mag = 8U;
            if (playing && cur_hz > 0U) {
                ULONG dist = (ULONG)((b > (int)step) ? (b - (int)step) : ((int)step - b));
                mag = (cur_hz / 7U) + ((16U - dist) * 5U);
                if (mag > 110U) mag = 110U;
            }
            LONG bx = vx + 16 + b * 31;
            LONG by = vy + vh - 10 - (LONG)mag;
            EngFillGradientV(bx, by, 22, (LONG)mag, th->AccentColor, th->TitleActiveLeft);
        }

        /* Now Playing Info + Progress Bar */
        EngDrawTextFont(wx + 16, wy + 184, g_Tracks[track_idx].Title, ApexFontUiBold, th->ClientText);
        EngDrawTextFont(wx + 16, wy + 202, g_Tracks[track_idx].Artist, ApexFontUiRegular, th->ClientText);

        LONG pbx = wx + 16, pby = wy + 226, pbw = ww - 32;
        EngFillRect(pbx, pby, pbw, 10, th->ClientBg);
        EngDrawRect(pbx, pby, pbw, 10, th->WindowBorderDark);
        EngFillRect(pbx + 1, pby + 1, (LONG)((pbw - 2) * (step + 1U) / 16U), 8, th->AccentColor);

        /* Transport Buttons */
        static const char *const kBtnLabels[5] = { "Prev", "Play/Pause", "Stop", "Next", "Mute" };
        for (int i = 0; i < 5; ++i) {
            LONG bx = wx + 16 + i * 106;
            BOOLEAN hi = (i == 1 && playing) || (i == 4 && muted);
            EngFillRect(bx, by, 98, 28, hi ? th->TitleActiveLeft : th->ButtonBg);
            EngDrawRect(bx, by, 98, 28, hi ? th->AccentColor : th->WindowBorderLight);
            EngDrawTextFont(bx + 14, by + 7, kBtnLabels[i], ApexFontUiBold,
                            hi ? th->TitleText : th->ButtonText);
        }

        /* Playlist */
        for (int t = 0; t < 3; ++t) {
            LONG ty = wy + 292 + t * 32;
            BOOLEAN act = (t == track_idx);
            EngFillRect(wx + 16, ty, ww - 32, 26, act ? th->TitleActiveLeft : th->ClientBg);
            EngDrawRect(wx + 16, ty, ww - 32, 26, act ? th->AccentColor : th->WindowBorderDark);
            EngDrawTextFont(wx + 24, ty + 6, g_Tracks[t].Title,
                            act ? ApexFontUiBold : ApexFontUiRegular,
                            act ? th->TitleText : th->ClientText);
        }

            EngPresentFrame(hw_fb);
            cur_mx = in->MouseX;
            cur_my = in->MouseY;
            EngUpdateCursorOverlay(-1, -1, cur_mx, cur_my, th->AccentColor);
            prev_mx = cur_mx;
            prev_my = cur_my;
            dirty = FALSE;
        } else if (cur_mx != prev_mx || cur_my != prev_my) {
            if (!EngUpdateCursorOverlay(prev_mx, prev_my, cur_mx, cur_my, th->AccentColor)) {
                dirty = TRUE;
                continue;
            }
            prev_mx = cur_mx;
            prev_my = cur_my;
        }

        char k = 0;
        BOOLEAN want_close = FALSE;
        if (Ps2PopLegacyAppKey(&k, &want_close)) {
            if (want_close || k == 27) break;
            if (k == ' ') { playing = !playing; dirty = TRUE; }
            if (k == 'm' || k == 'M') { muted = !muted; dirty = TRUE; }
        }

        BOOLEAN ldown = (in->MouseButtons & 1U) != 0;
        BOOLEAN prev_ldown = (prev_btn & 1U) != 0;
        if (ldown && !prev_ldown) {
            if (pt_in(in->MouseX, in->MouseY, cx, cy, 18, 18)) break;

            for (int i = 0; i < 5; ++i) {
                LONG bx = wx + 16 + i * 106;
                if (pt_in(in->MouseX, in->MouseY, bx, by, 98, 28)) {
                    if (i == 0) { track_idx = (track_idx + 2) % 3; step = 0; }
                    else if (i == 1) { playing = !playing; }
                    else if (i == 2) { playing = FALSE; step = 0; }
                    else if (i == 3) { track_idx = (track_idx + 1) % 3; step = 0; }
                    else if (i == 4) { muted = !muted; }
                    dirty = TRUE;
                }
            }
            for (int t = 0; t < 3; ++t) {
                LONG ty = wy + 292 + t * 32;
                if (pt_in(in->MouseX, in->MouseY, wx + 16, ty, ww - 32, 26)) {
                    track_idx = t;
                    step = 0;
                    playing = TRUE;
                    dirty = TRUE;
                }
            }
        }
        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("sti; hlt");
    }

    speaker_mute();
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
}
