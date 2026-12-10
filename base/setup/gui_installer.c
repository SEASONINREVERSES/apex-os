/* ============================================================================
 * Apex OS Milestone 42/44: Graphical Installer Implementation
 * Original MIT C11 GUI wizard built on M33 GDI/USER (GdiSurf + UserWm),
 * M41/M44 Installation Engine, and the official Ape X 128x128 logo asset.
 *
 * M44-03 / M44-05 Fixes:
 *   - Explicit kernel payload binding via GuiInstallerSetPayload (no stub).
 *   - Real stage progress callbacks from InstallRun (no hardcoded fake steps).
 *   - Truthful failure status messages (no false rollback claim).
 *   - Zero-write cancel lock & duplicate-install prevention.
 *   - exFAT disabled in UI while EXFAT_LICENSE_GATE_RESOLVED == 0U.
 * ============================================================================ */

#include "apex_gui_installer.h"
#include "apex_installer_logo.h"

/* Official Ape X brand palette + dark modern installer chrome */
#define GUI_COL_BG          0x00121814U
#define GUI_COL_SIDEBAR     0x000A100CU
#define GUI_COL_PANEL       0x001A221DU
#define GUI_COL_BRAND_GREEN 0x0010713BU
#define GUI_COL_BLACK       0x00000000U
#define GUI_COL_WHITE       0x00FFFFFFU
#define GUI_COL_ACCENT      0x0022A058U
#define GUI_COL_BORDER      0x0033443AU
#define GUI_COL_BTN_IDLE    0x0026332BU
#define GUI_COL_BTN_DANGER  0x00992222U
#define GUI_COL_TEXT_DIM    0x0099AA9FU
#define GUI_COL_DISABLED    0x00222824U

#define GUI_LOGO_X          12
#define GUI_LOGO_Y          16

static void gui_str_copy(char *dst, SIZE_T cap, const char *src) {
    if (!dst || cap == 0U) return;
    SIZE_T i = 0U;
    if (src) {
        while (src[i] != '\0' && i + 1U < cap) {
            dst[i] = src[i];
            ++i;
        }
    }
    dst[i] = '\0';
}

static void gui_zero_mem(void *p, SIZE_T n) {
    uint8_t *b = (uint8_t *)p;
    for (SIZE_T i = 0U; i < n; ++i) b[i] = 0U;
}

static BOOLEAN gui_hit(int32_t x, int32_t y, int32_t rx, int32_t ry, int32_t rw, int32_t rh) {
    return (x >= rx && x < rx + rw && y >= ry && y < ry + rh) ? TRUE : FALSE;
}

static BOOLEAN gui_exfat_allowed(const APEX_GUI_INSTALLER *ctx) {
    if (!ctx) return FALSE;
    return (EXFAT_LICENSE_GATE_RESOLVED != 0U ||
            (ctx->ExtraFlags & APEX_INSTALL_FLAG_EXFAT_QUAL) != 0U) ? TRUE : FALSE;
}

static void gui_fill_box(APEX_SURFACE *surf, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t col) {
    GDI_RECT rc;
    rc.Left   = (LONG)x;
    rc.Top    = (LONG)y;
    rc.Right  = (LONG)(x + w);
    rc.Bottom = (LONG)(y + h);
    (void)GdiSurfFillRect(surf, &rc, col, NULL);
}

static void gui_draw_frame(APEX_SURFACE *surf, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t col) {
    gui_fill_box(surf, x, y, w, 1, col);
    gui_fill_box(surf, x, y + h - 1, w, 1, col);
    gui_fill_box(surf, x, y, 1, h, col);
    gui_fill_box(surf, x + w - 1, y, 1, h, col);
}

static void gui_logo_plot_cb(void *ctx, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t rgb) {
    APEX_SURFACE *surf = (APEX_SURFACE *)ctx;
    if (!surf) return;
    gui_fill_box(surf, x, y, (int32_t)w, (int32_t)h, rgb & 0x00FFFFFFU);
}

