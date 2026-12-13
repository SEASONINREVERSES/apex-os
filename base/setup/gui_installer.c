/* ============================================================================
 * Apex OS Milestone 42/44: Graphical Installer Implementation
 * Original MIT C11 GUI wizard built on M33 GDI/USER (GdiSurf + UserWm),
 * M14A bitmap-font atlas (EngDrawTextToBufferClipped), M41/M44 Installation
 * Engine, and the official Ape X 128x128 logo asset.
 *
 * M44-03 / M44-05 / M44-06:
 *   - Explicit kernel payload binding via GuiInstallerSetPayload (no stub).
 *   - Real stage progress callbacks from InstallRun (no hardcoded fake steps).
 *   - Synchronous PresentCb hook called at the end of every GuiInstallerRender.
 *   - Truthful failure status messages (no false rollback or bootable claims).
 *   - Zero-write cancel lock & duplicate-install prevention.
 *   - exFAT disabled while EXFAT_LICENSE_GATE_RESOLVED == 0U; when 1U, labeled Experimental.
 *   - Readable wrapped bitmap-font text with overflow detection.
 *   - Unmistakable keyboard focus halo & non-destructive per-HWND PeekMessage.
 * ============================================================================ */

#include "apex_gui_installer.h"
#include "apex_installer_logo.h"
#include "apex_font.h"

/* Official Ape X brand palette + dark high-contrast installer chrome */
#define GUI_COL_BG           0x00121814U
#define GUI_COL_SIDEBAR      0x000A100CU
#define GUI_COL_PANEL        0x001A221DU
#define GUI_COL_BRAND_GREEN  0x0010713BU
#define GUI_COL_BLACK        0x00000000U
#define GUI_COL_WHITE        0x00FFFFFFU
#define GUI_COL_ACCENT       0x0022A058U
#define GUI_COL_BORDER       0x003B4E43U
#define GUI_COL_BTN_IDLE     0x0026332BU
#define GUI_COL_BTN_DANGER   0x00992222U
#define GUI_COL_BTN_CANCELLED 0x005A4312U
#define GUI_COL_TEXT_BODY    0x00E6EFE9U
#define GUI_COL_TEXT_DIM     0x00A4B5AAU
#define GUI_COL_TEXT_WARN    0x00FFD166U
#define GUI_COL_DISABLED     0x001C211EU
#define GUI_COL_DISABLED_BDR 0x0049544EU
#define GUI_COL_DISABLED_TXT 0x006F7C74U
#define GUI_COL_FOCUS        0x00FFD166U

#define GUI_LOGO_X           12
#define GUI_LOGO_Y           16

#define GUI_CARD_X           162
#define GUI_CARD_Y           8
#define GUI_CARD_W           228
#define GUI_CARD_H           185
#define GUI_HDR_H            26
#define GUI_BODY_X0          170
#define GUI_BODY_X1          382
#define GUI_BODY_W           (GUI_BODY_X1 - GUI_BODY_X0)
#define GUI_BODY_Y1          189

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

static void gui_str_append(char *dst, SIZE_T cap, const char *src) {
    if (!dst || !src || cap == 0U) return;
    SIZE_T len = 0U;
    while (len + 1U < cap && dst[len] != '\0') len++;
    SIZE_T i = 0U;
    while (len + 1U < cap && src[i] != '\0') {
        dst[len++] = src[i++];
    }
    dst[len] = '\0';
}

