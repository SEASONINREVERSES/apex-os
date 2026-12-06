/*
 * apps/clock_app.c — Milestone 30.1 (v0.4.1)
 * Live MC146818 CMOS RTC reader, double-buffered analog/digital Clock & Date
 * app (pure integer math, zero SSE/floating-point), PIT stopwatch, and
 * Ctrl+Alt+Del secure-attention session dialog.
 */
#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_font.h"
#include "apex_icon.h"
#include "apex_apps.h"

#define CMOS_ADDR_PORT 0x70U
#define CMOS_DATA_PORT 0x71U

#ifdef __x86_64__
#define APEX_PIT_HZ 200U
#else
#define APEX_PIT_HZ 100U
#endif

static const int16_t kSin60[60] = {
       0,   27,   53,   79,  104,  128,  150,  171,  190,  207,  222,  234,
     243,  250,  255,  256,  255,  250,  243,  234,  222,  207,  190,  171,
     150,  128,  104,   79,   53,   27,    0,  -27,  -53,  -79, -104, -128,
    -150, -171, -190, -207, -222, -234, -243, -250, -255, -256, -255, -250,
    -243, -234, -222, -207, -190, -171, -150, -128, -104,  -79,  -53,  -27
};

static const int16_t kCos60[60] = {
     256,  255,  250,  243,  234,  222,  207,  190,  171,  150,  128,  104,
      79,   53,   27,    0,  -27,  -53,  -79, -104, -128, -150, -171, -190,
    -207, -222, -234, -243, -250, -255, -256, -255, -250, -243, -234, -222,
    -207, -190, -171, -150, -128, -104,  -79,  -53,  -27,    0,   27,   53,
      79,  104,  128,  150,  171,  190,  207,  222,  234,  243,  250,  255
};

static const char *kDayNames[7] = {
    "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
};

static uint8_t cmos_read_reg(uint8_t reg) {
    HalOutByte(CMOS_ADDR_PORT, (uint8_t)(reg & 0x7FU));
    HalIoWait();
    return HalInByte(CMOS_DATA_PORT);
}

static BOOLEAN cmos_wait_uip_clear(void) {
    for (ULONG i = 0; i < 10000U; ++i) {
        if ((cmos_read_reg(0x0AU) & 0x80U) == 0U) {
            return TRUE;
        }
    }
    return FALSE;
}

static uint8_t bcd_to_bin(uint8_t v) {
    return (uint8_t)(((v >> 4) * 10U) + (v & 0x0FU));
}

/* Sakamoto integer day-of-week (0=Sun .. 6=Sat) */
static UCHAR calc_weekday(USHORT y, UCHAR m, UCHAR d) {
    static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    int yy = (int)y;
    if (m < 1U || m > 12U) return 0U;
    if (m < 3U) yy -= 1;
    int w = (yy + yy / 4 - yy / 100 + yy / 400 + t[m - 1U] + (int)d) % 7;
    if (w < 0) w += 7;
    return (UCHAR)w;
}

