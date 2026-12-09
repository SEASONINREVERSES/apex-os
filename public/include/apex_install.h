#ifndef APEX_INSTALL_H
#define APEX_INSTALL_H

#include "apex_types.h"
#include "apex_ext2.h"
#include "apex_exfat.h"
#include "apex_installer_logo.h"

/* ============================================================================
 * Apex OS Milestone 41/44: Installation Engine & Safety Controls
 * Original MIT C11 implementation reusing M34 APEX_BLOCK_DEV, M34 ext2, and
 * M40 exFAT via partition slices (no forking of filesystem drivers).
 *
 * M44-03 / M44-05 Hardening:
 *   - Production installation REQUIRES an explicit valid ELF kernel payload
 *     (no silent fallback to any synthetic kernel stub).
 *   - Bounded 4 KiB chunked full-payload verification (supports full-size
 *     release kernels well beyond 4 KiB without blowing the kernel pool).
 *   - Real stage progress callbacks and explicit pre-write vs post-write vs
 *     verify failure classification (no false rollback claims).
 *   - Checked 64-bit sector and MBR 32-bit LBA bounds arithmetic.
 * ============================================================================ */

#define APEX_INSTALL_FS_EXT2           1U
#define APEX_INSTALL_FS_EXFAT          2U

#define APEX_INSTALL_FLAG_CONFIRM_WIPE 0x00000001U
#define APEX_INSTALL_FLAG_EXFAT_QUAL   0x00000002U

#define APEX_MBR_PART_TYPE_FAT32_LBA   0x0CU
#define APEX_MBR_PART_TYPE_EXT2        0x83U
#define APEX_MBR_PART_TYPE_EXFAT       0x07U

#define APEX_INSTALL_MIN_SECTORS       2048ULL       /* 1 MiB minimum qualification target */
#define APEX_INSTALL_MAX_SECTORS_MBR   0xFFFFFFFFULL /* 32-bit MBR LBA field ceiling */
#define APEX_INSTALL_MIN_KERNEL_BYTES  64U           /* Minimum ELF64 header size */
#define APEX_INSTALL_VERIFY_CHUNK      4096U         /* Bounded chunk size for streaming readback */

#define APEX_BOOT_PART_START_LBA       64U
#define APEX_BOOT_PART_SECTORS         128U          /* 64 KiB FAT32 boot metadata partition */
#define APEX_ROOT_PART_START_LBA       (APEX_BOOT_PART_START_LBA + APEX_BOOT_PART_SECTORS)

#define APEX_BOOT_CFG_MAGIC            0x31544F42U   /* 'BOT1' */
#define APEX_BOOT_CFG_VERSION          1U

typedef enum _APEX_INSTALL_STATE {
    APEX_INSTALL_STATE_IDLE = 0,
    APEX_INSTALL_STATE_COMPLETE = 1,
    APEX_INSTALL_STATE_FAILED = 2
} APEX_INSTALL_STATE;

typedef enum _APEX_INSTALL_STAGE {
    APEX_INSTALL_STAGE_VALIDATE = 0,
    APEX_INSTALL_STAGE_PREPARE_MBR = 1,
    APEX_INSTALL_STAGE_FORMAT_ROOT = 2,
    APEX_INSTALL_STAGE_COPY_PAYLOAD = 3,
    APEX_INSTALL_STAGE_WRITE_BOOT = 4,
    APEX_INSTALL_STAGE_ACTIVATE = 5,
    APEX_INSTALL_STAGE_VERIFY = 6,
    APEX_INSTALL_STAGE_COMPLETE = 7
} APEX_INSTALL_STAGE;

typedef enum _APEX_INSTALL_FAILURE_KIND {
    APEX_INSTALL_FAIL_NONE = 0,
    APEX_INSTALL_FAIL_BEFORE_WRITES = 1,
    APEX_INSTALL_FAIL_AFTER_WRITES = 2,
    APEX_INSTALL_FAIL_VERIFY = 3
} APEX_INSTALL_FAILURE_KIND;

typedef void (*APEX_INSTALL_PROGRESS_FN)(void *ctx, APEX_INSTALL_STAGE stage,
                                         uint32_t pct, const char *detail);

typedef struct _APEX_INSTALL_DISK_INFO {
    uint64_t SectorCount;
    uint32_t SectorSize;
    uint64_t TotalBytes;
    BOOLEAN  ReadOnly;
    BOOLEAN  HasExistingMbr;
    BOOLEAN  HasExistingApexInstall;
    uint32_t ExistingGeneration;
} APEX_INSTALL_DISK_INFO;

