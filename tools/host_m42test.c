/* ============================================================================
 * Apex OS Milestone 42/44 - Host Graphical Installer & Safety Acceptance Test
 * Covers M42-T01..T08 + M44-03/M44-05 safety controls:
 *   - Explicit payload binding & missing-payload zero-write refusal
 *   - exFAT disabled in UI while EXFAT_LICENSE_GATE_RESOLVED == 0U
 *   - Zero-write Escape cancellation lock & duplicate-install prevention
 *   - Real stage progress callbacks & truthful non-rollback error text
 *   - External e2fsck/fsck.exfat + 0-leak pool accounting
 * ============================================================================ */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "apex_types.h"
#include "apex_mm.h"
#include "apex_drv.h"
#include "apex_ext2.h"
#include "apex_exfat.h"
#include "apex_gdi_user.h"
#include "apex_installer_logo.h"
#include "apex_install.h"
#include "apex_gui_installer.h"
#include "apex_wine_m38.h"
#include "apex_qt_m39.h"

/* Clearly labeled TEST-ONLY synthetic ELF fixture (production has no stub fallback) */
static const uint8_t k_HostM42TestElf[256] = {
    0x7FU, 'E', 'L', 'F', 2U, 1U, 1U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    2U, 0U, 0x3EU, 0U, 1U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 64U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    'A', 'P', 'E', 'X', '_', 'H', 'O', 'S',
    'T', '_', 'M', '4', '4', '_', 'T', 'E',
    'S', 'T', '_', 'K', 'E', 'R', 'N', 'E', 'L'
};

/* --- Tracked Host Pool Allocator (0-leak verification) --- */
typedef struct _H_ALLOC_HDR {
    SIZE_T Size;
    uint32_t Magic;
    uint32_t Pad;
} H_ALLOC_HDR;

#define H_ALLOC_MAGIC 0x4D343241U

static uint64_t g_alloc_bytes = 0ULL;
static uint64_t g_peak_bytes  = 0ULL;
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
    if (g_alloc_bytes > g_peak_bytes) g_peak_bytes = g_alloc_bytes;
    g_alloc_count++;
    return (void *)(hdr + 1);
}

void ExFreePool(void *P) {
    if (!P) return;
    H_ALLOC_HDR *hdr = ((H_ALLOC_HDR *)P) - 1;
    if (hdr->Magic != H_ALLOC_MAGIC) {
        fprintf(stderr, "[HOST_M42TEST] FATAL: corrupted pool header on free!\n");
        exit(2);
    }
    g_alloc_bytes -= hdr->Size;
    g_free_count++;
    hdr->Magic = 0U;
    free(hdr);
}

void *ExAllocatePoolWithTag(SIZE_T NumberOfBytes, ULONG Tag) {
    (void)Tag;
    return ExAllocatePool(0U, NumberOfBytes);
}

void ExFreePoolWithTag(void *P, ULONG Tag) {
    (void)Tag;
    ExFreePool(P);
}

/* --- In-Memory Block Device --- */
static NTSTATUS mem_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    memcpy(buf, base + (size_t)(lba * dev->SectorSize), (size_t)count * dev->SectorSize);
    dev->ReadOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS mem_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    if (dev->FaultEnabled) {
        if (dev->FailAfterWrites == 0U) return STATUS_DATA_ERROR;
        dev->FailAfterWrites--;
    }
    memcpy(base + (size_t)(lba * dev->SectorSize), buf, (size_t)count * dev->SectorSize);
    dev->WriteOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS mem_flush(APEX_BLOCK_DEV *dev) {
    dev->FlushOps++;
    return STATUS_SUCCESS;
}

