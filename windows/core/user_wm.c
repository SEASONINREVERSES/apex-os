#include "apex_types.h"
#include "apex_gdi_user.h"

/* Clean-room MIT USER window manager & message queue foundation (M33):
 *   - Parent/child window hierarchy with recursive teardown
 *   - Z-order occlusion clipping (UserWmComputeVisibleRegion)
 *   - Top-to-bottom hit testing + mouse capture routing
 *   - Keyboard focus transitions (WM_KILLFOCUS / WM_SETFOCUS)
 *   - InvalidateRect / BeginPaint / EndPaint damage coalescing
 *   - Bounded FIFO message queue with WM_TIMER coalescing */

static APEX_USER_WND g_WmWnds[APEX_USER_MAX_WINDOWS];
static APEX_USER_MSG g_WmQueue[APEX_USER_MSG_QUEUE_CAP];
static ULONG         g_WmQHead      = 0U;
static ULONG         g_WmQTail      = 0U;
static ULONG         g_WmQCount     = 0U;
static ULONG         g_WmNextHwnd   = 0x2000U;
static ULONG         g_WmNextZ      = 1U;
static ULONG         g_WmFocusHwnd  = 0U;
static ULONG         g_WmCaptureHwnd = 0U;
static ULONG         g_WmScreenW    = 800U;
static ULONG         g_WmScreenH    = 600U;
static ULONG         g_WmTick       = 1U;

static APEX_USER_WND *find_wnd(ULONG hwnd) {
    if (hwnd == 0U) return NULL;
    for (ULONG i = 0U; i < APEX_USER_MAX_WINDOWS; ++i) {
        if (g_WmWnds[i].InUse && g_WmWnds[i].Hwnd == hwnd) return &g_WmWnds[i];
    }
    return NULL;
}