static void gui_append_u64(char *dst, SIZE_T cap, uint64_t val) {
    char tmp[24];
    SIZE_T n = 0U;
    if (val == 0ULL) {
        tmp[n++] = '0';
    } else {
        while (val > 0ULL && n < sizeof(tmp)) {
            tmp[n++] = (char)('0' + (val % 10ULL));
            val /= 10ULL;
        }
    }
    SIZE_T len = 0U;
    while (len + 1U < cap && dst[len] != '\0') len++;
    while (n > 0U && len + 1U < cap) {
        dst[len++] = tmp[--n];
    }
    dst[len] = '\0';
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

static BOOLEAN gui_target_modified(const APEX_GUI_INSTALLER *ctx) {
    if (!ctx) return FALSE;
    return (ctx->InstallRes.TargetModified || ctx->InstallCompleted) ? TRUE : FALSE;
}

static const char *gui_fs_name(uint32_t fs_type) {
    return (fs_type == APEX_INSTALL_FS_EXFAT) ? "exFAT (Exp)" : "ext2";
}

static const char *gui_stage_label(APEX_INSTALL_STAGE stage) {
    switch (stage) {
        case APEX_INSTALL_STAGE_VALIDATE:     return "Stage: Validating";
        case APEX_INSTALL_STAGE_PREPARE_MBR:  return "Stage: Writing MBR";
        case APEX_INSTALL_STAGE_FORMAT_ROOT:  return "Stage: Formatting root";
        case APEX_INSTALL_STAGE_COPY_PAYLOAD: return "Stage: Copying payload";
        case APEX_INSTALL_STAGE_WRITE_BOOT:   return "Stage: Boot metadata";
        case APEX_INSTALL_STAGE_PRE_ACTIVATE_VERIFY: return "Stage: Verifying target";
        case APEX_INSTALL_STAGE_ACTIVATE:            return "Stage: Activating MBR";
        case APEX_INSTALL_STAGE_COMPLETE:     return "Stage: Complete";
        default:                              return "Stage: Working";
    }
}

static void gui_format_capacity(const APEX_INSTALL_DISK_INFO *info, char *out, SIZE_T cap) {
    out[0] = '\0';
    if (!info) return;
    uint64_t bytes = info->TotalBytes;
    const uint64_t kib = 1024ULL;
    const uint64_t mib = 1024ULL * 1024ULL;
    const uint64_t gib = 1024ULL * 1024ULL * 1024ULL;
    if (bytes >= gib) {
        uint64_t whole = bytes / gib;
        uint64_t tenths = ((bytes % gib) * 10ULL) / gib;
        gui_append_u64(out, cap, whole);
        if (tenths > 0ULL) {
            gui_str_append(out, cap, ".");
            gui_append_u64(out, cap, tenths);
        }
        gui_str_append(out, cap, " GiB");
    } else if (bytes >= mib) {
        gui_append_u64(out, cap, bytes / mib);
        gui_str_append(out, cap, " MiB");
    } else {
        gui_append_u64(out, cap, bytes / kib);
        gui_str_append(out, cap, " KiB");
    }
    gui_str_append(out, cap, " (");
    gui_append_u64(out, cap, info->SectorCount);
    gui_str_append(out, cap, " sect)");
}

static void gui_set_default_focus(APEX_GUI_INSTALLER *ctx) {
    if (!ctx) return;
    if (ctx->Cancelled || ctx->InstallInProgress) {
        ctx->FocusControl = APEX_GUI_FOCUS_NONE;
        return;
    }
    switch (ctx->Page) {
        case APEX_GUI_PAGE_WELCOME:
            ctx->FocusControl = APEX_GUI_FOCUS_NEXT;
            break;
        case APEX_GUI_PAGE_DISK_SELECT:
            ctx->FocusControl = (ctx->SelectedFs == APEX_INSTALL_FS_EXFAT && gui_exfat_allowed(ctx))
                                ? APEX_GUI_FOCUS_FS_EXFAT : APEX_GUI_FOCUS_FS_EXT2;
            break;
        case APEX_GUI_PAGE_CONFIRM_WIPE:
            ctx->FocusControl = ctx->ConfirmedWipe ? APEX_GUI_FOCUS_NEXT : APEX_GUI_FOCUS_CHK_WIPE;
            break;
        case APEX_GUI_PAGE_INSTALLING:
            ctx->FocusControl = APEX_GUI_FOCUS_NONE;
            break;
        case APEX_GUI_PAGE_COMPLETE:
        case APEX_GUI_PAGE_ERROR:
        default:
            ctx->FocusControl = APEX_GUI_FOCUS_NEXT;
            break;
    }
}

static void gui_cycle_focus(APEX_GUI_INSTALLER *ctx, int32_t dir) {
    APEX_GUI_FOCUS_ID order[6];
    int32_t count = 0;

    switch (ctx->Page) {
        case APEX_GUI_PAGE_WELCOME:
        case APEX_GUI_PAGE_COMPLETE:
            order[count++] = APEX_GUI_FOCUS_NEXT;
            order[count++] = APEX_GUI_FOCUS_CANCEL;
            break;
        case APEX_GUI_PAGE_DISK_SELECT:
            order[count++] = APEX_GUI_FOCUS_FS_EXT2;
            if (gui_exfat_allowed(ctx)) {
                order[count++] = APEX_GUI_FOCUS_FS_EXFAT;
            }
            order[count++] = APEX_GUI_FOCUS_BACK;
            order[count++] = APEX_GUI_FOCUS_NEXT;
            order[count++] = APEX_GUI_FOCUS_CANCEL;
            break;
        case APEX_GUI_PAGE_CONFIRM_WIPE:
            order[count++] = APEX_GUI_FOCUS_CHK_WIPE;
            order[count++] = APEX_GUI_FOCUS_BACK;
            order[count++] = APEX_GUI_FOCUS_NEXT;
            order[count++] = APEX_GUI_FOCUS_CANCEL;
            break;
        case APEX_GUI_PAGE_ERROR:
            order[count++] = APEX_GUI_FOCUS_BACK;
            order[count++] = APEX_GUI_FOCUS_NEXT;
            order[count++] = APEX_GUI_FOCUS_CANCEL;
            break;
        case APEX_GUI_PAGE_INSTALLING:
        default:
            ctx->FocusControl = APEX_GUI_FOCUS_NONE;
            return;
    }

    int32_t cur = 0;
    for (int32_t i = 0; i < count; ++i) {
        if (order[i] == ctx->FocusControl) {
            cur = i;
            break;
        }
    }
    int32_t next = (cur + dir) % count;
    if (next < 0) next += count;
    ctx->FocusControl = order[next];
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

static void gui_draw_dashed_frame(APEX_SURFACE *surf, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t col) {
    for (int32_t dx = 0; dx < w; dx += 5) {
        int32_t seg = (dx + 3 <= w) ? 3 : (w - dx);
        gui_fill_box(surf, x + dx, y, seg, 1, col);
        gui_fill_box(surf, x + dx, y + h - 1, seg, 1, col);
    }
    for (int32_t dy = 0; dy < h; dy += 5) {
        int32_t seg = (dy + 3 <= h) ? 3 : (h - dy);
        gui_fill_box(surf, x, y + dy, 1, seg, col);
        gui_fill_box(surf, x + w - 1, y + dy, 1, seg, col);
    }
}

static void gui_draw_focus_ring(APEX_SURFACE *surf, int32_t x, int32_t y, int32_t w, int32_t h) {
    gui_draw_frame(surf, x - 2, y - 2, w + 4, h + 4, GUI_COL_FOCUS);
    gui_draw_frame(surf, x - 1, y - 1, w + 2, h + 2, GUI_COL_FOCUS);
    gui_draw_frame(surf, x, y, w, h, GUI_COL_SIDEBAR);
}

static void gui_draw_text_clip(APEX_GUI_INSTALLER *ctx,
                               int32_t clip_x0, int32_t clip_y0,
                               int32_t clip_x1, int32_t clip_y1,
                               int32_t x, int32_t y,
                               const char *text, APEX_FONT_ID font_id,
                               uint32_t fg_rgb) {
    if (!ctx || !ctx->Surface || !ctx->Surface->Pixels || !text) return;
    LONG tw = EngMeasureTextWidth(text, font_id);
    if (x < clip_x0 || x + tw > clip_x1 || y < clip_y0 || y + 13 > clip_y1) {
        ctx->TextOverflowed = TRUE;
    }
    EngDrawTextToBufferClipped(ctx->Surface->Pixels,
                               (LONG)ctx->Surface->StridePixels,
                               (LONG)ctx->Surface->Height,
                               FALSE,
                               (LONG)clip_x0, (LONG)clip_y0,
                               (LONG)clip_x1, (LONG)clip_y1,
                               (LONG)x, (LONG)y,
                               text, font_id,
                               0xFF000000U | (fg_rgb & 0x00FFFFFFU),
                               0U);
}

static void gui_draw_text_centered(APEX_GUI_INSTALLER *ctx,
                                   int32_t rx, int32_t ry, int32_t rw, int32_t rh,
                                   const char *text, APEX_FONT_ID font_id,
                                   uint32_t fg_rgb, BOOLEAN strikethrough) {
    if (!ctx || !text) return;
    LONG tw = EngMeasureTextWidth(text, font_id);
    LONG lh = EngGetFontLineHeight(font_id);
    int32_t tx = rx + (rw - (int32_t)tw) / 2;
    int32_t ty = ry + (rh - (int32_t)lh) / 2;
    if (tx < rx + 2) tx = rx + 2;
    if (ty < ry) ty = ry;
    gui_draw_text_clip(ctx, rx + 1, ry, rx + rw - 1, ry + rh, tx, ty, text, font_id, fg_rgb);
    if (strikethrough && tw > 0) {
        int32_t sx = tx;
        int32_t sw = (int32_t)tw;
        if (sx + sw > rx + rw - 2) sw = (rx + rw - 2) - sx;
        if (sw > 0) {
            gui_fill_box(ctx->Surface, sx, ry + rh / 2, sw, 1, fg_rgb);
        }
    }
}

/* Word-wrapping bitmap-font text renderer; sets ctx->TextOverflowed if bottom bound is exceeded. */
static int32_t gui_draw_wrapped(APEX_GUI_INSTALLER *ctx,
                                int32_t x0, int32_t y0, int32_t max_w, int32_t max_y,
                                int32_t line_step, const char *text,
                                APEX_FONT_ID font_id, uint32_t fg_rgb) {
    if (!ctx || !text || max_w <= 4) return y0;
    char line[96];
    const char *p = text;
    int32_t y = y0;

    while (*p != '\0') {
        while (*p == ' ') p++;
        if (*p == '\0') break;
        if (*p == '\n') {
            p++;
            y += line_step;
            continue;
        }

        SIZE_T len = 0U;
        SIZE_T last_space_len = 0U;
        const char *last_space_ptr = NULL;
        const char *scan = p;

        while (*scan != '\0' && *scan != '\n' && len + 1U < sizeof(line)) {
            char ch = *scan;
            line[len] = ch;
            line[len + 1U] = '\0';
            LONG w = EngMeasureTextWidth(line, font_id);
            if (w > (LONG)max_w && len > 0U) {
                if (last_space_len > 0U) {
                    len = last_space_len;
                    scan = last_space_ptr;
                } else {
                    line[len] = '\0';
                }
                break;
            }
            len++;
            scan++;
            if (ch == ' ') {
                last_space_len = len - 1U;
                last_space_ptr = scan;
            }
        }
        while (len > 0U && line[len - 1U] == ' ') len--;
        line[len] = '\0';

        if (len > 0U) {
            gui_draw_text_clip(ctx, x0, y, x0 + max_w, max_y, x0, y, line, font_id, fg_rgb);
        }
        y += line_step;
        p = scan;
        if (*p == '\n') p++;
    }
    return y;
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
        ctx->FocusControl = APEX_GUI_FOCUS_CHK_WIPE;
        ctx->LastStatus   = STATUS_ACCESS_DENIED;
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
    ctx->FocusControl       = APEX_GUI_FOCUS_NONE;
    ctx->CurrentStage       = APEX_INSTALL_STAGE_VALIDATE;
    ctx->StageCallbackCount = 0U;
    ctx->ProgressPct        = 0U;

    APEX_INSTALL_SPEC spec;
    gui_zero_mem(&spec, sizeof(spec));
    spec.RootFsType          = ctx->SelectedFs;
    spec.Flags               = APEX_INSTALL_FLAG_CONFIRM_WIPE | ctx->ExtraFlags;
    spec.Hostname            = ctx->Hostname[0] ? ctx->Hostname : "APEX-OS";
    spec.KernelImage           = ctx->KernelImage;
    spec.KernelSize            = ctx->KernelSize;
    spec.ExpectedKernelFnv1a   = ctx->ExpectedKernelFnv1a;
    spec.GrubBootImg           = ctx->GrubBootImg;
    spec.GrubBootSize          = ctx->GrubBootSize;
    spec.ExpectedGrubBootFnv1a = ctx->ExpectedGrubBootFnv1a;
    spec.GrubCoreImg           = ctx->GrubCoreImg;
    spec.GrubCoreSize          = ctx->GrubCoreSize;
    spec.ExpectedGrubCoreFnv1a = ctx->ExpectedGrubCoreFnv1a;
    spec.RuntimeFiles          = ctx->RuntimeFiles;
    spec.RuntimeFileCount      = ctx->RuntimeFileCount;
    spec.ReadAssetCb           = ctx->ReadAssetCb;
    spec.FreeAssetCb           = ctx->FreeAssetCb;
    spec.AssetCtx              = ctx->AssetCtx;
    spec.ProgressCb            = gui_install_progress_cb;
    spec.ProgressCtx           = ctx;

    NTSTATUS st = InstallRun(ctx->TargetDisk, &spec, &ctx->InstallRes);
    if (!NT_SUCCESS(st)) {
        ctx->InstallInProgress = FALSE;
        ctx->Page              = APEX_GUI_PAGE_ERROR;
        ctx->ProgressPct       = 0U;
        ctx->LastStatus        = st;
        gui_set_default_focus(ctx);
        if (ctx->InstallRes.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES) {
            gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                         "Install refused before disk writes; target disk untouched.");
        } else if (ctx->InstallRes.FailedStage == APEX_INSTALL_STAGE_PRE_ACTIVATE_VERIFY) {
            gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                         "Pre-activation verify failed; MBR left inactive (disk NOT rolled back).");
        } else if (ctx->InstallRes.FailedStage == APEX_INSTALL_STAGE_ACTIVATE &&
                   ctx->InstallRes.FailureKind == APEX_INSTALL_FAIL_VERIFY) {
            gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                         "MBR activation read-back failed; disk state unknown (no cleanup; NOT rolled back).");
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

    /* Stage 5 pre-activate verify + Stage 6c 512-byte MBR read-back already ran
     * inside InstallRun(); populate BootCheck summary read-only with zero writes. */
    st = InstallVerifyBootTarget(ctx->TargetDisk, &ctx->BootCheck);
    if (!NT_SUCCESS(st)) {
        ctx->InstallInProgress      = FALSE;
        ctx->InstallRes.State       = APEX_INSTALL_STATE_FAILED;
        ctx->InstallRes.FailureKind = APEX_INSTALL_FAIL_VERIFY;
        ctx->InstallRes.FailedStage = APEX_INSTALL_STAGE_ACTIVATE;
        ctx->Page                   = APEX_GUI_PAGE_ERROR;
        ctx->ProgressPct            = 0U;
        ctx->LastStatus             = st;
        gui_set_default_focus(ctx);
        gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                     "MBR activation read-back failed; disk state unknown (no cleanup; NOT rolled back).");
        (void)GuiInstallerRender(ctx);
        return st;
    }

    ctx->InstallInProgress = FALSE;
    ctx->InstallCompleted  = TRUE;
    ctx->Page              = APEX_GUI_PAGE_COMPLETE;
    ctx->CurrentStage      = APEX_INSTALL_STAGE_COMPLETE;
    ctx->ProgressPct       = 100U;
    ctx->LastStatus        = STATUS_SUCCESS;
    gui_set_default_focus(ctx);
    gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                 "Apex OS payload installed and verified.");
    (void)GuiInstallerRender(ctx);
    return STATUS_SUCCESS;
}