void HalReadRtcTime(APEX_RTC_TIME *out) {
    if (!out) return;
    out->Year = 2026U;
    out->Month = 1U;
    out->Day = 1U;
    out->Weekday = 4U;
    out->Hour = 0U;
    out->Minute = 0U;
    out->Second = 0U;
    out->Valid = FALSE;

    uint8_t sec = 0, min = 0, hr = 0, day = 0, mon = 0, yr = 0, cen = 0;
    uint8_t s2 = 0, m2 = 0, h2 = 0, d2 = 0, mo2 = 0, y2 = 0, c2 = 0;
    BOOLEAN matched = FALSE;

    for (ULONG tries = 0; tries < 8U; ++tries) {
        if (!cmos_wait_uip_clear()) break;
        sec = cmos_read_reg(0x00U);
        min = cmos_read_reg(0x02U);
        hr  = cmos_read_reg(0x04U);
        day = cmos_read_reg(0x07U);
        mon = cmos_read_reg(0x08U);
        yr  = cmos_read_reg(0x09U);
        cen = cmos_read_reg(0x32U);

        if (!cmos_wait_uip_clear()) break;
        s2  = cmos_read_reg(0x00U);
        m2  = cmos_read_reg(0x02U);
        h2  = cmos_read_reg(0x04U);
        d2  = cmos_read_reg(0x07U);
        mo2 = cmos_read_reg(0x08U);
        y2  = cmos_read_reg(0x09U);
        c2  = cmos_read_reg(0x32U);

        if (sec == s2 && min == m2 && hr == h2 &&
            day == d2 && mon == mo2 && yr == y2 && cen == c2) {
            matched = TRUE;
            break;
        }
    }
    if (!matched) {
        return;
    }

    uint8_t reg_b = cmos_read_reg(0x0BU);
    BOOLEAN is_pm = ((hr & 0x80U) != 0U);
    uint8_t hr_raw = (uint8_t)(hr & 0x7FU);

    if ((reg_b & 0x04U) == 0U) {
        /* BCD mode */
        sec    = bcd_to_bin(sec);
        min    = bcd_to_bin(min);
        hr_raw = bcd_to_bin(hr_raw);
        day    = bcd_to_bin(day);
        mon    = bcd_to_bin(mon);
        yr     = bcd_to_bin(yr);
        cen    = bcd_to_bin(cen);
    }

    if ((reg_b & 0x02U) == 0U) {
        /* 12-hour mode -> convert to 24-hour */
        if (hr_raw == 12U) {
            hr_raw = is_pm ? 12U : 0U;
        } else if (is_pm) {
            hr_raw = (uint8_t)(hr_raw + 12U);
        }
    }

    USHORT full_year = (cen >= 19U && cen <= 21U)
                     ? (USHORT)((USHORT)cen * 100U + (USHORT)yr)
                     : (USHORT)(2000U + (USHORT)yr);

    if (mon < 1U || mon > 12U || day < 1U || day > 31U ||
        hr_raw >= 24U || min >= 60U || sec >= 60U) {
        return;
    }

    out->Year    = full_year;
    out->Month   = mon;
    out->Day     = day;
    out->Hour    = hr_raw;
    out->Minute  = min;
    out->Second  = sec;
    out->Weekday = calc_weekday(full_year, mon, day);
    out->Valid   = TRUE;
}

static BOOLEAN pt_in(LONG x, LONG y, LONG rx, LONG ry, LONG rw, LONG rh) {
    return (BOOLEAN)(x >= rx && x < rx + rw && y >= ry && y < ry + rh);
}

static void put_2d(char *dst, ULONG val) {
    ULONG v = val % 100U;
    dst[0] = (char)('0' + (v / 10U));
    dst[1] = (char)('0' + (v % 10U));
}

static void put_4d(char *dst, ULONG val) {
    dst[0] = (char)('0' + ((val / 1000U) % 10U));
    dst[1] = (char)('0' + ((val / 100U)  % 10U));
    dst[2] = (char)('0' + ((val / 10U)   % 10U));
    dst[3] = (char)('0' + (val % 10U));
}

static void draw_line_int(LONG x0, LONG y0, LONG x1, LONG y1, LONG thick, uint32_t col) {
    LONG dx = (x1 >= x0) ? (x1 - x0) : (x0 - x1);
    LONG dy = (y1 >= y0) ? (y1 - y0) : (y0 - y1);
    LONG sx = (x0 < x1) ? 1 : -1;
    LONG sy = (y0 < y1) ? 1 : -1;
    LONG err = dx - dy;
    LONG half = thick / 2;

    for (LONG step = 0; step < 512; ++step) {
        EngFillRect(x0 - half, y0 - half, thick, thick, col);
        if (x0 == x1 && y0 == y1) break;
        LONG e2 = err * 2;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx)  { err += dx; y0 += sy; }
    }
}

static void draw_filled_circle(LONG cx, LONG cy, LONG r, uint32_t fill, uint32_t rim) {
    LONG r2 = r * r;
    LONG inner = (r - 2) * (r - 2);
    for (LONG dy = -r; dy <= r; ++dy) {
        LONG dy2 = dy * dy;
        LONG row_start = -r;
        LONG row_end = r;
        while (row_start <= r && row_start * row_start + dy2 > r2) row_start++;
        while (row_end >= row_start && row_end * row_end + dy2 > r2) row_end--;
        if (row_start <= row_end) {
            EngFillRect(cx + row_start, cy + dy, row_end - row_start + 1, 1, rim);
        }
        LONG in_s = row_start;
        LONG in_e = row_end;
        while (in_s <= row_end && in_s * in_s + dy2 > inner) in_s++;
        while (in_e >= in_s && in_e * in_e + dy2 > inner) in_e--;
        if (in_s <= in_e) {
            EngFillRect(cx + in_s, cy + dy, in_e - in_s + 1, 1, fill);
        }
    }
}

