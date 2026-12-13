/* ============================================================================
 * Apex OS Milestone 42/44 - Kernel Graphical Installer Self-Test &
 *                           Interactive AMD64 QEMU Installer Runner (M44-06)
 * Runs self-test during APEX_BOOT_TEST regression boot and via 'm42-test'.
 * Runs real interactive framebuffer installer via 'inst-gui [hold|nopayload|fault <N>]'.
 * Emits: [M42_GUI_INST_PASS] ui=OK logo_fb=OK nav=OK gate=OK install=OK fault=OK teardown=OK leaks=0
 * ============================================================================ */

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "arch/amd64/apex_arch64.h"
#include "apex_drv.h"
#include "apex_io.h"
#include "apex_win32k.h"
#include "apex_gui_installer.h"

#define M42_SECTOR_SZ      512U
#define M44_FAT_POOL_TAG   0x33544146U
#define M44_FB_OFFSET_Y    60U
#define M44_FB_SCALE       2U
#define M44_VK_QUIT        0x51U

/* Shared 512 x 528 B = 264.0 KiB static BSS sparse mock & synthetic test fixtures (m41_selftest.c) */
extern void     M41SparseReset(uint64_t virtual_sectors, APEX_BLOCK_DEV *out_dev);
extern uint32_t M41SparseGetPeak(void);
extern void     M41InitSyntheticFixtures(const void **out_boot, const void **out_core,
                                         const APEX_INSTALL_RUNTIME_FILE **out_rt);

/* Clearly labeled TEST-ONLY synthetic ELF fixture (production has no stub fallback) */
static const uint8_t k_M42TestElfFixture[128] = {
    0x7FU, 'E', 'L', 'F', 2U, 1U, 1U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    2U, 0U, 0x3EU, 0U, 1U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 64U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    'A', 'P', 'E', 'X', '_', 'T', 'E', 'S',
    'T', '_', 'G', 'U', 'I', '_', 'M', '4',
    '4', '_', '0', '5', '_', 'F', 'I', 'X'
};

/* Block operations provided by M41SparseReset() */

static int64_t m42_make_lparam(int32_t x, int32_t y) {
    return (int64_t)(((uint64_t)(uint16_t)y << 16) | (uint64_t)(uint16_t)x);
}

static BOOLEAN m42_test_filtered_queue(APEX_GUI_INSTALLER *inst) {
    /* Drain any initial focus message emitted during GuiInstallerCreate */
    (void)GuiInstallerProcessMessages(inst);

    ULONG other = UserWmCreateWindow(0U, "M44Sibling", APEX_WS_VISIBLE, 0, 0, 64, 64, 0U);
    if (other == 0U) return FALSE;

    /* Drain sibling's initial WM_CREATE and clear dirty flag */
    {
        APEX_USER_MSG tmp;
        while (UserWmGetQueueCount() > 0U && UserWmPeekMessageForHwnd(other, &tmp, TRUE)) {}
    }
    USER_PAINTSTRUCT ps;
    if (UserWmBeginPaint(other, &ps)) {
        (void)UserWmEndPaint(other);
    }

    /* Post sibling-only messages; polling installer must leave queue unchanged */
    BOOLEAN ok = UserWmPostMessage(other, APEX_WM_KEYDOWN, 0x101ULL, 0LL) &&
                 UserWmPostMessage(other, APEX_WM_KEYDOWN, 0x102ULL, 0LL);
    (void)GuiInstallerProcessMessages(inst);
    if (UserWmGetQueueCount() != 2U || inst->Page != APEX_GUI_PAGE_WELCOME) {
        ok = FALSE;
    }

    /* Interleave an installer RETURN between sibling messages */
    if (!UserWmPostMessage(inst->Hwnd, APEX_WM_KEYDOWN, APEX_VK_RETURN, 0LL) ||
        !UserWmPostMessage(other, APEX_WM_KEYDOWN, 0x103ULL, 0LL)) {
        ok = FALSE;
    }
    (void)GuiInstallerProcessMessages(inst);
    if (inst->Page != APEX_GUI_PAGE_DISK_SELECT || UserWmGetQueueCount() != 3U) {
        ok = FALSE;
    }

    /* Verify sibling receives all 3 messages once in original FIFO order */
    uint64_t expected[3] = { 0x101ULL, 0x102ULL, 0x103ULL };
    for (int i = 0; i < 3; ++i) {
        APEX_USER_MSG m;
        if (!UserWmPeekMessageForHwnd(other, &m, TRUE) ||
            m.Hwnd != other || m.Message != APEX_WM_KEYDOWN || m.WParam != expected[i]) {
            ok = FALSE;
        }
    }
    if (UserWmGetQueueCount() != 0U) {
        ok = FALSE;
    }

    /* Verify no-match poll when sibling is dirty does not consume sibling's dirty bit */
    UserWmDestroyWindow(other);
    ULONG other2 = UserWmCreateWindow(0U, "M44SiblingDirty", APEX_WS_VISIBLE, 0, 0, 32, 32, 0U);
    if (other2 == 0U) return FALSE;
    (void)GuiInstallerProcessMessages(inst);
    const APEX_USER_WND *w2 = UserWmGetWindow(other2);
    if (!w2 || !w2->HasDirty) {
        ok = FALSE;
    }
    UserWmDestroyWindow(other2);
    return ok;
}

