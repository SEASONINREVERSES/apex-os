#ifndef APEX_GUI_INSTALLER_H
#define APEX_GUI_INSTALLER_H

#include "apex_types.h"
#include "apex_gdi_user.h"
#include "apex_install.h"

/* ============================================================================
 * Apex OS Milestone 42/44: Graphical Installer & Safety Controls
 * Original MIT C11 GUI wizard built on M33 GDI/USER (GdiSurf + UserWm),
 * M14A bitmap-font atlas (apex_font.h), M41/M44 Installation Engine, and
 * official Ape X 128x128 logo asset.
 *
 * M44-03 / M44-04 / M44-05 / M44-06 Hardening:
 *   - Explicit kernel payload, upstream GRUB 2.14 stages, and 10 runtime file
 *     binding (in-memory or sequential pull callback; zero silent stub fallback).
 *   - Real 8-stage progress callbacks from InstallRun (Stage 5 pre-activation
 *     read-only barrier before Stage 6 MBR activation).
 *   - Synchronous presentation callback (PresentCb) on every render pass.
 *   - Truthful pre-write vs post-write vs pre-activate/6c verify failure states.
 *   - Zero-write cancellation lock & duplicate-install prevention.
 *   - ext2 is the sole supported bootable root filesystem.
 *   - Readable bitmap-font text with word wrapping and overflow detection.
 *   - Keyboard focus indicator & non-destructive per-HWND message routing.
 * ============================================================================ */

#define APEX_GUI_INST_WIDTH   400U
#define APEX_GUI_INST_HEIGHT  240U

#define APEX_VK_BACK          0x08U
#define APEX_VK_TAB           0x09U
#define APEX_VK_RETURN        0x0DU
#define APEX_VK_ESCAPE        0x1BU
#define APEX_VK_SPACE         0x20U
#define APEX_VK_LEFT          0x25U
#define APEX_VK_UP            0x26U
#define APEX_VK_RIGHT         0x27U
#define APEX_VK_DOWN          0x28U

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
#define APEX_CHK_WIPE_Y       122
#define APEX_CHK_WIPE_W       208
#define APEX_CHK_WIPE_H       26

#define APEX_OPT_EXT2_X       172
#define APEX_OPT_EXT2_Y       94
#define APEX_OPT_EXT2_W       98
#define APEX_OPT_EXT2_H       26

/* M61: Partition table scheme toggle (MBR / GPT) on Disk Select page */
#define APEX_OPT_SCHEME_X     276
#define APEX_OPT_SCHEME_Y     94
#define APEX_OPT_SCHEME_W     108
#define APEX_OPT_SCHEME_H     26

/* Mode flags for kernel interactive QEMU launcher (M44-06 / M44-04) */
#define M44_INST_MODE_HOLD_PROGRESS 0x00000001U
#define M44_INST_MODE_NO_PAYLOAD    0x00000002U
#define M44_INST_MODE_FAULT_INJECT  0x00000004U

typedef enum _APEX_GUI_INST_PAGE {
    APEX_GUI_PAGE_WELCOME = 0,
    APEX_GUI_PAGE_DISK_SELECT = 1,
    APEX_GUI_PAGE_CONFIRM_WIPE = 2,
    APEX_GUI_PAGE_INSTALLING = 3,
    APEX_GUI_PAGE_COMPLETE = 4,
    APEX_GUI_PAGE_ERROR = 5
} APEX_GUI_INST_PAGE;

typedef enum _APEX_GUI_FOCUS_ID {
    APEX_GUI_FOCUS_NONE = 0,
    APEX_GUI_FOCUS_FS_EXT2 = 1,
    APEX_GUI_FOCUS_CHK_WIPE = 3,
    APEX_GUI_FOCUS_BACK = 4,
    APEX_GUI_FOCUS_NEXT = 5,
    APEX_GUI_FOCUS_CANCEL = 6
} APEX_GUI_FOCUS_ID;

typedef struct _APEX_GUI_INSTALLER APEX_GUI_INSTALLER;

typedef void (*APEX_GUI_PRESENT_FN)(void *present_ctx, const APEX_GUI_INSTALLER *inst);

struct _APEX_GUI_INSTALLER {
    ULONG                            Hwnd;
    APEX_SURFACE                    *Surface;
    APEX_BLOCK_DEV                  *TargetDisk;
    APEX_INSTALL_DISK_INFO           DiskInfo;
    APEX_INSTALL_RESULT              InstallRes;
    APEX_INSTALL_BOOT_CHECK          BootCheck;