static void draw_clock_face(LONG cx, LONG cy, LONG r, const APEX_RTC_TIME *rtc, const APEX_THEME *th) {
    draw_filled_circle(cx, cy, r, th->ClientBg, th->WindowBorderDark);
    draw_filled_circle(cx, cy, r - 3, th->ClientBg, th->AccentColor);

    /* 60 minute ticks and 12 bold hour ticks */
    for (int i = 0; i < 60; ++i) {
        BOOLEAN is_hr = ((i % 5) == 0);
        LONG r_out = r - 7;
        LONG r_in  = is_hr ? (r - 17) : (r - 11);
        LONG x0 = cx + ((LONG)kSin60[i] * r_in)  / 256;
        LONG y0 = cy - ((LONG)kCos60[i] * r_in)  / 256;
        LONG x1 = cx + ((LONG)kSin60[i] * r_out) / 256;
        LONG y1 = cy - ((LONG)kCos60[i] * r_out) / 256;
        draw_line_int(x0, y0, x1, y1, is_hr ? 2 : 1, is_hr ? th->ClientText : th->WindowBorderDark);
    }

    /* Cardinal hour numerals */
    EngDrawTextFont(cx - 8,     cy - r + 20, "12", ApexFontUiBold, th->ClientText);
    EngDrawTextFont(cx + r - 28, cy - 6,     "3",  ApexFontUiBold, th->ClientText);
    EngDrawTextFont(cx - 4,     cy + r - 33, "6",  ApexFontUiBold, th->ClientText);
    EngDrawTextFont(cx - r + 21, cy - 6,     "9",  ApexFontUiBold, th->ClientText);

    int hr_idx  = (int)(((rtc->Hour % 12U) * 5U + (rtc->Minute / 12U)) % 60U);
    int min_idx = (int)(rtc->Minute % 60U);
    int sec_idx = (int)(rtc->Second % 60U);

    /* Hour hand */
    draw_line_int(cx, cy,
                  cx + ((LONG)kSin60[hr_idx] * (r - 40)) / 256,
                  cy - ((LONG)kCos60[hr_idx] * (r - 40)) / 256,
                  4, th->ClientText);
    /* Minute hand */
    draw_line_int(cx, cy,
                  cx + ((LONG)kSin60[min_idx] * (r - 22)) / 256,
                  cy - ((LONG)kCos60[min_idx] * (r - 22)) / 256,
                  2, th->ClientText);
    /* Second hand */
    draw_line_int(cx - ((LONG)kSin60[sec_idx] * 14) / 256,
                  cy + ((LONG)kCos60[sec_idx] * 14) / 256,
                  cx + ((LONG)kSin60[sec_idx] * (r - 16)) / 256,
                  cy - ((LONG)kCos60[sec_idx] * (r - 16)) / 256,
                  1, th->AccentColor);

    /* Center pin */
    EngFillRect(cx - 3, cy - 3, 7, 7, th->AccentColor);
}

static void format_u32_dec(char *dst, SIZE_T max_len, ULONG val) {
    char tmp[12];
    int n = 0;
    if (val == 0U) {
        tmp[n++] = '0';
    } else {
        while (val > 0U && n < 11) {
            tmp[n++] = (char)('0' + (val % 10U));
            val /= 10U;
        }
    }
    SIZE_T p = 0;
    while (n > 0 && p + 1 < max_len) dst[p++] = tmp[--n];
    dst[p] = '\0';
}