BOOLEAN M42RunKernelSelfTest(void) {
    HalDisplayString("[M42] Running graphical installer & safety self-test...\n");
    APEX_POOL_STATS pool_before;
    ExQueryPoolStats(&pool_before);
    uint64_t pages_before = Mm64GetActivePages();
    UserWmInit(800U, 600U);
    ULONG wnds_before = UserWmGetWindowCount();

    BOOLEAN ok_ui = FALSE, ok_logo_fb = FALSE, ok_nav = FALSE, ok_gate = FALSE;
    BOOLEAN ok_install = FALSE, ok_fault = FALSE, ok_teardown = FALSE;

    const void *tboot = NULL;
    const void *tcore = NULL;
    const APEX_INSTALL_RUNTIME_FILE *trt = NULL;
    M41InitSyntheticFixtures(&tboot, &tcore, &trt);
    uint32_t peak_slots = 0U;

    APEX_BLOCK_DEV bdev;
    M41SparseReset(APEX_INSTALL_MIN_SECTORS, &bdev);

    APEX_GUI_INSTALLER inst;
    if (NT_SUCCESS(GuiInstallerCreate(&inst, &bdev, "APEX-M44")) &&
        inst.Hwnd != 0U && inst.Surface != NULL &&
        inst.Page == APEX_GUI_PAGE_WELCOME && !inst.TextOverflowed) {
        ok_ui = TRUE;
        uint32_t m42_fnv = InstallFnv1a32(k_M42TestElfFixture, (uint32_t)sizeof(k_M42TestElfFixture));
        GuiInstallerSetPayload(&inst, k_M42TestElfFixture, (uint32_t)sizeof(k_M42TestElfFixture), m42_fnv);
        GuiInstallerSetBootAssets(&inst, tboot, APEX_GRUB_BOOT_BYTES, 0U,
                                  tcore, M42_SECTOR_SZ, 0U, trt, APEX_INSTALL_RUNTIME_COUNT);

        /* Verify official Ape X logo pixels directly in M33 GDI framebuffer */
        APEX_GUI_LOGO_PIXELS lpx;
        GuiInstallerVerifyLogoPixels(&inst, &lpx);
        if (lpx.GreenPixels > 5000U && lpx.BlackPixels > 4000U && lpx.WhitePixels > 2000U) {
            ok_logo_fb = TRUE;
        }

        /* Non-destructive filtered queue routing advances WELCOME -> DISK_SELECT */
        BOOLEAN queue_ok = m42_test_filtered_queue(&inst);
        BOOLEAN at_disk = (queue_ok && inst.Page == APEX_GUI_PAGE_DISK_SELECT && !inst.TextOverflowed);

        /* Verify Tab cycles focus cleanly on ext2-only Disk Select with zero overflow */
        UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_TAB, 0);
        GuiInstallerProcessMessages(&inst);
        BOOLEAN f1 = (inst.FocusControl == APEX_GUI_FOCUS_BACK && inst.SelectedFs == APEX_INSTALL_FS_EXT2 && !inst.TextOverflowed);
        UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_TAB, 0);
        GuiInstallerProcessMessages(&inst);
        BOOLEAN f2 = (inst.FocusControl == APEX_GUI_FOCUS_NEXT && inst.SelectedFs == APEX_INSTALL_FS_EXT2 && !inst.TextOverflowed);
        UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_TAB, 0);
        GuiInstallerProcessMessages(&inst);
        BOOLEAN f3 = (inst.FocusControl == APEX_GUI_FOCUS_CANCEL && inst.SelectedFs == APEX_INSTALL_FS_EXT2 && !inst.TextOverflowed);
        UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_TAB, 0);
        GuiInstallerProcessMessages(&inst);
        BOOLEAN focus_cycle_ok = (f1 && f2 && f3 && inst.FocusControl == APEX_GUI_FOCUS_FS_EXT2 &&
                                  inst.SelectedFs == APEX_INSTALL_FS_EXT2 && !inst.TextOverflowed);

        UserWmPostMessage(inst.Hwnd, APEX_WM_LBUTTONDOWN, 0,
                          m42_make_lparam(APEX_BTN_NEXT_X + 10, APEX_BTN_NEXT_Y + 10));
        GuiInstallerProcessMessages(&inst);
        BOOLEAN at_confirm = (inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE && !inst.TextOverflowed);

        UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_BACK, 0);
        GuiInstallerProcessMessages(&inst);
        BOOLEAN back_disk = (inst.Page == APEX_GUI_PAGE_DISK_SELECT);

        UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_RETURN, 0);
        GuiInstallerProcessMessages(&inst);
        if (at_disk && focus_cycle_ok && at_confirm && back_disk &&
            inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE) {
            ok_nav = TRUE;
        }

        /* Safety gate: clicking Install without checkbox refused with 0 writes */
        NTSTATUS st_unconf = GuiInstallerHandleClick(&inst, APEX_BTN_NEXT_X + 10, APEX_BTN_NEXT_Y + 10);
        if (st_unconf == STATUS_ACCESS_DENIED && bdev.WriteOps == 0ULL &&
            inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE && !inst.TextOverflowed) {
            ok_gate = TRUE;
        }

        /* Confirm wipe via Spacebar + Install via Enter -> Complete + Verified Target */
        if (ok_gate) {
            UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_SPACE, 0);
            UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_RETURN, 0);
            GuiInstallerProcessMessages(&inst);
            peak_slots = M41SparseGetPeak();
            if (inst.Page == APEX_GUI_PAGE_COMPLETE && inst.ProgressPct == 100U &&
                inst.StageCallbackCount >= 8U && !inst.TextOverflowed &&
                inst.BootCheck.BootPartActive && inst.BootCheck.KernelVerified &&
                inst.BootCheck.LogoVerified) {
                ok_install = TRUE;
            }
        }

        GuiInstallerDestroy(&inst);

        /* Fault-injection on fresh installer instance -> PAGE_ERROR with inactive MBR */
        if (ok_install) {
            APEX_GUI_INSTALLER finst;
            if (NT_SUCCESS(GuiInstallerCreate(&finst, &bdev, "APEX-FLT"))) {
                GuiInstallerSetPayload(&finst, k_M42TestElfFixture,
                                       (uint32_t)sizeof(k_M42TestElfFixture), m42_fnv);
                GuiInstallerSetBootAssets(&finst, tboot, APEX_GRUB_BOOT_BYTES, 0U,
                                          tcore, M42_SECTOR_SZ, 0U, trt, APEX_INSTALL_RUNTIME_COUNT);
                GuiInstallerHandleKey(&finst, APEX_VK_RETURN);
                GuiInstallerHandleKey(&finst, APEX_VK_RETURN);
                GuiInstallerHandleKey(&finst, APEX_VK_SPACE);
                bdev.FaultEnabled = TRUE;
                bdev.FailAfterWrites = 6U;
                NTSTATUS st_flt = GuiInstallerHandleKey(&finst, APEX_VK_RETURN);
                bdev.FaultEnabled = FALSE;
                if (!NT_SUCCESS(st_flt) && finst.Page == APEX_GUI_PAGE_ERROR &&
                    !finst.TextOverflowed &&
                    finst.InstallRes.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES) {
                    ok_fault = TRUE;
                }
                GuiInstallerDestroy(&finst);
            }
        }

        ok_teardown = (inst.Hwnd == 0U && inst.Surface == NULL &&
                       UserWmGetWindowCount() == wnds_before);
    }

    APEX_POOL_STATS pool_after;
    ExQueryPoolStats(&pool_after);
    uint64_t pages_after = Mm64GetActivePages();
    BOOLEAN no_leaks = (pool_after.AllocatedBytes == pool_before.AllocatedBytes) &&
                       (pages_after == pages_before);

    BOOLEAN all_ok = (ok_ui && ok_logo_fb && ok_nav && ok_gate &&
                      ok_install && ok_fault && ok_teardown && no_leaks);
    HalDisplayString("[M42_SPARSE_MOCK] slots=512x528B(264KiB) heap=0 peak=");
    HalPrintDec(peak_slots);
    HalDisplayString("/512\n");
    if (all_ok) {
        HalDisplayString("[M42_GUI_INST_PASS] ui=OK logo_fb=OK nav=OK gate=OK install=OK fault=OK teardown=OK leaks=0\n");
    } else {
        HalDisplayString("[M42_GUI_INST_FAIL] flags=");
        HalPrintHex(((uint32_t)ok_ui << 0) | ((uint32_t)ok_logo_fb << 1) |
                    ((uint32_t)ok_nav << 2) | ((uint32_t)ok_gate << 3) |
                    ((uint32_t)ok_install << 4) | ((uint32_t)ok_fault << 5) |
                    ((uint32_t)ok_teardown << 6) | ((uint32_t)no_leaks << 7));
        HalDisplayString("\n");
    }
    return all_ok;
}

