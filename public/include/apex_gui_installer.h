#ifndef APEX_GUI_INSTALLER_H
#define APEX_GUI_INSTALLER_H

#include "apex_types.h"
#include "apex_gdi_user.h"
#include "apex_install.h"

/* ============================================================================
 * Apex OS Milestone 42 (0.5.0-rc1): Graphical Installer & Integrated Acceptance
 * Original MIT C11 GUI installer built on M33 GDI/USER (GdiSurf + UserWm),
 * M41 Installation Engine (InstallProbeDisk / InstallRun / InstallVerifyBootTarget),
 * and the official Ape X logo (1000427698.jpg -> 128x128 RLE C asset).
 * ============================================================================ */

#define APEX_GUI_INST_WIDTH   640U
#define APEX_GUI_INST_HEIGHT  420U

#define APEX_VK_BACK          0x08U
#define APEX_VK_TAB           0x09U
#define APEX_VK_RETURN        0x0DU
#define APEX_VK_ESCAPE        0x1BU
#define APEX_VK_SPACE         0x20U

/* Interactive control hit-test rectangles inside the 640x420 installer surface */
#define APEX_BTN_BACK_X       210
#define APEX_BTN_BACK_Y       366
#define APEX_BTN_BACK_W       100
#define APEX_BTN_BACK_H       32

#define APEX_BTN_NEXT_X       330
#define APEX_BTN_NEXT_Y       366
#define APEX_BTN_NEXT_W       140
#define APEX_BTN_NEXT_H       32

#define APEX_BTN_CANCEL_X     490
#define APEX_BTN_CANCEL_Y     366
#define APEX_BTN_CANCEL_W     120
#define APEX_BTN_CANCEL_H     32

#define APEX_CHK_WIPE_X       210
#define APEX_CHK_WIPE_Y       240
#define APEX_CHK_WIPE_W       260
#define APEX_CHK_WIPE_H       28

#define APEX_OPT_EXT2_X       210
#define APEX_OPT_EXT2_Y       180
#define APEX_OPT_EXT2_W       180
#define APEX_OPT_EXT2_H       28

#define APEX_OPT_EXFAT_X      410
#define APEX_OPT_EXFAT_Y      180
#define APEX_OPT_EXFAT_W      180
#define APEX_OPT_EXFAT_H      28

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

    APEX_GUI_INST_PAGE      Page;
    uint32_t                SelectedFs;      /* APEX_INSTALL_FS_EXT2 or APEX_INSTALL_FS_EXFAT */
    uint32_t                ExtraFlags;      /* e.g. APEX_INSTALL_FLAG_EXFAT_QUAL */
    BOOLEAN                 ConfirmedWipe;
    BOOLEAN                 Cancelled;
    BOOLEAN                 RebootRequested;
    uint32_t                ProgressPct;     /* 0..100 */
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
