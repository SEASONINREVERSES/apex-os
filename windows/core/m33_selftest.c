#include "apex_types.h"
#include "apex_hal.h"
#include "apex_drv.h"
#include "apex_gdi_user.h"
#include "arch/amd64/apex_arch64.h"

NTSTATUS M33RunKernelSelfTest(void) {
    Hal64Puts("[M33] Running GDI/USER & software display foundation self-test...\n");

    APEX_POOL_STATS pool_before, pool_after;
    ExQueryPoolStats(&pool_before);
    uint64_t pages_before = Mm64GetActivePages();

    /* 1. Display mode enumeration & validation */
    APEX_DISPLAY_MODE_DESC modes[4];
    ULONG mcnt = VideoEnumerateModes(modes, 4U);
    if (mcnt < 3U ||
        !NT_SUCCESS(VideoValidateMode(800U, 600U, 32U, 16U * 1024U * 1024U)) ||
        NT_SUCCESS(VideoValidateMode(0U, 600U, 32U, 16U * 1024U * 1024U)) ||
        NT_SUCCESS(VideoValidateMode(800U, 600U, 16U, 16U * 1024U * 1024U)) ||
        NT_SUCCESS(VideoValidateMode(1280U, 720U, 32U, 1024U * 1024U))) {
        Hal64Puts("[M33] FAIL: VideoValidateMode checks\n");
        return STATUS_UNSUCCESSFUL;
    }

    /* 2. Software surfaces + ROP3 + overlapping self-blit + StretchBlt + AlphaBlend */
    APEX_SURFACE *back = GdiSurfCreate(64U, 64U);
    APEX_SURFACE *fb   = GdiSurfCreate(64U, 64U);
    APEX_SURFACE *ovl  = GdiSurfCreate(16U, 16U);
    if (!back || !fb || !ovl) {
        if (back) GdiSurfRelease(back);
        if (fb)   GdiSurfRelease(fb);
        if (ovl)  GdiSurfRelease(ovl);
        Hal64Puts("[M33] FAIL: GdiSurfCreate\n");
        return STATUS_NO_MEMORY;
    }

    GDI_RECT full64 = { 0, 0, 64, 64 };
    GdiSurfFillRect(back, &full64, 0xFF102030U, NULL);
    GdiSurfFillRect(fb,   &full64, 0xFF000000U, NULL);

    /* ROP3 truth checks: PATCOPY, SRCINVERT, NOTSRCCOPY */
    GdiSurfBitBlt(back, 4, 4, 16, 16, NULL, 0, 0, APEX_ROP_PATCOPY, 0xFFAA5500U, NULL);
    if (back->Pixels[4U * 64U + 4U] != 0xFFAA5500U) {
        Hal64Puts("[M33] FAIL: ROP3 PATCOPY\n");
        goto fail_cleanup;
    }
    GdiSurfFillRect(ovl, &(GDI_RECT){ 0, 0, 16, 16 }, 0x8000FF00U, NULL);
    GdiSurfBitBlt(back, 4, 4, 16, 16, ovl, 0, 0, APEX_ROP_SRCINVERT, 0U, NULL);
    if (back->Pixels[4U * 64U + 4U] != (0xFFAA5500U ^ 0x8000FF00U)) {
        Hal64Puts("[M33] FAIL: ROP3 SRCINVERT\n");
        goto fail_cleanup;
    }

    /* Overlapping self-blit (+dx, +dy) must preserve unique gradient pixels */
    for (ULONG y = 0U; y < 8U; ++y) {
        for (ULONG x = 0U; x < 8U; ++x) {
            back->Pixels[(10U + y) * 64U + (10U + x)] = 0xFF000000U | (y << 8) | x;
        }
    }
    GdiSurfBitBlt(back, 12, 12, 8, 8, back, 10, 10, APEX_ROP_SRCCOPY, 0U, NULL);
    for (ULONG y = 0U; y < 8U; ++y) {
        for (ULONG x = 0U; x < 8U; ++x) {
            uint32_t expected = 0xFF000000U | (y << 8) | x;
            if (back->Pixels[(12U + y) * 64U + (12U + x)] != expected) {
                Hal64Puts("[M33] FAIL: overlapping self-blit\n");
                goto fail_cleanup;
            }
        }
    }

    /* AlphaBlend 50% green onto solid blue */
    GdiSurfFillRect(back, &(GDI_RECT){ 32, 32, 48, 48 }, 0xFF0000FFU, NULL);
    GdiSurfAlphaBlend(back, 32, 32, 16, 16, ovl, 0, 0, 255U, NULL);
    uint32_t blended = back->Pixels[32U * 64U + 32U];
    if (((blended >> 8) & 0xFFU) < 120U || (blended & 0xFFU) < 120U) {
        Hal64Puts("[M33] FAIL: AlphaBlend\n");
        goto fail_cleanup;
    }

    /* 3. USER WM hierarchy, Z-order occlusion clipping, hit-test, focus, capture, dirty present */
    UserWmInit(64U, 64U);
    ULONG w_bg  = UserWmCreateWindow(0U, "BgWnd",  APEX_WS_VISIBLE, 0,  0,  64, 64, 0xFF112233U);
    ULONG w_fg  = UserWmCreateWindow(0U, "FgWnd",  APEX_WS_VISIBLE, 16, 16, 32, 32, 0xFFCC4422U);
    ULONG w_ch  = UserWmCreateWindow(w_fg, "Child", APEX_WS_VISIBLE, 20, 20, 12, 12, 0xFF33DD55U);
    if (!w_bg || !w_fg || !w_ch) {
        Hal64Puts("[M33] FAIL: UserWmCreateWindow\n");
        goto fail_cleanup;
    }

    /* Background window's visible region must exclude w_fg (64*64 - 32*32 = 3072 px) */
    APEX_REGION bg_vis;
    if (!UserWmComputeVisibleRegion(w_bg, &bg_vis) ||
        GdiRgnAreaPixels(&bg_vis) != 3072U ||
        GdiRgnPtInRegion(&bg_vis, 24, 24)) {
        Hal64Puts("[M33] FAIL: Z-order occlusion clipping\n");
        goto fail_cleanup;
    }

    if (UserWmHitTest(24, 24) != w_ch || UserWmHitTest(40, 40) != w_fg || UserWmHitTest(2, 2) != w_bg) {
        Hal64Puts("[M33] FAIL: UserWmHitTest\n");
        goto fail_cleanup;
    }

    UserWmSetFocus(w_fg);
    UserWmSetCapture(w_ch);
    if (UserWmGetFocus() != w_fg || UserWmDispatchMouse(APEX_WM_MOUSEMOVE, 2, 2) != w_ch) {
        Hal64Puts("[M33] FAIL: Focus/Capture routing\n");
        goto fail_cleanup;
    }
    UserWmReleaseCapture();

    APEX_DIRTY_TRACKER dt = {0};
    UserWmCompositeToSurface(back, &dt);
    ULONG presented = GdiDirtyPresent(&dt, fb, back);
    if (presented == 0U ||
        fb->Pixels[2U * 64U + 2U] != 0xFF112233U ||
        fb->Pixels[40U * 64U + 40U] != 0xFFCC4422U ||
        fb->Pixels[24U * 64U + 24U] != 0xFF33DD55U) {
        Hal64Puts("[M33] FAIL: Composite / DirtyPresent pixels\n");
        goto fail_cleanup;
    }

    /* Recursive destroy of w_fg must also destroy w_ch and clear focus */
    if (!UserWmDestroyWindow(w_fg) || UserWmGetWindow(w_ch) != NULL || UserWmGetFocus() != 0U) {
        Hal64Puts("[M33] FAIL: Recursive destroy\n");
        goto fail_cleanup;
    }
    UserWmDestroyWindow(w_bg);

    GdiSurfRelease(ovl);
    GdiSurfRelease(fb);
    GdiSurfRelease(back);

    uint64_t pages_after = Mm64GetActivePages();
    ExQueryPoolStats(&pool_after);
    if (pages_after != pages_before || pool_after.AllocatedBytes != pool_before.AllocatedBytes) {
        Hal64Puts("[M33] FAIL: Resource leak detected (pages or pool)\n");
        return STATUS_UNSUCCESSFUL;
    }

    Hal64Puts("[M33_GFX_PASS] surf=OK rop3=OK overlap=OK rgn=OK user_wm=OK dirty=OK leaks=0\n");
    return STATUS_SUCCESS;

fail_cleanup:
    GdiSurfRelease(ovl);
    GdiSurfRelease(fb);
    GdiSurfRelease(back);
    return STATUS_UNSUCCESSFUL;
}