static void gui_install_progress_cb(void *vctx, APEX_INSTALL_STAGE stage,
                                    uint32_t pct, const char *detail) {
    APEX_GUI_INSTALLER *ctx = (APEX_GUI_INSTALLER *)vctx;
    if (!ctx) return;
    ctx->CurrentStage = stage;
    ctx->ProgressPct  = (pct <= 100U) ? pct : 100U;
    ctx->StageCallbackCount++;
    if (detail && detail[0] != '\0') {
        gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText), detail);
    }
    (void)GuiInstallerRender(ctx);
}

static NTSTATUS gui_execute_install(APEX_GUI_INSTALLER *ctx) {
    if (!ctx || !ctx->TargetDisk) return STATUS_INVALID_PARAMETER;
    if (ctx->Cancelled || ctx->InstallInProgress || ctx->InstallCompleted) {
        return STATUS_ACCESS_DENIED;
    }
    if (!ctx->ConfirmedWipe) {
        gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                     "Confirm disk wipe checkbox before installing.");
        ctx->LastStatus = STATUS_ACCESS_DENIED;
        (void)GuiInstallerRender(ctx);
        return STATUS_ACCESS_DENIED;
    }
    if (ctx->SelectedFs == APEX_INSTALL_FS_EXFAT && !gui_exfat_allowed(ctx)) {
        gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                     "exFAT install disabled (read-only gate active).");
        ctx->LastStatus = STATUS_MEDIA_WRITE_PROTECTED;
        (void)GuiInstallerRender(ctx);
        return STATUS_MEDIA_WRITE_PROTECTED;
    }

    ctx->InstallInProgress  = TRUE;
    ctx->Page               = APEX_GUI_PAGE_INSTALLING;
    ctx->CurrentStage       = APEX_INSTALL_STAGE_VALIDATE;
    ctx->StageCallbackCount = 0U;
    ctx->ProgressPct        = 0U;

    APEX_INSTALL_SPEC spec;
    gui_zero_mem(&spec, sizeof(spec));
    spec.RootFsType          = ctx->SelectedFs;
    spec.Flags               = APEX_INSTALL_FLAG_CONFIRM_WIPE | ctx->ExtraFlags;
    spec.Hostname            = ctx->Hostname[0] ? ctx->Hostname : "APEX-OS";
    spec.KernelImage         = ctx->KernelImage;
    spec.KernelSize          = ctx->KernelSize;
    spec.ExpectedKernelFnv1a = ctx->ExpectedKernelFnv1a;
    spec.ProgressCb          = gui_install_progress_cb;
    spec.ProgressCtx         = ctx;

    NTSTATUS st = InstallRun(ctx->TargetDisk, &spec, &ctx->InstallRes);
    if (!NT_SUCCESS(st)) {
        ctx->InstallInProgress = FALSE;
        ctx->Page              = APEX_GUI_PAGE_ERROR;
        ctx->ProgressPct       = 0U;
        ctx->LastStatus        = st;
        if (ctx->InstallRes.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES) {
            gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                         "Install refused before disk writes; target disk untouched.");
        } else if (ctx->InstallRes.FailedStage == APEX_INSTALL_STAGE_ACTIVATE) {
            gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                         "Install failed during MBR activation; partition table state is unknown (NOT rolled back).");
        } else {
            gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                         "Install failed after writes; MBR inactive (disk NOT rolled back).");
        }
        (void)GuiInstallerRender(ctx);
        return st;
    }

    gui_install_progress_cb(ctx, APEX_INSTALL_STAGE_VERIFY, 96U,
                            "Verifying installed payload and metadata...");
    st = InstallVerifyBootTarget(ctx->TargetDisk, &ctx->BootCheck);
    if (!NT_SUCCESS(st)) {
        ctx->InstallInProgress      = FALSE;
        ctx->InstallRes.State       = APEX_INSTALL_STATE_FAILED;
        ctx->InstallRes.FailureKind = APEX_INSTALL_FAIL_VERIFY;
        ctx->InstallRes.FailedStage = APEX_INSTALL_STAGE_VERIFY;
        ctx->Page                   = APEX_GUI_PAGE_ERROR;
        ctx->ProgressPct            = 0U;
        ctx->LastStatus             = st;
        gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                     "Install wrote disk, but post-install verification failed.");
        (void)GuiInstallerRender(ctx);
        return st;
    }

    ctx->InstallInProgress = FALSE;
    ctx->InstallCompleted  = TRUE;
    ctx->Page              = APEX_GUI_PAGE_COMPLETE;
    ctx->CurrentStage      = APEX_INSTALL_STAGE_COMPLETE;
    ctx->ProgressPct       = 100U;
    ctx->LastStatus        = STATUS_SUCCESS;
    gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                 "Apex OS payload installed and verified.");
    (void)GuiInstallerRender(ctx);
    return STATUS_SUCCESS;
}