    const void                      *KernelImage;
    uint32_t                         KernelSize;
    uint32_t                         ExpectedKernelFnv1a;

    const void                      *GrubBootImg;
    uint32_t                         GrubBootSize;
    uint32_t                         ExpectedGrubBootFnv1a;
    const void                      *GrubCoreImg;
    uint32_t                         GrubCoreSize;
    uint32_t                         ExpectedGrubCoreFnv1a;
    const APEX_INSTALL_RUNTIME_FILE *RuntimeFiles;
    uint32_t                         RuntimeFileCount;
    APEX_INSTALL_READ_ASSET_FN       ReadAssetCb;
    APEX_INSTALL_FREE_ASSET_FN       FreeAssetCb;
    void                            *AssetCtx;

    APEX_GUI_INST_PAGE               Page;
    APEX_GUI_FOCUS_ID                FocusControl;
    BOOLEAN                          UseGpt;
    APEX_INSTALL_STAGE               CurrentStage;
    uint32_t                         StageCallbackCount;
    uint32_t                         SelectedFs;      /* APEX_INSTALL_FS_EXT2 (sole supported root fs) */
    uint32_t                         ExtraFlags;      /* Reserved install flags */
    BOOLEAN                          ConfirmedWipe;
    BOOLEAN                          Cancelled;
    BOOLEAN                          InstallInProgress;
    BOOLEAN                          InstallCompleted;
    BOOLEAN                          RebootRequested;
    BOOLEAN                          TextOverflowed;
    uint32_t                         ProgressPct;     /* 0..100 driven by InstallRun callbacks */
    uint32_t                         RenderCount;
    uint32_t                         PresentCount;
    uint32_t                         LastFrameCrc32;
    NTSTATUS                         LastStatus;
    APEX_GUI_PRESENT_FN              PresentCb;
    void                            *PresentCtx;
    char                             Hostname[32];
    char                             DiskLabel[48];
    char                             StatusText[128];
};

typedef struct _APEX_GUI_LOGO_PIXELS {
    uint32_t GreenPixels;
    uint32_t BlackPixels;
    uint32_t WhitePixels;
} APEX_GUI_LOGO_PIXELS;

void     GuiInstallerSetPartitionScheme(APEX_GUI_INSTALLER *ctx, BOOLEAN use_gpt);
NTSTATUS GuiInstallerCreate(APEX_GUI_INSTALLER *ctx, APEX_BLOCK_DEV *target_disk, const char *hostname);
void     GuiInstallerSetPayload(APEX_GUI_INSTALLER *ctx, const void *kernel_image,
                                uint32_t kernel_size, uint32_t expected_fnv1a);
void     GuiInstallerSetBootAssets(APEX_GUI_INSTALLER *ctx,
                                   const void *grub_boot_img, uint32_t grub_boot_size,
                                   uint32_t expected_boot_fnv1a,
                                   const void *grub_core_img, uint32_t grub_core_size,
                                   uint32_t expected_core_fnv1a,
                                   const APEX_INSTALL_RUNTIME_FILE *runtime_files,
                                   uint32_t runtime_file_count);
void     GuiInstallerSetAssetProvider(APEX_GUI_INSTALLER *ctx,
                                      APEX_INSTALL_READ_ASSET_FN read_cb,
                                      APEX_INSTALL_FREE_ASSET_FN free_cb,
                                      void *asset_ctx);
void     GuiInstallerSetDiskLabel(APEX_GUI_INSTALLER *ctx, const char *label);
void     GuiInstallerSetPresentCallback(APEX_GUI_INSTALLER *ctx,
                                        APEX_GUI_PRESENT_FN present_cb,
                                        void *present_ctx);
void     GuiInstallerDestroy(APEX_GUI_INSTALLER *ctx);
NTSTATUS GuiInstallerRender(APEX_GUI_INSTALLER *ctx);
NTSTATUS GuiInstallerHandleKey(APEX_GUI_INSTALLER *ctx, uint32_t vk);
NTSTATUS GuiInstallerHandleClick(APEX_GUI_INSTALLER *ctx, int32_t x, int32_t y);
NTSTATUS GuiInstallerProcessMessages(APEX_GUI_INSTALLER *ctx);
void     GuiInstallerVerifyLogoPixels(const APEX_GUI_INSTALLER *ctx, APEX_GUI_LOGO_PIXELS *out_px);

#ifndef APEX_HOST_BUILD
BOOLEAN  M42RunKernelSelfTest(void);
void     M44RunInteractiveInstaller(uint32_t mode_flags, uint32_t fail_after_writes);
#endif

#endif /* APEX_GUI_INSTALLER_H */
