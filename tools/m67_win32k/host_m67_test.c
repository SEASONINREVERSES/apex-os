/* ============================================================================
 * Paragon OS Milestone 67 — Host ASan/UBSan Verification Suite
 * Exercises scalable GDI handle tables (512+ handles, cross-process denial,
 * zero-copy DIBs, deterministic process cleanup), client-side GDI batching,
 * GIQ line & top-left rect rasterizers, pure-integer fixed-point ARGB
 * compositing + opaque fast path, per-thread input queues with 16-slot
 * key-up/mouse-up headroom, hung-window frosting + SendMessageTimeout,
 * AttachThreadInput + implicit cross-thread parent attachment, GetAncestor +
 * owner promotion, SPI_SETWORKAREA + fullscreen clamping, 3-tier Z-order bands,
 * RegisterShellHookWindow (all 4 HSHELL_*), WM_DISPLAYCHANGE/WM_DEVICECHANGE,
 * and RegNotifyChangeKeyValue + LastKnownGood ControlSet rollback.
 * ============================================================================ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "apex_m67.h"

static void test_gdi_scaling_and_isolation(void) {
    M67Initialize(1280, 720);

    /* Allocate 512+ concurrent handles across process 100 */
    uint64_t handles[600];
    for (int i = 0; i < 600; i++) {
        uint32_t type = (i % 2 == 0) ? M67_GDI_OBJ_DC : M67_GDI_OBJ_BRUSH;
        assert(Gdi67CreateObject(100U, type, &handles[i]) == STATUS_SUCCESS);
        assert((handles[i] & 0xFF000000ULL) == M67_GDI_HANDLE_BASE);
    }

    /* Cross-process access denial */
    assert(Gdi67ValidateHandle(100U, handles[0], M67_GDI_OBJ_DC) == STATUS_SUCCESS);
    assert(Gdi67ValidateHandle(200U, handles[0], M67_GDI_OBJ_DC) == STATUS_ACCESS_DENIED);
    assert(Gdi67DeleteObject(200U, handles[0]) == STATUS_ACCESS_DENIED);

    /* Zero-copy DIB sections (64 concurrent DIBs) */
    uint64_t dibs[64];
    for (int i = 0; i < 64; i++) {
        void *bits = NULL;
        uint32_t stride = 0U, bytes = 0U;
        assert(Gdi67CreateDibSection(100U, 64, -32, 32U, &dibs[i], &bits, &stride, &bytes) == STATUS_SUCCESS);
        assert(bits != NULL);
        assert(stride == 256U);
        assert(bytes == 8192U);
        ((uint32_t *)bits)[0] = 0xFF112233U;
    }

    M67_WIN32K_STATS st;
    M67GetStats(&st);
    assert(st.ActiveGdiHandles == 664U);
    assert(st.PeakGdiHandles >= 664U);
    assert(st.ActiveDibs == 64U);
    assert(st.CrossProcessDenied >= 2U);

    /* Deterministic process termination cleanup (zero leaks) */
    uint32_t freed = Gdi67CleanupProcess(100U);
    assert(freed == 664U);
    M67GetStats(&st);
    assert(st.ActiveGdiHandles == 0U);
    assert(st.ActiveDibs == 0U);
    printf("[HOST_M67] GDI scaling (664 handles + 64 DIBs), isolation & zero-leak cleanup: PASS\n");
}

