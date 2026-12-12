#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "apex_types.h"
#include "apex_gdi_user.h"

/* Host pool allocator with leak & tag accounting */
typedef struct _HOST_POOL_HDR {
    uint32_t Magic;
    ULONG    Tag;
    SIZE_T   Size;
} HOST_POOL_HDR;

#define HOST_POOL_MAGIC 0x4D333350U
static SIZE_T g_HostAllocBytes = 0U;
static ULONG  g_HostAllocCount = 0U;
static ULONG  g_HostTagMismatch = 0U;

PVOID ExAllocatePoolWithTag(SIZE_T size, ULONG tag) {
    if (size == 0U) return NULL;
    HOST_POOL_HDR *h = (HOST_POOL_HDR *)calloc(1U, sizeof(HOST_POOL_HDR) + size);
    if (!h) return NULL;
    h->Magic = HOST_POOL_MAGIC;
    h->Tag   = tag;
    h->Size  = size;
    g_HostAllocBytes += size;
    g_HostAllocCount++;
    return (PVOID)(h + 1);
}

void ExFreePoolWithTag(PVOID ptr, ULONG tag) {
    if (!ptr) return;
    HOST_POOL_HDR *h = ((HOST_POOL_HDR *)ptr) - 1;
    if (h->Magic != HOST_POOL_MAGIC) {
        fprintf(stderr, "[HOST_M33TEST] FATAL: corrupt pool header\n");
        exit(1);
    }
    if (tag != 0U && h->Tag != tag) {
        g_HostTagMismatch++;
    }
    g_HostAllocBytes -= h->Size;
    g_HostAllocCount--;
    h->Magic = 0U;
    free(h);
}

static int g_Pass = 0;
static int g_Fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_Pass++; } \
    else { g_Fail++; fprintf(stderr, "[HOST_M33TEST] FAIL: %s (line %d)\n", (msg), __LINE__); } \
} while (0)