typedef struct _APEX_MBR_ENTRY {
    uint8_t  BootIndicator; /* 0x80 = active */
    uint8_t  PartitionType;
    uint32_t StartLba;
    uint32_t SectorCount;
} APEX_MBR_ENTRY;

typedef struct _APEX_MBR_LAYOUT {
    BOOLEAN        ValidSignature;
    APEX_MBR_ENTRY Part[4];
} APEX_MBR_LAYOUT;

typedef struct __attribute__((packed)) _APEX_BOOT_CONFIG {
    uint32_t Magic;
    uint32_t Version;
    uint32_t Generation;
    uint32_t BootPartLba;
    uint32_t BootPartSectors;
    uint32_t RootPartLba;
    uint32_t RootPartSectors;
    uint32_t RootFsType;
    uint32_t KernelFnv1a;
    uint32_t ConfigFnv1a;
    uint32_t LogoFnv1a;
    uint32_t KernelSize;
    char     Hostname[32];
    char     KernelPath[64];
    uint32_t HeaderFnv1a;
} APEX_BOOT_CONFIG;

typedef struct _APEX_INSTALL_SPEC {
    uint32_t                 RootFsType;          /* APEX_INSTALL_FS_EXT2 or APEX_INSTALL_FS_EXFAT */
    uint32_t                 Flags;               /* Must include APEX_INSTALL_FLAG_CONFIRM_WIPE */
    const char              *Hostname;
    const void              *KernelImage;         /* REQUIRED real ELF payload (no stub fallback) */
    uint32_t                 KernelSize;          /* REQUIRED >= APEX_INSTALL_MIN_KERNEL_BYTES */
    uint32_t                 ExpectedKernelFnv1a; /* Optional pre-write integrity check if != 0 */
    APEX_INSTALL_PROGRESS_FN ProgressCb;          /* Optional real stage progress callback */
    void                    *ProgressCtx;         /* Opaque context passed to ProgressCb */
} APEX_INSTALL_SPEC;

typedef struct _APEX_INSTALL_RESULT {
    APEX_INSTALL_STATE        State;
    APEX_INSTALL_FAILURE_KIND FailureKind;
    APEX_INSTALL_STAGE        FailedStage;
    BOOLEAN                   TargetModified;
    uint32_t                  Generation;
    uint32_t                  BootPartLba;
    uint32_t                  BootPartSectors;
    uint32_t                  RootPartLba;
    uint32_t                  RootPartSectors;
    uint32_t                  RootFsType;
    uint32_t                  FilesDeployed;
    uint32_t                  KernelFnv1a;
    uint32_t                  LogoFnv1a;
} APEX_INSTALL_RESULT;

typedef struct _APEX_INSTALL_BOOT_CHECK {
    BOOLEAN  MbrValid;
    BOOLEAN  BootPartActive;
    BOOLEAN  BootConfigValid;
    BOOLEAN  RootMounted;
    BOOLEAN  KernelVerified;
    BOOLEAN  ConfigVerified;
    BOOLEAN  LogoVerified;
    uint32_t Generation;
    uint32_t RootFsType;
    char     Hostname[32];
} APEX_INSTALL_BOOT_CHECK;

/* --- Public Installation Engine API --- */
uint32_t InstallFnv1a32Init(void);
uint32_t InstallFnv1a32Update(uint32_t hash, const void *data, uint32_t len);
uint32_t InstallFnv1a32(const void *data, uint32_t len);
NTSTATUS InstallProbeDisk(APEX_BLOCK_DEV *bdev, APEX_INSTALL_DISK_INFO *out_info);
NTSTATUS InstallParseMbr(APEX_BLOCK_DEV *bdev, APEX_MBR_LAYOUT *out_layout);
NTSTATUS InstallRun(APEX_BLOCK_DEV *bdev, const APEX_INSTALL_SPEC *spec, APEX_INSTALL_RESULT *out_res);
NTSTATUS InstallVerifyBootTarget(APEX_BLOCK_DEV *bdev, APEX_INSTALL_BOOT_CHECK *out_check);

#ifndef APEX_HOST_BUILD
BOOLEAN  M41RunKernelSelfTest(void);
#endif

#endif /* APEX_INSTALL_H */