static void test_gdi_batching_and_dib_engine(void) {
    M67Initialize(1280, 720);

    uint64_t hdc = 0ULL;
    assert(Gdi67CreateObject(101U, M67_GDI_OBJ_DC, &hdc) == STATUS_SUCCESS);

    /* Client-side GDI batching (32 ops) */
    M67_GDI_BATCH_OP ops[32];
    memset(ops, 0, sizeof(ops));
    for (int i = 0; i < 32; i++) {
        ops[i].OpCode = (i % 3 == 0) ? M67_BATCH_SET_TEXT_COLOR :
                        (i % 3 == 1) ? M67_BATCH_SET_BK_COLOR : M67_BATCH_SET_BK_MODE;
        ops[i].Hdc = hdc;
        ops[i].Color = 0x00102030U + (uint32_t)i;
    }
    uint32_t exec_n = 0U;
    assert(Gdi67ExecuteBatch(101U, ops, 32U, &exec_n) == STATUS_SUCCESS);
    assert(exec_n == 32U);
    assert(Gdi67ExecuteBatch(999U, ops, 1U, &exec_n) == STATUS_ACCESS_DENIED);

    /* Top-left inclusion / bottom-right exclusion rect fill */
    uint32_t fb[16 * 16];
    memset(fb, 0, sizeof(fb));
    M67_RECT rc = {2, 3, 6, 7};
    Gdi67FillRectTopLeft(fb, 16, 16, &rc, 0xFFAA5500U);
    assert(fb[3 * 16 + 2] == 0xFFAA5500U); /* top-left included */
    assert(fb[6 * 16 + 5] == 0xFFAA5500U); /* interior included */
    assert(fb[3 * 16 + 6] == 0U);          /* right edge excluded */
    assert(fb[7 * 16 + 2] == 0U);          /* bottom edge excluded */

    /* GIQ integer line rasterizer (diagonal excludes last endpoint) */
    memset(fb, 0, sizeof(fb));
    uint32_t px = Gdi67DrawLineGIQ(fb, 16, 16, 1, 1, 5, 5, 0xFF00FF00U);
    assert(px == 4U);
    assert(fb[1 * 16 + 1] == 0xFF00FF00U);
    assert(fb[4 * 16 + 4] == 0xFF00FF00U);
    assert(fb[5 * 16 + 5] == 0U);

    /* Pure-integer ARGB compositing + opaque fast path + colorkey */
    uint32_t dst[4] = {0xFF0000FFU, 0xFF0000FFU, 0xFF0000FFU, 0xFF0000FFU};
    uint32_t src[4] = {0x80FF0000U, 0xFFFF0000U, 0x00000000U, 0xFF00FF00U};
    /* Opaque fast path (const_alpha=255, no per-pixel alpha, no colorkey) */
    Gdi67CompositeArgbOver(dst, 2, 2, src, 2, 2, 0, 0, 255U, FALSE, FALSE, 0U);
    assert(dst[1] == 0xFFFF0000U);

    /* Per-pixel alpha blend over blue background */
    for (int i = 0; i < 4; i++) dst[i] = 0xFF0000FFU;
    Gdi67CompositeArgbOver(dst, 2, 2, src, 2, 2, 0, 0, 255U, TRUE, FALSE, 0U);
    uint8_t r0 = (uint8_t)((dst[0] >> 16) & 0xFFU);
    uint8_t b0 = (uint8_t)(dst[0] & 0xFFU);
    assert(r0 >= 120U && r0 <= 135U);
    assert(b0 >= 120U && b0 <= 135U);
    assert(dst[1] == 0xFFFF0000U); /* alpha=255 replaces */
    assert(dst[2] == 0xFF0000FFU); /* alpha=0 preserves */

    /* Colorkey transparency */
    for (int i = 0; i < 4; i++) dst[i] = 0xFF111111U;
    uint32_t ck_src[4] = {0xFFFF00FFU, 0xFF00FF00U, 0xFFFF00FFU, 0xFF0000FFU};
    Gdi67CompositeArgbOver(dst, 2, 2, ck_src, 2, 2, 0, 0, 255U, FALSE, TRUE, 0x00FF00FFU);
    assert(dst[0] == 0xFF111111U);
    assert(dst[1] == 0xFF00FF00U);

    M67_WIN32K_STATS st;
    M67GetStats(&st);
    assert(st.BatchFlushes >= 1U);
    assert(st.BatchedOpsExecuted >= 32U);
    assert(st.OpaqueFastPathBlits >= 1U);
    assert(st.LayeredComposites >= 2U);
    (void)Gdi67CleanupProcess(101U);
    printf("[HOST_M67] GDI batching, GIQ line, top-left rect, ARGB compositing & fast-path: PASS\n");
}