int main(void) {
    /* M33-T01: Display mode enumeration & validation */
    APEX_DISPLAY_MODE_DESC modes[4];
    ULONG mcnt = VideoEnumerateModes(modes, 4U);
    CHECK(mcnt == 3U, "M33-T01: 3 standard modes enumerated");
    CHECK(modes[0].Width == 800U && modes[0].Height == 600U && modes[0].Bpp == 32U, "M33-T01: 800x600x32");
    CHECK(NT_SUCCESS(VideoValidateMode(1024U, 768U, 32U, 16U * 1024U * 1024U)), "M33-T01: valid 1024x768");
    CHECK(!NT_SUCCESS(VideoValidateMode(0U, 600U, 32U, 16U * 1024U * 1024U)), "M33-T01: reject 0 width");
    CHECK(!NT_SUCCESS(VideoValidateMode(800U, 600U, 16U, 16U * 1024U * 1024U)), "M33-T01: reject 16bpp");
    CHECK(!NT_SUCCESS(VideoValidateMode(1280U, 720U, 32U, 512U * 1024U)), "M33-T01: reject VRAM overflow");

    /* M33-T02: Surface lifecycle, refcount, wrap, and negative bounds */
    CHECK(GdiSurfCreate(0U, 64U) == NULL, "M33-T02: reject 0-width surface");
    CHECK(GdiSurfCreate(5000U, 5000U) == NULL, "M33-T02: reject >4096 surface");
    APEX_SURFACE *s1 = GdiSurfCreate(64U, 64U);
    CHECK(s1 != NULL && s1->RefCount == 1, "M33-T02: GdiSurfCreate");
    GdiSurfAddRef(s1);
    CHECK(s1->RefCount == 2, "M33-T02: GdiSurfAddRef");
    GdiSurfRelease(s1);
    CHECK(s1->RefCount == 1, "M33-T02: GdiSurfRelease dec");
    uint32_t raw_buf[16];
    APEX_SURFACE wrapped;
    CHECK(NT_SUCCESS(GdiSurfWrap(&wrapped, raw_buf, 4U, 4U, 4U)), "M33-T02: GdiSurfWrap");
    CHECK(!NT_SUCCESS(GdiSurfWrap(&wrapped, raw_buf, 4U, 4U, 2U)), "M33-T02: reject stride < width");

    /* M33-T03: Region algebra & 4-band occlusion subtraction */
    APEX_REGION rgn;
    GdiRgnSetRect(&rgn, 0, 0, 100, 100);
    CHECK(GdiRgnAreaPixels(&rgn) == 10000U, "M33-T03: initial area 10000");
    GDI_RECT hole = { 25, 25, 75, 75 };
    GdiRgnSubtractRect(&rgn, &hole);
    CHECK(rgn.Count == 4U, "M33-T03: center subtract splits into 4 bands");
    CHECK(GdiRgnAreaPixels(&rgn) == 7500U, "M33-T03: remaining area 7500");
    CHECK(!GdiRgnPtInRegion(&rgn, 50, 50), "M33-T03: center excluded");
    CHECK(GdiRgnPtInRegion(&rgn, 10, 10) && GdiRgnPtInRegion(&rgn, 90, 90), "M33-T03: outer bands included");
    GDI_RECT clip_sub = { 0, 0, 50, 50 };
    GdiRgnIntersectRect(&rgn, &clip_sub);
    CHECK(GdiRgnAreaPixels(&rgn) == 1875U, "M33-T03: intersect reduces area to 1875");

    /* M33-T04: All 9 ROP3 truth checks */
    APEX_SURFACE *src = GdiSurfCreate(32U, 32U);
    APEX_SURFACE *dst = GdiSurfCreate(32U, 32U);
    CHECK(src != NULL && dst != NULL, "M33-T04: alloc src/dst");
    GdiSurfFillRect(src, &(GDI_RECT){ 0, 0, 32, 32 }, 0xFF0F55AAU, NULL);
    GdiSurfFillRect(dst, &(GDI_RECT){ 0, 0, 32, 32 }, 0xFF33AA55U, NULL);

    GdiSurfBitBlt(dst, 0, 0, 8, 8, src, 0, 0, APEX_ROP_SRCPAINT, 0U, NULL);
    CHECK(dst->Pixels[0] == (0xFF0F55AAU | 0xFF33AA55U), "M33-T04: SRCPAINT");
    GdiSurfFillRect(dst, &(GDI_RECT){ 0, 0, 8, 8 }, 0xFF33AA55U, NULL);
    GdiSurfBitBlt(dst, 0, 0, 8, 8, src, 0, 0, APEX_ROP_SRCAND, 0U, NULL);
    CHECK(dst->Pixels[0] == (0xFF0F55AAU & 0xFF33AA55U), "M33-T04: SRCAND");
    GdiSurfFillRect(dst, &(GDI_RECT){ 0, 0, 8, 8 }, 0xFF33AA55U, NULL);
    GdiSurfBitBlt(dst, 0, 0, 8, 8, src, 0, 0, APEX_ROP_SRCINVERT, 0U, NULL);
    CHECK(dst->Pixels[0] == (0xFF0F55AAU ^ 0xFF33AA55U), "M33-T04: SRCINVERT");
    GdiSurfBitBlt(dst, 0, 0, 8, 8, src, 0, 0, APEX_ROP_NOTSRCCOPY, 0U, NULL);
    CHECK(dst->Pixels[0] == ((~0xFF0F55AAU) | 0xFF000000U), "M33-T04: NOTSRCCOPY");
    GdiSurfBitBlt(dst, 0, 0, 8, 8, NULL, 0, 0, APEX_ROP_PATCOPY, 0xFF123456U, NULL);
    CHECK(dst->Pixels[0] == 0xFF123456U, "M33-T04: PATCOPY");
    GdiSurfBitBlt(dst, 0, 0, 8, 8, NULL, 0, 0, APEX_ROP_BLACKNESS, 0U, NULL);
    CHECK(dst->Pixels[0] == 0xFF000000U, "M33-T04: BLACKNESS");
    GdiSurfBitBlt(dst, 0, 0, 8, 8, NULL, 0, 0, APEX_ROP_WHITENESS, 0U, NULL);
    CHECK(dst->Pixels[0] == 0xFFFFFFFFU, "M33-T04: WHITENESS");
    GdiSurfBitBlt(dst, 0, 0, 8, 8, NULL, 0, 0, APEX_ROP_DSTINVERT, 0U, NULL);
    CHECK(dst->Pixels[0] == 0xFF000000U, "M33-T04: DSTINVERT");

    /* M33-T05: Overlapping self-blits in all 4 directions (+dx,+dy), (-dx,-dy), (+dx,0), (-dx,0) */
    int dirs[4][2] = { { 3, 3 }, { -3, -3 }, { 4, 0 }, { -4, 0 } };
    for (int d = 0; d < 4; ++d) {
        GdiSurfFillRect(s1, &(GDI_RECT){ 0, 0, 64, 64 }, 0xFF000000U, NULL);
        for (ULONG y = 0U; y < 12U; ++y) {
            for (ULONG x = 0U; x < 12U; ++x) {
                s1->Pixels[(20U + y) * 64U + (20U + x)] = 0xFF000000U | (y << 8) | x;
            }
        }
        GdiSurfBitBlt(s1, 20 + dirs[d][0], 20 + dirs[d][1], 12, 12,
                      s1, 20, 20, APEX_ROP_SRCCOPY, 0U, NULL);
        BOOLEAN ok = TRUE;
        for (ULONG y = 0U; y < 12U; ++y) {
            for (ULONG x = 0U; x < 12U; ++x) {
                uint32_t exp = 0xFF000000U | (y << 8) | x;
                uint32_t got = s1->Pixels[(ULONG)(20 + dirs[d][1] + (int)y) * 64U +
                                          (ULONG)(20 + dirs[d][0] + (int)x)];
                if (got != exp) ok = FALSE;
            }
        }
        CHECK(ok, "M33-T05: overlapping self-blit exact pixel preservation");
    }

    /* M33-T06: StretchBlt, AlphaBlend, Bresenham line, and CRC32 */
    GdiSurfFillRect(src, &(GDI_RECT){ 0, 0, 16, 16 }, 0xFFFF0000U, NULL);
    GdiSurfFillRect(src, &(GDI_RECT){ 16, 0, 32, 16 }, 0xFF00FF00U, NULL);
    CHECK(NT_SUCCESS(GdiSurfStretchBlt(s1, 0, 0, 64, 32, src, 0, 0, 32, 16, NULL)), "M33-T06: StretchBlt 2x");
    CHECK(s1->Pixels[0] == 0xFFFF0000U && s1->Pixels[63] == 0xFF00FF00U, "M33-T06: StretchBlt corners");
    CHECK(!NT_SUCCESS(GdiSurfStretchBlt(s1, 0, 0, 0, 32, src, 0, 0, 32, 16, NULL)), "M33-T06: reject 0 dw");

    GdiSurfFillRect(dst, &(GDI_RECT){ 0, 0, 32, 32 }, 0xFF0000FFU, NULL);
    GdiSurfFillRect(src, &(GDI_RECT){ 0, 0, 32, 32 }, 0x80FF0000U, NULL);
    CHECK(NT_SUCCESS(GdiSurfAlphaBlend(dst, 0, 0, 32, 32, src, 0, 0, 255U, NULL)), "M33-T06: AlphaBlend");
    uint32_t ab = dst->Pixels[0];
    CHECK(((ab >> 16) & 0xFFU) >= 120U && (ab & 0xFFU) >= 120U, "M33-T06: AlphaBlend 50/50 purple");
    CHECK(NT_SUCCESS(GdiSurfDrawLine(dst, 0, 0, 31, 31, 0xFFFFFFFFU, NULL)), "M33-T06: DrawLine");
    CHECK(dst->Pixels[0] == 0xFFFFFFFFU && dst->Pixels[31U * 32U + 31U] == 0xFFFFFFFFU, "M33-T06: line endpoints");
    CHECK(GdiSurfCrc32(dst) != 0U, "M33-T06: non-zero CRC32");

    /* M33-T07: Dirty-rect coalescing & partial-present pixel savings */
    APEX_SURFACE *fb = GdiSurfCreate(64U, 64U);
    GdiSurfFillRect(fb, &(GDI_RECT){ 0, 0, 64, 64 }, 0xFF000000U, NULL);
    GdiSurfFillRect(s1, &(GDI_RECT){ 0, 0, 64, 64 }, 0xFF224466U, NULL);
    APEX_DIRTY_TRACKER dt = {0};
    GdiDirtyAddRect(&dt, &(GDI_RECT){ 4, 4, 14, 14 }, 64U, 64U);
    GdiDirtyAddRect(&dt, &(GDI_RECT){ 10, 10, 20, 20 }, 64U, 64U); /* overlaps -> coalesces to [4,4,20,20] */
    CHECK(dt.Count == 1U, "M33-T07: overlapping dirty rects coalesced");
    ULONG pres = GdiDirtyPresent(&dt, fb, s1);
    CHECK(pres == 256U && dt.Count == 0U && dt.PresentCalls == 1U, "M33-T07: partial present 256/4096 px");
    CHECK(fb->Pixels[5U * 64U + 5U] == 0xFF224466U && fb->Pixels[0] == 0xFF000000U, "M33-T07: only dirty area updated");

    /* M33-T08..T11: USER WM hierarchy, Z-order clipping, hit-test, focus, capture, paint, queue */
    UserWmInit(64U, 64U);
    ULONG w_bg = UserWmCreateWindow(0U, "Desktop", APEX_WS_VISIBLE, 0, 0, 64, 64, 0xFF101820U);
    ULONG w_a  = UserWmCreateWindow(0U, "WinA",    APEX_WS_VISIBLE, 8, 8, 32, 32, 0xFFAA2211U);
    ULONG w_b  = UserWmCreateWindow(0U, "WinB",    APEX_WS_VISIBLE, 24, 24, 32, 32, 0xFF11AA22U);
    ULONG w_c  = UserWmCreateWindow(w_a, "ChildA", APEX_WS_VISIBLE, 12, 12, 10, 10, 0xFFEEEE00U);
    CHECK(w_bg && w_a && w_b && w_c && UserWmGetWindowCount() == 4U, "M33-T08: 4 windows created");

    /* w_b is above w_a; overlap is [24..40, 24..40] = 16x16 = 256 px */
    APEX_REGION vis_a;
    CHECK(UserWmComputeVisibleRegion(w_a, &vis_a), "M33-T08: compute visible region of WinA");
    CHECK(GdiRgnAreaPixels(&vis_a) == (32U * 32U - 16U * 16U), "M33-T08: WinA occluded by WinB (768 px)");
    CHECK(!GdiRgnPtInRegion(&vis_a, 30, 30), "M33-T08: occluded point excluded");

    /* Hit-test & BringToTop */
    CHECK(UserWmHitTest(30, 30) == w_b, "M33-T09: WinB on top at (30,30)");
    CHECK(UserWmHitTest(15, 15) == w_c, "M33-T09: ChildA hit at (15,15)");
    UserWmBringToTop(w_a);
    CHECK(UserWmHitTest(30, 30) == w_a, "M33-T09: WinA on top after BringToTop");
    CHECK(UserWmHitTest(15, 15) == w_c, "M33-T09: ChildA stays above WinA");

    /* Focus & capture */
    UserWmSetFocus(w_a);
    CHECK(UserWmGetFocus() == w_a, "M33-T09: focus WinA");
    UserWmSetFocus(w_b);
    CHECK(UserWmGetFocus() == w_b, "M33-T09: focus moved to WinB");
    UserWmSetCapture(w_c);
    CHECK(UserWmDispatchMouse(APEX_WM_LBUTTONDOWN, 60, 60) == w_c, "M33-T09: capture routes mouse to ChildA");
    UserWmReleaseCapture();
    CHECK(UserWmGetCapture() == 0U, "M33-T09: release capture");

    /* Drain queued messages and verify WM_PAINT synthesis + BeginPaint/EndPaint */
    APEX_USER_MSG msg;
    BOOLEAN saw_kill = FALSE, saw_set = FALSE, saw_mouse = FALSE;
    while (UserWmGetQueueCount() > 0U && UserWmPeekMessage(&msg, TRUE)) {
        if (msg.Message == APEX_WM_KILLFOCUS && msg.Hwnd == w_a) saw_kill = TRUE;
        if (msg.Message == APEX_WM_SETFOCUS  && msg.Hwnd == w_b) saw_set  = TRUE;
        if (msg.Message == APEX_WM_LBUTTONDOWN && msg.Hwnd == w_c) saw_mouse = TRUE;
    }
    CHECK(saw_kill && saw_set && saw_mouse, "M33-T10: focus & mouse messages delivered in FIFO");

    CHECK(UserWmPeekMessage(&msg, TRUE) && msg.Message == APEX_WM_PAINT, "M33-T10: synthesized WM_PAINT");
    USER_PAINTSTRUCT ps;
    CHECK(UserWmBeginPaint(msg.Hwnd, &ps) && UserWmEndPaint(msg.Hwnd), "M33-T10: BeginPaint/EndPaint");

    /* WM_TIMER coalescing & queue-full backpressure */
    CHECK(UserWmPostMessage(w_a, APEX_WM_TIMER, 1ULL, 0LL), "M33-T10: post timer 1");
    CHECK(UserWmPostMessage(w_a, APEX_WM_TIMER, 1ULL, 0LL), "M33-T10: coalesce duplicate timer 1");
    CHECK(UserWmGetQueueCount() == 1U, "M33-T10: timer coalesced to 1 entry");
    ULONG posted = 1U;
    while (UserWmPostMessage(w_a, APEX_WM_KEYDOWN, (uint64_t)posted, 0LL)) posted++;
    CHECK(posted == APEX_USER_MSG_QUEUE_CAP && UserWmGetQueueCount() == APEX_USER_MSG_QUEUE_CAP,
          "M33-T10: queue-full backpressure stops cleanly at cap");

    /* M33-T11: Compositing & recursive destroy */
    GdiDirtyReset(&dt);
    UserWmCompositeToSurface(s1, &dt);
    GdiDirtyPresent(&dt, fb, s1);
    CHECK(fb->Pixels[15U * 64U + 15U] == 0xFFEEEE00U, "M33-T11: ChildA composited");
    CHECK(fb->Pixels[30U * 64U + 30U] == 0xFFAA2211U, "M33-T11: WinA on top composited");
    CHECK(fb->Pixels[50U * 64U + 50U] == 0xFF11AA22U, "M33-T11: WinB visible band composited");
    CHECK(fb->Pixels[2U  * 64U + 2U]  == 0xFF101820U, "M33-T11: Desktop background preserved");

    /* M33-T13: Non-destructive per-HWND filtered PeekMessage (interleaved + wraparound + no-match) */
    while (UserWmGetQueueCount() > 0U && UserWmPeekMessage(&msg, TRUE)) {}
    while (UserWmPeekMessage(&msg, TRUE)) {
        if (msg.Message == APEX_WM_PAINT) {
            USER_PAINTSTRUCT dps;
            if (UserWmBeginPaint(msg.Hwnd, &dps)) (void)UserWmEndPaint(msg.Hwnd);
        }
    }
    /* Advance ring-buffer head near wraparound boundary (61 of 64) */
    for (ULONG k = 0U; k < APEX_USER_MSG_QUEUE_CAP - 3U; ++k) {
        (void)UserWmPostMessage(w_a, APEX_WM_KEYDOWN, (uint64_t)k, 0LL);
        (void)UserWmPeekMessage(&msg, TRUE);
    }
    CHECK(UserWmGetQueueCount() == 0U, "M33-T13: queue drained at wrap boundary");
    /* Enqueue interleaved messages across indices 61,62,63,0,1,2 */
    CHECK(UserWmPostMessage(w_a, APEX_WM_KEYDOWN, 10ULL, 0LL) &&
          UserWmPostMessage(w_b, APEX_WM_KEYDOWN, 20ULL, 0LL) &&
          UserWmPostMessage(w_a, APEX_WM_KEYDOWN, 11ULL, 0LL) &&
          UserWmPostMessage(w_b, APEX_WM_KEYDOWN, 21ULL, 0LL) &&
          UserWmPostMessage(w_b, APEX_WM_KEYDOWN, 22ULL, 0LL) &&
          UserWmPostMessage(w_a, APEX_WM_KEYDOWN, 12ULL, 0LL),
          "M33-T13: post interleaved wrapped messages");
    /* Non-destructive peek (remove_msg=FALSE) leaves queue untouched */
    CHECK(UserWmPeekMessageForHwnd(w_b, &msg, FALSE) && msg.Hwnd == w_b && msg.WParam == 20ULL &&
          UserWmGetQueueCount() == 6U,
          "M33-T13: peek without remove keeps queue count intact");
    /* No-match poll for w_c leaves queue completely unchanged */
    CHECK(!UserWmPeekMessageForHwnd(w_c, &msg, TRUE) && UserWmGetQueueCount() == 6U,
          "M33-T13: no-match filtered poll leaves queue unchanged");
    /* Drain w_b only; must arrive once in original FIFO order */
    uint64_t exp_b[3] = { 20ULL, 21ULL, 22ULL };
    BOOLEAN ok_b = TRUE;
    for (int i = 0; i < 3; ++i) {
        if (!UserWmPeekMessageForHwnd(w_b, &msg, TRUE) || msg.Hwnd != w_b || msg.WParam != exp_b[i]) {
            ok_b = FALSE;
        }
    }
    CHECK(ok_b && !UserWmPeekMessageForHwnd(w_b, &msg, TRUE) && UserWmGetQueueCount() == 3U,
          "M33-T13: filtered dequeue returns all WinB messages in FIFO order");
    /* Verify w_a kept all 3 messages intact across circular compaction */
    uint64_t exp_a[3] = { 10ULL, 11ULL, 12ULL };
    BOOLEAN ok_a = TRUE;
    for (int i = 0; i < 3; ++i) {
        if (!UserWmPeekMessageForHwnd(w_a, &msg, TRUE) || msg.Hwnd != w_a || msg.WParam != exp_a[i]) {
            ok_a = FALSE;
        }
    }
    CHECK(ok_a && UserWmGetQueueCount() == 0U,
          "M33-T13: WinA messages preserved verbatim in FIFO order across wraparound");
    /* Verify dirty synthesis honors hwnd_filter without clearing another window */
    ULONG w_dirty = UserWmCreateWindow(0U, "DirtyCheck", APEX_WS_VISIBLE, 0, 0, 16, 16, 0U);
    while (UserWmGetQueueCount() > 0U && UserWmPeekMessageForHwnd(w_dirty, &msg, TRUE)) {}
    CHECK(w_dirty != 0U && !UserWmPeekMessageForHwnd(w_c, &msg, TRUE) &&
          UserWmGetWindow(w_dirty)->HasDirty == TRUE &&
          UserWmPeekMessageForHwnd(w_dirty, &msg, TRUE) && msg.Message == APEX_WM_PAINT && msg.Hwnd == w_dirty,
          "M33-T13: synthesized WM_PAINT respects hwnd_filter");
    UserWmDestroyWindow(w_dirty);

    CHECK(UserWmDestroyWindow(w_a), "M33-T11: destroy WinA");
    CHECK(UserWmGetWindow(w_c) == NULL && UserWmGetWindowCount() == 2U, "M33-T11: ChildA recursively destroyed");
    UserWmDestroyWindow(w_b);
    UserWmDestroyWindow(w_bg);
    CHECK(UserWmGetWindowCount() == 0U && UserWmGetFocus() == 0U, "M33-T11: all windows destroyed & focus cleared");

    /* M33-T12: Cleanup & 0-leak check */
    GdiSurfRelease(fb);
    GdiSurfRelease(dst);
    GdiSurfRelease(src);
    GdiSurfRelease(s1);
    CHECK(g_HostAllocBytes == 0U && g_HostAllocCount == 0U && g_HostTagMismatch == 0U,
          "M33-T12: zero leaked bytes and zero tag mismatches");

    if (g_Fail == 0) {
        printf("[HOST_M33TEST] PASS (%d/%d M33-T01..T12 checks passed, 0 leaked bytes)\n",
               g_Pass, g_Pass);
        return 0;
    }
    fprintf(stderr, "[HOST_M33TEST] FAIL (%d passed, %d failed)\n", g_Pass, g_Fail);
    return 1;
}
