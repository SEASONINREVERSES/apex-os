/* ============================================================================
 * Apex OS Milestone 42/44 - Kernel Graphical Installer Self-Test
 * Runs during APEX_BOOT_TEST regression boot and via 'm42-test' serial command.
 * Emits: [M42_GUI_INST_PASS] ui=OK logo_fb=OK nav=OK gate=OK install=OK fault=OK teardown=OK leaks=0
 * ============================================================================ */

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "arch/amd64/apex_arch64.h"
#include "apex_drv.h"
#include "apex_gui_installer.h"

#define M42_RAM_BYTES  (1024U * 1024U) /* 1 MiB static BSS disk */
#define M42_SECTOR_SZ  512U

extern uint8_t g_m41_ram_disk[M42_RAM_BYTES]; /* shared 1 MiB BSS disk; keeps kernel < 8 MiB */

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

static NTSTATUS m42_ram_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    const uint8_t *src = base + (SIZE_T)(lba * M42_SECTOR_SZ);
    uint8_t *dst = (uint8_t *)buf;
    SIZE_T n = (SIZE_T)count * M42_SECTOR_SZ;
    for (SIZE_T i = 0; i < n; ++i) dst[i] = src[i];
    dev->ReadOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS m42_ram_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    if (dev->FaultEnabled) {
        if (dev->FailAfterWrites == 0U) return STATUS_DATA_ERROR;
        dev->FailAfterWrites--;
    }
    uint8_t *dst = base + (SIZE_T)(lba * M42_SECTOR_SZ);
    const uint8_t *src = (const uint8_t *)buf;
    SIZE_T n = (SIZE_T)count * M42_SECTOR_SZ;
    for (SIZE_T i = 0; i < n; ++i) dst[i] = src[i];
    dev->WriteOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS m42_ram_flush(APEX_BLOCK_DEV *dev) {
    dev->FlushOps++;
    return STATUS_SUCCESS;
}

static int64_t m42_make_lparam(int32_t x, int32_t y) {
    return (int64_t)(((uint64_t)(uint16_t)y << 16) | (uint64_t)(uint16_t)x);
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

    for (SIZE_T i = 0; i < M42_RAM_BYTES; ++i) g_m41_ram_disk[i] = 0U;

    APEX_BLOCK_DEV bdev;
    bdev.SectorCount     = M42_RAM_BYTES / M42_SECTOR_SZ;
    bdev.SectorSize      = M42_SECTOR_SZ;
    bdev.ReadOnly        = FALSE;
    bdev.Context         = g_m41_ram_disk;
    bdev.ReadSectors     = m42_ram_read;
    bdev.WriteSectors    = m42_ram_write;
    bdev.Flush           = m42_ram_flush;
    bdev.ReadOps         = 0ULL;
    bdev.WriteOps        = 0ULL;
    bdev.FlushOps        = 0ULL;
    bdev.FaultEnabled    = FALSE;
    bdev.FailAfterWrites = 0U;

    APEX_GUI_INSTALLER inst;
    if (NT_SUCCESS(GuiInstallerCreate(&inst, &bdev, "APEX-M44")) &&
        inst.Hwnd != 0U && inst.Surface != NULL && inst.Page == APEX_GUI_PAGE_WELCOME) {
        ok_ui = TRUE;
        uint32_t m42_fnv = InstallFnv1a32(k_M42TestElfFixture, (uint32_t)sizeof(k_M42TestElfFixture));
        GuiInstallerSetPayload(&inst, k_M42TestElfFixture, (uint32_t)sizeof(k_M42TestElfFixture), m42_fnv);

        /* Verify official Ape X logo pixels directly in M33 GDI framebuffer */
        APEX_GUI_LOGO_PIXELS lpx;
        GuiInstallerVerifyLogoPixels(&inst, &lpx);
        if (lpx.GreenPixels > 5000U && lpx.BlackPixels > 4000U && lpx.WhitePixels > 2000U) {
            ok_logo_fb = TRUE;
        }

        /* Keyboard & mouse navigation through USER_WM queue */
        UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_RETURN, 0);
        GuiInstallerProcessMessages(&inst);
        BOOLEAN at_disk = (inst.Page == APEX_GUI_PAGE_DISK_SELECT);

        /* Verify exFAT stays disabled when gate=0 */
        UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_TAB, 0);
        GuiInstallerProcessMessages(&inst);
        BOOLEAN exfat_blocked = (inst.SelectedFs == APEX_INSTALL_FS_EXT2);

        UserWmPostMessage(inst.Hwnd, APEX_WM_LBUTTONDOWN, 0,
                          m42_make_lparam(APEX_BTN_NEXT_X + 10, APEX_BTN_NEXT_Y + 10));
        GuiInstallerProcessMessages(&inst);
        BOOLEAN at_confirm = (inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE);

        UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_BACK, 0);
        GuiInstallerProcessMessages(&inst);
        BOOLEAN back_disk = (inst.Page == APEX_GUI_PAGE_DISK_SELECT);

        UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_RETURN, 0);
        GuiInstallerProcessMessages(&inst);
        if (at_disk && exfat_blocked && at_confirm && back_disk &&
            inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE) {
            ok_nav = TRUE;
        }

        /* Safety gate: clicking Install without checkbox refused with 0 writes */
        NTSTATUS st_unconf = GuiInstallerHandleClick(&inst, APEX_BTN_NEXT_X + 10, APEX_BTN_NEXT_Y + 10);
        if (st_unconf == STATUS_ACCESS_DENIED && bdev.WriteOps == 0ULL &&
            inst.Page == APEX_GUI_PAGE_CONFIRM_WIPE) {
            ok_gate = TRUE;
        }

        /* Confirm wipe via Spacebar + Install via Enter -> Complete + Verified Target */
        if (ok_gate) {
            UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_SPACE, 0);
            UserWmPostMessage(inst.Hwnd, APEX_WM_KEYDOWN, APEX_VK_RETURN, 0);
            GuiInstallerProcessMessages(&inst);
            if (inst.Page == APEX_GUI_PAGE_COMPLETE && inst.ProgressPct == 100U &&
                inst.StageCallbackCount >= 5U &&
                inst.BootCheck.BootPartActive && inst.BootCheck.KernelVerified &&
                inst.BootCheck.LogoVerified) {
                ok_install = TRUE;
            }
        }

        GuiInstallerDestroy(&inst);

        /* Fault-injection on fresh installer instance -> PAGE_ERROR with non-bootable disk */
        if (ok_install) {
            APEX_GUI_INSTALLER finst;
            if (NT_SUCCESS(GuiInstallerCreate(&finst, &bdev, "APEX-FLT"))) {
                GuiInstallerSetPayload(&finst, k_M42TestElfFixture,
                                       (uint32_t)sizeof(k_M42TestElfFixture), m42_fnv);
                GuiInstallerHandleKey(&finst, APEX_VK_RETURN);
                GuiInstallerHandleKey(&finst, APEX_VK_RETURN);
                GuiInstallerHandleKey(&finst, APEX_VK_SPACE);
                bdev.FaultEnabled = TRUE;
                bdev.FailAfterWrites = 6U;
                NTSTATUS st_flt = GuiInstallerHandleKey(&finst, APEX_VK_RETURN);
                bdev.FaultEnabled = FALSE;
                if (!NT_SUCCESS(st_flt) && finst.Page == APEX_GUI_PAGE_ERROR &&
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