static void test_input_queues_headroom_and_hung_windows(void) {
    M67Initialize(1280, 720);

    /* Flood queue for TID 10 with 100 normal messages (limit is CAP - HEADROOM = 48) */
    M67_MSG m = {0x100ULL, 0x0200U /* WM_MOUSEMOVE */, 0U, 1ULL, 2ULL};
    uint32_t ok = 0U, dropped = 0U;
    for (int i = 0; i < 100; i++) {
        if (User67PostThreadMsg(10U, &m) == STATUS_SUCCESS) ok++;
        else dropped++;
    }
    assert(ok == (M67_USER_QUEUE_CAP - M67_USER_UP_HEADROOM));
    assert(dropped == 100U - ok);

    /* Key-up and button-up MUST still succeed using the 16-slot reserved headroom */
    M67_MSG keyup = {0x100ULL, M67_WM_KEYUP, 0U, 'A', 0ULL};
    M67_MSG btnup = {0x100ULL, M67_WM_LBUTTONUP, 0U, 0ULL, 0ULL};
    assert(User67PostThreadMsg(10U, &keyup) == STATUS_SUCCESS);
    assert(User67PostThreadMsg(10U, &btnup) == STATUS_SUCCESS);

    /* Drain queue and verify both up-transitions are preserved */
    int saw_keyup = 0, saw_btnup = 0;
    M67_MSG out;
    while (User67PeekThreadMsg(10U, &out, TRUE) == STATUS_SUCCESS) {
        if (out.Message == M67_WM_KEYUP) saw_keyup = 1;
        if (out.Message == M67_WM_LBUTTONUP) saw_btnup = 1;
    }
    assert(saw_keyup == 1 && saw_btnup == 1);

    /* Hung-window frosting & SendMessageTimeout */
    M67_WND_CREATE_REQ wreq;
    memset(&wreq, 0, sizeof(wreq));
    wreq.Style = M67_WS_VISIBLE | M67_WS_CAPTION;
    wreq.Width = 400; wreq.Height = 300;
    uint64_t hwnd = 0ULL;
    assert(User67CreateWindow(10U, 10U, &wreq, &hwnd) == STATUS_SUCCESS);
    assert(!User67IsWindowHung(hwnd));

    uint64_t res = 0ULL;
    assert(User67SendMessageTimeout(hwnd, 0x000DU, 0ULL, 0ULL, 100U, &res) == STATUS_SUCCESS);

    assert(User67MarkThreadHung(10U, TRUE) == STATUS_SUCCESS);
    assert(User67IsWindowHung(hwnd));
    assert(User67SendMessageTimeout(hwnd, 0x000DU, 0ULL, 0ULL, 100U, &res) == STATUS_TIMEOUT);

    /* Implicit cross-thread AttachThreadInput on cross-thread parent */
    M67_WND_CREATE_REQ creq;
    memset(&creq, 0, sizeof(creq));
    creq.ParentHwnd = hwnd;
    creq.Style = M67_WS_VISIBLE | M67_WS_CHILD;
    uint64_t child_hwnd = 0ULL;
    assert(User67CreateWindow(10U, 20U, &creq, &child_hwnd) == STATUS_SUCCESS);
    assert(User67AreThreadsAttached(20U, 10U));

    assert(User67GetAncestor(child_hwnd, M67_GA_PARENT) == hwnd);
    assert(User67GetAncestor(child_hwnd, M67_GA_ROOT) == hwnd);
    assert(User67GetAncestor(child_hwnd, M67_GA_ROOTOWNER) == hwnd);

    /* Owned dialog: owner promotion to root */
    M67_WND_CREATE_REQ dlg;
    memset(&dlg, 0, sizeof(dlg));
    dlg.OwnerHwnd = child_hwnd;
    dlg.Style = M67_WS_VISIBLE | M67_WS_CAPTION;
    uint64_t dlg_hwnd = 0ULL;
    assert(User67CreateWindow(10U, 10U, &dlg, &dlg_hwnd) == STATUS_SUCCESS);
    assert(User67GetAncestor(dlg_hwnd, M67_GA_ROOTOWNER) == hwnd);

    (void)User67CleanupProcess(10U);
    printf("[HOST_M67] Input queue headroom, hung frosting, SendMessageTimeout & AttachThreadInput: PASS\n");
}

