#include "apex_types.h"
#include "apex_ke.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_font.h"
#include "apex_icon.h"
#include "apex_wallpaper.h"
#include "apex_apps.h"

static BOOLEAN pt_in(LONG px, LONG py, LONG x, LONG y, LONG w, LONG h) {
    return (BOOLEAN)(px >= x && px < x + w && py >= y && py < y + h);
}

static uint32_t g_RngState = 0x1337A5E5U;
static uint32_t next_rand(void) {
    g_RngState = g_RngState * 1664525U + 1013904223U;
    return g_RngState;
}

static void u32_to_str(ULONG v, char *out, size_t max_len) {
    char tmp[16];
    size_t i = 0, p = 0;
    if (v == 0U) tmp[i++] = '0';
    while (v > 0U && i < 15U) {
        tmp[i++] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    while (i > 0U && p + 1U < max_len) out[p++] = tmp[--i];
    out[p] = '\0';
}

/* =========================================================================
 * 1. MINESWEEPER (9x9 Grid, 10 Mines, Flood-Fill, Flags)
 * ========================================================================= */
#define MS_N     9
#define MS_MINES 10

typedef struct _MS_CELL {
    uint8_t Mine;
    uint8_t Revealed;
    uint8_t Flagged;
    uint8_t Adj;
} MS_CELL;

static void ms_init(MS_CELL board[MS_N][MS_N]) {
    g_RngState ^= (uint32_t)KeQuerySystemTicks() + 0x9E3779B9U;
    for (int r = 0; r < MS_N; ++r)
        for (int c = 0; c < MS_N; ++c) {
            board[r][c].Mine = 0; board[r][c].Revealed = 0;
            board[r][c].Flagged = 0; board[r][c].Adj = 0;
        }
    int placed = 0;
    while (placed < MS_MINES) {
        int r = (int)(next_rand() % MS_N);
        int c = (int)(next_rand() % MS_N);
        if (!board[r][c].Mine) { board[r][c].Mine = 1; placed++; }
    }
    for (int r = 0; r < MS_N; ++r) {
        for (int c = 0; c < MS_N; ++c) {
            uint8_t cnt = 0;
            for (int dr = -1; dr <= 1; ++dr) {
                for (int dc = -1; dc <= 1; ++dc) {
                    int nr = r + dr, nc = c + dc;
                    if (nr >= 0 && nr < MS_N && nc >= 0 && nc < MS_N && board[nr][nc].Mine) cnt++;
                }
            }
            board[r][c].Adj = cnt;
        }
    }
}

static void ms_flood_reveal(MS_CELL board[MS_N][MS_N], int sr, int sc) {
    int q_r[MS_N * MS_N], q_c[MS_N * MS_N];
    int head = 0, tail = 0;
    q_r[tail] = sr; q_c[tail] = sc; tail++;
    while (head < tail) {
        int r = q_r[head], c = q_c[head]; head++;
        if (board[r][c].Revealed || board[r][c].Flagged) continue;
        board[r][c].Revealed = 1;
        if (board[r][c].Adj == 0 && !board[r][c].Mine) {
            for (int dr = -1; dr <= 1; ++dr) {
                for (int dc = -1; dc <= 1; ++dc) {
                    int nr = r + dr, nc = c + dc;
                    if (nr >= 0 && nr < MS_N && nc >= 0 && nc < MS_N &&
                        !board[nr][nc].Revealed && !board[nr][nc].Mine && tail < MS_N * MS_N) {
                        q_r[tail] = nr; q_c[tail] = nc; tail++;
                    }
                }
            }
        }
    }
}

static void run_minesweeper(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) return;

    MS_CELL board[MS_N][MS_N];
    ms_init(board);
    int state = 0; /* 0=playing, 1=won, 2=lost */
    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn = in->MouseButtons;
    LONG prev_mx = -1, prev_my = -1;
    BOOLEAN dirty = TRUE;

    for (;;) {
        const APEX_THEME *th = ThemeGetActive();
        LONG wx = 220, wy = 76, ww = 360, wh = 420;
        LONG cx = wx + ww - 24, cy = wy + 5;
        LONG gx = wx + 27, gy = wy + 72, cs = 34;
        LONG cur_mx = in->MouseX, cur_my = in->MouseY;
        if (dirty) {
            uint32_t *hw_fb = EngBeginFrame();
            WallpaperRenderBackground((LONG)vm->Width, (LONG)vm->Height);
        EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
        EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
        EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

        EngFillGradientH(wx + 2, wy + 2, ww - 4, 24, th->TitleActiveLeft, th->TitleActiveRight);
        EngDrawIcon16(wx + 8, wy + 6, ApexIconGames);
        EngDrawTextFont(wx + 28, wy + 8, "Apex Minesweeper", ApexFontUiBold, th->TitleText);

        EngFillRect(cx, cy, 18, 18, th->ButtonBg);
        EngDrawRect(cx, cy, 18, 18, th->WindowBorderDark);
        EngDrawTextFont(cx + 5, cy + 2, "X", ApexFontUiBold, th->ButtonText);

        PCSTR banner = (state == 1) ? "YOU WIN! All safe tiles cleared."
                     : (state == 2) ? "BOOM! Mine triggered."
                     : "L-Click: Reveal | R-Click: Flag";
        EngDrawTextFont(wx + 16, wy + 38, banner, ApexFontUiRegular, th->ClientText);

        EngFillRect(wx + ww - 104, wy + 34, 88, 24, th->ButtonBg);
        EngDrawRect(wx + ww - 104, wy + 34, 88, 24, th->AccentColor);
        EngDrawTextFont(wx + ww - 94, wy + 39, "New Game", ApexFontUiBold, th->ButtonText);

        for (int r = 0; r < MS_N; ++r) {
            for (int c = 0; c < MS_N; ++c) {
                LONG tx = gx + c * cs, ty = gy + r * cs;
                const MS_CELL *cell = &board[r][c];
                if (cell->Revealed) {
                    EngFillRect(tx, ty, cs - 2, cs - 2, cell->Mine ? 0xFFDC2626U : th->ClientBg);
                    EngDrawRect(tx, ty, cs - 2, cs - 2, th->WindowBorderDark);
                    if (cell->Mine) {
                        EngDrawTextFont(tx + 11, ty + 8, "*", ApexFontUiBold, 0xFFFFFFFFU);
                    } else if (cell->Adj > 0) {
                        char d[2] = { (char)('0' + cell->Adj), '\0' };
                        uint32_t nc = (cell->Adj == 1) ? 0xFF38BDF8U : (cell->Adj == 2) ? 0xFF22C55EU : 0xFFF59E0BU;
                        EngDrawTextFont(tx + 11, ty + 8, d, ApexFontUiBold, nc);
                    }
                } else {
                    EngFillRect(tx, ty, cs - 2, cs - 2, th->ButtonBg);
                    EngDrawRect(tx, ty, cs - 2, cs - 2, th->WindowBorderLight);
                    if (cell->Flagged) {
                        EngDrawTextFont(tx + 11, ty + 8, "F", ApexFontUiBold, 0xFFEF4444U);
                    }
                }
            }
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

        {
            char k = 0;
            BOOLEAN want_close = FALSE;
            if (Ps2PopLegacyAppKey(&k, &want_close) && (want_close || k == 27)) break;
        }

        BOOLEAN lclick = ((in->MouseButtons & 1U) != 0) && ((prev_btn & 1U) == 0);
        BOOLEAN rclick = ((in->MouseButtons & 2U) != 0) && ((prev_btn & 2U) == 0);
        if (lclick) {
            if (pt_in(in->MouseX, in->MouseY, cx, cy, 18, 18)) break;
            if (pt_in(in->MouseX, in->MouseY, wx + ww - 104, wy + 34, 88, 24)) {
                ms_init(board);
                state = 0;
                dirty = TRUE;
            } else if (state == 0 && pt_in(in->MouseX, in->MouseY, gx, gy, MS_N * cs, MS_N * cs)) {
                dirty = TRUE;
                int c = (int)((in->MouseX - gx) / cs);
                int r = (int)((in->MouseY - gy) / cs);
                if (!board[r][c].Flagged) {
                    if (board[r][c].Mine) {
                        board[r][c].Revealed = 1;
                        state = 2;
                    } else {
                        ms_flood_reveal(board, r, c);
                        int safe_left = 0;
                        for (int rr = 0; rr < MS_N; ++rr)
                            for (int cc = 0; cc < MS_N; ++cc)
                                if (!board[rr][cc].Mine && !board[rr][cc].Revealed) safe_left++;
                        if (safe_left == 0) state = 1;
                    }
                }
            }
        } else if (rclick && state == 0 && pt_in(in->MouseX, in->MouseY, gx, gy, MS_N * cs, MS_N * cs)) {
            int c = (int)((in->MouseX - gx) / cs);
            int r = (int)((in->MouseY - gy) / cs);
            if (!board[r][c].Revealed) { board[r][c].Flagged = !board[r][c].Flagged; dirty = TRUE; }
        }

        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("sti; hlt");
    }
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
}

/* =========================================================================
 * 2. SNAKE (24x16 Arcade Grid, PIT-Paced, W/A/S/D)
 * ========================================================================= */
#define SN_W 24
#define SN_H 16
#define SN_MAX (SN_W * SN_H)

static void run_snake(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) return;

    int sx[SN_MAX], sy[SN_MAX];
    int len = 4, dx = 1, dy = 0, score = 0;
    BOOLEAN dead = FALSE;
    for (int i = 0; i < len; ++i) { sx[i] = 10 - i; sy[i] = 8; }
    int fx = 16, fy = 8;
    ULONGLONG last_tick = KeQuerySystemTicks();

    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn = in->MouseButtons;
    LONG prev_mx = -1, prev_my = -1;
    BOOLEAN dirty = TRUE;

    for (;;) {
        const APEX_THEME *th = ThemeGetActive();
        LONG wx = 140, wy = 70, ww = 520, wh = 420;
        LONG cx = wx + ww - 24, cy = wy + 5;

        ULONGLONG now = KeQuerySystemTicks();
        if (!dead && (now - last_tick >= 14ULL)) {
            last_tick = now;
            dirty = TRUE;
            int nx = sx[0] + dx, ny = sy[0] + dy;
            if (nx < 0 || nx >= SN_W || ny < 0 || ny >= SN_H) {
                dead = TRUE;
            } else {
                for (int i = 0; i < len; ++i) {
                    if (sx[i] == nx && sy[i] == ny) { dead = TRUE; break; }
                }
            }
            if (!dead) {
                BOOLEAN ate = (nx == fx && ny == fy);
                if (ate && len < SN_MAX - 1) len++;
                for (int i = len - 1; i > 0; --i) { sx[i] = sx[i - 1]; sy[i] = sy[i - 1]; }
                sx[0] = nx; sy[0] = ny;
                if (ate) {
                    score += 10;
                    fx = (int)(next_rand() % SN_W);
                    fy = (int)(next_rand() % SN_H);
                }
            }
        }

        LONG cur_mx = in->MouseX, cur_my = in->MouseY;
        if (dirty) {
            uint32_t *hw_fb = EngBeginFrame();
            WallpaperRenderBackground((LONG)vm->Width, (LONG)vm->Height);
        EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
        EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
        EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

        EngFillGradientH(wx + 2, wy + 2, ww - 4, 24, th->TitleActiveLeft, th->TitleActiveRight);
        EngDrawIcon16(wx + 8, wy + 6, ApexIconGames);
        EngDrawTextFont(wx + 28, wy + 8, "Apex Snake - W/A/S/D to Steer", ApexFontUiBold, th->TitleText);

        EngFillRect(cx, cy, 18, 18, th->ButtonBg);
        EngDrawRect(cx, cy, 18, 18, th->WindowBorderDark);
        EngDrawTextFont(cx + 5, cy + 2, "X", ApexFontUiBold, th->ButtonText);

        char sc_buf[16];
        u32_to_str((ULONG)score, sc_buf, sizeof(sc_buf));
        EngDrawTextFont(wx + 16, wy + 38, "Score:", ApexFontUiBold, th->ClientText);
        EngDrawTextFont(wx + 68, wy + 38, sc_buf, ApexFontMono, th->AccentColor);
        if (dead) {
            EngDrawTextFont(wx + 160, wy + 38, "GAME OVER - Press R to Restart", ApexFontUiBold, 0xFFEF4444U);
        }

        LONG bx = wx + 20, by = wy + 68, cs = 20;
        EngFillRect(bx, by, SN_W * cs, SN_H * cs, 0xFF0A101EU);
        EngDrawRect(bx - 1, by - 1, SN_W * cs + 2, SN_H * cs + 2, th->AccentColor);

        EngFillRect(bx + fx * cs + 2, by + fy * cs + 2, cs - 4, cs - 4, 0xFFEF4444U);
        for (int i = 0; i < len; ++i) {
            uint32_t col = (i == 0) ? 0xFF38BDF8U : 0xFF22C55EU;
            EngFillRect(bx + sx[i] * cs + 1, by + sy[i] * cs + 1, cs - 2, cs - 2, col);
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
            if ((k == 'w' || k == 'W') && dy != 1)  { dx = 0; dy = -1; }
            if ((k == 's' || k == 'S') && dy != -1) { dx = 0; dy = 1; }
            if ((k == 'a' || k == 'A') && dx != 1)  { dx = -1; dy = 0; }
            if ((k == 'd' || k == 'D') && dx != -1) { dx = 1; dy = 0; }
            if (k == 'r' || k == 'R') {
                len = 4; dx = 1; dy = 0; score = 0; dead = FALSE;
                for (int i = 0; i < len; ++i) { sx[i] = 10 - i; sy[i] = 8; }
                dirty = TRUE;
            }
        }
        BOOLEAN lclick = ((in->MouseButtons & 1U) != 0) && ((prev_btn & 1U) == 0);
        if (lclick && pt_in(in->MouseX, in->MouseY, cx, cy, 18, 18)) break;

        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("sti; hlt");
    }
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
}

/* =========================================================================
 * 3. TIC-TAC-TOE (Interactive Mouse vs AI)
 * ========================================================================= */
static int ttt_check_win(const char b[9]) {
    static const int lines[8][3] = {
        {0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6}
    };
    for (int i = 0; i < 8; ++i) {
        char c = b[lines[i][0]];
        if (c != 0 && c == b[lines[i][1]] && c == b[lines[i][2]]) return (c == 'X') ? 1 : 2;
    }
    for (int i = 0; i < 9; ++i) if (b[i] == 0) return 0;
    return 3; /* Draw */
}

static void ttt_ai_move(char b[9]) {
    /* 1. Try winning move, 2. Block player win, 3. Take center, 4. First free */
    for (int pass = 0; pass < 2; ++pass) {
        char sym = (pass == 0) ? 'O' : 'X';
        int want = (pass == 0) ? 2 : 1;
        for (int i = 0; i < 9; ++i) {
            if (b[i] == 0) {
                b[i] = sym;
                if (ttt_check_win(b) == want) { b[i] = 'O'; return; }
                b[i] = 0;
            }
        }
    }
    if (b[4] == 0) { b[4] = 'O'; return; }
    for (int i = 0; i < 9; ++i) { if (b[i] == 0) { b[i] = 'O'; return; } }
}

static void run_tictactoe(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) return;

    char board[9];
    for (int i = 0; i < 9; ++i) board[i] = 0;
    int result = 0;
    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn = in->MouseButtons;
    LONG prev_mx = -1, prev_my = -1;
    BOOLEAN dirty = TRUE;

    for (;;) {
        const APEX_THEME *th = ThemeGetActive();
        LONG wx = 240, wy = 95, ww = 320, wh = 370;
        LONG cx = wx + ww - 24, cy = wy + 5;
        LONG gx = wx + 25, gy = wy + 76, cs = 90;
        LONG cur_mx = in->MouseX, cur_my = in->MouseY;
        if (dirty) {
            uint32_t *hw_fb = EngBeginFrame();
            WallpaperRenderBackground((LONG)vm->Width, (LONG)vm->Height);
        EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
        EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
        EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

        EngFillGradientH(wx + 2, wy + 2, ww - 4, 24, th->TitleActiveLeft, th->TitleActiveRight);
        EngDrawIcon16(wx + 8, wy + 6, ApexIconGames);
        EngDrawTextFont(wx + 28, wy + 8, "Apex Tic-Tac-Toe", ApexFontUiBold, th->TitleText);

        EngFillRect(cx, cy, 18, 18, th->ButtonBg);
        EngDrawRect(cx, cy, 18, 18, th->WindowBorderDark);
        EngDrawTextFont(cx + 5, cy + 2, "X", ApexFontUiBold, th->ButtonText);

        PCSTR msg = (result == 1) ? "You Win (X)!"
                  : (result == 2) ? "Apex AI Wins (O)!"
                  : (result == 3) ? "Draw Game!"
                  : "Your Turn (X)";
        EngDrawTextFont(wx + 20, wy + 40, msg, ApexFontUiBold, th->ClientText);

        EngFillRect(wx + ww - 104, wy + 34, 88, 24, th->ButtonBg);
        EngDrawRect(wx + ww - 104, wy + 34, 88, 24, th->AccentColor);
        EngDrawTextFont(wx + ww - 94, wy + 39, "New Round", ApexFontUiBold, th->ButtonText);

        for (int i = 0; i < 9; ++i) {
            LONG tx = gx + (i % 3) * cs, ty = gy + (i / 3) * cs;
            EngFillRect(tx, ty, cs - 6, cs - 6, th->ClientBg);
            EngDrawRect(tx, ty, cs - 6, cs - 6, th->WindowBorderDark);
            if (board[i] != 0) {
                char s[2] = { board[i], '\0' };
                uint32_t col = (board[i] == 'X') ? th->AccentColor : 0xFFEF4444U;
                EngDrawTextFont(tx + 36, ty + 34, s, ApexFontUiBold, col);
            }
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

        {
            char k = 0;
            BOOLEAN want_close = FALSE;
            if (Ps2PopLegacyAppKey(&k, &want_close) && (want_close || k == 27)) break;
        }
        BOOLEAN lclick = ((in->MouseButtons & 1U) != 0) && ((prev_btn & 1U) == 0);
        if (lclick) {
            if (pt_in(in->MouseX, in->MouseY, cx, cy, 18, 18)) break;
            if (pt_in(in->MouseX, in->MouseY, wx + ww - 104, wy + 34, 88, 24)) {
                for (int i = 0; i < 9; ++i) board[i] = 0;
                result = 0;
                dirty = TRUE;
            } else if (result == 0 && pt_in(in->MouseX, in->MouseY, gx, gy, cs * 3, cs * 3)) {
                dirty = TRUE;
                int c = (int)((in->MouseX - gx) / cs);
                int r = (int)((in->MouseY - gy) / cs);
                int idx = r * 3 + c;
                if (board[idx] == 0) {
                    board[idx] = 'X';
                    result = ttt_check_win(board);
                    if (result == 0) {
                        ttt_ai_move(board);
                        result = ttt_check_win(board);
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

/* =========================================================================
 * GAMES LAUNCHER HUB
 * ========================================================================= */
void AppRunGamesHub(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) return;

    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn = in->MouseButtons;

    static const char *const kNames[3] = {
        "1. Minesweeper  (9x9 Classic Grid & Flags)",
        "2. Snake Arcade (PIT-Paced W/A/S/D)",
        "3. Tic-Tac-Toe  (Mouse vs Tactical AI)"
    };

    LONG prev_mx = -1, prev_my = -1;
    BOOLEAN dirty = TRUE;

    for (;;) {
        const APEX_THEME *th = ThemeGetActive();
        LONG wx = 190, wy = 140, ww = 420, wh = 260;
        LONG cx = wx + ww - 24, cy = wy + 5;
        LONG cur_mx = in->MouseX, cur_my = in->MouseY;
        if (dirty) {
            uint32_t *hw_fb = EngBeginFrame();
            WallpaperRenderBackground((LONG)vm->Width, (LONG)vm->Height);
        EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
        EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
        EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

        EngFillGradientH(wx + 2, wy + 2, ww - 4, 24, th->TitleActiveLeft, th->TitleActiveRight);
        EngDrawIcon16(wx + 8, wy + 6, ApexIconGames);
        EngDrawTextFont(wx + 28, wy + 8, "Apex Classic Games Suite", ApexFontUiBold, th->TitleText);

        EngFillRect(cx, cy, 18, 18, th->ButtonBg);
        EngDrawRect(cx, cy, 18, 18, th->WindowBorderDark);
        EngDrawTextFont(cx + 5, cy + 2, "X", ApexFontUiBold, th->ButtonText);

        EngDrawTextFont(wx + 20, wy + 40, "Select a game to launch (or press 1-3, Esc):",
                        ApexFontUiRegular, th->ClientText);

        for (int i = 0; i < 3; ++i) {
            LONG by = wy + 72 + i * 54;
            EngFillRect(wx + 20, by, ww - 40, 42, th->ButtonBg);
            EngDrawRect(wx + 20, by, ww - 40, 42, th->AccentColor);
            EngDrawIcon24(wx + 30, by + 9, ApexIconGames);
            EngDrawTextFont(wx + 64, by + 13, kNames[i], ApexFontUiBold, th->ButtonText);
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
            if (k == '1') { run_minesweeper(); dirty = TRUE; }
            if (k == '2') { run_snake(); dirty = TRUE; }
            if (k == '3') { run_tictactoe(); dirty = TRUE; }
        }

        BOOLEAN lclick = ((in->MouseButtons & 1U) != 0) && ((prev_btn & 1U) == 0);
        if (lclick) {
            if (pt_in(in->MouseX, in->MouseY, cx, cy, 18, 18)) break;
            for (int i = 0; i < 3; ++i) {
                LONG by = wy + 72 + i * 54;
                if (pt_in(in->MouseX, in->MouseY, wx + 20, by, ww - 40, 42)) {
                    if (i == 0) { run_minesweeper(); dirty = TRUE; }
                    else if (i == 1) { run_snake(); dirty = TRUE; }
                    else if (i == 2) { run_tictactoe(); dirty = TRUE; }
                }
            }
        }
        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("sti; hlt");
    }
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
}