/* ============================================================================
 * M44-06 Interactive Hardware-Framebuffer Installer Runner (Primary Slave IDE)
 * Strictly never touches Primary Master (index=0) for writes.
 * ============================================================================ */

static NTSTATUS m44_ata_slave_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    if (!dev || !buf || lba > 0xFFFFFFFFULL || count > dev->SectorCount ||
        lba > dev->SectorCount - count) {
        return STATUS_INVALID_PARAMETER;
    }
    NTSTATUS st = AtaSlaveReadSectors((ULONG)lba, (ULONG)count, buf);
    if (NT_SUCCESS(st)) {
        dev->ReadOps++;
    }
    return st;
}

static NTSTATUS m44_ata_slave_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    if (!dev || !buf || lba > 0xFFFFFFFFULL || count > dev->SectorCount ||
        lba > dev->SectorCount - count) {
        return STATUS_INVALID_PARAMETER;
    }
    if (dev->FaultEnabled) {
        if (dev->FailAfterWrites == 0U) {
            return STATUS_DATA_ERROR;
        }
        dev->FailAfterWrites--;
    }
    NTSTATUS st = AtaSlaveWriteSectors((ULONG)lba, (ULONG)count, buf);
    if (NT_SUCCESS(st)) {
        dev->WriteOps++;
    }
    return st;
}