static void test_shell_contracts_and_registry(void) {
    M67Initialize(1920, 1080);

    /* Shell hook window (taskbar/panel) */
    M67_WND_CREATE_REQ panel_req;
    memset(&panel_req, 0, sizeof(panel_req));
    panel_req.Style = M67_WS_VISIBLE;
    panel_req.ExStyle = M67_WS_EX_TOPMOST | M67_WS_EX_NOACTIVATE | M67_WS_EX_TOOLWINDOW;
    panel_req.Width = 1920; panel_req.Height = 40;
    uint64_t panel_hwnd = 0ULL;
    assert(User67CreateWindow(1U, 1U, &panel_req, &panel_hwnd) == STATUS_SUCCESS);
    assert(User67GetWindowZBand(panel_hwnd) == M67_ZBAND_TOPMOST);
    assert(User67RegisterShellHookWindow(panel_hwnd) == STATUS_SUCCESS);

    /* Reserve bottom 40px taskbar via SPI_SETWORKAREA */
    M67_RECT wa = {0, 0, 1920, 1040};
    assert(User67SetWorkArea(&wa, TRUE) == STATUS_SUCCESS);
    M67_RECT got_wa;
    User67GetWorkArea(&got_wa);
    assert(got_wa.Bottom == 1040 && got_wa.Right == 1920);

    /* Normal captioned app window vs captionless fullscreen window */
    M67_WND_CREATE_REQ app_req;
    memset(&app_req, 0, sizeof(app_req));
    app_req.Style = M67_WS_VISIBLE | M67_WS_CAPTION;
    app_req.Width = 800; app_req.Height = 600;
    uint64_t app_hwnd = 0ULL;
    assert(User67CreateWindow(2U, 2U, &app_req, &app_hwnd) == STATUS_SUCCESS);
    assert(User67GetWindowZBand(app_hwnd) == M67_ZBAND_NORMAL);

    M67_RECT max_rc;
    assert(User67ComputeMaximizedRect(app_hwnd, &max_rc) == STATUS_SUCCESS);
    assert(max_rc.Bottom == 1040); /* Clamped to work area */

    M67_WND_CREATE_REQ fs_req;
    memset(&fs_req, 0, sizeof(fs_req));
    fs_req.Style = M67_WS_VISIBLE; /* No WS_CAPTION -> fullscreen */
    uint64_t fs_hwnd = 0ULL;
    assert(User67CreateWindow(3U, 3U, &fs_req, &fs_hwnd) == STATUS_SUCCESS);
    assert(User67ComputeMaximizedRect(fs_hwnd, &max_rc) == STATUS_SUCCESS);
    assert(max_rc.Bottom == 1080); /* Covers full display */

    /* Clicking WS_EX_NOACTIVATE panel does NOT steal foreground from app_hwnd */
    assert(User67SetForegroundWindow(app_hwnd) == STATUS_SUCCESS);
    assert(User67GetForegroundWindow() == app_hwnd);
    assert(User67ClickWindow(panel_hwnd) == STATUS_SUCCESS);
    assert(User67GetForegroundWindow() == app_hwnd);

    /* WS_EX_TOOLWINDOW omitted from taskbar enumeration */
    uint64_t tb_list[8];
    uint32_t tb_count = User67EnumTaskbarWindows(tb_list, 8U);
    assert(tb_count == 2U); /* app_hwnd and fs_hwnd, NOT panel_hwnd */

    /* Destroy app_hwnd -> HSHELL_WINDOWDESTROYED delivered to panel_hwnd's queue */
    assert(User67DestroyWindow(2U, app_hwnd) == STATUS_SUCCESS);

    int saw_created = 0, saw_activated = 0, saw_destroyed = 0, saw_setting = 0;
    M67_MSG msg;
    while (User67PeekThreadMsg(1U, &msg, TRUE) == STATUS_SUCCESS) {
        if (msg.Message == M67_WM_SETTINGCHANGE) saw_setting = 1;
        if (msg.Message == M67_WM_SHELLHOOK) {
            if (msg.WParam == M67_HSHELL_WINDOWCREATED) saw_created = 1;
            if (msg.WParam == M67_HSHELL_WINDOWACTIVATED) saw_activated = 1;
            if (msg.WParam == M67_HSHELL_WINDOWDESTROYED) saw_destroyed = 1;
        }
    }
    assert(saw_setting == 1 && saw_created == 1 && saw_activated == 1 && saw_destroyed == 1);

    /* WM_DISPLAYCHANGE & WM_DEVICECHANGE broadcasts */
    User67BroadcastDisplayChange(1600, 900, 32U);
    User67BroadcastDeviceChange(M67_DBT_DEVNODES_CHANGED);
    int saw_disp = 0, saw_dev = 0;
    while (User67PeekThreadMsg(1U, &msg, TRUE) == STATUS_SUCCESS) {
        if (msg.Message == M67_WM_DISPLAYCHANGE) saw_disp = 1;
        if (msg.Message == M67_WM_DEVICECHANGE) saw_dev = 1;
    }
    assert(saw_disp == 1 && saw_dev == 1);

    /* Registry change notification + LastKnownGood ControlSet rollback */
    assert(Cm67RegisterNotify("HKLM\\SOFTWARE\\Paragon\\Shell", 77U) == STATUS_SUCCESS);
    assert(!Cm67ConsumeNotify(77U));
    assert(Cm67SignalKeyChange("HKLM\\SOFTWARE\\Paragon\\Shell") == 1U);
    assert(Cm67ConsumeNotify(77U));
    assert(!Cm67ConsumeNotify(77U));

    Cm67SetControlSetState(2U, 1U, FALSE);
    assert(Cm67RollbackToLkg() == 1U);

    M67_WIN32K_STATS st;
    M67GetStats(&st);
    assert(st.CurrentControlSet == 1U && st.LastKnownGoodSet == 1U);
    assert(st.RegNotifyWakeups >= 1U);
    assert(st.DisplayChangeBroadcasts >= 1U);
    assert(st.DeviceChangeBroadcasts >= 1U);

    (void)User67CleanupProcess(1U);
    (void)User67CleanupProcess(3U);
    printf("[HOST_M67] Shell contracts (WorkArea, Z-Bands, ShellHook, Broadcasts) & RegNotify/LKG: PASS\n");
}

int main(void) {
    test_gdi_scaling_and_isolation();
    test_gdi_batching_and_dib_engine();
    test_input_queues_headroom_and_hung_windows();
    test_shell_contracts_and_registry();
    printf("M67_HOST_TESTS_ALL_PASS\n");
    return 0;
}