NTSTATUS GuiInstallerCreate(APEX_GUI_INSTALLER *ctx, APEX_BLOCK_DEV *target_disk, const char *hostname) {
    if (!ctx || !target_disk) return STATUS_INVALID_PARAMETER;
    gui_zero_mem(ctx, sizeof(*ctx));

    ctx->TargetDisk   = target_disk;
    ctx->Page         = APEX_GUI_PAGE_WELCOME;
    ctx->FocusControl = APEX_GUI_FOCUS_NEXT;
    ctx->SelectedFs   = APEX_INSTALL_FS_EXT2;
    ctx->LastStatus   = STATUS_SUCCESS;
    gui_str_copy(ctx->Hostname, sizeof(ctx->Hostname),
                 (hostname && hostname[0]) ? hostname : "APEX-OS");
    gui_str_copy(ctx->DiskLabel, sizeof(ctx->DiskLabel),
                 "Target Disk (512B)");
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
    {
        USER_PAINTSTRUCT ps;
        if (UserWmBeginPaint(ctx->Hwnd, &ps)) {
            st = GuiInstallerRender(ctx);
            (void)UserWmEndPaint(ctx->Hwnd);
            return st;
        }
    }
    return GuiInstallerRender(ctx);
}

void GuiInstallerSetPayload(APEX_GUI_INSTALLER *ctx, const void *kernel_image,
                            uint32_t kernel_size, uint32_t expected_fnv1a) {
    if (!ctx) return;
    ctx->KernelImage         = kernel_image;
    ctx->KernelSize          = kernel_size;
    ctx->ExpectedKernelFnv1a = expected_fnv1a;
}