static void init_ram_disk(APEX_BLOCK_DEV *bdev, uint8_t *buf, size_t bytes) {
    memset(buf, 0, bytes);
    memset(bdev, 0, sizeof(*bdev));
    bdev->SectorSize   = 512U;
    bdev->SectorCount  = (uint64_t)(bytes / 512U);
    bdev->ReadOnly     = FALSE;
    bdev->Context      = buf;
    bdev->ReadSectors  = mem_read;
    bdev->WriteSectors = mem_write;
    bdev->Flush        = mem_flush;
}

static int64_t make_lparam(int32_t x, int32_t y) {
    return (int64_t)(((uint64_t)(uint16_t)y << 16) | (uint64_t)(uint16_t)x);
}

/* --- Partition Slice Block Device for M42-T06 Integrated Acceptance --- */
typedef struct _PART_SLICE {
    APEX_BLOCK_DEV *Parent;
    uint64_t        StartLba;
    uint64_t        SectorCount;
} PART_SLICE;

static NTSTATUS slice_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    PART_SLICE *s = (PART_SLICE *)dev->Context;
    if (!s || lba + count > s->SectorCount) return STATUS_INVALID_PARAMETER;
    return s->Parent->ReadSectors(s->Parent, s->StartLba + lba, count, buf);
}

static NTSTATUS slice_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    PART_SLICE *s = (PART_SLICE *)dev->Context;
    if (!s || lba + count > s->SectorCount) return STATUS_INVALID_PARAMETER;
    return s->Parent->WriteSectors(s->Parent, s->StartLba + lba, count, buf);
}

static NTSTATUS slice_flush(APEX_BLOCK_DEV *dev) {
    PART_SLICE *s = (PART_SLICE *)dev->Context;
    return s && s->Parent->Flush ? s->Parent->Flush(s->Parent) : STATUS_SUCCESS;
}

/* --- External fsck Helpers --- */
static int tool_available(const char *cmd_check) {
    return system(cmd_check) == 0 ? 1 : 0;
}

static int verify_partition_fsck(const uint8_t *disk, uint32_t start_lba, uint32_t sector_count,
                                 const char *tmp_path, const char *fsck_cmd) {
    FILE *f = fopen(tmp_path, "wb");
    if (!f) return 0;
    size_t bytes = (size_t)sector_count * 512U;
    size_t wr = fwrite(disk + (size_t)start_lba * 512U, 1U, bytes, f);
    fclose(f);
    if (wr != bytes) return 0;
    int rc = system(fsck_cmd);
    remove(tmp_path);
    return (rc == 0) ? 1 : 0;
}

static uint32_t g_pass = 0U;
static uint32_t g_fail = 0U;

static void check(int cond, const char *id, const char *desc) {
    if (cond) {
        g_pass++;
    } else {
        g_fail++;
        fprintf(stderr, "[HOST_M42TEST] FAIL %s: %s\n", id, desc);
    }
}

