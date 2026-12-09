#ifndef APEX_GUI_INSTALLER_H
#define APEX_GUI_INSTALLER_H

#include "apex_types.h"
#include "apex_gdi_user.h"
#include "apex_install.h"

/* ============================================================================
 * Apex OS Milestone 42/44: Graphical Installer & Safety Controls
 * Original MIT C11 GUI installer built on M33 GDI/USER (GdiSurf + UserWm),
 * M41/M44 Installation Engine, and official Ape X 128x128 logo asset.
 *
 * M44-03 / M44-05 Hardening:
 *   - Explicit kernel payload binding via GuiInstallerSetPayload (no stub).
 *   - Real stage progress callbacks from InstallRun (no synthetic percentages).
 *   - Truthful pre-write vs post-write vs verify failure states (no false rollback).
 *   - Zero-write cancellation lock & duplicate-install prevention.
 *   - exFAT selection disabled in UI while EXFAT_LICENSE_GATE_RESOLVED == 0U.
 * ============================================================================ */

#define APEX_GUI_INST_WIDTH   400U
#define APEX_GUI_INST_HEIGHT  240U

#define APEX_VK_BACK          0x08U
#define APEX_VK_TAB           0x09U
#define APEX_VK_RETURN        0x0DU
#define APEX_VK_ESCAPE        0x1BU
#define APEX_VK_SPACE         0x20U

/* Interactive control hit-test rectangles inside the 400x240 installer surface (375 KiB) */
#define APEX_BTN_BACK_X       162
#define APEX_BTN_BACK_Y       200
#define APEX_BTN_BACK_W       68
#define APEX_BTN_BACK_H       28

#define APEX_BTN_NEXT_X       238
#define APEX_BTN_NEXT_Y       200
#define APEX_BTN_NEXT_W       78
#define APEX_BTN_NEXT_H       28

#define APEX_BTN_CANCEL_X     324
#define APEX_BTN_CANCEL_Y     200
#define APEX_BTN_CANCEL_W     66
#define APEX_BTN_CANCEL_H     28

#define APEX_CHK_WIPE_X       172
#define APEX_CHK_WIPE_Y       134
#define APEX_CHK_WIPE_W       206
#define APEX_CHK_WIPE_H       26

#define APEX_OPT_EXT2_X       172
#define APEX_OPT_EXT2_Y       96
#define APEX_OPT_EXT2_W       98
#define APEX_OPT_EXT2_H       26

#define APEX_OPT_EXFAT_X      280
#define APEX_OPT_EXFAT_Y      96
#define APEX_OPT_EXFAT_W      98
#define APEX_OPT_EXFAT_H      26

typedef enum _APEX_GUI_INST_PAGE {
    APEX_GUI_PAGE_WELCOME = 0,
    APEX_GUI_PAGE_DISK_SELECT = 1,
    APEX_GUI_PAGE_CONFIRM_WIPE = 2,
    APEX_GUI_PAGE_INSTALLING = 3,
    APEX_GUI_PAGE_COMPLETE = 4,
    APEX_GUI_PAGE_ERROR = 5
} APEX_GUI_INST_PAGE;

typedef struct _APEX_GUI_INSTALLER {
    ULONG                   Hwnd;
    APEX_SURFACE           *Surface;
    APEX_BLOCK_DEV         *TargetDisk;
    APEX_INSTALL_DISK_INFO  DiskInfo;
    APEX_INSTALL_RESULT     InstallRes;
    APEX_INSTALL_BOOT_CHECK BootCheck;

    const void             *KernelImage;
    uint32_t                KernelSize;
    uint32_t                ExpectedKernelFnv1a;

    APEX_GUI_INST_PAGE      Page;
    APEX_INSTALL_STAGE      CurrentStage;
    uint32_t                StageCallbackCount;
    uint32_t                SelectedFs;      /* APEX_INSTALL_FS_EXT2 or APEX_INSTALL_FS_EXFAT */
    uint32_t                ExtraFlags;      /* e.g. APEX_INSTALL_FLAG_EXFAT_QUAL */
    BOOLEAN                 ConfirmedWipe;
    BOOLEAN                 Cancelled;
    BOOLEAN                 InstallInProgress;
    BOOLEAN                 InstallCompleted;
    BOOLEAN                 RebootRequested;
    uint32_t                ProgressPct;     /* 0..100 driven by InstallRun callbacks */
    uint32_t                RenderCount;
    uint32_t                LastFrameCrc32;
    NTSTATUS                LastStatus;
    char                    Hostname[32];
    char                    StatusText[96];
} APEX_GUI_INSTALLER;

typedef struct _APEX_GUI_LOGO_PIXELS {
    uint32_t GreenPixels;
    uint32_t BlackPixels;
    uint32_t WhitePixels;
} APEX_GUI_LOGO_PIXELS;

NTSTATUS GuiInstallerCreate(APEX_GUI_INSTALLER *ctx, APEX_BLOCK_DEV *target_disk, const char *hostname);
void     GuiInstallerSetPayload(APEX_GUI_INSTALLER *ctx, const void *kernel_image,
                                uint32_t kernel_size, uint32_t expected_fnv1a);
void     GuiInstallerDestroy(APEX_GUI_INSTALLER *ctx);
NTSTATUS GuiInstallerRender(APEX_GUI_INSTALLER *ctx);
NTSTATUS GuiInstallerHandleKey(APEX_GUI_INSTALLER *ctx, uint32_t vk);
NTSTATUS GuiInstallerHandleClick(APEX_GUI_INSTALLER *ctx, int32_t x, int32_t y);
NTSTATUS GuiInstallerProcessMessages(APEX_GUI_INSTALLER *ctx);
void     GuiInstallerVerifyLogoPixels(const APEX_GUI_INSTALLER *ctx, APEX_GUI_LOGO_PIXELS *out_px);

#ifndef APEX_HOST_BUILD
BOOLEAN  M42RunKernelSelfTest(void);
#endif

#endif /* APEX_GUI_INSTALLER_H */