static NTSTATUS m44_ata_slave_flush(APEX_BLOCK_DEV *dev) {
    if (!dev) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = AtaSlaveFlush();
    if (NT_SUCCESS(st)) {
        dev->FlushOps++;
    }
    return st;
}

typedef struct _M44_PRESENT_STATE {
    PVIDEO_MODE_INFO Vm;
    APEX_BLOCK_DEV  *BlockDev;
    uint32_t         ModeFlags;
    LONG             CursorX;
    LONG             CursorY;
    BOOLEAN          HoldDone;
    uint32_t         LastStage;
    uint32_t         LastPct;
} M44_PRESENT_STATE;

static const char *const k_M44CursorSprite[12] = {
    "X.........",
    "XX........",
    "XWX.......",
    "XWWX......",
    "XWWWX.....",
    "XWWWWX....",
    "XWWWWWX...",
    "XWWWWWWX..",
    "XWWWXXXX..",
    "XWWX......",
    "XX.X......",
    "X........."
};

static void m44_blit_frame(const M44_PRESENT_STATE *ps, const APEX_SURFACE *surf) {
    if (!ps || !ps->Vm || !ps->Vm->Framebuffer || !surf || !surf->Pixels) return;
    uint32_t *fb = ps->Vm->Framebuffer;
    ULONG pitch_px = ps->Vm->PitchBytes / 4U;
    ULONG fb_w = ps->Vm->Width;
    ULONG fb_h = ps->Vm->Height;
    const uint32_t bar_col = 0x00080C0AU;

    /* Top & bottom letterbox margins around the 2x2 centered 800x480 installer view */
    for (ULONG y = 0U; y < M44_FB_OFFSET_Y && y < fb_h; ++y) {
        uint32_t *row = fb + y * pitch_px;
        for (ULONG x = 0U; x < fb_w; ++x) row[x] = bar_col;
    }
    for (ULONG sy = 0U; sy < surf->Height; ++sy) {
        ULONG dy0 = M44_FB_OFFSET_Y + sy * M44_FB_SCALE;
        if (dy0 + 1U >= fb_h) break;
        const uint32_t *src = surf->Pixels + sy * surf->StridePixels;
        uint32_t *dst0 = fb + dy0 * pitch_px;
        uint32_t *dst1 = fb + (dy0 + 1U) * pitch_px;
        for (ULONG sx = 0U; sx < surf->Width; ++sx) {
            ULONG dx0 = sx * M44_FB_SCALE;
            if (dx0 + 1U >= fb_w) break;
            uint32_t px = src[sx] & 0x00FFFFFFU;
            dst0[dx0]      = px;
            dst0[dx0 + 1U] = px;
            dst1[dx0]      = px;
            dst1[dx0 + 1U] = px;
        }
    }
    ULONG bot_y = M44_FB_OFFSET_Y + surf->Height * M44_FB_SCALE;
    for (ULONG y = bot_y; y < fb_h; ++y) {
        uint32_t *row = fb + y * pitch_px;
        for (ULONG x = 0U; x < fb_w; ++x) row[x] = bar_col;
    }

    /* Software pointer sprite drawn without heap allocation */
    for (LONG cy = 0; cy < 12; ++cy) {
        LONG py = ps->CursorY + cy;
        if (py < 0 || (ULONG)py >= fb_h) continue;
        const char *mask = k_M44CursorSprite[cy];
        for (LONG cx = 0; cx < 10; ++cx) {
            char m = mask[cx];
            if (m == '.') continue;
            LONG px = ps->CursorX + cx;
            if (px < 0 || (ULONG)px >= fb_w) continue;
            fb[(ULONG)py * pitch_px + (ULONG)px] = (m == 'W') ? 0x00FFFFFFU : 0x00000000U;
        }
    }
    __asm__ __volatile__ ("sfence" ::: "memory");
}