void GuiInstallerSetBootAssets(APEX_GUI_INSTALLER *ctx,
                               const void *grub_boot_img, uint32_t grub_boot_size,
                               uint32_t expected_boot_fnv1a,
                               const void *grub_core_img, uint32_t grub_core_size,
                               uint32_t expected_core_fnv1a,
                               const APEX_INSTALL_RUNTIME_FILE *runtime_files,
                               uint32_t runtime_file_count) {
    if (!ctx) return;
    ctx->GrubBootImg           = grub_boot_img;
    ctx->GrubBootSize          = grub_boot_size;
    ctx->ExpectedGrubBootFnv1a = expected_boot_fnv1a;
    ctx->GrubCoreImg           = grub_core_img;
    ctx->GrubCoreSize          = grub_core_size;
    ctx->ExpectedGrubCoreFnv1a = expected_core_fnv1a;
    ctx->RuntimeFiles          = runtime_files;
    ctx->RuntimeFileCount      = runtime_file_count;
}

void GuiInstallerSetAssetProvider(APEX_GUI_INSTALLER *ctx,
                                  APEX_INSTALL_READ_ASSET_FN read_cb,
                                  APEX_INSTALL_FREE_ASSET_FN free_cb,
                                  void *asset_ctx) {
    if (!ctx) return;
    ctx->ReadAssetCb = read_cb;
    ctx->FreeAssetCb = free_cb;
    ctx->AssetCtx    = asset_ctx;
}

void GuiInstallerSetDiskLabel(APEX_GUI_INSTALLER *ctx, const char *label) {
    if (!ctx || !label || label[0] == '\0') return;
    gui_str_copy(ctx->DiskLabel, sizeof(ctx->DiskLabel), label);
}

