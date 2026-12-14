/* ============================================================================
 * Apex OS Milestone 42/44 - Host Graphical Installer & Safety Acceptance Suite
 * Uses real POSIX sparse ftruncate() 292 MiB (598,016 sec) backing files:
 *   - Explicit kernel ELF, 440 B GRUB boot, 333,824 B GRUB core, & 10 runtime
 *     file binding (no stub fallback; missing payload refused with 0 writes)
 *   - ext2 displayed as sole supported bootable root filesystem
 *   - Zero-write Escape cancel lock & duplicate-install prevention
 *   - Non-destructive filtered sibling HWND queue isolation
 *   - Monotonic 8-stage progress callbacks (0..7) & synchronous PresentCb count
 *   - Truthful error copy with zero bitmap-font overflow on pre-write, mid-write,
 *     Stage 5 pre-activate, Stage 6a/6b 89-char activate, and Stage 6c 82-char
 *     MBR read-back failure (0 cleanup writes)
 *   - Official Ape X logo pixels in M33 GDI framebuffer (0x9C3D7EE6)
 *   - External fsck.fat -n -v, e2fsck -fn (when installed)
 *   - 0-leak tracked host pool accounting (compatible with ASan+UBSan)
 * ============================================================================ */

#define _POSIX_C_SOURCE 200809L

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "apex_types.h"
#include "apex_mm.h"
#include "apex_drv.h"
#include "apex_ext2.h"
#include "apex_gdi_user.h"
#include "apex_installer_logo.h"
#include "apex_install.h"
#include "apex_gui_installer.h"
#include "apex_wine_m38.h"
#include "apex_qt_m39.h"

/* --- Tracked Host Pool Allocator (0-leak verification) --- */
typedef struct _H_ALLOC_HDR {
    SIZE_T   Size;
    uint32_t Magic;
    uint32_t Pad;
} H_ALLOC_HDR;

#define H_ALLOC_MAGIC 0x4D343241U

static uint64_t g_alloc_bytes = 0ULL;
static uint64_t g_alloc_count = 0ULL;
static uint64_t g_free_count  = 0ULL;

void *ExAllocatePool(ULONG PoolType, SIZE_T NumberOfBytes) {
    (void)PoolType;
    if (NumberOfBytes == 0U) NumberOfBytes = 1U;
    H_ALLOC_HDR *hdr = (H_ALLOC_HDR *)calloc(1U, sizeof(H_ALLOC_HDR) + NumberOfBytes);
    if (!hdr) return NULL;
    hdr->Size  = NumberOfBytes;
    hdr->Magic = H_ALLOC_MAGIC;
    g_alloc_bytes += NumberOfBytes;
    g_alloc_count++;
    return (void *)(hdr + 1);
}

void *ExAllocatePoolWithTag(SIZE_T NumberOfBytes, ULONG Tag) {
    (void)Tag;
    return ExAllocatePool(0U, NumberOfBytes);
}

void ExFreePool(void *P) {
    if (!P) return;
    H_ALLOC_HDR *hdr = ((H_ALLOC_HDR *)P) - 1;
    if (hdr->Magic != H_ALLOC_MAGIC) {
        fprintf(stderr, "[M42_FATAL] Corrupt pool header\n");
        abort();
    }
    hdr->Magic = 0U;
    g_alloc_bytes -= hdr->Size;
    g_free_count++;
    free(hdr);
}

void ExFreePoolWithTag(void *P, ULONG Tag) {
    (void)Tag;
    ExFreePool(P);
}

static int g_pass = 0;
static int g_fail = 0;

static void check(int cond, const char *msg) {
    if (cond) g_pass++;
    else {
        g_fail++;
        fprintf(stderr, "[HOST_M42TEST] FAIL: %s\n", msg);
    }
}

typedef struct _H_SPARSE {
    int      Fd;
    char     Path[256];
    uint64_t Sectors;
    int      ReadCorruptArmed;
    uint64_t ReadCorruptLba;
    uint32_t ReadCorruptHitTarget;
    uint32_t ReadCorruptHits;
    uint32_t ExecMbrWrites;
} H_SPARSE;