static void m44_present_cb(void *vctx, const APEX_GUI_INSTALLER *inst) {
    M44_PRESENT_STATE *ps = (M44_PRESENT_STATE *)vctx;
    if (!ps || !inst || !inst->Surface) return;
    m44_blit_frame(ps, inst->Surface);

    if (inst->Page == APEX_GUI_PAGE_INSTALLING &&
        ((uint32_t)inst->CurrentStage != ps->LastStage || inst->ProgressPct != ps->LastPct)) {
        ps->LastStage = (uint32_t)inst->CurrentStage;
        ps->LastPct   = inst->ProgressPct;
        Hal64Puts("[M44_INST_STAGE] stage=");
        Hal64PrintDec((uint64_t)inst->CurrentStage);
        Hal64Puts(" pct=");
        Hal64PrintDec((uint64_t)inst->ProgressPct);
        Hal64Puts(" fb_present=");
        Hal64PrintDec((uint64_t)inst->PresentCount);
        Hal64Puts(" writes=");
        Hal64PrintDec(ps->BlockDev ? ps->BlockDev->WriteOps : 0ULL);
        Hal64Puts(" overflow=");
        Hal64PrintDec(inst->TextOverflowed ? 1ULL : 0ULL);
        Hal64Puts("\n");

        if ((ps->ModeFlags & M44_INST_MODE_HOLD_PROGRESS) != 0U &&
            !ps->HoldDone &&
            inst->CurrentStage == APEX_INSTALL_STAGE_COPY_PAYLOAD &&
            inst->ProgressPct == 55U) {
            ps->HoldDone = TRUE;
            Hal64Puts("[M44_INST_PROGRESS_HOLD] stage=3 pct=55 fb_present=");
            Hal64PrintDec((uint64_t)inst->PresentCount);
            Hal64Puts("\n");
            for (;;) {
                char ch = Hal64ReadSerialChar();
                if (ch == 'g' || ch == 'G') break;
            }
            Hal64Puts("[M44_INST_PROGRESS_RESUME] stage=3 pct=55 fb_present=");
            Hal64PrintDec((uint64_t)inst->PresentCount);
            Hal64Puts("\n");
        }
    }
}

static void m44_emit_state(const char *tag, const APEX_GUI_INSTALLER *inst,
                           const APEX_BLOCK_DEV *bdev, NTSTATUS last_st) {
    Hal64Puts("[M44_INST_STATE] tag=");
    Hal64Puts(tag);
    Hal64Puts(" page=");
    Hal64PrintDec((uint64_t)inst->Page);
    Hal64Puts(" focus=");
    Hal64PrintDec((uint64_t)inst->FocusControl);
    Hal64Puts(" fs=");
    Hal64PrintDec((uint64_t)inst->SelectedFs);
    Hal64Puts(" wipe=");
    Hal64PrintDec(inst->ConfirmedWipe ? 1ULL : 0ULL);
    Hal64Puts(" cancel=");
    Hal64PrintDec(inst->Cancelled ? 1ULL : 0ULL);
    Hal64Puts(" done=");
    Hal64PrintDec(inst->InstallCompleted ? 1ULL : 0ULL);
    Hal64Puts(" reboot=");
    Hal64PrintDec(inst->RebootRequested ? 1ULL : 0ULL);
    Hal64Puts(" pct=");
    Hal64PrintDec((uint64_t)inst->ProgressPct);
    Hal64Puts(" fail_kind=");
    Hal64PrintDec((uint64_t)inst->InstallRes.FailureKind);
    Hal64Puts(" fail_stage=");
    Hal64PrintDec((uint64_t)inst->InstallRes.FailedStage);
    Hal64Puts(" mbr_inv=");
    Hal64PrintDec(inst->InstallRes.MbrInvalidated ? 1ULL : 0ULL);
    Hal64Puts(" overflow=");
    Hal64PrintDec(inst->TextOverflowed ? 1ULL : 0ULL);
    Hal64Puts(" st=");
    Hal64PrintHex((uint64_t)(uint32_t)last_st);
    Hal64Puts(" writes=");
    Hal64PrintDec(bdev->WriteOps);
    Hal64Puts(" fb_present=");
    Hal64PrintDec((uint64_t)inst->PresentCount);
    Hal64Puts(" status=\"");
    for (SIZE_T i = 0U; i < sizeof(inst->StatusText) && inst->StatusText[i] != '\0'; ++i) {
        char c = inst->StatusText[i];
        char out[2];
        out[0] = (c == '\r' || c == '\n' || c == '"') ? ' ' : c;
        out[1] = '\0';
        Hal64Puts(out);
    }
    Hal64Puts("\"\n");
}

static void m44_build_disk_label(char *dst, SIZE_T cap, const char *model) {
    const char *prefix = "ATA1: ";
    const char *src = (model && model[0] != '\0') ? model : "Slave Disk";
    SIZE_T i = 0U;
    while (*prefix && i + 1U < cap) dst[i++] = *prefix++;
    while (*src && i + 1U < cap) dst[i++] = *src++;
    dst[i] = '\0';
}