NTSTATUS GuiInstallerCreate(APEX_GUI_INSTALLER *ctx, APEX_BLOCK_DEV *target_disk, const char *hostname) {
    if (!ctx || !target_disk) return STATUS_INVALID_PARAMETER;
    gui_zero_mem(ctx, sizeof(*ctx));

    ctx->TargetDisk = target_disk;
    ctx->Page       = APEX_GUI_PAGE_WELCOME;
    ctx->SelectedFs = APEX_INSTALL_FS_EXT2;
    ctx->LastStatus = STATUS_SUCCESS;
    gui_str_copy(ctx->Hostname, sizeof(ctx->Hostname),
                 (hostname && hostname[0]) ? hostname : "APEX-OS");
    gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                 "Welcome to Ape X Graphical Installer");

    NTSTATUS st = InstallProbeDisk(target_disk, &ctx->DiskInfo);
    if (!NT_SUCCESS(st)) {
        ctx->LastStatus = st;
        return st;
    }

    ctx->Surface = GdiSurfCreate(APEX_GUI_INST_WIDTH, APEX_GUI_INST_HEIGHT);
    if (!ctx->Surface) return STATUS_INSUFFICIENT_RESOURCES;

    ctx->Hwnd = UserWmCreateWindow(0U, "Ape X Graphical Installer",
                                   APEX_WS_VISIBLE,
                                   40, 40,
                                   (LONG)APEX_GUI_INST_WIDTH,
                                   (LONG)APEX_GUI_INST_HEIGHT,
                                   GUI_COL_BG);
    if (ctx->Hwnd == 0U) {
        GdiSurfRelease(ctx->Surface);
        ctx->Surface = NULL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    (void)UserWmSetFocus(ctx->Hwnd);
    return GuiInstallerRender(ctx);
}

void GuiInstallerSetPayload(APEX_GUI_INSTALLER *ctx, const void *kernel_image,
                            uint32_t kernel_size, uint32_t expected_fnv1a) {
    if (!ctx) return;
    ctx->KernelImage         = kernel_image;
    ctx->KernelSize          = kernel_size;
    ctx->ExpectedKernelFnv1a = expected_fnv1a;
}

void GuiInstallerDestroy(APEX_GUI_INSTALLER *ctx) {
    if (!ctx) return;
    if (ctx->Hwnd != 0U) {
        (void)UserWmDestroyWindow(ctx->Hwnd);
        ctx->Hwnd = 0U;
    }
    if (ctx->Surface != NULL) {
        GdiSurfRelease(ctx->Surface);
        ctx->Surface = NULL;
    }
}