void AppRunClockApp(void) {
    const APEX_THEME *th = ThemeGetActive();
    PINPUT_STATE in = Ps2GetInputState();
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();

    LONG wx = 120, wy = 82, ww = 560, wh = 408;
    LONG cx_btn = wx + ww - 24, cy_btn = wy + 5;
    LONG rx = wx + 266, rw = ww - 282;

    BOOLEAN use_12h     = FALSE;
    BOOLEAN sw_running  = FALSE;
    ULONGLONG sw_accum  = 0ULL;
    ULONGLONG sw_start  = 0ULL;
    ULONG last_sw_tenth = 0xFFFFFFFFU;

    APEX_RTC_TIME rtc;
    HalReadRtcTime(&rtc);
    int last_sec = rtc.Valid ? (int)rtc.Second : -1;
    ULONGLONG last_poll = KeQuerySystemTicks();

    BOOLEAN dirty = TRUE;
    BOOLEAN announced = FALSE;
    BOOLEAN running = TRUE;
    LONG prev_mx = -1, prev_my = -1;

    while (running) {
        ULONGLONG now = KeQuerySystemTicks();
        if (now - last_poll >= (ULONGLONG)(APEX_PIT_HZ / 10U)) {
            last_poll = now;
            APEX_RTC_TIME probe;
            HalReadRtcTime(&probe);
            int psec = probe.Valid ? (int)probe.Second : -1;
            if (psec != last_sec || probe.Minute != rtc.Minute || probe.Hour != rtc.Hour) {
                rtc = probe;
                last_sec = psec;
                dirty = TRUE;
            }
            if (sw_running) {
                ULONGLONG total_ticks = sw_accum + (now - sw_start);
                ULONG tenth = (ULONG)((total_ticks * 10ULL) / (ULONGLONG)APEX_PIT_HZ);
                if (tenth != last_sw_tenth) {
                    last_sw_tenth = tenth;
                    dirty = TRUE;
                }
            }
        }

        if (dirty) {
            uint32_t *hw_fb = EngBeginFrame();

            /* Dim shadow + window chrome */
            EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
            EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
            EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);
            EngFillRect(wx + 1, wy + 1, ww - 2, 1, th->WindowBorderLight);
            EngFillRect(wx + 1, wy + 1, 1, wh - 2, th->WindowBorderLight);

            /* Title bar */
            EngFillGradientH(wx + 3, wy + 3, ww - 6, 24, th->TitleActiveLeft, th->TitleActiveRight);
            EngDrawIcon16(wx + 8, wy + 7, ApexIconSystem);
            EngDrawTextFont(wx + 28, wy + 8, "Apex OS v" APEX_VERSION_STRING " - Clock & Date (UTC)", ApexFontUiBold, th->TitleText);
            EngFillRect(cx_btn, cy_btn, 18, 18, th->ButtonBg);
            EngDrawRect(cx_btn, cy_btn, 18, 18, th->WindowBorderDark);
            EngDrawText(cx_btn + 6, cy_btn + 5, "X", th->ButtonText, 0);

            /* Left card: Analog CMOS RTC face */
            EngFillRect(wx + 14, wy + 38, 240, 326, th->ClientBg);
            EngDrawRect(wx + 14, wy + 38, 240, 326, th->WindowBorderDark);
            EngDrawTextFont(wx + 28, wy + 48, "CMOS RTC (MC146818)", ApexFontUiBold, th->ClientText);
            draw_clock_face(wx + 134, wy + 196, 94, &rtc, th);
            EngDrawTextFont(wx + 74, wy + 332, rtc.Valid ? "Source: CMOS 0x70/71" : "RTC Read Pending", ApexFontUiRegular, th->WindowBorderDark);

            /* Right top card: Digital time & date */
            EngFillRect(rx, wy + 38, rw, 128, th->ClientBg);
            EngDrawRect(rx, wy + 38, rw, 128, th->WindowBorderDark);
            EngDrawTextFont(rx + 14, wy + 48, "Digital Time (UTC)", ApexFontUiBold, th->ClientText);

            char time_buf[32];
            if (rtc.Valid) {
                ULONG dh = rtc.Hour;
                if (use_12h) {
                    BOOLEAN pm = (dh >= 12U);
                    ULONG h12 = dh % 12U;
                    if (h12 == 0U) h12 = 12U;
                    put_2d(time_buf + 0, h12);
                    time_buf[2] = ':';
                    put_2d(time_buf + 3, rtc.Minute);
                    time_buf[5] = ':';
                    put_2d(time_buf + 6, rtc.Second);
                    time_buf[8] = ' ';
                    time_buf[9] = pm ? 'P' : 'A';
                    time_buf[10] = 'M';
                    time_buf[11] = ' ';
                    time_buf[12] = 'U';
                    time_buf[13] = 'T';
                    time_buf[14] = 'C';
                    time_buf[15] = '\0';
                } else {
                    put_2d(time_buf + 0, dh);
                    time_buf[2] = ':';
                    put_2d(time_buf + 3, rtc.Minute);
                    time_buf[5] = ':';
                    put_2d(time_buf + 6, rtc.Second);
                    time_buf[8] = ' ';
                    time_buf[9] = 'U';
                    time_buf[10] = 'T';
                    time_buf[11] = 'C';
                    time_buf[12] = '\0';
                }
            } else {
                time_buf[0] = '-'; time_buf[1] = '-'; time_buf[2] = ':';
                time_buf[3] = '-'; time_buf[4] = '-'; time_buf[5] = ':';
                time_buf[6] = '-'; time_buf[7] = '-'; time_buf[8] = '\0';
            }
            EngFillRect(rx + 14, wy + 70, rw - 28, 30, th->TaskbarBg);
            EngDrawRect(rx + 14, wy + 70, rw - 28, 30, th->AccentColor);
            EngDrawTextFont(rx + 28, wy + 78, time_buf, ApexFontMono, th->TaskbarText);

            char date_buf[32];
            put_4d(date_buf + 0, rtc.Year);
            date_buf[4] = '-';
            put_2d(date_buf + 5, rtc.Month);
            date_buf[7] = '-';
            put_2d(date_buf + 8, rtc.Day);
            date_buf[10] = ' ';
            date_buf[11] = '(';
            const char *dn = kDayNames[rtc.Weekday % 7U];
            date_buf[12] = dn[0];
            date_buf[13] = dn[1];
            date_buf[14] = dn[2];
            date_buf[15] = ')';
            date_buf[16] = '\0';
            EngDrawTextFont(rx + 14, wy + 110, date_buf, ApexFontUiRegular, th->ClientText);

            /* 12H/24H toggle button */
            EngFillRect(rx + 14, wy + 132, 124, 24, th->ButtonBg);
            EngDrawRect(rx + 14, wy + 132, 124, 24, th->WindowBorderDark);
            EngDrawTextFont(rx + 26, wy + 137, use_12h ? "Switch to 24H [T]" : "Switch to 12H [T]", ApexFontUiRegular, th->ButtonText);

            /* Right middle card: PIT Stopwatch */
            EngFillRect(rx, wy + 178, rw, 102, th->ClientBg);
            EngDrawRect(rx, wy + 178, rw, 102, th->WindowBorderDark);
            EngDrawTextFont(rx + 14, wy + 188, "Stopwatch (PIT Timer)", ApexFontUiBold, th->ClientText);

            ULONGLONG sw_ticks = sw_accum + (sw_running ? (now - sw_start) : 0ULL);
            ULONG sw_tenths = (ULONG)((sw_ticks * 10ULL) / (ULONGLONG)APEX_PIT_HZ);
            ULONG sw_d = sw_tenths % 10U;
            ULONG sw_s_tot = sw_tenths / 10U;
            ULONG sw_s = sw_s_tot % 60U;
            ULONG sw_m = (sw_s_tot / 60U) % 100U;
            char sw_buf[16];
            put_2d(sw_buf + 0, sw_m);
            sw_buf[2] = ':';
            put_2d(sw_buf + 3, sw_s);
            sw_buf[5] = '.';
            sw_buf[6] = (char)('0' + sw_d);
            sw_buf[7] = '\0';

            EngFillRect(rx + 14, wy + 210, rw - 28, 26, th->TaskbarBg);
            EngDrawRect(rx + 14, wy + 210, rw - 28, 26, th->WindowBorderDark);
            EngDrawTextFont(rx + 28, wy + 216, sw_buf, ApexFontMono, th->TaskbarText);

            EngFillRect(rx + 14, wy + 244, 118, 26, th->ButtonBg);
            EngDrawRect(rx + 14, wy + 244, 118, 26, th->AccentColor);
            EngDrawTextFont(rx + 26, wy + 250, sw_running ? "Pause [Space]" : "Start [Space]", ApexFontUiBold, th->ButtonText);

            EngFillRect(rx + 142, wy + 244, 96, 26, th->ButtonBg);
            EngDrawRect(rx + 142, wy + 244, 96, 26, th->WindowBorderDark);
            EngDrawTextFont(rx + 158, wy + 250, "Reset [R]", ApexFontUiRegular, th->ButtonText);

            /* Right bottom card: Uptime */
            EngFillRect(rx, wy + 292, rw, 72, th->ClientBg);
            EngDrawRect(rx, wy + 292, rw, 72, th->WindowBorderDark);
            EngDrawTextFont(rx + 14, wy + 302, "System Uptime", ApexFontUiBold, th->ClientText);

            ULONG up_s = (ULONG)(now / (ULONGLONG)APEX_PIT_HZ);
            char up_buf[32];
            put_2d(up_buf + 0, (up_s / 3600U) % 100U);
            up_buf[2] = ':';
            put_2d(up_buf + 3, (up_s / 60U) % 60U);
            up_buf[5] = ':';
            put_2d(up_buf + 6, up_s % 60U);
            up_buf[8] = ' ';
            up_buf[9] = '(';
            format_u32_dec(up_buf + 10, sizeof(up_buf) - 10, (ULONG)now);
            SIZE_T ulen = 0;
            while (up_buf[ulen] != '\0') ulen++;
            if (ulen + 7 < sizeof(up_buf)) {
                up_buf[ulen++] = ' '; up_buf[ulen++] = 't'; up_buf[ulen++] = 'i';
                up_buf[ulen++] = 'c'; up_buf[ulen++] = 'k'; up_buf[ulen++] = 's';
                up_buf[ulen++] = ')'; up_buf[ulen] = '\0';
            }
            EngDrawTextFont(rx + 14, wy + 324, up_buf, ApexFontMono, th->ClientText);
            EngDrawTextFont(rx + 14, wy + 344, "Timezone: UTC (no TZ offset table)", ApexFontUiRegular, th->WindowBorderDark);

            /* Status footer */
            EngFillRect(wx + 14, wy + 374, ww - 28, 22, th->ButtonBg);
            EngDrawRect(wx + 14, wy + 374, ww - 28, 22, th->WindowBorderLight);
            EngDrawTextFont(wx + 24, wy + 379, "T: 12H/24H   Space: Stopwatch   R: Reset   Esc / Alt+F4: Close", ApexFontUiRegular, th->ButtonText);

            if (hw_fb) {
                EngPresentFrame(hw_fb);
            }
            prev_mx = in->MouseX;
            prev_my = in->MouseY;
            EngUpdateCursorOverlay(-1, -1, prev_mx, prev_my, th->AccentColor);
            dirty = FALSE;

            if (!announced) {
                announced = TRUE;
                HalDisplayString("[SHELL] CLOCK_OPEN\n");
            }
        } else {
            LONG cur_mx = in->MouseX;
            LONG cur_my = in->MouseY;
            if (cur_mx != prev_mx || cur_my != prev_my) {
                if (!EngUpdateCursorOverlay(prev_mx, prev_my, cur_mx, cur_my, th->AccentColor)) {
                    dirty = TRUE;
                    continue;
                }
                prev_mx = cur_mx;
                prev_my = cur_my;
            }
        }

        if (Ps2HasSecureAttention()) {
            running = FALSE;
            break;
        }

        ULONG kind = 0U;
        while ((kind = Ps2PeekNextInputKind()) != 0U) {
            if (kind == 2U) {
                ULONG vk = 0, sc = 0;
                char k = 0;
                UCHAR mods = 0;
                if (!Ps2PopKeyEventEx(&vk, &sc, &k, &mods)) break;
                (void)sc;
                if ((vk == 0x1BU && (mods & PS2_MOD_CTRL) == 0U) ||
                    (vk == 0x73U && (mods & PS2_MOD_ALT) != 0U)) {
                    running = FALSE;
                    break;
                }
                if (k == 't' || k == 'T') {
                    use_12h = use_12h ? FALSE : TRUE;
                    dirty = TRUE;
                } else if (k == ' ' || vk == 0x20U) {
                    ULONGLONG tnow = KeQuerySystemTicks();
                    if (sw_running) {
                        sw_accum += (tnow - sw_start);
                        sw_running = FALSE;
                    } else {
                        sw_start = tnow;
                        sw_running = TRUE;
                    }
                    dirty = TRUE;
                } else if (k == 'r' || k == 'R') {
                    sw_running = FALSE;
                    sw_accum = 0ULL;
                    last_sw_tenth = 0xFFFFFFFFU;
                    dirty = TRUE;
                }
            } else if (kind == 1U) {
                LONG mx = 0, my = 0;
                UCHAR btn = 0, chg = 0;
                if (!Ps2PopMouseEvent(&mx, &my, &btn, &chg)) break;
                if ((chg & 1U) != 0U && (btn & 1U) != 0U) {
                    if (pt_in(mx, my, cx_btn, cy_btn, 18, 18)) {
                        running = FALSE;
                        break;
                    }
                    if (pt_in(mx, my, rx + 14, wy + 132, 124, 24)) {
                        use_12h = use_12h ? FALSE : TRUE;
                        dirty = TRUE;
                    } else if (pt_in(mx, my, rx + 14, wy + 244, 118, 26)) {
                        ULONGLONG tnow = KeQuerySystemTicks();
                        if (sw_running) {
                            sw_accum += (tnow - sw_start);
                            sw_running = FALSE;
                        } else {
                            sw_start = tnow;
                            sw_running = TRUE;
                        }
                        dirty = TRUE;
                    } else if (pt_in(mx, my, rx + 142, wy + 244, 96, 26)) {
                        sw_running = FALSE;
                        sw_accum = 0ULL;
                        last_sw_tenth = 0xFFFFFFFFU;
                        dirty = TRUE;
                    }
                }
            } else {
                break;
            }
        }
        if (!running) break;
        __asm__ __volatile__ ("sti; hlt");
    }

    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
}