static NTSTATUS m44_fat_read_asset(void *ctx, APEX_INSTALL_ASSET_KIND kind,
                                   uint32_t index, const char *name83,
                                   const void **out_data, uint32_t *out_size,
                                   uint32_t *out_expected_fnv1a) {
    (void)ctx;
    (void)index;
    if (!out_data || !out_size || !out_expected_fnv1a) return STATUS_INVALID_PARAMETER;
    *out_data = NULL;
    *out_size = 0U;
    *out_expected_fnv1a = 0U;

    const char *fname = (kind == APEX_INSTALL_ASSET_GRUB_CORE) ? "GRUBCORE.IMG" : name83;
    if (!fname || fname[0] == '\0') return STATUS_INVALID_PARAMETER;

    char path[40];
    const char *pfx = "\\APEX\\";
    SIZE_T pos = 0U;
    while (*pfx && pos + 1U < sizeof(path)) path[pos++] = *pfx++;
    while (*fname && pos + 1U < sizeof(path)) path[pos++] = *fname++;
    path[pos] = '\0';

    uint8_t *buf = NULL;
    SIZE_T sz = 0U;
    NTSTATUS st = Fat32ReadWholeFile(path, &buf, &sz);
    if (!NT_SUCCESS(st) || !buf || sz == 0U || sz > 0xFFFFFFFFULL) {
        if (buf) ExFreePoolWithTag(buf, M44_FAT_POOL_TAG);
        return !NT_SUCCESS(st) ? st : STATUS_DATA_ERROR;
    }
    *out_data = buf;
    *out_size = (uint32_t)sz;
    return STATUS_SUCCESS;
}

static void m44_fat_free_asset(void *ctx, APEX_INSTALL_ASSET_KIND kind, const void *data) {
    (void)ctx;
    (void)kind;
    if (data) {
        ExFreePoolWithTag((void *)(uintptr_t)data, M44_FAT_POOL_TAG);
    }
}