NTSTATUS GuiInstallerRender(APEX_GUI_INSTALLER *ctx) {
    if (!ctx || !ctx->Surface) return STATUS_INVALID_PARAMETER;
    APEX_SURFACE *s = ctx->Surface;

    /* Main window background + left branding sidebar */
    gui_fill_box(s, 0, 0, (int32_t)APEX_GUI_INST_WIDTH, (int32_t)APEX_GUI_INST_HEIGHT, GUI_COL_BG);
    gui_fill_box(s, 0, 0, 152, (int32_t)APEX_GUI_INST_HEIGHT, GUI_COL_SIDEBAR);
    gui_fill_box(s, 152, 0, 2, (int32_t)APEX_GUI_INST_HEIGHT, GUI_COL_BRAND_GREEN);

    /* Official Ape X 128x128 logo rendered directly into the GDI framebuffer */
    (void)ApexInstallerLogoRender(GUI_LOGO_X, GUI_LOGO_Y, 1U, gui_logo_plot_cb, s);
    gui_draw_frame(s, GUI_LOGO_X - 2, GUI_LOGO_Y - 2,
                   (int32_t)APEX_INSTALLER_LOGO_WIDTH + 4,
                   (int32_t)APEX_INSTALLER_LOGO_HEIGHT + 4,
                   GUI_COL_BRAND_GREEN);

    /* Left sidebar step indicators (0..4) */
    for (int32_t step = 0; step < 5; ++step) {
        int32_t sy = 154 + step * 15;
        uint32_t col = ((int32_t)ctx->Page == step) ? GUI_COL_ACCENT : GUI_COL_BTN_IDLE;
        gui_fill_box(s, 12, sy, 128, 11, col);
        gui_draw_frame(s, 12, sy, 128, 11, GUI_COL_BORDER);
    }

    /* Main content card */
    gui_fill_box(s, 162, 14, 228, 176, GUI_COL_PANEL);
    gui_draw_frame(s, 162, 14, 228, 176, GUI_COL_BORDER);

    /* Page header banner */
    uint32_t hdr_col = (ctx->Page == APEX_GUI_PAGE_ERROR) ? GUI_COL_BTN_DANGER : GUI_COL_BRAND_GREEN;
    gui_fill_box(s, 162, 14, 228, 30, hdr_col);

    /* Page-specific interactive controls */
    if (ctx->Page == APEX_GUI_PAGE_DISK_SELECT) {
        BOOLEAN exfat_ok = gui_exfat_allowed(ctx);
        uint32_t c_ext2  = (ctx->SelectedFs == APEX_INSTALL_FS_EXT2) ? GUI_COL_ACCENT : GUI_COL_BTN_IDLE;
        uint32_t c_exfat = !exfat_ok ? GUI_COL_DISABLED
                           : ((ctx->SelectedFs == APEX_INSTALL_FS_EXFAT) ? GUI_COL_ACCENT : GUI_COL_BTN_IDLE);
        uint32_t f_exfat = exfat_ok ? GUI_COL_WHITE : GUI_COL_BORDER;
        gui_fill_box(s, APEX_OPT_EXT2_X, APEX_OPT_EXT2_Y, APEX_OPT_EXT2_W, APEX_OPT_EXT2_H, c_ext2);
        gui_draw_frame(s, APEX_OPT_EXT2_X, APEX_OPT_EXT2_Y, APEX_OPT_EXT2_W, APEX_OPT_EXT2_H, GUI_COL_WHITE);
        gui_fill_box(s, APEX_OPT_EXFAT_X, APEX_OPT_EXFAT_Y, APEX_OPT_EXFAT_W, APEX_OPT_EXFAT_H, c_exfat);
        gui_draw_frame(s, APEX_OPT_EXFAT_X, APEX_OPT_EXFAT_Y, APEX_OPT_EXFAT_W, APEX_OPT_EXFAT_H, f_exfat);
    } else if (ctx->Page == APEX_GUI_PAGE_CONFIRM_WIPE) {
        uint32_t chk_col = ctx->ConfirmedWipe ? GUI_COL_ACCENT : GUI_COL_BTN_IDLE;
        gui_fill_box(s, APEX_CHK_WIPE_X, APEX_CHK_WIPE_Y, APEX_CHK_WIPE_W, APEX_CHK_WIPE_H, chk_col);
        gui_draw_frame(s, APEX_CHK_WIPE_X, APEX_CHK_WIPE_Y, APEX_CHK_WIPE_W, APEX_CHK_WIPE_H, GUI_COL_WHITE);
    } else if (ctx->Page == APEX_GUI_PAGE_INSTALLING || ctx->Page == APEX_GUI_PAGE_COMPLETE) {
        int32_t bar_w = 204;
        int32_t fill_w = (int32_t)((ctx->ProgressPct * (uint32_t)bar_w) / 100U);
        if (fill_w > bar_w) fill_w = bar_w;
        gui_fill_box(s, 174, 108, bar_w, 22, GUI_COL_BTN_IDLE);
        if (fill_w > 0) gui_fill_box(s, 174, 108, fill_w, 22, GUI_COL_ACCENT);
        gui_draw_frame(s, 174, 108, bar_w, 22, GUI_COL_WHITE);
    }

    /* Footer action buttons: Back, Next/Install/Finish, Cancel */
    gui_fill_box(s, APEX_BTN_BACK_X, APEX_BTN_BACK_Y, APEX_BTN_BACK_W, APEX_BTN_BACK_H, GUI_COL_BTN_IDLE);
    gui_draw_frame(s, APEX_BTN_BACK_X, APEX_BTN_BACK_Y, APEX_BTN_BACK_W, APEX_BTN_BACK_H, GUI_COL_BORDER);

    uint32_t next_col = (ctx->Cancelled || (ctx->Page == APEX_GUI_PAGE_CONFIRM_WIPE && !ctx->ConfirmedWipe))
                        ? GUI_COL_TEXT_DIM : GUI_COL_ACCENT;
    gui_fill_box(s, APEX_BTN_NEXT_X, APEX_BTN_NEXT_Y, APEX_BTN_NEXT_W, APEX_BTN_NEXT_H, next_col);
    gui_draw_frame(s, APEX_BTN_NEXT_X, APEX_BTN_NEXT_Y, APEX_BTN_NEXT_W, APEX_BTN_NEXT_H, GUI_COL_WHITE);

    gui_fill_box(s, APEX_BTN_CANCEL_X, APEX_BTN_CANCEL_Y, APEX_BTN_CANCEL_W, APEX_BTN_CANCEL_H, GUI_COL_BTN_IDLE);
    gui_draw_frame(s, APEX_BTN_CANCEL_X, APEX_BTN_CANCEL_Y, APEX_BTN_CANCEL_W, APEX_BTN_CANCEL_H, GUI_COL_BORDER);

    ctx->RenderCount++;
    ctx->LastFrameCrc32 = GdiSurfCrc32(s);
    return STATUS_SUCCESS;
}

