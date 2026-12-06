#include "apex_types.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_font.h"
#include "apex_icon.h"
#include "apex_wallpaper.h"
#include "apex_net.h"
#include "apex_apps.h"

static BOOLEAN pt_in(LONG px, LONG py, LONG x, LONG y, LONG w, LONG h) {
    return (BOOLEAN)(px >= x && px < x + w && py >= y && py < y + h);
}

static int str_eq(PCSTR a, PCSTR b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static void str_copy(char *dst, PCSTR src, size_t max_len) {
    size_t i = 0;
    if (src) {
        while (src[i] && i + 1 < max_len) { dst[i] = src[i]; i++; }
    }
    dst[i] = '\0';
}

typedef struct _WEB_LINK_RECT {
    LONG  X, Y, W, H;
    PCSTR TargetUrl;
} WEB_LINK_RECT;

static PCSTR get_page_html(PCSTR url) {
    if (str_eq(url, "apex://docs")) {
        return
            "<h1>Apex Technical Documentation</h1>"
            "<p>Apex OS v" APEX_VERSION_STRING " is a clean-room AMD64 Developer Preview (MIT).</p>"
            "<h2>Core Subsystems</h2>"
            "<li>Kernel: 4-level PML4 AMD64 (i386 frozen at v0.2.38c)</li>"
            "<li>Storage: FAT32 + TJF ($MFT USA fixups + ARIES WAL)</li>"
            "<li>Security: Portable SEH, ProbeForRead/Write, Guarded Pool</li>"
            "<li>Graphics: 800x600x32 BGA, DejaVu Fonts, Adwaita Icons</li>"
            "<a href=\"apex://home\">[Back to Apex Home]</a>"
            "<a href=\"apex://network\">[Inspect Network & Gateway]</a>";
    }
    if (str_eq(url, "apex://network") || str_eq(url, "http://10.0.2.2/")) {
        return
            "<h1>Apex Network & HTTP Diagnostics</h1>"
            "<p>Network Demo: Software loopback NDIS stub (no live internet)</p>"
            "<pre>IPv4 Address : 10.0.2.15 / 255.255.255.0</pre>"
            "<pre>Gateway      : 10.0.2.2 (QEMU SLIRP / ARP+ICMP)</pre>"
            "<p>Click below to send a live ARP/ICMP probe to the gateway:</p>"
            "<a href=\"apex://ping\">[Run Live ICMP Gateway Ping]</a>"
            "<a href=\"apex://home\">[Back to Apex Home]</a>";
    }
    if (str_eq(url, "apex://about")) {
        return
            "<h1>About Apex Web Browser</h1>"
            "<p>Built-in offline HTML demo viewer for Apex OS v" APEX_VERSION_STRING ".</p>"
            "<li>Supports h1, h2, p, li, pre, and clickable hyperlinks</li>"
            "<li>Rendered with FOSS DejaVu Sans, Bold, and Mono fonts</li>"
            "<a href=\"apex://home\">[Return to Start Page]</a>";
    }
    /* Default: apex://home */
    return
        "<h1>Welcome to Apex Web Browser</h1>"
        "<p>Offline built-in hypertext demo viewer for Apex OS v" APEX_VERSION_STRING ".</p>"
        "<h2>Quick Bookmarks</h2>"
        "<a href=\"apex://docs\">[Apex Architecture & Subsystem Docs]</a>"
        "<a href=\"apex://network\">[Network Stack & Gateway HTTP Probe]</a>"
        "<a href=\"apex://about\">[About Apex Browser]</a>"
        "<pre>Tip: Click any blue link or press Esc to close.</pre>";
}

static int render_html_page(PCSTR html, LONG vx, LONG vy, LONG vw, LONG vh,
                            const APEX_THEME *th,
                            WEB_LINK_RECT *links, int max_links) {
    LONG pen_y = vy + 12;
    int link_count = 0;
    PCSTR p = html;

    while (*p && pen_y < vy + vh - 20) {
        if (*p == '<') {
            p++;
            char tag[16];
            int ti = 0;
            while (*p && *p != '>' && *p != ' ' && ti < 15) tag[ti++] = *p++;
            tag[ti] = '\0';

            char href[64];
            href[0] = '\0';
            if (tag[0] == 'a' && tag[1] == '\0') {
                while (*p && *p != '>') {
                    if (p[0] == 'h' && p[1] == 'r' && p[2] == 'e' && p[3] == 'f' && p[4] == '=' && p[5] == '"') {
                        p += 6;
                        int hi = 0;
                        while (*p && *p != '"' && hi < 63) href[hi++] = *p++;
                        href[hi] = '\0';
                    }
                    if (*p && *p != '>') p++;
                }
            } else {
                while (*p && *p != '>') p++;
            }
            if (*p == '>') p++;

            /* Extract inner text until next '<' */
            char text[96];
            int ci = 0;
            while (*p && *p != '<' && ci < 95) text[ci++] = *p++;
            text[ci] = '\0';

            /* Skip closing tag </...> */
            if (*p == '<' && p[1] == '/') {
                while (*p && *p != '>') p++;
                if (*p == '>') p++;
            }

            if (str_eq(tag, "h1")) {
                EngDrawTextFont(vx + 16, pen_y, text, ApexFontUiBold, th->AccentColor);
                EngFillRect(vx + 16, pen_y + 18, vw - 32, 1, th->WindowBorderLight);
                pen_y += 28;
            } else if (str_eq(tag, "h2")) {
                EngDrawTextFont(vx + 16, pen_y, text, ApexFontUiBold, th->ClientText);
                pen_y += 24;
            } else if (str_eq(tag, "li")) {
                EngFillRect(vx + 22, pen_y + 6, 4, 4, th->AccentColor);
                EngDrawTextFont(vx + 32, pen_y, text, ApexFontUiRegular, th->ClientText);
                pen_y += 22;
            } else if (str_eq(tag, "pre")) {
                EngFillRect(vx + 16, pen_y - 2, vw - 32, 20, th->WindowFrameBg);
                EngDrawTextFont(vx + 22, pen_y + 1, text, ApexFontMono, th->ClientText);
                pen_y += 24;
            } else if (str_eq(tag, "a")) {
                LONG tw = EngMeasureTextWidth(text, ApexFontUiBold);
                EngDrawTextFont(vx + 20, pen_y, text, ApexFontUiBold, th->AccentColor);
                EngFillRect(vx + 20, pen_y + 16, tw, 1, th->AccentColor);
                if (link_count < max_links) {
                    links[link_count].X = vx + 18;
                    links[link_count].Y = pen_y - 2;
                    links[link_count].W = tw + 6;
                    links[link_count].H = 20;
                    if (str_eq(href, "apex://docs"))         links[link_count].TargetUrl = "apex://docs";
                    else if (str_eq(href, "apex://network")) links[link_count].TargetUrl = "apex://network";
                    else if (str_eq(href, "apex://about"))   links[link_count].TargetUrl = "apex://about";
                    else if (str_eq(href, "apex://ping"))    links[link_count].TargetUrl = "apex://ping";
                    else                                     links[link_count].TargetUrl = "apex://home";
                    link_count++;
                }
                pen_y += 26;
            } else {
                EngDrawTextFont(vx + 16, pen_y, text, ApexFontUiRegular, th->ClientText);
                pen_y += 22;
            }
        } else {
            p++;
        }
    }
    return link_count;
}

void AppRunWebBrowser(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) return;

    char cur_url[64];
    char prev_url[64];
    char status_msg[80];
    str_copy(cur_url, "apex://home", sizeof(cur_url));
    str_copy(prev_url, "apex://home", sizeof(prev_url));
    str_copy(status_msg, "Ready (Apex HTML Engine)", sizeof(status_msg));

    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn = in->MouseButtons;
    WEB_LINK_RECT links[8];
    int link_count = 0;
    LONG prev_mx = -1, prev_my = -1;
    BOOLEAN dirty = TRUE;

    for (;;) {
        const APEX_THEME *th = ThemeGetActive();
        LONG wx = 56, wy = 44, ww = 688, wh = 480;
        LONG cx = wx + ww - 24, cy = wy + 5;
        LONG ty = wy + 32;
        LONG cur_mx = in->MouseX, cur_my = in->MouseY;

        if (dirty) {
            LONG sw = (LONG)vm->Width, sh = (LONG)vm->Height;
            uint32_t *hw_fb = EngBeginFrame();
            WallpaperRenderBackground(sw, sh);
        EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
        EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
        EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

        /* Titlebar */
        EngFillGradientH(wx + 2, wy + 2, ww - 4, 24, th->TitleActiveLeft, th->TitleActiveRight);
        EngDrawIcon16(wx + 8, wy + 6, ApexIconBrowser);
        EngDrawTextFont(wx + 28, wy + 8, "Apex Web Browser", ApexFontUiBold, th->TitleText);

        EngFillRect(cx, cy, 18, 18, th->ButtonBg);
        EngDrawRect(cx, cy, 18, 18, th->WindowBorderDark);
        EngDrawTextFont(cx + 5, cy + 2, "X", ApexFontUiBold, th->ButtonText);

        /* Navigation Toolbar */
        EngFillRect(wx + 8, ty, 52, 24, th->ButtonBg);
        EngDrawRect(wx + 8, ty, 52, 24, th->WindowBorderLight);
        EngDrawTextFont(wx + 18, ty + 5, "Back", ApexFontUiRegular, th->ButtonText);

        EngFillRect(wx + 66, ty, 56, 24, th->ButtonBg);
        EngDrawRect(wx + 66, ty, 56, 24, th->WindowBorderLight);
        EngDrawTextFont(wx + 76, ty + 5, "Home", ApexFontUiRegular, th->ButtonText);

        /* Address Bar */
        EngFillRect(wx + 128, ty, ww - 136, 24, th->ClientBg);
        EngDrawRect(wx + 128, ty, ww - 136, 24, th->AccentColor);
        EngDrawTextFont(wx + 136, ty + 5, cur_url, ApexFontMono, th->ClientText);

        /* Viewport */
        LONG vx = wx + 8, vy = wy + 62, vw = ww - 16, vh = wh - 94;
        EngFillRect(vx, vy, vw, vh, th->ClientBg);
        EngDrawRect(vx, vy, vw, vh, th->WindowBorderDark);

        link_count = render_html_page(get_page_html(cur_url), vx, vy, vw, vh, th, links, 8);

        /* Status Bar */
        EngFillRect(wx + 8, wy + wh - 26, ww - 16, 20, th->ButtonBg);
        EngDrawRect(wx + 8, wy + wh - 26, ww - 16, 20, th->WindowBorderDark);
        EngDrawTextFont(wx + 16, wy + wh - 23, status_msg, ApexFontUiRegular, th->ButtonText);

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

        {
            char k = 0;
            BOOLEAN want_close = FALSE;
            if (Ps2PopLegacyAppKey(&k, &want_close) && (want_close || k == 27)) break;
        }

        BOOLEAN ldown = (in->MouseButtons & 1U) != 0;
        BOOLEAN prev_ldown = (prev_btn & 1U) != 0;
        if (ldown && !prev_ldown) {
            if (pt_in(in->MouseX, in->MouseY, cx, cy, 18, 18)) break;
            if (pt_in(in->MouseX, in->MouseY, wx + 8, ty, 52, 24)) {
                str_copy(cur_url, prev_url, sizeof(cur_url));
                str_copy(status_msg, "Navigated Back", sizeof(status_msg));
                dirty = TRUE;
            } else if (pt_in(in->MouseX, in->MouseY, wx + 66, ty, 56, 24)) {
                str_copy(prev_url, cur_url, sizeof(prev_url));
                str_copy(cur_url, "apex://home", sizeof(cur_url));
                str_copy(status_msg, "Loaded apex://home", sizeof(status_msg));
                dirty = TRUE;
            } else {
                for (int i = 0; i < link_count; ++i) {
                    if (pt_in(in->MouseX, in->MouseY, links[i].X, links[i].Y, links[i].W, links[i].H)) {
                        if (str_eq(links[i].TargetUrl, "apex://ping")) {
                            NetPingGateway();
                            str_copy(status_msg, "Sent ARP/ICMP probe to 10.0.2.2 (see COM1 log)", sizeof(status_msg));
                        } else {
                            str_copy(prev_url, cur_url, sizeof(prev_url));
                            str_copy(cur_url, links[i].TargetUrl, sizeof(cur_url));
                            str_copy(status_msg, cur_url, sizeof(status_msg));
                        }
                        dirty = TRUE;
                        break;
                    }
                }
            }
        }
        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("sti; hlt");
    }
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
}