static void copy_title(char *dst, SIZE_T cap, const char *src) {
    if (!dst || cap == 0U) return;
    if (!src) { dst[0] = '\0'; return; }
    SIZE_T i = 0U;
    while (i + 1U < cap && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

static BOOLEAN is_effectively_visible(const APEX_USER_WND *w) {
    ULONG guard = 0U;
    while (w && guard < APEX_USER_MAX_WINDOWS) {
        if (!(w->Style & APEX_WS_VISIBLE)) return FALSE;
        if (w->ParentHwnd == 0U) return TRUE;
        w = find_wnd(w->ParentHwnd);
        guard++;
    }
    return FALSE;
}

void UserWmInit(ULONG screen_w, ULONG screen_h) {
    for (ULONG i = 0U; i < APEX_USER_MAX_WINDOWS; ++i) {
        g_WmWnds[i].InUse = FALSE;
        g_WmWnds[i].Hwnd  = 0U;
    }
    g_WmQHead       = 0U;
    g_WmQTail       = 0U;
    g_WmQCount      = 0U;
    g_WmNextHwnd    = 0x2000U;
    g_WmNextZ       = 1U;
    g_WmFocusHwnd   = 0U;
    g_WmCaptureHwnd = 0U;
    g_WmScreenW     = (screen_w > 0U) ? screen_w : 800U;
    g_WmScreenH     = (screen_h > 0U) ? screen_h : 600U;
    g_WmTick        = 1U;
}

ULONG UserWmCreateWindow(ULONG parent_hwnd, const char *title, ULONG style,
                         LONG x, LONG y, LONG w, LONG h, uint32_t bg_color) {
    if (w <= 0 || h <= 0) return 0U;
    if (parent_hwnd != 0U && !find_wnd(parent_hwnd)) return 0U;

    ULONG slot = APEX_USER_MAX_WINDOWS;
    for (ULONG i = 0U; i < APEX_USER_MAX_WINDOWS; ++i) {
        if (!g_WmWnds[i].InUse) { slot = i; break; }
    }
    if (slot >= APEX_USER_MAX_WINDOWS) return 0U;

    APEX_USER_WND *wnd = &g_WmWnds[slot];
    wnd->Hwnd       = g_WmNextHwnd++;
    wnd->InUse      = TRUE;
    wnd->ParentHwnd = parent_hwnd;
    wnd->Style      = style | ((parent_hwnd != 0U) ? APEX_WS_CHILD : 0U);
    wnd->ZOrder     = g_WmNextZ++;
    wnd->Rect.Left  = x;
    wnd->Rect.Top   = y;
    wnd->Rect.Right = x + w;
    wnd->Rect.Bottom = y + h;
    wnd->DirtyRect  = wnd->Rect;
    wnd->HasDirty   = (style & APEX_WS_VISIBLE) ? TRUE : FALSE;
    wnd->InPaint    = FALSE;
    wnd->BgColor    = bg_color;
    copy_title(wnd->Title, sizeof(wnd->Title), title);

    UserWmPostMessage(wnd->Hwnd, APEX_WM_CREATE, 0ULL, 0LL);
    return wnd->Hwnd;
}

BOOLEAN UserWmDestroyWindow(ULONG hwnd) {
    APEX_USER_WND *wnd = find_wnd(hwnd);
    if (!wnd) return FALSE;

    /* Recursively destroy child windows first */
    for (ULONG i = 0U; i < APEX_USER_MAX_WINDOWS; ++i) {
        if (g_WmWnds[i].InUse && g_WmWnds[i].ParentHwnd == hwnd) {
            UserWmDestroyWindow(g_WmWnds[i].Hwnd);
        }
    }

    if (g_WmFocusHwnd == hwnd) {
        UserWmPostMessage(hwnd, APEX_WM_KILLFOCUS, 0ULL, 0LL);
        g_WmFocusHwnd = 0U;
    }
    if (g_WmCaptureHwnd == hwnd) {
        g_WmCaptureHwnd = 0U;
    }
    UserWmPostMessage(hwnd, APEX_WM_DESTROY, 0ULL, 0LL);
    wnd->InUse = FALSE;
    wnd->Hwnd  = 0U;
    return TRUE;
}

BOOLEAN UserWmShowWindow(ULONG hwnd, BOOLEAN visible) {
    APEX_USER_WND *wnd = find_wnd(hwnd);
    if (!wnd) return FALSE;
    if (visible) {
        wnd->Style |= APEX_WS_VISIBLE;
        UserWmInvalidateRect(hwnd, NULL);
    } else {
        wnd->Style &= ~APEX_WS_VISIBLE;
        if (g_WmFocusHwnd == hwnd) g_WmFocusHwnd = 0U;
        if (g_WmCaptureHwnd == hwnd) g_WmCaptureHwnd = 0U;
    }
    return TRUE;
}

BOOLEAN UserWmMoveWindow(ULONG hwnd, LONG x, LONG y, LONG w, LONG h) {
    APEX_USER_WND *wnd = find_wnd(hwnd);
    if (!wnd || w <= 0 || h <= 0) return FALSE;
    LONG dx = x - wnd->Rect.Left;
    LONG dy = y - wnd->Rect.Top;
    wnd->Rect.Left   = x;
    wnd->Rect.Top    = y;
    wnd->Rect.Right  = x + w;
    wnd->Rect.Bottom = y + h;

    /* Shift direct children with parent */
    for (ULONG i = 0U; i < APEX_USER_MAX_WINDOWS; ++i) {
        if (g_WmWnds[i].InUse && g_WmWnds[i].ParentHwnd == hwnd) {
            g_WmWnds[i].Rect.Left   += dx;
            g_WmWnds[i].Rect.Right  += dx;
            g_WmWnds[i].Rect.Top    += dy;
            g_WmWnds[i].Rect.Bottom += dy;
        }
    }

    UserWmInvalidateRect(hwnd, NULL);
    UserWmPostMessage(hwnd, APEX_WM_MOVE, 0ULL, ((int64_t)(uint32_t)y << 16) | ((uint32_t)x & 0xFFFFU));
    UserWmPostMessage(hwnd, APEX_WM_SIZE, 0ULL, ((int64_t)(uint32_t)h << 16) | ((uint32_t)w & 0xFFFFU));
    return TRUE;
}

BOOLEAN UserWmBringToTop(ULONG hwnd) {
    APEX_USER_WND *wnd = find_wnd(hwnd);
    if (!wnd) return FALSE;
    wnd->ZOrder = g_WmNextZ++;
    /* Bring direct children above parent so they stay visible */
    for (ULONG i = 0U; i < APEX_USER_MAX_WINDOWS; ++i) {
        if (g_WmWnds[i].InUse && g_WmWnds[i].ParentHwnd == hwnd) {
            g_WmWnds[i].ZOrder = g_WmNextZ++;
        }
    }
    UserWmInvalidateRect(hwnd, NULL);
    return TRUE;
}

const APEX_USER_WND *UserWmGetWindow(ULONG hwnd) {
    return find_wnd(hwnd);
}

ULONG UserWmGetWindowCount(void) {
    ULONG cnt = 0U;
    for (ULONG i = 0U; i < APEX_USER_MAX_WINDOWS; ++i) {
        if (g_WmWnds[i].InUse) cnt++;
    }
    return cnt;
}

/* Compute screen-space visible region of hwnd:
 * Start with hwnd->Rect clipped to screen (and parent if child), then subtract
 * every visible window with a strictly higher ZOrder (plus visible children if
 * WS_CLIPCHILDREN is set). */
BOOLEAN UserWmComputeVisibleRegion(ULONG hwnd, APEX_REGION *out_rgn) {
    if (!out_rgn) return FALSE;
    APEX_USER_WND *wnd = find_wnd(hwnd);
    if (!wnd || !is_effectively_visible(wnd)) {
        GdiRgnSetEmpty(out_rgn);
        return FALSE;
    }

    GdiRgnSetRect(out_rgn, wnd->Rect.Left, wnd->Rect.Top, wnd->Rect.Right, wnd->Rect.Bottom);
    GDI_RECT scr = { 0, 0, (LONG)g_WmScreenW, (LONG)g_WmScreenH };
    GdiRgnIntersectRect(out_rgn, &scr);

    if (wnd->ParentHwnd != 0U) {
        APEX_USER_WND *p = find_wnd(wnd->ParentHwnd);
        if (p) GdiRgnIntersectRect(out_rgn, &p->Rect);
    }

    for (ULONG i = 0U; i < APEX_USER_MAX_WINDOWS; ++i) {
        const APEX_USER_WND *other = &g_WmWnds[i];
        if (!other->InUse || other->Hwnd == hwnd || !is_effectively_visible(other)) continue;

        /* Skip own children unless WS_CLIPCHILDREN is set */
        if (other->ParentHwnd == hwnd && !(wnd->Style & APEX_WS_CLIPCHILDREN)) continue;

        if (other->ZOrder > wnd->ZOrder) {
            GdiRgnSubtractRect(out_rgn, &other->Rect);
        }
    }
    return TRUE;
}

ULONG UserWmHitTest(LONG x, LONG y) {
    if (x < 0 || y < 0 || x >= (LONG)g_WmScreenW || y >= (LONG)g_WmScreenH) return 0U;
    ULONG best_hwnd = 0U;
    ULONG best_z    = 0U;
    for (ULONG i = 0U; i < APEX_USER_MAX_WINDOWS; ++i) {
        const APEX_USER_WND *w = &g_WmWnds[i];
        if (!w->InUse || !is_effectively_visible(w)) continue;
        if (x >= w->Rect.Left && x < w->Rect.Right &&
            y >= w->Rect.Top  && y < w->Rect.Bottom) {
            if (w->ZOrder >= best_z) {
                best_z    = w->ZOrder;
                best_hwnd = w->Hwnd;
            }
        }
    }
    return best_hwnd;
}

ULONG UserWmSetFocus(ULONG hwnd) {
    ULONG prev = g_WmFocusHwnd;
    if (hwnd != 0U) {
        APEX_USER_WND *w = find_wnd(hwnd);
        if (!w || !is_effectively_visible(w) || (w->Style & APEX_WS_DISABLED)) {
            return prev;
        }
    }
    if (prev != hwnd) {
        if (prev != 0U) UserWmPostMessage(prev, APEX_WM_KILLFOCUS, (uint64_t)hwnd, 0LL);
        g_WmFocusHwnd = hwnd;
        if (hwnd != 0U) UserWmPostMessage(hwnd, APEX_WM_SETFOCUS, (uint64_t)prev, 0LL);
    }
    return prev;
}

ULONG UserWmGetFocus(void) {
    return g_WmFocusHwnd;
}

ULONG UserWmSetCapture(ULONG hwnd) {
    ULONG prev = g_WmCaptureHwnd;
    if (hwnd != 0U && !find_wnd(hwnd)) return prev;
    g_WmCaptureHwnd = hwnd;
    return prev;
}

BOOLEAN UserWmReleaseCapture(void) {
    g_WmCaptureHwnd = 0U;
    return TRUE;
}

ULONG UserWmGetCapture(void) {
    return g_WmCaptureHwnd;
}

BOOLEAN UserWmInvalidateRect(ULONG hwnd, const GDI_RECT *opt_rect) {
    APEX_USER_WND *wnd = find_wnd(hwnd);
    if (!wnd) return FALSE;
    GDI_RECT add = opt_rect ? *opt_rect : wnd->Rect;
    if (add.Right <= add.Left || add.Bottom <= add.Top) return FALSE;
    if (!wnd->HasDirty) {
        wnd->DirtyRect = add;
        wnd->HasDirty  = TRUE;
    } else {
        if (add.Left   < wnd->DirtyRect.Left)   wnd->DirtyRect.Left   = add.Left;
        if (add.Top    < wnd->DirtyRect.Top)    wnd->DirtyRect.Top    = add.Top;
        if (add.Right  > wnd->DirtyRect.Right)  wnd->DirtyRect.Right  = add.Right;
        if (add.Bottom > wnd->DirtyRect.Bottom) wnd->DirtyRect.Bottom = add.Bottom;
    }
    return TRUE;
}

BOOLEAN UserWmBeginPaint(ULONG hwnd, USER_PAINTSTRUCT *out_ps) {
    APEX_USER_WND *wnd = find_wnd(hwnd);
    if (!wnd || !out_ps) return FALSE;
    out_ps->Hwnd    = hwnd;
    out_ps->RcPaint = wnd->HasDirty ? wnd->DirtyRect : wnd->Rect;
    out_ps->Erase   = TRUE;
    wnd->InPaint    = TRUE;
    return TRUE;
}

BOOLEAN UserWmEndPaint(ULONG hwnd) {
    APEX_USER_WND *wnd = find_wnd(hwnd);
    if (!wnd || !wnd->InPaint) return FALSE;
    wnd->InPaint  = FALSE;
    wnd->HasDirty = FALSE;
    return TRUE;
}

BOOLEAN UserWmPostMessage(ULONG hwnd, ULONG msg, uint64_t wparam, int64_t lparam) {
    /* Coalesce duplicate WM_TIMER for same hwnd + timer id */
    if (msg == APEX_WM_TIMER) {
        for (ULONG i = 0U; i < g_WmQCount; ++i) {
            ULONG idx = (g_WmQHead + i) % APEX_USER_MSG_QUEUE_CAP;
            if (g_WmQueue[idx].Hwnd == hwnd &&
                g_WmQueue[idx].Message == APEX_WM_TIMER &&
                g_WmQueue[idx].WParam == wparam) {
                g_WmQueue[idx].Time = g_WmTick++;
                return TRUE;
            }
        }
    }
    if (g_WmQCount >= APEX_USER_MSG_QUEUE_CAP) return FALSE;
    APEX_USER_MSG *slot = &g_WmQueue[g_WmQTail];
    slot->Hwnd    = hwnd;
    slot->Message = msg;
    slot->WParam  = wparam;
    slot->LParam  = lparam;
    slot->Time    = g_WmTick++;
    g_WmQTail = (g_WmQTail + 1U) % APEX_USER_MSG_QUEUE_CAP;
    g_WmQCount++;
    return TRUE;
}

BOOLEAN UserWmPeekMessageForHwnd(ULONG hwnd_filter, APEX_USER_MSG *out_msg, BOOLEAN remove_msg) {
    if (!out_msg) return FALSE;
    for (ULONG i = 0U; i < g_WmQCount; ++i) {
        ULONG idx = (g_WmQHead + i) % APEX_USER_MSG_QUEUE_CAP;
        if (hwnd_filter != 0U && g_WmQueue[idx].Hwnd != hwnd_filter) {
            continue;
        }
        *out_msg = g_WmQueue[idx];
        if (remove_msg) {
            if (i == 0U) {
                g_WmQHead = (g_WmQHead + 1U) % APEX_USER_MSG_QUEUE_CAP;
            } else {
                for (ULONG j = i; j + 1U < g_WmQCount; ++j) {
                    ULONG dst = (g_WmQHead + j) % APEX_USER_MSG_QUEUE_CAP;
                    ULONG src = (g_WmQHead + j + 1U) % APEX_USER_MSG_QUEUE_CAP;
                    g_WmQueue[dst] = g_WmQueue[src];
                }
            }
            g_WmQCount--;
            g_WmQTail = (g_WmQHead + g_WmQCount) % APEX_USER_MSG_QUEUE_CAP;
        }
        return TRUE;
    }
    /* Synthesize WM_PAINT only when no matching message is queued and target is dirty */
    if (hwnd_filter != 0U) {
        APEX_USER_WND *w = find_wnd(hwnd_filter);
        if (w && w->HasDirty && is_effectively_visible(w)) {
            out_msg->Hwnd    = w->Hwnd;
            out_msg->Message = APEX_WM_PAINT;
            out_msg->WParam  = 0ULL;
            out_msg->LParam  = 0LL;
            out_msg->Time    = g_WmTick++;
            return TRUE;
        }
        return FALSE;
    }
    for (ULONG i = 0U; i < APEX_USER_MAX_WINDOWS; ++i) {
        if (g_WmWnds[i].InUse && g_WmWnds[i].HasDirty && is_effectively_visible(&g_WmWnds[i])) {
            out_msg->Hwnd    = g_WmWnds[i].Hwnd;
            out_msg->Message = APEX_WM_PAINT;
            out_msg->WParam  = 0ULL;
            out_msg->LParam  = 0LL;
            out_msg->Time    = g_WmTick++;
            return TRUE;
        }
    }
    return FALSE;
}

BOOLEAN UserWmPeekMessage(APEX_USER_MSG *out_msg, BOOLEAN remove_msg) {
    return UserWmPeekMessageForHwnd(0U, out_msg, remove_msg);
}

ULONG UserWmGetQueueCount(void) {
    return g_WmQCount;
}

ULONG UserWmDispatchMouse(ULONG msg, LONG x, LONG y) {
    ULONG target = (g_WmCaptureHwnd != 0U) ? g_WmCaptureHwnd : UserWmHitTest(x, y);
    if (target != 0U) {
        int64_t lp = ((int64_t)(uint32_t)(y & 0xFFFF) << 16) | (uint32_t)(x & 0xFFFF);
        UserWmPostMessage(target, msg, 0ULL, lp);
    }
    return target;
}

ULONG UserWmCompositeToSurface(APEX_SURFACE *target, APEX_DIRTY_TRACKER *dirty) {
    if (!target || !target->Pixels) return 0U;
    ULONG painted = 0U;
    for (ULONG i = 0U; i < APEX_USER_MAX_WINDOWS; ++i) {
        APEX_USER_WND *w = &g_WmWnds[i];
        if (!w->InUse || !is_effectively_visible(w)) continue;
        APEX_REGION vis;
        if (!UserWmComputeVisibleRegion(w->Hwnd, &vis) || GdiRgnIsEmpty(&vis)) continue;
        GdiSurfFillRect(target, &w->Rect, w->BgColor, &vis);
        if (dirty) {
            for (ULONG r = 0U; r < vis.Count; ++r) {
                GdiDirtyAddRect(dirty, &vis.Rects[r], target->Width, target->Height);
            }
        }
        painted++;
    }
    return painted;
}