NTSTATUS GuiInstallerHandleKey(APEX_GUI_INSTALLER *ctx, uint32_t vk) {
    if (!ctx) return STATUS_INVALID_PARAMETER;

    /* Once cancelled or actively installing, block all triggers (zero-write lock) */
    if (ctx->Cancelled || ctx->InstallInProgress) {
        ctx->LastStatus = STATUS_ACCESS_DENIED;
        return STATUS_ACCESS_DENIED;
    }

    if (vk == APEX_VK_ESCAPE) {
        ctx->Cancelled     = TRUE;
        ctx->ConfirmedWipe = FALSE;
        ctx->LastStatus    = STATUS_SUCCESS;
        if (!ctx->InstallRes.TargetModified && !ctx->InstallCompleted) {
            gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                         "Installation cancelled by user; zero writes performed.");
        } else {
            gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                         "Installer exited after disk writes; target disk was modified.");
        }
        return GuiInstallerRender(ctx);
    }

    if (vk == APEX_VK_BACK) {
        if (ctx->Page == APEX_GUI_PAGE_DISK_SELECT) {
            ctx->Page = APEX_GUI_PAGE_WELCOME;
        } else if (ctx->Page == APEX_GUI_PAGE_CONFIRM_WIPE) {
            ctx->Page = APEX_GUI_PAGE_DISK_SELECT;
        } else if (ctx->Page == APEX_GUI_PAGE_ERROR) {
            ctx->Page = APEX_GUI_PAGE_CONFIRM_WIPE;
            ctx->ConfirmedWipe = FALSE;
        }
        return GuiInstallerRender(ctx);
    }

    if (vk == APEX_VK_TAB && ctx->Page == APEX_GUI_PAGE_DISK_SELECT) {
        if (gui_exfat_allowed(ctx)) {
            ctx->SelectedFs = (ctx->SelectedFs == APEX_INSTALL_FS_EXT2)
                              ? APEX_INSTALL_FS_EXFAT : APEX_INSTALL_FS_EXT2;
        } else {
            ctx->SelectedFs = APEX_INSTALL_FS_EXT2;
            gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                         "exFAT install disabled (read-only gate active).");
        }
        return GuiInstallerRender(ctx);
    }

    if (vk == APEX_VK_SPACE && ctx->Page == APEX_GUI_PAGE_CONFIRM_WIPE) {
        ctx->ConfirmedWipe = ctx->ConfirmedWipe ? FALSE : TRUE;
        return GuiInstallerRender(ctx);
    }

    if (vk == APEX_VK_RETURN) {
        if (ctx->Page == APEX_GUI_PAGE_WELCOME) {
            ctx->Page = APEX_GUI_PAGE_DISK_SELECT;
            return GuiInstallerRender(ctx);
        }
        if (ctx->Page == APEX_GUI_PAGE_DISK_SELECT) {
            ctx->Page = APEX_GUI_PAGE_CONFIRM_WIPE;
            ctx->ConfirmedWipe = FALSE;
            return GuiInstallerRender(ctx);
        }
        if (ctx->Page == APEX_GUI_PAGE_CONFIRM_WIPE) {
            return gui_execute_install(ctx);
        }
        if (ctx->Page == APEX_GUI_PAGE_COMPLETE) {
            ctx->RebootRequested = TRUE;
            return GuiInstallerRender(ctx);
        }
        if (ctx->Page == APEX_GUI_PAGE_ERROR) {
            ctx->Page = APEX_GUI_PAGE_CONFIRM_WIPE;
            ctx->ConfirmedWipe = FALSE;
            return GuiInstallerRender(ctx);
        }
    }

    return STATUS_SUCCESS;
}