void M44RunInteractiveInstaller(uint32_t mode_flags, uint32_t fail_after_writes) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm || !vm->HardwareBacked || !vm->Framebuffer || vm->Width < 800U || vm->Height < 600U) {
        Hal64Puts("[M44_INST_FAIL] reason=no_hardware_fb\n");
        return;
    }

    APEX_POOL_STATS pool_before;
    ExQueryPoolStats(&pool_before);
    uint64_t pages_before = Mm64GetActivePages();

    /* Load kernel ELF and 440-byte GRUB boot stage from Primary Master FAT32;
     * GRUBCORE.IMG and the 10 \APEX\* runtime files are streamed sequentially via
     * m44_fat_read_asset / m44_fat_free_asset to stay well inside 2 MiB POOL64_SIZE. */
    uint8_t *krnl_buf = NULL;
    SIZE_T   krnl_sz  = 0U;
    uint32_t krnl_fnv = 0U;
    uint8_t  grub_boot_buf[APEX_GRUB_BOOT_BYTES];
    BOOLEAN  have_grub_boot = FALSE;
    uint32_t grub_boot_fnv = 0U;
    for (uint32_t bi = 0U; bi < APEX_GRUB_BOOT_BYTES; ++bi) grub_boot_buf[bi] = 0U;
    if ((mode_flags & M44_INST_MODE_NO_PAYLOAD) == 0U) {
        NTSTATUS pst = Fat32ReadWholeFile("\\APEX\\APEX64.ELF", &krnl_buf, &krnl_sz);
        if (!NT_SUCCESS(pst) || !krnl_buf || krnl_sz == 0U || krnl_sz > 0xFFFFFFFFULL) {
            if (krnl_buf) ExFreePoolWithTag(krnl_buf, M44_FAT_POOL_TAG);
            Hal64Puts("[M44_INST_FAIL] reason=payload_load_failed st=");
            Hal64PrintHex((uint64_t)(uint32_t)pst);
            Hal64Puts("\n");
            return;
        }
        krnl_fnv = InstallFnv1a32(krnl_buf, (uint32_t)krnl_sz);

        uint8_t *gb_tmp = NULL;
        SIZE_T   gb_sz  = 0U;
        NTSTATUS bst = Fat32ReadWholeFile("\\APEX\\GRUBBOOT.BIN", &gb_tmp, &gb_sz);
        if (!NT_SUCCESS(bst) || !gb_tmp || gb_sz != APEX_GRUB_BOOT_BYTES) {
            if (gb_tmp) ExFreePoolWithTag(gb_tmp, M44_FAT_POOL_TAG);
            ExFreePoolWithTag(krnl_buf, M44_FAT_POOL_TAG);
            Hal64Puts("[M44_INST_FAIL] reason=grub_boot_load_failed st=");
            Hal64PrintHex((uint64_t)(uint32_t)bst);
            Hal64Puts("\n");
            return;
        }
        for (uint32_t bi = 0U; bi < APEX_GRUB_BOOT_BYTES; ++bi) grub_boot_buf[bi] = gb_tmp[bi];
        ExFreePoolWithTag(gb_tmp, M44_FAT_POOL_TAG);
        grub_boot_fnv = InstallFnv1a32(grub_boot_buf, APEX_GRUB_BOOT_BYTES);
        have_grub_boot = TRUE;
    }

    DISK_GEOMETRY geom;
    if (!AtaSlaveProbe(&geom) || (uint64_t)geom.TotalSectors < APEX_INSTALL_MIN_SECTORS) {
        if (krnl_buf) ExFreePoolWithTag(krnl_buf, M44_FAT_POOL_TAG);
        Hal64Puts("[M44_INST_FAIL] reason=no_slave_disk\n");
        return;
    }

    APEX_BLOCK_DEV bdev;
    bdev.SectorCount     = (uint64_t)geom.TotalSectors;
    bdev.SectorSize      = 512U;
    bdev.ReadOnly        = FALSE;
    bdev.Context         = NULL;
    bdev.ReadSectors     = m44_ata_slave_read;
    bdev.WriteSectors    = m44_ata_slave_write;
    bdev.Flush           = m44_ata_slave_flush;
    bdev.ReadOps         = 0ULL;
    bdev.WriteOps        = 0ULL;
    bdev.FlushOps        = 0ULL;
    bdev.FaultEnabled    = ((mode_flags & M44_INST_MODE_FAULT_INJECT) != 0U) ? TRUE : FALSE;
    bdev.FailAfterWrites = fail_after_writes;

    UserWmInit(vm->Width, vm->Height);
    ULONG wnds_before = UserWmGetWindowCount();

    APEX_GUI_INSTALLER inst;
    NTSTATUS cst = GuiInstallerCreate(&inst, &bdev, "APEX-QEMU");
    if (!NT_SUCCESS(cst)) {
        if (krnl_buf) ExFreePoolWithTag(krnl_buf, M44_FAT_POOL_TAG);
        Hal64Puts("[M44_INST_FAIL] reason=create_failed st=");
        Hal64PrintHex((uint64_t)(uint32_t)cst);
        Hal64Puts("\n");
        return;
    }

    char disk_label[48];
    m44_build_disk_label(disk_label, sizeof(disk_label), geom.Model);
    GuiInstallerSetDiskLabel(&inst, disk_label);
    if (krnl_buf) {
        GuiInstallerSetPayload(&inst, krnl_buf, (uint32_t)krnl_sz, krnl_fnv);
    }
    if (have_grub_boot) {
        GuiInstallerSetBootAssets(&inst, grub_boot_buf, APEX_GRUB_BOOT_BYTES, grub_boot_fnv,
                                  NULL, 0U, 0U, NULL, 0U);
        GuiInstallerSetAssetProvider(&inst, m44_fat_read_asset, m44_fat_free_asset, NULL);
    }

    /* Drain initial WM_SETFOCUS from GuiInstallerCreate so queue starts empty */
    (void)GuiInstallerProcessMessages(&inst);

    M44_PRESENT_STATE pstate;
    pstate.Vm        = vm;
    pstate.BlockDev  = &bdev;
    pstate.ModeFlags = mode_flags;
    pstate.CursorX   = 400;
    pstate.CursorY   = 300;
    pstate.HoldDone  = FALSE;
    pstate.LastStage = 0xFFFFFFFFU;
    pstate.LastPct   = 0xFFFFFFFFU;

    GuiInstallerSetPresentCallback(&inst, m44_present_cb, &pstate);
    (void)GuiInstallerRender(&inst);

    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
    Ps2ResetMousePosition(400, 300);

    Hal64Puts("[M44_INST_READY] sectors=");
    Hal64PrintDec((uint64_t)geom.TotalSectors);
    Hal64Puts(" model=\"");
    Hal64Puts(geom.Model);
    Hal64Puts("\" payload_bytes=");
    Hal64PrintDec((uint64_t)krnl_sz);
    Hal64Puts(" payload_fnv=");
    Hal64PrintHex((uint64_t)krnl_fnv);
    Hal64Puts(" page=");
    Hal64PrintDec((uint64_t)inst.Page);
    Hal64Puts(" focus=");
    Hal64PrintDec((uint64_t)inst.FocusControl);
    Hal64Puts(" overflow=");
    Hal64PrintDec(inst.TextOverflowed ? 1ULL : 0ULL);
    Hal64Puts(" fb_present=");
    Hal64PrintDec((uint64_t)inst.PresentCount);
    Hal64Puts("\n");

    const char *exit_reason = "cancel";
    BOOLEAN running = TRUE;
    BOOLEAN wait_close_emitted = FALSE;

    while (running) {
        BOOLEAN cursor_dirty = FALSE;
        ULONG kind = 0U;
        while (running && (kind = Ps2PeekNextInputKind()) != 0U) {
            if (kind == 2U) {
                ULONG vk = 0U, sc = 0U;
                char ascii = 0;
                if (!Ps2PopKeyEvent(&vk, &sc, &ascii)) break;
                (void)sc;
                if (inst.Cancelled && (vk == M44_VK_QUIT || ascii == 'q' || ascii == 'Q')) {
                    exit_reason = "cancel";
                    running = FALSE;
                    break;
                }
                pstate.LastStage = 0xFFFFFFFFU;
                pstate.LastPct   = 0xFFFFFFFFU;
                (void)UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, (uint64_t)vk, 0LL);
                NTSTATUS st = GuiInstallerProcessMessages(&inst);
                if (bdev.FaultEnabled && inst.Page == APEX_GUI_PAGE_ERROR) {
                    /* Disarm one-shot fault injection so interactive Retry completes unpaused */
                    bdev.FaultEnabled = FALSE;
                }
                m44_emit_state("key", &inst, &bdev, (st != STATUS_SUCCESS) ? st : inst.LastStatus);
                if (inst.Cancelled && !wait_close_emitted) {
                    wait_close_emitted = TRUE;
                    Hal64Puts("[M44_INST_WAIT_CLOSE]\n");
                }
                if (inst.RebootRequested) {
                    exit_reason = "finish";
                    running = FALSE;
                    break;
                }
            } else if (kind == 1U) {
                LONG mx = 0, my = 0;
                UCHAR btn = 0U, chg = 0U;
                if (!Ps2PopMouseEvent(&mx, &my, &btn, &chg)) break;
                pstate.CursorX = mx;
                pstate.CursorY = my;
                cursor_dirty = TRUE;
                if ((chg & 0x01U) != 0U && (btn & 0x01U) != 0U) {
                    if (my >= (LONG)M44_FB_OFFSET_Y &&
                        my < (LONG)(M44_FB_OFFSET_Y + APEX_GUI_INST_HEIGHT * M44_FB_SCALE) &&
                        mx >= 0 &&
                        mx < (LONG)(APEX_GUI_INST_WIDTH * M44_FB_SCALE)) {
                        int32_t sx = (int32_t)(mx / (LONG)M44_FB_SCALE);
                        int32_t sy = (int32_t)((my - (LONG)M44_FB_OFFSET_Y) / (LONG)M44_FB_SCALE);
                        uint32_t pres_before = inst.PresentCount;
                        pstate.LastStage = 0xFFFFFFFFU;
                        pstate.LastPct   = 0xFFFFFFFFU;
                        (void)UserWmPostMessage(inst.Hwnd, APEX_WM_LBUTTONDOWN, 0ULL, m42_make_lparam(sx, sy));
                        NTSTATUS st = GuiInstallerProcessMessages(&inst);
                        if (inst.PresentCount != pres_before) {
                            cursor_dirty = FALSE;
                        } else {
                            m44_blit_frame(&pstate, inst.Surface);
                            cursor_dirty = FALSE;
                        }
                        if (bdev.FaultEnabled && inst.Page == APEX_GUI_PAGE_ERROR) {
                            bdev.FaultEnabled = FALSE;
                        }
                        m44_emit_state("click", &inst, &bdev, (st != STATUS_SUCCESS) ? st : inst.LastStatus);
                        if (inst.Cancelled && !wait_close_emitted) {
                            wait_close_emitted = TRUE;
                            Hal64Puts("[M44_INST_WAIT_CLOSE]\n");
                        }
                        if (inst.RebootRequested) {
                            exit_reason = "finish";
                            running = FALSE;
                            break;
                        }
                    }
                }
            } else {
                break;
            }
        }
        if (running && cursor_dirty) {
            m44_blit_frame(&pstate, inst.Surface);
        }
        if (running) {
            __asm__ __volatile__ ("sti; hlt");
        }
    }

    uint32_t total_presents = inst.PresentCount;
    GuiInstallerDestroy(&inst);
    if (krnl_buf) {
        ExFreePoolWithTag(krnl_buf, M44_FAT_POOL_TAG);
        krnl_buf = NULL;
    }

    ULONG wnds_after = UserWmGetWindowCount();
    APEX_POOL_STATS pool_after;
    ExQueryPoolStats(&pool_after);
    uint64_t pages_after = Mm64GetActivePages();
    BOOLEAN clean = (pool_after.AllocatedBytes == pool_before.AllocatedBytes) &&
                    (pages_after == pages_before) &&
                    (wnds_after == wnds_before);

    Win32kCompositeDesktop();

    Hal64Puts("[M44_INST_EXIT] reason=");
    Hal64Puts(exit_reason);
    Hal64Puts(" writes=");
    Hal64PrintDec(bdev.WriteOps);
    Hal64Puts(" reads=");
    Hal64PrintDec(bdev.ReadOps);
    Hal64Puts(" flushes=");
    Hal64PrintDec(bdev.FlushOps);
    Hal64Puts(" fb_present=");
    Hal64PrintDec((uint64_t)total_presents);
    Hal64Puts(" leaks=");
    Hal64PrintDec(clean ? 0ULL : 1ULL);
    Hal64Puts("\n");
}