/*
 * Ctrl+Alt+Del Secure-Attention Session Dialog
 * Returns: 0=Cancel, 1=System Info, 2=Clock, 3=Exit to Serial,
 *          4=Reboot (ACPI), 5=Shutdown (ACPI)
 */
int AppRunSecurityDialog(void) {
    const APEX_THEME *th = ThemeGetActive();
    PINPUT_STATE in = Ps2GetInputState();
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();

    LONG wx = 200, wy = 112, ww = 400, wh = 342;
    LONG cx_btn = wx + ww - 24, cy_btn = wy + 5;

    static const char *kLabels[5] = {
        "1.  System Info & About",
        "2.  Clock & Date (UTC)",
        "3.  Exit to Serial Shell",
        "4.  Reboot System (ACPI)",
        "5.  Shutdown System (ACPI)"
    };
    static const APEX_ICON_ID kIcons[5] = {
        ApexIconInfo,
        ApexIconSystem,
        ApexIconTerminal,
        ApexIconComputer,
        ApexIconPower
    };

    BOOLEAN dirty = TRUE;
    BOOLEAN announced = FALSE;
    int result = -1;
    LONG prev_mx = -1, prev_my = -1;

    while (result < 0) {
        if (dirty) {
            uint32_t *hw_fb = EngBeginFrame();

            EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
            EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
            EngDrawRect(wx, wy, ww, wh, th->AccentColor);
            EngFillRect(wx + 1, wy + 1, ww - 2, 1, th->WindowBorderLight);
            EngFillRect(wx + 1, wy + 1, 1, wh - 2, th->WindowBorderLight);

            EngFillGradientH(wx + 3, wy + 3, ww - 6, 24, th->TitleActiveLeft, th->TitleActiveRight);
            EngDrawIcon16(wx + 8, wy + 7, ApexIconPower);
            EngDrawTextFont(wx + 28, wy + 8, "Apex OS Security (Ctrl+Alt+Del)", ApexFontUiBold, th->TitleText);

            EngFillRect(cx_btn, cy_btn, 18, 18, th->ButtonBg);
            EngDrawRect(cx_btn, cy_btn, 18, 18, th->WindowBorderDark);
            EngDrawText(cx_btn + 6, cy_btn + 5, "X", th->ButtonText, 0);

            EngFillRect(wx + 14, wy + 38, ww - 28, 40, th->ClientBg);
            EngDrawRect(wx + 14, wy + 38, ww - 28, 40, th->WindowBorderDark);
            EngDrawTextFont(wx + 24, wy + 45, "Apex OS v" APEX_VERSION_STRING " (" APEX_PREVIEW_LABEL ")", ApexFontUiBold, th->ClientText);
            EngDrawTextFont(wx + 24, wy + 61, "Single-user live session - choose an action:", ApexFontUiRegular, th->WindowBorderDark);

            for (int i = 0; i < 5; ++i) {
                LONG by = wy + 92 + i * 38;
                EngFillRect(wx + 24, by, ww - 48, 30, th->ButtonBg);
                EngDrawRect(wx + 24, by, ww - 48, 30, (i >= 3) ? th->AccentColor : th->WindowBorderDark);
                EngDrawIcon16(wx + 34, by + 7, kIcons[i]);
                EngDrawTextFont(wx + 58, by + 9, kLabels[i], ApexFontUiBold, th->ButtonText);
            }

            LONG cancel_y = wy + 292;
            EngFillRect(wx + 140, cancel_y, 120, 28, th->ButtonBg);
            EngDrawRect(wx + 140, cancel_y, 120, 28, th->WindowBorderLight);
            EngDrawTextFont(wx + 164, cancel_y + 8, "Cancel [Esc]", ApexFontUiRegular, th->ButtonText);

            if (hw_fb) {
                EngPresentFrame(hw_fb);
            }
            prev_mx = in->MouseX;
            prev_my = in->MouseY;
            EngUpdateCursorOverlay(-1, -1, prev_mx, prev_my, th->AccentColor);
            dirty = FALSE;

            if (!announced) {
                announced = TRUE;
                HalDisplayString("[SHELL] CAD_MENU_OPEN\n");
            }
        } else {
            LONG cur_mx = in->MouseX;
            LONG cur_my = in->MouseY;
            if (cur_mx != prev_mx || cur_my != prev_my) {
                if (!EngUpdateCursorOverlay(prev_mx, prev_my, cur_mx, cur_my, th->AccentColor)) {
                    dirty = TRUE;
                    continue;
                }
                prev_mx = cur_mx;
                prev_my = cur_my;
            }
        }

        /* Pressing Ctrl+Alt+Del again while already inside the dialog cancels harmlessly */
        if (Ps2ConsumeSecureAttention()) {
            result = 0;
            break;
        }

        ULONG kind = 0U;
        while ((kind = Ps2PeekNextInputKind()) != 0U) {
            if (kind == 2U) {
                ULONG vk = 0, sc = 0;
                char k = 0;
                UCHAR mods = 0;
                if (!Ps2PopKeyEventEx(&vk, &sc, &k, &mods)) break;
                (void)sc;
                if ((vk == 0x1BU && (mods & PS2_MOD_CTRL) == 0U) ||
                    (vk == 0x73U && (mods & PS2_MOD_ALT) != 0U)) {
                    result = 0;
                    break;
                }
                if (k >= '1' && k <= '5') {
                    result = (int)(k - '0');
                    break;
                }
            } else if (kind == 1U) {
                LONG mx = 0, my = 0;
                UCHAR btn = 0, chg = 0;
                if (!Ps2PopMouseEvent(&mx, &my, &btn, &chg)) break;
                if ((chg & 1U) != 0U && (btn & 1U) != 0U) {
                    if (pt_in(mx, my, cx_btn, cy_btn, 18, 18) ||
                        pt_in(mx, my, wx + 140, wy + 292, 120, 28)) {
                        result = 0;
                        break;
                    }
                    for (int i = 0; i < 5; ++i) {
                        LONG by = wy + 92 + i * 38;
                        if (pt_in(mx, my, wx + 24, by, ww - 48, 30)) {
                            result = i + 1;
                            break;
                        }
                    }
                }
            } else {
                break;
            }
        }
        if (result >= 0) break;
        __asm__ __volatile__ ("sti; hlt");
    }

    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
    return result;
}