NTSTATUS GuiInstallerHandleClick(APEX_GUI_INSTALLER *ctx, int32_t x, int32_t y) {
    if (!ctx) return STATUS_INVALID_PARAMETER;
    if (ctx->Cancelled || ctx->InstallInProgress) {
        ctx->LastStatus = STATUS_ACCESS_DENIED;
        return STATUS_ACCESS_DENIED;
    }

    if (gui_hit(x, y, APEX_BTN_CANCEL_X, APEX_BTN_CANCEL_Y, APEX_BTN_CANCEL_W, APEX_BTN_CANCEL_H)) {
        return GuiInstallerHandleKey(ctx, APEX_VK_ESCAPE);
    }
    if (gui_hit(x, y, APEX_BTN_BACK_X, APEX_BTN_BACK_Y, APEX_BTN_BACK_W, APEX_BTN_BACK_H)) {
        return GuiInstallerHandleKey(ctx, APEX_VK_BACK);
    }
    if (gui_hit(x, y, APEX_BTN_NEXT_X, APEX_BTN_NEXT_Y, APEX_BTN_NEXT_W, APEX_BTN_NEXT_H)) {
        return GuiInstallerHandleKey(ctx, APEX_VK_RETURN);
    }

    if (ctx->Page == APEX_GUI_PAGE_DISK_SELECT) {
        if (gui_hit(x, y, APEX_OPT_EXT2_X, APEX_OPT_EXT2_Y, APEX_OPT_EXT2_W, APEX_OPT_EXT2_H)) {
            ctx->SelectedFs = APEX_INSTALL_FS_EXT2;
            return GuiInstallerRender(ctx);
        }
        if (gui_hit(x, y, APEX_OPT_EXFAT_X, APEX_OPT_EXFAT_Y, APEX_OPT_EXFAT_W, APEX_OPT_EXFAT_H)) {
            if (gui_exfat_allowed(ctx)) {
                ctx->SelectedFs = APEX_INSTALL_FS_EXFAT;
            } else {
                ctx->SelectedFs = APEX_INSTALL_FS_EXT2;
                gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                             "exFAT install disabled (read-only gate active).");
            }
            return GuiInstallerRender(ctx);
        }
    }

    if (ctx->Page == APEX_GUI_PAGE_CONFIRM_WIPE) {
        if (gui_hit(x, y, APEX_CHK_WIPE_X, APEX_CHK_WIPE_Y, APEX_CHK_WIPE_W, APEX_CHK_WIPE_H)) {
            return GuiInstallerHandleKey(ctx, APEX_VK_SPACE);
        }
    }

    return STATUS_SUCCESS;
}