void GuiInstallerSetPresentCallback(APEX_GUI_INSTALLER *ctx,
                                    APEX_GUI_PRESENT_FN present_cb,
                                    void *present_ctx) {
    if (!ctx) return;
    ctx->PresentCb  = present_cb;
    ctx->PresentCtx = present_ctx;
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

static void gui_render_button(APEX_GUI_INSTALLER *ctx,
                              int32_t x, int32_t y, int32_t w, int32_t h,
                              uint32_t fill, uint32_t border, uint32_t txt_col,
                              const char *label, BOOLEAN focused, BOOLEAN disabled) {
    gui_fill_box(ctx->Surface, x, y, w, h, fill);
    if (disabled) {
        gui_draw_dashed_frame(ctx->Surface, x, y, w, h, border);
    } else {
        gui_draw_frame(ctx->Surface, x, y, w, h, border);
    }
    if (focused && !disabled) {
        gui_draw_focus_ring(ctx->Surface, x, y, w, h);
    }
    gui_draw_text_centered(ctx, x, y, w, h, label,
                           focused ? ApexFontUiBold : ApexFontUiRegular,
                           txt_col, FALSE);
}

NTSTATUS GuiInstallerRender(APEX_GUI_INSTALLER *ctx) {
    static const char *kStepLabels[5] = {
        "1. Welcome",
        "2. Target Disk",
        "3. Confirm Wipe",
        "4. Installing",
        "5. Complete"
    };

    if (!ctx || !ctx->Surface) return STATUS_INVALID_PARAMETER;
    APEX_SURFACE *s = ctx->Surface;
    ctx->TextOverflowed = FALSE;

    char cap_buf[40];
    char line_buf[96];
    gui_format_capacity(&ctx->DiskInfo, cap_buf, sizeof(cap_buf));

    /* Main window background + left branding sidebar */
    gui_fill_box(s, 0, 0, (int32_t)APEX_GUI_INST_WIDTH, (int32_t)APEX_GUI_INST_HEIGHT, GUI_COL_BG);
    gui_fill_box(s, 0, 0, 152, (int32_t)APEX_GUI_INST_HEIGHT, GUI_COL_SIDEBAR);
    gui_fill_box(s, 152, 0, 2, (int32_t)APEX_GUI_INST_HEIGHT, GUI_COL_BRAND_GREEN);

    /* Official Ape X 128x128 logo rendered directly into the GDI framebuffer (untouched bounds) */
    (void)ApexInstallerLogoRender(GUI_LOGO_X, GUI_LOGO_Y, 1U, gui_logo_plot_cb, s);
    gui_draw_frame(s, GUI_LOGO_X - 2, GUI_LOGO_Y - 2,
                   (int32_t)APEX_INSTALLER_LOGO_WIDTH + 4,
                   (int32_t)APEX_INSTALLER_LOGO_HEIGHT + 4,
                   GUI_COL_BRAND_GREEN);

    /* Left sidebar labeled step pills (0..4) */
    for (int32_t step = 0; step < 5; ++step) {
        int32_t sy = 149 + step * 18;
        BOOLEAN active = ((int32_t)ctx->Page == step) ? TRUE : FALSE;
        BOOLEAN err_step = (ctx->Page == APEX_GUI_PAGE_ERROR && step == 3) ? TRUE : FALSE;
        uint32_t col = err_step ? GUI_COL_BTN_DANGER : (active ? GUI_COL_ACCENT : GUI_COL_BTN_IDLE);
        uint32_t bdr = (active || err_step) ? GUI_COL_WHITE : GUI_COL_BORDER;
        uint32_t tcol = (active || err_step) ? GUI_COL_WHITE : GUI_COL_TEXT_DIM;
        gui_fill_box(s, 12, sy, 128, 17, col);
        gui_draw_frame(s, 12, sy, 128, 17, bdr);
        gui_draw_text_clip(ctx, 15, sy, 138, sy + 17, 17, sy,
                           kStepLabels[step],
                           (active || err_step) ? ApexFontUiBold : ApexFontUiRegular,
                           tcol);
    }

    /* Main content card */
    gui_fill_box(s, GUI_CARD_X, GUI_CARD_Y, GUI_CARD_W, GUI_CARD_H, GUI_COL_PANEL);
    gui_draw_frame(s, GUI_CARD_X, GUI_CARD_Y, GUI_CARD_W, GUI_CARD_H, GUI_COL_BORDER);

    /* Page header banner & title */
    const char *title = "Ape X Installer";
    uint32_t hdr_col = GUI_COL_BRAND_GREEN;
    if (ctx->Cancelled) {
        title = gui_target_modified(ctx) ? "Installer Exited" : "Install Cancelled";
        hdr_col = GUI_COL_BTN_CANCELLED;
    } else if (ctx->Page == APEX_GUI_PAGE_DISK_SELECT) {
        title = "Select Target Disk";
    } else if (ctx->Page == APEX_GUI_PAGE_CONFIRM_WIPE) {
        title = "Confirm Disk Wipe";
    } else if (ctx->Page == APEX_GUI_PAGE_INSTALLING) {
        title = "Installing Ape X";
    } else if (ctx->Page == APEX_GUI_PAGE_COMPLETE) {
        title = "Install Complete";
    } else if (ctx->Page == APEX_GUI_PAGE_ERROR) {
        title = "Installation Error";
        hdr_col = GUI_COL_BTN_DANGER;
    }
    gui_fill_box(s, GUI_CARD_X, GUI_CARD_Y, GUI_CARD_W, GUI_HDR_H, hdr_col);
    gui_draw_text_clip(ctx, GUI_BODY_X0, GUI_CARD_Y + 2, GUI_BODY_X1, GUI_CARD_Y + GUI_HDR_H,
                       GUI_BODY_X0, GUI_CARD_Y + 5, title, ApexFontUiBold, GUI_COL_WHITE);

    /* Page body */
    if (ctx->Cancelled) {
        int32_t y = 42;
        uint32_t badge_col = gui_target_modified(ctx) ? GUI_COL_TEXT_WARN : GUI_COL_ACCENT;
        const char *summary = gui_target_modified(ctx)
                              ? "Disk status: MODIFIED"
                              : "Disk status: UNTOUCHED";
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, GUI_BODY_Y1, 16,
                             summary, ApexFontUiBold, badge_col);
        y += 4;
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, GUI_BODY_Y1, 16,
                             ctx->StatusText, ApexFontUiRegular, GUI_COL_TEXT_BODY);
        y += 6;
        line_buf[0] = '\0';
        gui_str_append(line_buf, sizeof(line_buf), "Disk: ");
        gui_str_append(line_buf, sizeof(line_buf), ctx->DiskLabel);
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, GUI_BODY_Y1, 15,
                             line_buf, ApexFontUiRegular, GUI_COL_TEXT_DIM);
        (void)gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, GUI_BODY_Y1, 15,
                               "Further install input locked.", ApexFontUiRegular, GUI_COL_TEXT_DIM);
    } else if (ctx->Page == APEX_GUI_PAGE_WELCOME) {
        int32_t y = 40;
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, GUI_BODY_Y1, 16,
                             "Install Ape X payload to a dedicated target disk.",
                             ApexFontUiRegular, GUI_COL_TEXT_BODY);
        y += 4;
        line_buf[0] = '\0';
        gui_str_append(line_buf, sizeof(line_buf), "Disk: ");
        gui_str_append(line_buf, sizeof(line_buf), ctx->DiskLabel);
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, GUI_BODY_Y1, 15,
                             line_buf, ApexFontUiRegular, GUI_COL_TEXT_BODY);
        line_buf[0] = '\0';
        gui_str_append(line_buf, sizeof(line_buf), "Size: ");
        gui_str_append(line_buf, sizeof(line_buf), cap_buf);
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, GUI_BODY_Y1, 15,
                             line_buf, ApexFontUiRegular, GUI_COL_TEXT_DIM);
        line_buf[0] = '\0';
        gui_str_append(line_buf, sizeof(line_buf), "Host: ");
        gui_str_append(line_buf, sizeof(line_buf), ctx->Hostname);
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, GUI_BODY_Y1, 15,
                             line_buf, ApexFontUiRegular, GUI_COL_TEXT_DIM);
        (void)gui_draw_wrapped(ctx, GUI_BODY_X0, 156, GUI_BODY_W, GUI_BODY_Y1, 15,
                               "Tab: focus  Enter: Next\nEsc: Cancel (zero writes)",
                               ApexFontUiRegular, GUI_COL_TEXT_DIM);
    } else if (ctx->Page == APEX_GUI_PAGE_DISK_SELECT) {
        BOOLEAN exfat_ok = gui_exfat_allowed(ctx);
        int32_t y = 39;
        line_buf[0] = '\0';
        gui_str_append(line_buf, sizeof(line_buf), "Disk: ");
        gui_str_append(line_buf, sizeof(line_buf), ctx->DiskLabel);
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, 92, 15,
                             line_buf, ApexFontUiRegular, GUI_COL_TEXT_BODY);
        line_buf[0] = '\0';
        gui_str_append(line_buf, sizeof(line_buf), "Size: ");
        gui_str_append(line_buf, sizeof(line_buf), cap_buf);
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, 92, 15,
                             line_buf, ApexFontUiRegular, GUI_COL_TEXT_DIM);
        (void)gui_draw_text_clip(ctx, GUI_BODY_X0, 74, GUI_BODY_X1, 92,
                                 GUI_BODY_X0, 75, "Filesystem:",
                                 ApexFontUiBold, GUI_COL_TEXT_BODY);

        BOOLEAN ext2_sel  = (ctx->SelectedFs == APEX_INSTALL_FS_EXT2) ? TRUE : FALSE;
        BOOLEAN exfat_sel = (exfat_ok && ctx->SelectedFs == APEX_INSTALL_FS_EXFAT) ? TRUE : FALSE;
        uint32_t c_ext2   = ext2_sel ? GUI_COL_ACCENT : GUI_COL_BTN_IDLE;
        uint32_t c_exfat  = !exfat_ok ? GUI_COL_DISABLED : (exfat_sel ? GUI_COL_ACCENT : GUI_COL_BTN_IDLE);
        uint32_t f_exfat  = exfat_ok ? (exfat_sel ? GUI_COL_WHITE : GUI_COL_BORDER) : GUI_COL_DISABLED_BDR;
        uint32_t t_exfat  = exfat_ok ? GUI_COL_WHITE : GUI_COL_DISABLED_TXT;

        gui_fill_box(s, APEX_OPT_EXT2_X, APEX_OPT_EXT2_Y, APEX_OPT_EXT2_W, APEX_OPT_EXT2_H, c_ext2);
        gui_draw_frame(s, APEX_OPT_EXT2_X, APEX_OPT_EXT2_Y, APEX_OPT_EXT2_W, APEX_OPT_EXT2_H,
                       ext2_sel ? GUI_COL_WHITE : GUI_COL_BORDER);
        if (ctx->FocusControl == APEX_GUI_FOCUS_FS_EXT2) {
            gui_draw_focus_ring(s, APEX_OPT_EXT2_X, APEX_OPT_EXT2_Y, APEX_OPT_EXT2_W, APEX_OPT_EXT2_H);
        }
        gui_draw_text_centered(ctx, APEX_OPT_EXT2_X, APEX_OPT_EXT2_Y, APEX_OPT_EXT2_W, APEX_OPT_EXT2_H,
                               ext2_sel ? "(*) ext2" : "( ) ext2",
                               ext2_sel ? ApexFontUiBold : ApexFontUiRegular,
                               GUI_COL_WHITE, FALSE);

        gui_fill_box(s, APEX_OPT_EXFAT_X, APEX_OPT_EXFAT_Y, APEX_OPT_EXFAT_W, APEX_OPT_EXFAT_H, c_exfat);
        if (exfat_ok) {
            gui_draw_frame(s, APEX_OPT_EXFAT_X, APEX_OPT_EXFAT_Y, APEX_OPT_EXFAT_W, APEX_OPT_EXFAT_H, f_exfat);
            if (ctx->FocusControl == APEX_GUI_FOCUS_FS_EXFAT) {
                gui_draw_focus_ring(s, APEX_OPT_EXFAT_X, APEX_OPT_EXFAT_Y, APEX_OPT_EXFAT_W, APEX_OPT_EXFAT_H);
            }
        } else {
            gui_draw_dashed_frame(s, APEX_OPT_EXFAT_X, APEX_OPT_EXFAT_Y, APEX_OPT_EXFAT_W, APEX_OPT_EXFAT_H, f_exfat);
        }
        gui_draw_text_centered(ctx, APEX_OPT_EXFAT_X, APEX_OPT_EXFAT_Y, APEX_OPT_EXFAT_W, APEX_OPT_EXFAT_H,
                               exfat_ok ? (exfat_sel ? "(*) exFAT*" : "( ) exFAT*") : "exFAT (RO)",
                               exfat_sel ? ApexFontUiBold : ApexFontUiRegular,
                               t_exfat, exfat_ok ? FALSE : TRUE);

        const char *note = ctx->StatusText;
        uint32_t note_col = GUI_COL_TEXT_DIM;
        if (ctx->LastStatus == STATUS_MEDIA_WRITE_PROTECTED) {
            note_col = GUI_COL_TEXT_WARN;
        } else if (!exfat_ok) {
            note = "exFAT is read-only and disabled for install.";
        } else if (exfat_sel) {
            note_col = GUI_COL_TEXT_WARN;
            note = "*exFAT is Experimental (not stable; boot uses ext2).";
        } else {
            note = "ext2 is default. *exFAT is Experimental.";
        }
        (void)gui_draw_wrapped(ctx, GUI_BODY_X0, 127, GUI_BODY_W, 169, 15,
                               note, ApexFontUiRegular, note_col);
        (void)gui_draw_text_clip(ctx, GUI_BODY_X0, 170, GUI_BODY_X1, GUI_BODY_Y1,
                                 GUI_BODY_X0, 171, "Arrows: focus  Enter: Next",
                                 ApexFontUiRegular, GUI_COL_TEXT_DIM);
    } else if (ctx->Page == APEX_GUI_PAGE_CONFIRM_WIPE) {
        int32_t y = 39;
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, 118, 15,
                             "WARNING: All data on target disk will be erased!",
                             ApexFontUiBold, GUI_COL_TEXT_WARN);
        y += 2;
        line_buf[0] = '\0';
        gui_str_append(line_buf, sizeof(line_buf), "Disk: ");
        gui_str_append(line_buf, sizeof(line_buf), ctx->DiskLabel);
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, 118, 15,
                             line_buf, ApexFontUiRegular, GUI_COL_TEXT_BODY);
        line_buf[0] = '\0';
        gui_str_append(line_buf, sizeof(line_buf), cap_buf);
        gui_str_append(line_buf, sizeof(line_buf), " - ");
        gui_str_append(line_buf, sizeof(line_buf), gui_fs_name(ctx->SelectedFs));
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, 118, 15,
                             line_buf, ApexFontUiRegular, GUI_COL_TEXT_DIM);
        line_buf[0] = '\0';
        gui_str_append(line_buf, sizeof(line_buf), "Existing: ");
        if (ctx->DiskInfo.HasExistingApexInstall) {
            gui_str_append(line_buf, sizeof(line_buf), "Apex gen ");
            gui_append_u64(line_buf, sizeof(line_buf), ctx->DiskInfo.ExistingGeneration);
        } else if (ctx->DiskInfo.HasExistingMbr) {
            gui_str_append(line_buf, sizeof(line_buf), "MBR partition table");
        } else {
            gui_str_append(line_buf, sizeof(line_buf), "none");
        }
        (void)gui_draw_text_clip(ctx, GUI_BODY_X0, y, GUI_BODY_X1, 120,
                                 GUI_BODY_X0, y, line_buf, ApexFontUiRegular, GUI_COL_TEXT_DIM);

        uint32_t chk_col = ctx->ConfirmedWipe ? GUI_COL_ACCENT : GUI_COL_BTN_IDLE;
        gui_fill_box(s, APEX_CHK_WIPE_X, APEX_CHK_WIPE_Y, APEX_CHK_WIPE_W, APEX_CHK_WIPE_H, chk_col);
        gui_draw_frame(s, APEX_CHK_WIPE_X, APEX_CHK_WIPE_Y, APEX_CHK_WIPE_W, APEX_CHK_WIPE_H, GUI_COL_WHITE);
        if (ctx->FocusControl == APEX_GUI_FOCUS_CHK_WIPE) {
            gui_draw_focus_ring(s, APEX_CHK_WIPE_X, APEX_CHK_WIPE_Y, APEX_CHK_WIPE_W, APEX_CHK_WIPE_H);
        }
        gui_draw_text_centered(ctx, APEX_CHK_WIPE_X, APEX_CHK_WIPE_Y, APEX_CHK_WIPE_W, APEX_CHK_WIPE_H,
                               ctx->ConfirmedWipe ? "[X] Wipe disk confirmed" : "[ ] Confirm disk wipe",
                               ApexFontUiBold, GUI_COL_WHITE, FALSE);

        const char *hint = ctx->ConfirmedWipe
                           ? "Ready. Press Enter to install."
                           : "Space: confirm wipe  Esc: cancel";
        uint32_t hcol = GUI_COL_TEXT_DIM;
        if (!ctx->ConfirmedWipe && ctx->LastStatus == STATUS_ACCESS_DENIED) {
            hint = ctx->StatusText;
            hcol = GUI_COL_TEXT_WARN;
        }
        (void)gui_draw_wrapped(ctx, GUI_BODY_X0, 154, GUI_BODY_W, GUI_BODY_Y1, 15,
                               hint, ApexFontUiRegular, hcol);
    } else if (ctx->Page == APEX_GUI_PAGE_INSTALLING || ctx->Page == APEX_GUI_PAGE_COMPLETE) {
        const char *stage_s = (ctx->Page == APEX_GUI_PAGE_COMPLETE)
                              ? "Stage: Complete"
                              : gui_stage_label(ctx->CurrentStage);
        (void)gui_draw_text_clip(ctx, GUI_BODY_X0, 40, GUI_BODY_X1, 58,
                                 GUI_BODY_X0, 41, stage_s, ApexFontUiBold, GUI_COL_WHITE);

        line_buf[0] = '\0';
        gui_str_append(line_buf, sizeof(line_buf), "Disk: ");
        gui_str_append(line_buf, sizeof(line_buf), ctx->DiskLabel);
        (void)gui_draw_wrapped(ctx, GUI_BODY_X0, 60, GUI_BODY_W, 96, 15,
                               line_buf, ApexFontUiRegular, GUI_COL_TEXT_BODY);

        char pct_buf[16];
        pct_buf[0] = '\0';
        gui_append_u64(pct_buf, sizeof(pct_buf), ctx->ProgressPct);
        gui_str_append(pct_buf, sizeof(pct_buf), "%");

        line_buf[0] = '\0';
        gui_str_append(line_buf, sizeof(line_buf), "Progress: ");
        gui_str_append(line_buf, sizeof(line_buf), pct_buf);
        gui_str_append(line_buf, sizeof(line_buf), "  FS: ");
        gui_str_append(line_buf, sizeof(line_buf), gui_fs_name(ctx->SelectedFs));
        (void)gui_draw_text_clip(ctx, GUI_BODY_X0, 76, GUI_BODY_X1, 93,
                                 GUI_BODY_X0, 76, line_buf, ApexFontUiRegular, GUI_COL_TEXT_DIM);

        int32_t bar_w = 204;
        int32_t fill_w = (int32_t)((ctx->ProgressPct * (uint32_t)bar_w) / 100U);
        if (fill_w > bar_w) fill_w = bar_w;
        gui_fill_box(s, 174, 95, bar_w, 22, GUI_COL_BTN_IDLE);
        if (fill_w > 0) gui_fill_box(s, 174, 95, fill_w, 22, GUI_COL_ACCENT);
        gui_draw_frame(s, 174, 95, bar_w, 22, GUI_COL_WHITE);
        gui_draw_text_centered(ctx, 174, 95, bar_w, 22, pct_buf, ApexFontUiBold, GUI_COL_WHITE, FALSE);

        int32_t y = gui_draw_wrapped(ctx, GUI_BODY_X0, 122, GUI_BODY_W, GUI_BODY_Y1, 15,
                                     ctx->StatusText, ApexFontUiRegular, GUI_COL_TEXT_BODY);
        if (ctx->Page == APEX_GUI_PAGE_COMPLETE) {
            (void)gui_draw_wrapped(ctx, GUI_BODY_X0, y + 2, GUI_BODY_W, GUI_BODY_Y1, 14,
                                   "Files & MBR checked (not boot-tested).",
                                   ApexFontUiRegular, GUI_COL_TEXT_DIM);
        }
    } else if (ctx->Page == APEX_GUI_PAGE_ERROR) {
        const char *state_hdr = gui_target_modified(ctx)
                                ? "Target disk modified (NOT rolled back)"
                                : "Target disk untouched (0 writes)";
        int32_t y = 40;
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, GUI_BODY_Y1, 15,
                             state_hdr, ApexFontUiBold, GUI_COL_TEXT_WARN);
        y += 4;
        y = gui_draw_wrapped(ctx, GUI_BODY_X0, y, GUI_BODY_W, 168, 16,
                             ctx->StatusText, ApexFontUiRegular, GUI_COL_TEXT_BODY);
        (void)y;
        (void)gui_draw_text_clip(ctx, GUI_BODY_X0, 170, GUI_BODY_X1, GUI_BODY_Y1,
                                 GUI_BODY_X0, 171, "Enter: Retry   Esc: Exit",
                                 ApexFontUiRegular, GUI_COL_TEXT_DIM);
    }

    /* Footer action buttons: Back, Next/Install/Finish/Retry, Cancel/Exit */
    BOOLEAN back_enabled = (!ctx->Cancelled &&
                            (ctx->Page == APEX_GUI_PAGE_DISK_SELECT ||
                             ctx->Page == APEX_GUI_PAGE_CONFIRM_WIPE ||
                             ctx->Page == APEX_GUI_PAGE_ERROR)) ? TRUE : FALSE;
    BOOLEAN next_enabled = (!ctx->Cancelled && !ctx->InstallInProgress &&
                            !(ctx->Page == APEX_GUI_PAGE_CONFIRM_WIPE && !ctx->ConfirmedWipe))
                           ? TRUE : FALSE;
    BOOLEAN cancel_enabled = (!ctx->Cancelled && !ctx->InstallInProgress) ? TRUE : FALSE;

    const char *next_lbl = "Next";
    if (ctx->Page == APEX_GUI_PAGE_CONFIRM_WIPE) {
        next_lbl = "Install";
    } else if (ctx->Page == APEX_GUI_PAGE_INSTALLING) {
        next_lbl = "Wait...";
    } else if (ctx->Page == APEX_GUI_PAGE_COMPLETE) {
        next_lbl = "Finish";
    } else if (ctx->Page == APEX_GUI_PAGE_ERROR) {
        next_lbl = "Retry";
    }
    const char *cancel_lbl = gui_target_modified(ctx) ? "Exit" : "Cancel";

    gui_render_button(ctx, APEX_BTN_BACK_X, APEX_BTN_BACK_Y, APEX_BTN_BACK_W, APEX_BTN_BACK_H,
                      back_enabled ? GUI_COL_BTN_IDLE : GUI_COL_DISABLED,
                      back_enabled ? GUI_COL_BORDER : GUI_COL_DISABLED_BDR,
                      back_enabled ? GUI_COL_WHITE : GUI_COL_DISABLED_TXT,
                      "Back",
                      (ctx->FocusControl == APEX_GUI_FOCUS_BACK) ? TRUE : FALSE,
                      back_enabled ? FALSE : TRUE);

    gui_render_button(ctx, APEX_BTN_NEXT_X, APEX_BTN_NEXT_Y, APEX_BTN_NEXT_W, APEX_BTN_NEXT_H,
                      next_enabled ? GUI_COL_ACCENT : GUI_COL_DISABLED,
                      next_enabled ? GUI_COL_WHITE : GUI_COL_DISABLED_BDR,
                      next_enabled ? GUI_COL_WHITE : GUI_COL_DISABLED_TXT,
                      next_lbl,
                      (ctx->FocusControl == APEX_GUI_FOCUS_NEXT) ? TRUE : FALSE,
                      next_enabled ? FALSE : TRUE);

    gui_render_button(ctx, APEX_BTN_CANCEL_X, APEX_BTN_CANCEL_Y, APEX_BTN_CANCEL_W, APEX_BTN_CANCEL_H,
                      cancel_enabled ? GUI_COL_BTN_IDLE : GUI_COL_DISABLED,
                      cancel_enabled ? GUI_COL_BORDER : GUI_COL_DISABLED_BDR,
                      cancel_enabled ? GUI_COL_WHITE : GUI_COL_DISABLED_TXT,
                      cancel_lbl,
                      (ctx->FocusControl == APEX_GUI_FOCUS_CANCEL) ? TRUE : FALSE,
                      cancel_enabled ? FALSE : TRUE);

    ctx->RenderCount++;
    ctx->LastFrameCrc32 = GdiSurfCrc32(s);
    if (ctx->PresentCb) {
        ctx->PresentCount++;
        ctx->PresentCb(ctx->PresentCtx, ctx);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS gui_do_back(APEX_GUI_INSTALLER *ctx) {
    if (ctx->Page == APEX_GUI_PAGE_DISK_SELECT) {
        ctx->Page = APEX_GUI_PAGE_WELCOME;
    } else if (ctx->Page == APEX_GUI_PAGE_CONFIRM_WIPE) {
        ctx->Page = APEX_GUI_PAGE_DISK_SELECT;
    } else if (ctx->Page == APEX_GUI_PAGE_ERROR) {
        ctx->Page = APEX_GUI_PAGE_CONFIRM_WIPE;
        ctx->ConfirmedWipe = FALSE;
    }
    ctx->LastStatus = STATUS_SUCCESS;
    gui_set_default_focus(ctx);
    return GuiInstallerRender(ctx);
}

static NTSTATUS gui_do_cancel(APEX_GUI_INSTALLER *ctx) {
    ctx->Cancelled     = TRUE;
    ctx->ConfirmedWipe = FALSE;
    ctx->FocusControl  = APEX_GUI_FOCUS_NONE;
    ctx->LastStatus    = STATUS_SUCCESS;
    if (!gui_target_modified(ctx)) {
        gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                     "Installation cancelled by user; zero writes performed.");
    } else {
        gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                     "Installer exited after disk writes; target disk was modified.");
    }
    return GuiInstallerRender(ctx);
}