int main(void) {
    UserWmInit(1024U, 768U);

    const size_t disk_bytes = 8U * 1024U * 1024U; /* 8 MiB */
    uint8_t *disk = (uint8_t *)malloc(disk_bytes);
    if (!disk) {
        fprintf(stderr, "[HOST_M42TEST] OOM\n");
        return 1;
    }
    APEX_BLOCK_DEV bdev;
    init_ram_disk(&bdev, disk, disk_bytes);

    int have_e2fsck     = tool_available("command -v e2fsck >/dev/null 2>&1");
    int have_fsck_exfat = tool_available("command -v fsck.exfat >/dev/null 2>&1");
    int e2fsck_ok       = 0;
    int fsck_exfat_ok   = 0;

    /* ========================================================================
     * M42-T01: GUI Installer Create + Official Ape X Logo Framebuffer Pixels
     * ======================================================================== */
    APEX_GUI_INSTALLER inst;
    NTSTATUS st = GuiInstallerCreate(&inst, &bdev, "APEX-M44-HOST");
    check(NT_SUCCESS(st), "M42-T01", "GuiInstallerCreate succeeds");
    check(inst.Hwnd != 0U && inst.Surface != NULL, "M42-T01", "Window + GDI surface created");
    check(inst.Page == APEX_GUI_PAGE_WELCOME, "M42-T01", "Initial page is WELCOME");
    check(inst.DiskInfo.SectorCount == disk_bytes / 512U, "M42-T01", "Disk probed accurately");

    APEX_GUI_LOGO_PIXELS lpx;
    GuiInstallerVerifyLogoPixels(&inst, &lpx);
    check(lpx.GreenPixels > 5000U, "M42-T01", "Ape X brand green (#10713B) rendered in framebuffer");
    check(lpx.BlackPixels > 4000U, "M42-T01", "Ape X brand black (#000000) rendered in framebuffer");
    check(lpx.WhitePixels > 2000U, "M42-T01", "Ape X white chimp/wordmark rendered in framebuffer");
    check(ApexInstallerLogoChecksum() == APEX_INSTALLER_LOGO_FNV1A, "M42-T01", "Logo FNV1a matches 0x9C3D7EE6");
    uint32_t crc_welcome = inst.LastFrameCrc32;

    /* ========================================================================
     * M42-T02 + M44-05: Navigation & exFAT Disabled While License Gate = 0
     * ======================================================================== */
    UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_RETURN, 0);
    GuiInstallerProcessMessages(&inst);
    check(inst.Page == APEX_GUI_PAGE_DISK_SELECT, "M42-T02", "Enter advances WELCOME -> DISK_SELECT");
    check(inst.LastFrameCrc32 != crc_welcome, "M42-T02", "Framebuffer re-renders on page change");

    /* Clicking or Tab-selecting exFAT while EXFAT_LICENSE_GATE_RESOLVED==0 MUST NOT select exFAT */
    UserWmPostMessage(inst.Hwnd, APEX_WM_LBUTTONDOWN, 0,
                      make_lparam(APEX_OPT_EXFAT_X + 12, APEX_OPT_EXFAT_Y + 10));
    GuiInstallerProcessMessages(&inst);
    check(inst.SelectedFs == APEX_INSTALL_FS_EXT2, "M44-05", "Click on exFAT ignored when license gate=0");

    UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_TAB, 0);
    GuiInstallerProcessMessages(&inst);
    check(inst.SelectedFs == APEX_INSTALL_FS_EXT2, "M44-05", "Tab does not select exFAT when license gate=0");

    UserWmPostMessage(inst.Hwnd, APEX_WM_LBUTTONDOWN, 0,
                      make_lparam(APEX_BTN_NEXT_X + 12, APEX_BTN_NEXT_Y + 12));
    GuiInstallerProcessMessages(&inst);
    check(inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE, "M42-T02", "Click Next -> CONFIRM_WIPE");

    UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_BACK, 0);
    GuiInstallerProcessMessages(&inst);
    check(inst.Page == APEX_GUI_PAGE_DISK_SELECT, "M42-T02", "Backspace returns to DISK_SELECT");

    UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_RETURN, 0);
    GuiInstallerProcessMessages(&inst);
    check(inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE, "M42-T02", "Enter advances to CONFIRM_WIPE");

    /* ========================================================================
     * M42-T03 + M44-03: Wipe Gate & Missing Payload Refused With Zero Writes
     * ======================================================================== */
    NTSTATUS st_unconf = GuiInstallerHandleClick(&inst, APEX_BTN_NEXT_X + 12, APEX_BTN_NEXT_Y + 12);
    check(st_unconf == STATUS_ACCESS_DENIED, "M42-T03", "Install refused without wipe confirmation");
    check(bdev.WriteOps == 0ULL, "M42-T03", "Zero disk writes before confirmation");
    check(inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE, "M42-T03", "Remains on CONFIRM_WIPE");

    /* Confirm wipe WITHOUT setting KernelImage -> must refuse before writes */
    GuiInstallerHandleKey(&inst, APEX_VK_SPACE);
    NTSTATUS st_nopayload = GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    check(!NT_SUCCESS(st_nopayload) && inst.Page == APEX_GUI_PAGE_ERROR &&
          inst.InstallRes.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES &&
          bdev.WriteOps == 0ULL &&
          strstr(inst.StatusText, "untouched") != NULL,
          "M44-03", "Missing kernel payload refused before writes with truthful status");

    /* M44-03b Negative: Zero ExpectedKernelFnv1a refused before writes */
    uint32_t host_elf_fnv = InstallFnv1a32(k_HostM42TestElf, (uint32_t)sizeof(k_HostM42TestElf));
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    check(inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE, "M44-05", "Enter on ERROR returns to CONFIRM_WIPE");
    GuiInstallerSetPayload(&inst, k_HostM42TestElf, (uint32_t)sizeof(k_HostM42TestElf), 0U);
    GuiInstallerHandleKey(&inst, APEX_VK_SPACE);
    NTSTATUS st_zhash = GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    check(!NT_SUCCESS(st_zhash) && inst.Page == APEX_GUI_PAGE_ERROR &&
          inst.InstallRes.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES &&
          bdev.WriteOps == 0ULL,
          "M44-03b", "GUI installer refuses zero ExpectedKernelFnv1a with zero writes");

    /* Return from error, attach explicit test ELF payload + nonzero hash, confirm & install */
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    GuiInstallerSetPayload(&inst, k_HostM42TestElf, (uint32_t)sizeof(k_HostM42TestElf), host_elf_fnv);

    /* ========================================================================
     * M42-T04: End-to-End GUI Install (ext2) + Real Callbacks + Duplicate Guard
     * ======================================================================== */
    UserWmPostMessage(inst.Hwnd, APEX_WM_LBUTTONDOWN, 0,
                      make_lparam(APEX_CHK_WIPE_X + 10, APEX_CHK_WIPE_Y + 10));
    UserWmPostMessage(inst.Hwnd, APEX_WM_LBUTTONDOWN, 0,
                      make_lparam(APEX_BTN_NEXT_X + 12, APEX_BTN_NEXT_Y + 12));
    GuiInstallerProcessMessages(&inst);
    check(inst.Page == APEX_GUI_PAGE_COMPLETE, "M42-T04", "Install reaches PAGE_COMPLETE");
    check(inst.ProgressPct == 100U && inst.StageCallbackCount >= 6U,
          "M44-05", "Progress driven by real InstallRun stage callbacks");
    check(inst.BootCheck.BootPartActive && inst.BootCheck.KernelVerified &&
          inst.BootCheck.LogoVerified, "M42-T04", "Target metadata, kernel & logo verified");

    if (have_e2fsck) {
        e2fsck_ok = verify_partition_fsck(
            disk, inst.InstallRes.RootPartLba, inst.InstallRes.RootPartSectors,
            "build/host/.m42_ext2_part.img",
            "e2fsck -fn build/host/.m42_ext2_part.img >/dev/null 2>&1");
        check(e2fsck_ok, "M42-T04", "External e2fsck -fn passes on GUI-installed ext2 root");
    }

    /* Duplicate install guard after completion */
    {
        uint64_t writes_done = bdev.WriteOps;
        inst.Page = APEX_GUI_PAGE_CONFIRM_WIPE;
        inst.ConfirmedWipe = TRUE;
        NTSTATUS st_dup = GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
        check(st_dup == STATUS_ACCESS_DENIED && bdev.WriteOps == writes_done,
              "M44-05", "Duplicate install after completion is blocked with zero extra writes");
        inst.Page = APEX_GUI_PAGE_COMPLETE;
    }

    /* ========================================================================
     * M42-T06: Integrated Prototype Acceptance (M38/M39 Native Shims on ext2)
     * ======================================================================== */
    PART_SLICE root_slice;
    root_slice.Parent      = &bdev;
    root_slice.StartLba    = inst.InstallRes.RootPartLba;
    root_slice.SectorCount = inst.InstallRes.RootPartSectors;

    APEX_BLOCK_DEV slice_dev;
    memset(&slice_dev, 0, sizeof(slice_dev));
    slice_dev.SectorSize   = 512U;
    slice_dev.SectorCount  = root_slice.SectorCount;
    slice_dev.Context      = &root_slice;
    slice_dev.ReadSectors  = slice_read;
    slice_dev.WriteSectors = slice_write;
    slice_dev.Flush        = slice_flush;

    EXT2_VOLUME ext2_vol;
    NTSTATUS st_mnt = Ext2Mount(&ext2_vol, &slice_dev, FALSE);
    check(NT_SUCCESS(st_mnt), "M42-T06", "Installed ext2 root mounts cleanly");

    char combined[128];
    char *pcomb = ApexShlwapiPathCombineA(combined, "C:\\apex", "rc1_note.txt");
    check(pcomb != NULL && strcmp(combined, "C:\\apex\\rc1_note.txt") == 0,
          "M42-T06", "M38 shlwapi shim PathCombineA works");
    check(ApexShlwapiPathMatchSpecA("rc1_note.txt", "*.txt"),
          "M42-T06", "M38 shlwapi shim PathMatchSpecA works");

    ApexQtResetResourceStats();
    APEX_QT_PLATFORM_PLUGIN qpl;
    ApexQtGetDefaultPlugin(&qpl);
    APEX_QT_APP qt;
    char qdiag[128];
    APEX_QT_ERROR qerr = ApexQtInitApp(&qt, &qpl, "Apex M44 Proto", 20, 20, 480, 320,
                                       qdiag, sizeof(qdiag));
    check(qerr == APEX_QT_OK && qt.MainHwnd != 0U, "M42-T06", "M39 native UI prototype initializes");

    ULONG native_hwnd = UserWmCreateWindow(0U, "Apex Native Terminal", APEX_WS_VISIBLE, 80, 80, 320, 200, 0x001E1E1EU);
    check(native_hwnd != 0U, "M42-T06", "Concurrent native GUI window runs alongside Installer");

    const char *msg = "Apex OS M44 verified persistence!";
    for (size_t i = 0; msg[i]; ++i) ApexQtSendKeyChar(&qt, msg[i]);
    check(ApexQtSaveToExt2(&qt, &ext2_vol, "/rc1_note.txt") == APEX_QT_OK,
          "M42-T06", "App saves file to installed ext2 root");

    APEX_QT_APP qt2;
    qerr = ApexQtInitApp(&qt2, &qpl, "Apex M44 Reader", 40, 40, 480, 320, qdiag, sizeof(qdiag));
    check(qerr == APEX_QT_OK &&
          ApexQtOpenFromExt2(&qt2, &ext2_vol, "/rc1_note.txt") == APEX_QT_OK &&
          strcmp(qt2.DocText, msg) == 0,
          "M42-T06", "App re-opens & verifies saved file from installed ext2 root");

    ApexQtShutdownApp(&qt2);
    ApexQtShutdownApp(&qt);
    UserWmDestroyWindow(native_hwnd);
    Ext2Unmount(&ext2_vol);

    APEX_QT_RESOURCE_STATS qstats;
    ApexQtGetResourceStats(&qstats);
    check(qstats.LeakedBytes == 0U && qstats.WindowsCreated == qstats.WindowsDestroyed,
          "M42-T06", "Zero leaked prototype resources after integrated acceptance");

    UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_RETURN, 0);
    GuiInstallerProcessMessages(&inst);
    check(inst.RebootRequested == TRUE, "M42-T04", "Finish/Reboot sets RebootRequested=TRUE");
    GuiInstallerDestroy(&inst);

    /* ========================================================================
     * M42-T05: Optional exFAT Target Install via GUI (Qualification Flag Only)
     * ======================================================================== */
    init_ram_disk(&bdev, disk, disk_bytes);
    check(NT_SUCCESS(GuiInstallerCreate(&inst, &bdev, "APEX-EXFAT")), "M42-T05", "Create installer for exFAT");
    GuiInstallerSetPayload(&inst, k_HostM42TestElf, (uint32_t)sizeof(k_HostM42TestElf), host_elf_fnv);
    inst.ExtraFlags = APEX_INSTALL_FLAG_EXFAT_QUAL;
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN); /* -> DISK_SELECT */
    GuiInstallerHandleClick(&inst, APEX_OPT_EXFAT_X + 10, APEX_OPT_EXFAT_Y + 10);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN); /* -> CONFIRM_WIPE */
    GuiInstallerHandleKey(&inst, APEX_VK_SPACE);  /* confirm wipe */
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN); /* install */
    check(inst.Page == APEX_GUI_PAGE_COMPLETE &&
          inst.InstallRes.RootFsType == APEX_INSTALL_FS_EXFAT &&
          inst.BootCheck.BootPartActive && inst.BootCheck.LogoVerified,
          "M42-T05", "GUI exFAT install completes under qualification flag");

    if (have_fsck_exfat) {
        fsck_exfat_ok = verify_partition_fsck(
            disk, inst.InstallRes.RootPartLba, inst.InstallRes.RootPartSectors,
            "build/host/.m42_exfat_part.img",
            "fsck.exfat -n build/host/.m42_exfat_part.img >/dev/null 2>&1");
        check(fsck_exfat_ok, "M42-T05", "External fsck.exfat passes on GUI-installed exFAT root");
    }
    GuiInstallerDestroy(&inst);

    /* ========================================================================
     * M42-T07 + M44-05: Fault Injection -> Truthful Non-Rollback Error + Retry
     * ======================================================================== */
    init_ram_disk(&bdev, disk, disk_bytes);
    check(NT_SUCCESS(GuiInstallerCreate(&inst, &bdev, "APEX-FAULT")), "M42-T07", "Create installer for fault test");
    GuiInstallerSetPayload(&inst, k_HostM42TestElf, (uint32_t)sizeof(k_HostM42TestElf), host_elf_fnv);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&inst, APEX_VK_SPACE);
    bdev.FaultEnabled    = TRUE;
    bdev.FailAfterWrites = 8U;
    NTSTATUS st_flt = GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    bdev.FaultEnabled    = FALSE;
    check(!NT_SUCCESS(st_flt) && inst.Page == APEX_GUI_PAGE_ERROR &&
          inst.InstallRes.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES,
          "M42-T07", "Interrupted install transitions cleanly to PAGE_ERROR");
    check(strstr(inst.StatusText, "NOT rolled back") != NULL &&
          strstr(inst.StatusText, "target disk rolled back") == NULL,
          "M44-05", "Fault status truthfully states disk NOT rolled back");

    /* M44-05b: Escape on ERROR after disk writes must NOT claim zero writes */
    GuiInstallerHandleKey(&inst, APEX_VK_ESCAPE);
    check(inst.Cancelled == TRUE &&
          strstr(inst.StatusText, "zero writes") == NULL &&
          strstr(inst.StatusText, "modified") != NULL,
          "M44-05b", "Escape on post-write ERROR reports disk modified (not zero writes)");
    inst.Cancelled = FALSE;
    inst.Page = APEX_GUI_PAGE_ERROR;

    APEX_INSTALL_BOOT_CHECK bad_chk;
    NTSTATUS st_bad = InstallVerifyBootTarget(&bdev, &bad_chk);
    check(!NT_SUCCESS(st_bad), "M42-T07", "Interrupted disk is not bootable");

    /* Retry via Enter on PAGE_ERROR -> returns to CONFIRM_WIPE -> retry succeeds */
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    check(inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE, "M42-T07", "Retry from PAGE_ERROR returns to CONFIRM_WIPE");
    GuiInstallerHandleKey(&inst, APEX_VK_SPACE);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    check(inst.Page == APEX_GUI_PAGE_COMPLETE && inst.BootCheck.BootPartActive,
          "M42-T07", "Clean retry after fault succeeds and verifies target");
    GuiInstallerDestroy(&inst);

    /* ========================================================================
     * M44-05: Zero-Write Cancellation Lock (Escape blocks subsequent triggers)
     * ======================================================================== */
    init_ram_disk(&bdev, disk, disk_bytes);
    check(NT_SUCCESS(GuiInstallerCreate(&inst, &bdev, "APEX-CANCEL")), "M44-05", "Create installer for cancel test");
    GuiInstallerSetPayload(&inst, k_HostM42TestElf, (uint32_t)sizeof(k_HostM42TestElf), host_elf_fnv);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&inst, APEX_VK_SPACE);
    GuiInstallerHandleKey(&inst, APEX_VK_ESCAPE);
    check(inst.Cancelled == TRUE && inst.ConfirmedWipe == FALSE && bdev.WriteOps == 0ULL,
          "M44-05", "Escape cancels before install with zero writes");
    NTSTATUS st_post_cancel_key = GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    NTSTATUS st_post_cancel_clk = GuiInstallerHandleClick(&inst, APEX_BTN_NEXT_X + 10, APEX_BTN_NEXT_Y + 10);
    check(st_post_cancel_key == STATUS_ACCESS_DENIED &&
          st_post_cancel_clk == STATUS_ACCESS_DENIED &&
          bdev.WriteOps == 0ULL,
          "M44-05", "Cancelled installer blocks all later key/click install triggers with zero writes");
    GuiInstallerDestroy(&inst);

    /* ========================================================================
     * M42-T08: Repeated Lifecycle Cycles + 1 MiB Kernel Self-Test Mirror + 0 Leaks
     * ======================================================================== */
    ULONG wnds_before = UserWmGetWindowCount();
    for (int cyc = 0; cyc < 5; ++cyc) {
        APEX_GUI_INSTALLER tmp;
        check(NT_SUCCESS(GuiInstallerCreate(&tmp, &bdev, "APEX-CYC")), "M42-T08", "Cycle create");
        GuiInstallerHandleKey(&tmp, APEX_VK_ESCAPE);
        check(tmp.Cancelled == TRUE, "M42-T08", "Escape cancels cleanly");
        GuiInstallerDestroy(&tmp);
    }
    check(UserWmGetWindowCount() == wnds_before, "M42-T08", "Zero leaked USER windows across 5 cycles");

    /* 1 MiB kernel RAM-disk parity check (mirrors M42RunKernelSelfTest in QEMU) */
    g_peak_bytes = g_alloc_bytes;
    uint8_t *small_disk = (uint8_t *)malloc(1024U * 1024U);
    APEX_BLOCK_DEV small_bdev;
    init_ram_disk(&small_bdev, small_disk, 1024U * 1024U);
    APEX_GUI_INSTALLER kinst;
    check(NT_SUCCESS(GuiInstallerCreate(&kinst, &small_bdev, "APEX-M44")),
          "M42-T08", "1 MiB kernel parity disk create");
    GuiInstallerSetPayload(&kinst, k_HostM42TestElf, (uint32_t)sizeof(k_HostM42TestElf), host_elf_fnv);
    GuiInstallerHandleKey(&kinst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&kinst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&kinst, APEX_VK_SPACE);
    GuiInstallerHandleKey(&kinst, APEX_VK_RETURN);
    check(kinst.Page == APEX_GUI_PAGE_COMPLETE && kinst.BootCheck.BootPartActive &&
          kinst.BootCheck.KernelVerified && kinst.BootCheck.LogoVerified,
          "M42-T08", "1 MiB kernel parity disk installs & verifies target");

    /* M44-05b: Escape on COMPLETE page must NOT claim zero writes */
    GuiInstallerHandleKey(&kinst, APEX_VK_ESCAPE);
    check(kinst.Cancelled == TRUE &&
          strstr(kinst.StatusText, "zero writes") == NULL &&
          strstr(kinst.StatusText, "modified") != NULL,
          "M44-05b", "Escape on COMPLETE page reports disk modified (not zero writes)");
    GuiInstallerDestroy(&kinst);

    /* M44-05b: Fault during ACTIVATE stage reports unknown partition table state */
    uint64_t total_writes_needed = 0ULL;
    {
        APEX_GUI_INSTALLER probe;
        init_ram_disk(&bdev, disk, disk_bytes);
        GuiInstallerCreate(&probe, &bdev, "APEX-PRB");
        GuiInstallerSetPayload(&probe, k_HostM42TestElf, (uint32_t)sizeof(k_HostM42TestElf), host_elf_fnv);
        GuiInstallerHandleKey(&probe, APEX_VK_RETURN);
        GuiInstallerHandleKey(&probe, APEX_VK_RETURN);
        GuiInstallerHandleKey(&probe, APEX_VK_SPACE);
        GuiInstallerHandleKey(&probe, APEX_VK_RETURN);
        total_writes_needed = bdev.WriteOps;
        GuiInstallerDestroy(&probe);
    }
    init_ram_disk(&bdev, disk, disk_bytes);
    check(NT_SUCCESS(GuiInstallerCreate(&inst, &bdev, "APEX-ACT")), "M44-05b", "Create installer for activate-fault test");
    GuiInstallerSetPayload(&inst, k_HostM42TestElf, (uint32_t)sizeof(k_HostM42TestElf), host_elf_fnv);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    GuiInstallerHandleKey(&inst, APEX_VK_SPACE);
    bdev.FaultEnabled    = TRUE;
    bdev.FailAfterWrites = (uint32_t)(total_writes_needed - 1ULL);
    NTSTATUS st_act_flt  = GuiInstallerHandleKey(&inst, APEX_VK_RETURN);
    bdev.FaultEnabled    = FALSE;
    check(!NT_SUCCESS(st_act_flt) &&
          inst.Page == APEX_GUI_PAGE_ERROR &&
          inst.InstallRes.FailedStage == APEX_INSTALL_STAGE_ACTIVATE &&
          strstr(inst.StatusText, "partition table state is unknown") != NULL &&
          strstr(inst.StatusText, "NOT rolled back") != NULL,
          "M44-05b", "ACTIVATE-stage fault reports unknown partition table state");
    GuiInstallerDestroy(&inst);
    free(small_disk);

    free(disk);
    check(g_alloc_bytes == 0ULL && g_alloc_count == g_free_count,
          "M42-T08", "Zero leaked heap bytes");
    check(g_peak_bytes < (512ULL * 1024ULL),
          "M42-T08", "Peak pool allocation stays under 512 KiB kernel budget");

    if (g_fail == 0U) {
        printf("[HOST_M42TEST] PASS (%u/%u M42+M44 checks passed, e2fsck=%s fsck_exfat=%s, logo=0x%08X, leaks=%llu)\n",
               g_pass, g_pass + g_fail,
               have_e2fsck ? (e2fsck_ok ? "YES" : "FAIL") : "SKIP",
               have_fsck_exfat ? (fsck_exfat_ok ? "YES" : "FAIL") : "SKIP",
               (unsigned)APEX_INSTALLER_LOGO_FNV1A,
               (unsigned long long)g_alloc_bytes);
        return 0;
    }
    fprintf(stderr, "[HOST_M42TEST] FAILED (%u passed, %u failed, leaks=%llu)\n",
            g_pass, g_fail, (unsigned long long)g_alloc_bytes);
    return 1;
}