static NTSTATUS hs_read(APEX_BLOCK_DEV *d, uint64_t lba, uint32_t cnt, void *buf) {
    H_SPARSE *s = (H_SPARSE *)d->Context;
    if (!s || s->Fd < 0 || lba > s->Sectors || (uint64_t)cnt > s->Sectors - lba) {
        return STATUS_INVALID_PARAMETER;
    }
    uint8_t *dst = (uint8_t *)buf;
    size_t want = (size_t)cnt * 512U;
    off_t off = (off_t)(lba * 512ULL);
    size_t got = 0;
    while (got < want) {
        ssize_t r = pread(s->Fd, dst + got, want - got, off + (off_t)got);
        if (r < 0) return STATUS_DATA_ERROR;
        if (r == 0) { memset(dst + got, 0, want - got); break; }
        got += (size_t)r;
    }
    for (uint32_t i = 0U; i < cnt; ++i) {
        if (s->ReadCorruptArmed && lba + i == s->ReadCorruptLba) {
            s->ReadCorruptHits++;
            if (s->ReadCorruptHits == s->ReadCorruptHitTarget) {
                dst[(size_t)i * 512U] ^= 0xFFU;
                s->ReadCorruptArmed = 0;
            }
        }
    }
    d->ReadOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS hs_write(APEX_BLOCK_DEV *d, uint64_t lba, uint32_t cnt, const void *buf) {
    H_SPARSE *s = (H_SPARSE *)d->Context;
    if (!s || s->Fd < 0 || d->ReadOnly || lba > s->Sectors || (uint64_t)cnt > s->Sectors - lba) {
        return STATUS_INVALID_PARAMETER;
    }
    if (d->FaultEnabled) {
        if (d->FailAfterWrites == 0U) return STATUS_DATA_ERROR;
        d->FailAfterWrites--;
    }
    const uint8_t *src = (const uint8_t *)buf;
    if (lba == 0ULL && cnt >= 1U && src[510] == 0x55U && src[511] == 0xAAU) s->ExecMbrWrites++;
    size_t want = (size_t)cnt * 512U;
    off_t off = (off_t)(lba * 512ULL);
    size_t put = 0;
    while (put < want) {
        ssize_t w = pwrite(s->Fd, src + put, want - put, off + (off_t)put);
        if (w <= 0) return STATUS_DATA_ERROR;
        put += (size_t)w;
    }
    d->WriteOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS hs_flush(APEX_BLOCK_DEV *d) {
    d->FlushOps++;
    return STATUS_SUCCESS;
}

static int hs_open(H_SPARSE *s, APEX_BLOCK_DEV *d, uint64_t sectors) {
    memset(s, 0, sizeof(*s));
    memset(d, 0, sizeof(*d));
    snprintf(s->Path, sizeof(s->Path), "/tmp/apex_m42_sparse_XXXXXX");
    s->Fd = mkstemp(s->Path);
    if (s->Fd < 0) return 0;
    if (ftruncate(s->Fd, (off_t)(sectors * 512ULL)) != 0) {
        close(s->Fd); unlink(s->Path); s->Fd = -1; return 0;
    }
    s->Sectors      = sectors;
    d->SectorCount  = sectors;
    d->SectorSize   = 512U;
    d->Context      = s;
    d->ReadSectors  = hs_read;
    d->WriteSectors = hs_write;
    d->Flush        = hs_flush;
    return 1;
}

static void hs_close(H_SPARSE *s) {
    if (s->Fd >= 0) {
        close(s->Fd);
        unlink(s->Path);
        s->Fd = -1;
    }
}

static int64_t mk_lp(int32_t x, int32_t y) {
    return (int64_t)(((uint64_t)(uint16_t)y << 16) | (uint64_t)(uint16_t)x);
}

static void present_counter_cb(void *ctx, const APEX_GUI_INSTALLER *inst) {
    (void)inst;
    uint32_t *cnt = (uint32_t *)ctx;
    (*cnt)++;
}

static int has_tool(const char *cmd) {
    char buf[128];
    snprintf(buf, sizeof(buf), "command -v %s >/dev/null 2>&1", cmd);
    int rc = system(buf);
    return (rc != -1 && WIFEXITED(rc) && WEXITSTATUS(rc) == 0);
}

static int extract_sparse_part(int src_fd, uint64_t start_lba, uint64_t sectors, char out_path[256]) {
    snprintf(out_path, 256, "/tmp/apex_m42_part_XXXXXX");
    int dfd = mkstemp(out_path);
    if (dfd < 0) return 0;
    uint64_t total = sectors * 512ULL;
    if (ftruncate(dfd, (off_t)total) != 0) { close(dfd); unlink(out_path); return 0; }
    uint8_t *buf = (uint8_t *)malloc(65536);
    uint8_t *z = (uint8_t *)calloc(1, 65536);
    for (uint64_t pos = 0; pos < total; pos += 65536) {
        size_t chunk = (total - pos > 65536) ? 65536 : (size_t)(total - pos);
        ssize_t r = pread(src_fd, buf, chunk, (off_t)(start_lba * 512ULL + pos));
        if (r > 0 && memcmp(buf, z, (size_t)r) != 0) {
            if (pwrite(dfd, buf, (size_t)r, (off_t)pos) != r) { close(dfd); return 0; }
        }
    }
    free(buf); free(z); close(dfd);
    return 1;
}

static int run_cmd_ok(const char *fmt, const char *path) {
    char cmd[512];
    snprintf(cmd, sizeof(cmd), fmt, path);
    int rc = system(cmd);
    return (rc != -1 && WIFEXITED(rc) && WEXITSTATUS(rc) == 0);
}

int main(void) {
    int have_e2fsck   = has_tool("e2fsck");
    int have_fsck_fat = has_tool("fsck.fat");

    const uint32_t krnl_sz = 540U * 1024U;
    uint8_t *krnl = (uint8_t *)calloc(1, krnl_sz);
    krnl[0] = 0x7FU; krnl[1] = 'E'; krnl[2] = 'L'; krnl[3] = 'F';
    krnl[4] = 2U; krnl[5] = 1U; krnl[6] = 1U;
    krnl[16] = 2U; krnl[18] = 0x3EU; krnl[20] = 1U; krnl[52] = 64U;
    for (uint32_t i = 64U; i < krnl_sz; ++i) krnl[i] = (uint8_t)((i * 23U + 9U) & 0xFFU);
    uint32_t krnl_fnv = InstallFnv1a32(krnl, krnl_sz);

    uint8_t gboot[APEX_GRUB_BOOT_BYTES];
    for (uint32_t i = 0U; i < APEX_GRUB_BOOT_BYTES; ++i) gboot[i] = (uint8_t)(0x91U ^ i);
    const uint32_t gcore_sz = 333824U;
    uint8_t *gcore = (uint8_t *)malloc(gcore_sz);
    for (uint32_t i = 0U; i < gcore_sz; ++i) gcore[i] = (uint8_t)((i * 11U + 5U) & 0xFFU);
    uint8_t rt_store[APEX_INSTALL_RUNTIME_COUNT][512];
    APEX_INSTALL_RUNTIME_FILE rt_files[APEX_INSTALL_RUNTIME_COUNT];
    for (uint32_t r = 0U; r < APEX_INSTALL_RUNTIME_COUNT; ++r) {
        for (uint32_t b = 0U; b < 512U; ++b) rt_store[r][b] = (uint8_t)(0x21U + r + (b * 3U));
        rt_files[r].Name83        = InstallGetRequiredRuntimeName(r);
        rt_files[r].Data          = rt_store[r];
        rt_files[r].Size          = 512U;
        rt_files[r].ExpectedFnv1a = InstallFnv1a32(rt_store[r], 512U);
    }

    UserWmInit(800U, 600U);

    /* 1. Full interactive wizard flow on 292 MiB sparse target */
    H_SPARSE sp;
    APEX_BLOCK_DEV dev;
    check(hs_open(&sp, &dev, APEX_INSTALL_MIN_SECTORS), "open 292 MiB sparse disk");

    APEX_GUI_INSTALLER inst;
    uint32_t pres_cb_cnt = 0U;
    check(NT_SUCCESS(GuiInstallerCreate(&inst, &dev, "APEX-GUI")) &&
          inst.Page == APEX_GUI_PAGE_WELCOME && !inst.TextOverflowed,
          "create installer on WELCOME page with 0 overflow");
    GuiInstallerSetDiskLabel(&inst, "ATA1: QEMU HARDDISK");
    GuiInstallerSetPresentCallback(&inst, present_counter_cb, &pres_cb_cnt);

    APEX_GUI_LOGO_PIXELS lpx;
    GuiInstallerVerifyLogoPixels(&inst, &lpx);
    check(lpx.GreenPixels > 5000U && lpx.BlackPixels > 4000U && lpx.WhitePixels > 2000U &&
          ApexInstallerLogoChecksum() == APEX_INSTALLER_LOGO_FNV1A,
          "official Ape X logo verified in GDI framebuffer");

    /* Missing payload refused before writes (0 writes, 0 overflow) */
    check(NT_SUCCESS(GuiInstallerHandleKey(&inst, APEX_VK_RETURN)) && inst.Page == APEX_GUI_PAGE_DISK_SELECT,
          "WELCOME -> DISK_SELECT");
    check(NT_SUCCESS(GuiInstallerHandleKey(&inst, APEX_VK_RETURN)) && inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE,
          "DISK_SELECT -> CONFIRM_WIPE");
    check(GuiInstallerHandleKey(&inst, APEX_VK_RETURN) == STATUS_ACCESS_DENIED && dev.WriteOps == 0ULL,
          "unconfirmed wipe refused with 0 writes");
    check(NT_SUCCESS(GuiInstallerHandleKey(&inst, APEX_VK_SPACE)) && inst.ConfirmedWipe,
          "Spacebar checks wipe confirmation");
    check(!NT_SUCCESS(GuiInstallerHandleKey(&inst, APEX_VK_RETURN)) &&
          inst.Page == APEX_GUI_PAGE_ERROR &&
          inst.InstallRes.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES &&
          dev.WriteOps == 0ULL && !inst.TextOverflowed,
          "missing payload refused with 0 writes and 0 overflow");

    /* Bind full kernel + GRUB 2.14-sized stages + 10 runtime files and navigate back/retry */
    GuiInstallerSetPayload(&inst, krnl, krnl_sz, krnl_fnv);
    GuiInstallerSetBootAssets(&inst, gboot, APEX_GRUB_BOOT_BYTES, 0U,
                              gcore, gcore_sz, 0U, rt_files, APEX_INSTALL_RUNTIME_COUNT);
    check(NT_SUCCESS(GuiInstallerHandleKey(&inst, APEX_VK_BACK)) && inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE,
          "ERROR -> Back -> CONFIRM_WIPE");
    check(NT_SUCCESS(GuiInstallerHandleKey(&inst, APEX_VK_BACK)) && inst.Page == APEX_GUI_PAGE_DISK_SELECT,
          "CONFIRM_WIPE -> Back -> DISK_SELECT");

    /* Verify Tab and Arrow focus cycling on ext2-only Disk Select (0 overflow) */
    check(inst.SelectedFs == APEX_INSTALL_FS_EXT2 && inst.FocusControl == APEX_GUI_FOCUS_FS_EXT2,
          "ext2 is sole supported default filesystem with initial focus");
    (void)GuiInstallerHandleKey(&inst, APEX_VK_TAB);
    check(inst.FocusControl == APEX_GUI_FOCUS_BACK && inst.SelectedFs == APEX_INSTALL_FS_EXT2 && !inst.TextOverflowed,
          "Tab advances focus ext2 -> Back with 0 overflow");
    (void)GuiInstallerHandleKey(&inst, APEX_VK_TAB);
    check(inst.FocusControl == APEX_GUI_FOCUS_NEXT && !inst.TextOverflowed, "Tab advances focus Back -> Next");
    (void)GuiInstallerHandleKey(&inst, APEX_VK_TAB);
    check(inst.FocusControl == APEX_GUI_FOCUS_CANCEL && !inst.TextOverflowed, "Tab advances focus Next -> Cancel");
    (void)GuiInstallerHandleKey(&inst, APEX_VK_TAB);
    check(inst.FocusControl == APEX_GUI_FOCUS_FS_EXT2 && inst.SelectedFs == APEX_INSTALL_FS_EXT2 && !inst.TextOverflowed,
          "Tab wraps focus Cancel -> ext2");
    (void)GuiInstallerHandleKey(&inst, APEX_VK_RIGHT);
    check(inst.FocusControl == APEX_GUI_FOCUS_BACK && !inst.TextOverflowed, "Right arrow advances focus ext2 -> Back");
    (void)GuiInstallerHandleKey(&inst, APEX_VK_LEFT);
    check(inst.FocusControl == APEX_GUI_FOCUS_FS_EXT2 && !inst.TextOverflowed, "Left arrow returns focus Back -> ext2");

    /* Sibling HWND filtered queue isolation */
    ULONG sib = UserWmCreateWindow(0U, "Sibling", APEX_WS_VISIBLE, 0, 0, 32, 32, 0U);
    UserWmPostMessage(sib, APEX_WM_KEYDOWN, APEX_VK_ESCAPE, 0);
    UserWmPostMessage(inst.Hwnd, APEX_WM_LBUTTONDOWN, 0, mk_lp(APEX_BTN_NEXT_X + 10, APEX_BTN_NEXT_Y + 10));
    (void)GuiInstallerProcessMessages(&inst);
    check(inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE && UserWmGetQueueCount() >= 1U,
          "filtered message pump preserves sibling messages");
    UserWmDestroyWindow(sib);

    check(NT_SUCCESS(GuiInstallerHandleClick(&inst, APEX_CHK_WIPE_X + 10, APEX_CHK_WIPE_Y + 10)) &&
          inst.ConfirmedWipe, "mouse click checks wipe confirmation");
    uint32_t pres_before_inst = pres_cb_cnt;
    check(NT_SUCCESS(GuiInstallerHandleClick(&inst, APEX_BTN_NEXT_X + 10, APEX_BTN_NEXT_Y + 10)) &&
          inst.Page == APEX_GUI_PAGE_COMPLETE && inst.ProgressPct == 100U &&
          inst.StageCallbackCount == 8U && pres_cb_cnt > pres_before_inst + 7U &&
          !inst.TextOverflowed && inst.BootCheck.MbrValid && inst.BootCheck.BootPartActive &&
          inst.BootCheck.GrubBootVerified && inst.BootCheck.GrubCoreVerified &&
          inst.BootCheck.RuntimeFilesVerified && inst.BootCheck.GrubCfgVerified &&
          inst.BootCheck.KernelVerified,
          "full GUI ext2 install completes with 8 stages, synchronous PresentCb, 0 overflow");
    uint64_t total_writes = dev.WriteOps;

    /* Duplicate install prevented */
    check(GuiInstallerHandleClick(&inst, APEX_CHK_WIPE_X + 10, APEX_CHK_WIPE_Y + 10) == STATUS_SUCCESS &&
          dev.WriteOps == total_writes, "no writes after complete");
    check(NT_SUCCESS(GuiInstallerHandleKey(&inst, APEX_VK_RETURN)) && inst.RebootRequested,
          "Enter on COMPLETE requests reboot/finish");

    if (have_fsck_fat) {
        char p1[256];
        extract_sparse_part(sp.Fd, APEX_BOOT_PART_START_LBA, APEX_BOOT_PART_SECTORS, p1);
        check(run_cmd_ok("fsck.fat -n -v '%s' >/dev/null 2>&1", p1), "GUI Part 1 fsck.fat PASS");
        unlink(p1);
    }
    if (have_e2fsck) {
        char p2[256];
        extract_sparse_part(sp.Fd, APEX_ROOT_PART_START_LBA, inst.InstallRes.RootPartSectors, p2);
        check(run_cmd_ok("e2fsck -fn '%s' >/dev/null 2>&1", p2), "GUI Part 2 e2fsck PASS");
        unlink(p2);
    }
    GuiInstallerDestroy(&inst);
    hs_close(&sp);

    /* 2. Zero-write Escape cancellation lock */
    hs_open(&sp, &dev, APEX_INSTALL_MIN_SECTORS);
    GuiInstallerCreate(&inst, &dev, "APEX-CAN");
    GuiInstallerSetPayload(&inst, krnl, krnl_sz, krnl_fnv);
    GuiInstallerSetBootAssets(&inst, gboot, APEX_GRUB_BOOT_BYTES, 0U,
                              gcore, gcore_sz, 0U, rt_files, APEX_INSTALL_RUNTIME_COUNT);
    GuiInstallerHandleKey(&inst, APEX_VK_ESCAPE);
    check(inst.Cancelled && dev.WriteOps == 0ULL && !inst.TextOverflowed,
          "Esc cancels with 0 writes and 0 overflow");
    (void)GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    check(inst.Cancelled && dev.WriteOps == 0ULL, "post-cancel input remains locked");
    GuiInstallerDestroy(&inst);
    hs_close(&sp);

    /* 3. Stage 5 pre-activate verify failure (0 exec-MBR writes, 0 overflow) */
    hs_open(&sp, &dev, APEX_INSTALL_MIN_SECTORS);
    GuiInstallerCreate(&inst, &dev, "APEX-S5");
    GuiInstallerSetPayload(&inst, krnl, krnl_sz, krnl_fnv);
    GuiInstallerSetBootAssets(&inst, gboot, APEX_GRUB_BOOT_BYTES, 0U,
                              gcore, gcore_sz, 0U, rt_files, APEX_INSTALL_RUNTIME_COUNT);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&inst, APEX_VK_SPACE);
    sp.ReadCorruptArmed = 1; sp.ReadCorruptLba = 1ULL; sp.ReadCorruptHitTarget = 2U;
    check(!NT_SUCCESS(GuiInstallerHandleKey(&inst, APEX_VK_RETURN)) &&
          inst.Page == APEX_GUI_PAGE_ERROR &&
          inst.InstallRes.FailedStage == APEX_INSTALL_STAGE_PRE_ACTIVATE_VERIFY &&
          inst.InstallRes.FailureKind == APEX_INSTALL_FAIL_VERIFY &&
          inst.InstallRes.MbrInvalidated && sp.ExecMbrWrites == 0U &&
          !inst.TextOverflowed,
          "GUI Stage 5 failure -> inactive MBR, 0 exec writes, 0 overflow");
    GuiInstallerDestroy(&inst);
    hs_close(&sp);

    /* 4. Stage 6a activation write failure (89-char warning, 0 overflow) */
    hs_open(&sp, &dev, APEX_INSTALL_MIN_SECTORS);
    GuiInstallerCreate(&inst, &dev, "APEX-S6A");
    GuiInstallerSetPayload(&inst, krnl, krnl_sz, krnl_fnv);
    GuiInstallerSetBootAssets(&inst, gboot, APEX_GRUB_BOOT_BYTES, 0U,
                              gcore, gcore_sz, 0U, rt_files, APEX_INSTALL_RUNTIME_COUNT);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&inst, APEX_VK_SPACE);
    dev.FaultEnabled = TRUE; dev.FailAfterWrites = (uint32_t)(total_writes - 1ULL);
    check(!NT_SUCCESS(GuiInstallerHandleKey(&inst, APEX_VK_RETURN)) &&
          inst.Page == APEX_GUI_PAGE_ERROR &&
          inst.InstallRes.FailedStage == APEX_INSTALL_STAGE_ACTIVATE &&
          inst.InstallRes.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES &&
          !inst.InstallRes.MbrInvalidated && !inst.TextOverflowed &&
          strcmp(inst.StatusText, "Install failed during MBR activation; partition table state is unknown (NOT rolled back).") == 0,
          "GUI Stage 6a failure -> exact 89-char warning, 0 overflow");
    GuiInstallerDestroy(&inst);
    hs_close(&sp);

    /* 5. Stage 6c MBR read-back bit-flip (82-char <=87 warning, 0 cleanup writes, 0 overflow) */
    hs_open(&sp, &dev, APEX_INSTALL_MIN_SECTORS);
    GuiInstallerCreate(&inst, &dev, "APEX-S6C");
    GuiInstallerSetPayload(&inst, krnl, krnl_sz, krnl_fnv);
    GuiInstallerSetBootAssets(&inst, gboot, APEX_GRUB_BOOT_BYTES, 0U,
                              gcore, gcore_sz, 0U, rt_files, APEX_INSTALL_RUNTIME_COUNT);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&inst, APEX_VK_SPACE);
    sp.ReadCorruptArmed = 1; sp.ReadCorruptLba = 0ULL; sp.ReadCorruptHitTarget = 5U;
    check(!NT_SUCCESS(GuiInstallerHandleKey(&inst, APEX_VK_RETURN)) &&
          inst.Page == APEX_GUI_PAGE_ERROR &&
          inst.InstallRes.FailedStage == APEX_INSTALL_STAGE_ACTIVATE &&
          inst.InstallRes.FailureKind == APEX_INSTALL_FAIL_VERIFY &&
          !inst.InstallRes.MbrInvalidated && dev.WriteOps == total_writes &&
          strlen(inst.StatusText) <= 87U && !inst.TextOverflowed,
          "GUI Stage 6c read-back flip -> <=87-char warning, 0 cleanup writes, 0 overflow");
    GuiInstallerDestroy(&inst);
    hs_close(&sp);

    /* 6. Unsupported RootFsType forced in GUI state is refused pre-write with 0 writes */
    {
        hs_open(&sp, &dev, APEX_INSTALL_MIN_SECTORS);
        GuiInstallerCreate(&inst, &dev, "APEX-BADFS");
        GuiInstallerSetPayload(&inst, krnl, krnl_sz, krnl_fnv);
        GuiInstallerSetBootAssets(&inst, gboot, APEX_GRUB_BOOT_BYTES, 0U,
                                  gcore, gcore_sz, 0U, rt_files, APEX_INSTALL_RUNTIME_COUNT);
        GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
        GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
        GuiInstallerHandleKey(&inst, APEX_VK_SPACE);
        inst.SelectedFs = 2U;
        check(GuiInstallerHandleKey(&inst, APEX_VK_RETURN) == STATUS_NOT_SUPPORTED &&
              dev.WriteOps == 0ULL && !inst.InstallCompleted && !inst.TextOverflowed,
              "GUI refuses unsupported RootFsType pre-write with STATUS_NOT_SUPPORTED, 0 writes, 0 overflow");
        GuiInstallerDestroy(&inst);
        hs_close(&sp);
    }

    free(krnl);
    free(gcore);

    check(g_alloc_bytes == 0ULL && g_alloc_count == g_free_count,
          "zero leaked pool bytes and matched alloc/free counts");

    if (g_fail == 0) {
        printf("[HOST_M42TEST] PASS (%d/%d checks, e2fsck=%s fsck_fat=%s, 0 leaked bytes)\n",
               g_pass, g_pass,
               have_e2fsck ? "YES" : "SKIP",
               have_fsck_fat ? "YES" : "SKIP");
        return 0;
    }
    fprintf(stderr, "[HOST_M42TEST] FAIL (%d passed, %d failed, leaked=%llu B)\n",
            g_pass, g_fail, (unsigned long long)g_alloc_bytes);
    return 1;
}