static NTSTATUS gui_do_advance(APEX_GUI_INSTALLER *ctx) {
    if (ctx->Page == APEX_GUI_PAGE_WELCOME) {
        ctx->Page = APEX_GUI_PAGE_DISK_SELECT;
        ctx->LastStatus = STATUS_SUCCESS;
        gui_set_default_focus(ctx);
        return GuiInstallerRender(ctx);
    }
    if (ctx->Page == APEX_GUI_PAGE_DISK_SELECT) {
        ctx->Page = APEX_GUI_PAGE_CONFIRM_WIPE;
        ctx->ConfirmedWipe = FALSE;
        ctx->LastStatus = STATUS_SUCCESS;
        gui_set_default_focus(ctx);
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
        ctx->LastStatus = STATUS_SUCCESS;
        gui_set_default_focus(ctx);
        return GuiInstallerRender(ctx);
    }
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
        return gui_do_cancel(ctx);
    }

    if (vk == APEX_VK_BACK) {
        return gui_do_back(ctx);
    }

    if (vk == APEX_VK_TAB) {
        if (ctx->Page == APEX_GUI_PAGE_DISK_SELECT) {
            if (gui_exfat_allowed(ctx)) {
                ctx->SelectedFs = (ctx->SelectedFs == APEX_INSTALL_FS_EXT2)
                                  ? APEX_INSTALL_FS_EXFAT : APEX_INSTALL_FS_EXT2;
                ctx->FocusControl = (ctx->SelectedFs == APEX_INSTALL_FS_EXFAT)
                                    ? APEX_GUI_FOCUS_FS_EXFAT : APEX_GUI_FOCUS_FS_EXT2;
                ctx->LastStatus = STATUS_SUCCESS;
            } else {
                ctx->SelectedFs   = APEX_INSTALL_FS_EXT2;
                ctx->FocusControl = APEX_GUI_FOCUS_FS_EXT2;
                ctx->LastStatus   = STATUS_MEDIA_WRITE_PROTECTED;
                gui_str_copy(ctx->StatusText, sizeof(ctx->StatusText),
                             "exFAT install disabled (read-only gate active).");
            }
        } else {
            gui_cycle_focus(ctx, 1);
        }
        return GuiInstallerRender(ctx);
    }

    if (vk == APEX_VK_RIGHT || vk == APEX_VK_DOWN) {
        gui_cycle_focus(ctx, 1);
        return GuiInstallerRender(ctx);
    }

    if (vk == APEX_VK_LEFT || vk == APEX_VK_UP) {
        gui_cycle_focus(ctx, -1);
        return GuiInstallerRender(ctx);
    }

    if (vk == APEX_VK_SPACE) {
        if (ctx->Page == APEX_GUI_PAGE_CONFIRM_WIPE) {
            ctx->ConfirmedWipe = ctx->ConfirmedWipe ? FALSE : TRUE;
            ctx->LastStatus    = STATUS_SUCCESS;
            ctx->FocusControl  = ctx->ConfirmedWipe ? APEX_GUI_FOCUS_NEXT : APEX_GUI_FOCUS_CHK_WIPE;
            return GuiInstallerRender(ctx);
        }
        if (ctx->Page == APEX_GUI_PAGE_DISK_SELECT) {
            if (ctx->FocusControl == APEX_GUI_FOCUS_FS_EXT2) {
                ctx->SelectedFs = APEX_INSTALL_FS_EXT2;
                ctx->LastStatus = STATUS_SUCCESS;
                return GuiInstallerRender(ctx);
            }
            if (ctx->FocusControl == APEX_GUI_FOCUS_FS_EXFAT && gui_exfat_allowed(ctx)) {
                ctx->SelectedFs = APEX_INSTALL_FS_EXFAT;
                ctx->LastStatus = STATUS_SUCCESS;
                return GuiInstallerRender(ctx);
            }
        }
        return STATUS_SUCCESS;
    }

    if (vk == APEX_VK_RETURN) {
        if (ctx->FocusControl == APEX_GUI_FOCUS_BACK) {
            return gui_do_back(ctx);
        }
        if (ctx->FocusControl == APEX_GUI_FOCUS_CANCEL) {
            return gui_do_cancel(ctx);
        }
        return gui_do_advance(ctx);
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
        return gui_do_cancel(ctx);
    }
    if (gui_hit(x, y, APEX_BTN_BACK_X, APEX_BTN_BACK_Y, APEX_BTN_BACK_W, APEX_BTN_BACK_H)) {
        return gui_do_back(ctx);
    }
    if (gui_hit(x, y, APEX_BTN_NEXT_X, APEX_BTN_NEXT_Y, APEX_BTN_NEXT_W, APEX_BTN_NEXT_H)) {
        return gui_do_advance(ctx);
    }

    if (ctx->Page == APEX_GUI_PAGE_DISK_SELECT) {
        if (gui_hit(x, y, APEX_OPT_EXT2_X, APEX_OPT_EXT2_Y, APEX_OPT_EXT2_W, APEX_OPT_EXT2_H)) {
            ctx->SelectedFs   = APEX_INSTALL_FS_EXT2;
            ctx->FocusControl = APEX_GUI_FOCUS_FS_EXT2;
            ctx->LastStatus   = STATUS_SUCCESS;
            return GuiInstallerRender(ctx);
        }
        if (gui_hit(x, y, APEX_OPT_EXFAT_X, APEX_OPT_EXFAT_Y, APEX_OPT_EXFAT_W, APEX_OPT_EXFAT_H)) {
            if (gui_exfat_allowed(ctx)) {
                ctx->SelectedFs   = APEX_INSTALL_FS_EXFAT;
                ctx->FocusControl = APEX_GUI_FOCUS_FS_EXFAT;
                ctx->LastStatus   = STATUS_SUCCESS;
            } else {
                ctx->SelectedFs   = APEX_INSTALL_FS_EXT2;
                ctx->FocusControl = APEX_GUI_FOCUS_FS_EXT2;
                ctx->LastStatus   = STATUS_MEDIA_WRITE_PROTECTED;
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
    if (!ctx || ctx->Hwnd == 0U) return STATUS_INVALID_PARAMETER;
    APEX_USER_MSG msg;
    NTSTATUS last_st = STATUS_SUCCESS;
    while (UserWmPeekMessageForHwnd(ctx->Hwnd, &msg, TRUE)) {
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