NTSTATUS GuiInstallerProcessMessages(APEX_GUI_INSTALLER *ctx) {
    if (!ctx) return STATUS_INVALID_PARAMETER;
    APEX_USER_MSG msg;
    NTSTATUS last_st = STATUS_SUCCESS;
    while (UserWmPeekMessage(&msg, TRUE)) {
        if (msg.Hwnd != ctx->Hwnd) continue;
        if (msg.Message == APEX_WM_KEYDOWN) {
            last_st = GuiInstallerHandleKey(ctx, (uint32_t)msg.WParam);
        } else if (msg.Message == APEX_WM_LBUTTONDOWN) {
            int32_t x = (int32_t)(uint16_t)(msg.LParam & 0xFFFFLL);
            int32_t y = (int32_t)(uint16_t)((msg.LParam >> 16) & 0xFFFFLL);
            last_st = GuiInstallerHandleClick(ctx, x, y);
        } else if (msg.Message == APEX_WM_PAINT) {
            USER_PAINTSTRUCT ps;
            if (UserWmBeginPaint(ctx->Hwnd, &ps)) {
                last_st = GuiInstallerRender(ctx);
                (void)UserWmEndPaint(ctx->Hwnd);
            }
        }
    }
    return last_st;
}

void GuiInstallerVerifyLogoPixels(const APEX_GUI_INSTALLER *ctx, APEX_GUI_LOGO_PIXELS *out_px) {
    if (!out_px) return;
    out_px->GreenPixels = 0U;
    out_px->BlackPixels = 0U;
    out_px->WhitePixels = 0U;
    if (!ctx || !ctx->Surface || !ctx->Surface->Pixels) return;

    const APEX_SURFACE *s = ctx->Surface;
    for (uint32_t dy = 0U; dy < APEX_INSTALLER_LOGO_HEIGHT; ++dy) {
        uint32_t py = (uint32_t)GUI_LOGO_Y + dy;
        if (py >= s->Height) break;
        for (uint32_t dx = 0U; dx < APEX_INSTALLER_LOGO_WIDTH; ++dx) {
            uint32_t px = (uint32_t)GUI_LOGO_X + dx;
            if (px >= s->Width) break;
            uint32_t rgb = s->Pixels[py * s->StridePixels + px] & 0x00FFFFFFU;
            if (rgb == GUI_COL_BRAND_GREEN) {
                out_px->GreenPixels++;
            } else if (rgb == GUI_COL_BLACK) {
                out_px->BlackPixels++;
            } else if (rgb == GUI_COL_WHITE) {
                out_px->WhitePixels++;
            }
        }
    }
}
