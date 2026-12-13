#ifndef APEX_INSTALL_H
#define APEX_INSTALL_H

#include "apex_types.h"
#include "apex_ext2.h"
#include "apex_exfat.h"
#include "apex_installer_logo.h"

/* ============================================================================
 * Apex OS Milestone 41/44: Installation Engine & Safety Controls (Design Rev 2)
 * Original MIT C11 implementation reusing M34 APEX_BLOCK_DEV, M34 ext2, and
 * M40 exFAT via partition slices (no forking of filesystem drivers).
 *
 * M44-04 Independent Boot Disk Layout (512 B/sec, 1 MiB aligned):
 *   - LBA 0            : MBR (bytes 0..439 upstream GNU GRUB 2.14 boot.img,
 *                        440..443 'APEX' disk signature, 444..445 0x0000,
 *                        446..509 partition table, 510..511 0xAA55 written
 *                        ONLY in Stage 6a after Stage 5 verification passes).
 *   - LBA 1..2047      : Post-MBR embedding gap (GRUB 2.14 core.img at
 *                        LBA 1..embed_end_lba <= 2047; remaining tail zeroed).
 *   - LBA 2048..534527 : Partition 1 (0x0C FAT32 LBA, 532,480 sec = 260 MiB,
 *                        SPC=8, Rsvd=32, NumFATs=2, FATSz32=520, DataStartRel=1072,
 *                        CountOfClusters=66,426 indices 2..66,427).
 *                        Rel sectors 0..2 match backup sectors 6..8 byte-for-byte.
 *                        Rel sector 16 (abs LBA 2,064) holds packed 176-byte
 *                        APEX_BOOT_CONFIG v2 ('BOT2').
 *                        Hosts the 10 mandatory \APEX\* release runtime files.
 *   - LBA 534528..end  : Partition 2 (0x83 ext2 default bootable target;
 *                        0x07 exFAT Experimental non-boot target).
 *                        For ext2, Partition 2 SectorCount is aligned down to
 *                        a multiple of 8 sectors (4 KiB) so MBR length equals
 *                        s_blocks_count * 8 exactly; trailing sub-block sectors
 *                        stay unallocated.
 * ============================================================================ */

#define APEX_INSTALL_FS_EXT2           1U
#define APEX_INSTALL_FS_EXFAT          2U

#define APEX_INSTALL_FLAG_CONFIRM_WIPE 0x00000001U
#define APEX_INSTALL_FLAG_EXFAT_QUAL   0x00000002U

#define APEX_MBR_PART_TYPE_FAT32_LBA   0x0CU
#define APEX_MBR_PART_TYPE_EXT2        0x83U
#define APEX_MBR_PART_TYPE_EXFAT       0x07U
#define APEX_MBR_DISK_SIGNATURE        0x41504558U   /* 'APEX' little-endian */

#define APEX_BOOT_PART_START_LBA       2048U
#define APEX_BOOT_PART_SECTORS         532480U       /* 260 MiB FAT32 system partition */
#define APEX_ROOT_PART_START_LBA       (APEX_BOOT_PART_START_LBA + APEX_BOOT_PART_SECTORS) /* 534,528 */

#define APEX_FAT32_SPC                 8U            /* 4 KiB clusters */
#define APEX_FAT32_CLUSTER_BYTES       4096U
#define APEX_FAT32_RESERVED_SECTORS    32U
#define APEX_FAT32_NUM_FATS            2U
#define APEX_FAT32_FAT_SECTORS         520U          /* fatgen103 for 532,480 sec, SPC=8, Rsvd=32 */
#define APEX_FAT32_DATA_START_REL      (APEX_FAT32_RESERVED_SECTORS + (APEX_FAT32_NUM_FATS * APEX_FAT32_FAT_SECTORS)) /* 1,072 */
#define APEX_FAT32_DATA_SECTORS        (APEX_BOOT_PART_SECTORS - APEX_FAT32_DATA_START_REL) /* 531,408 */
#define APEX_FAT32_CLUSTER_COUNT       (APEX_FAT32_DATA_SECTORS / APEX_FAT32_SPC)           /* 66,426 */
#define APEX_FAT32_MAX_CLUSTER         (APEX_FAT32_CLUSTER_COUNT + 1U)                      /* 66,427 */
#define APEX_FAT32_FSINFO_REL          1U
#define APEX_FAT32_BACKUP_BOOT_REL     6U
#define APEX_FAT32_VOL_ID              0x41504558U
#define APEX_BOOT_CFG_REL_SECTOR       16U
#define APEX_BOOT_CFG_ABS_LBA          (APEX_BOOT_PART_START_LBA + APEX_BOOT_CFG_REL_SECTOR) /* 2,064 */

#define APEX_ROOT_MIN_SECTORS_EXT2     63488ULL      /* 31 MiB (7,936 4 KiB blocks, 1 group) */
#define APEX_ROOT_MAX_SECTORS_EXT2     4194304ULL    /* 2,048 MiB (524,288 4 KiB blocks, 16-group Ext2Format cap) */

#define APEX_INSTALL_MIN_SECTORS       ((uint64_t)APEX_ROOT_PART_START_LBA + APEX_ROOT_MIN_SECTORS_EXT2) /* 598,016 (292 MiB) */
#define APEX_INSTALL_MAX_SECTORS_EXT2  ((uint64_t)APEX_ROOT_PART_START_LBA + APEX_ROOT_MAX_SECTORS_EXT2) /* 4,728,832 (2,309 MiB) */
#define APEX_INSTALL_MAX_SECTORS_LBA28 0x0FFFFFFFULL /* Primary/Slave ATA LBA28 hardware ceiling */
#define APEX_INSTALL_MAX_SECTORS_MBR   0xFFFFFFFFULL /* 32-bit MBR LBA field ceiling */

#define APEX_INSTALL_MIN_KERNEL_BYTES  64U           /* Minimum ELF64 header size */
#define APEX_INSTALL_VERIFY_CHUNK      4096U         /* Bounded chunk size for streaming readback */

#define APEX_GRUB_BOOT_BYTES           440U          /* MBR bootstrap code region [0, 440) */
#define APEX_GRUB_GAP_START_LBA        1U
#define APEX_GRUB_GAP_MAX_SECTORS      (APEX_BOOT_PART_START_LBA - 1U) /* 2,047 sectors */
#define APEX_GRUB_CORE_MAX_BYTES       (APEX_GRUB_GAP_MAX_SECTORS * 512U) /* 1,048,064 B */

#define APEX_INSTALL_RUNTIME_COUNT     10U

#define APEX_BOOT_CFG_MAGIC            0x32544F42U   /* 'BOT2' */
#define APEX_BOOT_CFG_VERSION          2U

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
    APEX_INSTALL_STAGE_PRE_ACTIVATE_VERIFY = 5,
    APEX_INSTALL_STAGE_ACTIVATE = 6,
    APEX_INSTALL_STAGE_COMPLETE = 7
} APEX_INSTALL_STAGE;

#define APEX_INSTALL_STAGE_VERIFY APEX_INSTALL_STAGE_PRE_ACTIVATE_VERIFY

typedef enum _APEX_INSTALL_FAILURE_KIND {
    APEX_INSTALL_FAIL_NONE = 0,
    APEX_INSTALL_FAIL_BEFORE_WRITES = 1,
    APEX_INSTALL_FAIL_AFTER_WRITES = 2,
    APEX_INSTALL_FAIL_VERIFY = 3
} APEX_INSTALL_FAILURE_KIND;

typedef enum _APEX_INSTALL_ASSET_KIND {
    APEX_INSTALL_ASSET_GRUB_CORE = 1,
    APEX_INSTALL_ASSET_RUNTIME_FILE = 2
} APEX_INSTALL_ASSET_KIND;

typedef struct _APEX_INSTALL_RUNTIME_FILE {
    const char *Name83;        /* e.g. "SYSTEM.HIV" (uppercase 8.3 name inside \APEX) */
    const void *Data;          /* File content bytes */
    uint32_t    Size;          /* File length in bytes (must be > 0) */
    uint32_t    ExpectedFnv1a; /* Optional pre-write integrity check if != 0 */
} APEX_INSTALL_RUNTIME_FILE;

/* Pull-style sequential asset provider (keeps peak kernel pool safely under 2 MiB) */
typedef NTSTATUS (*APEX_INSTALL_READ_ASSET_FN)(
    void *ctx,
    APEX_INSTALL_ASSET_KIND kind,
    uint32_t index,
    const char *name83,
    const void **out_data,
    uint32_t *out_size,
    uint32_t *out_expected_fnv1a
);

typedef void (*APEX_INSTALL_FREE_ASSET_FN)(
    void *ctx,
    APEX_INSTALL_ASSET_KIND kind,
    const void *data
);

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
    uint32_t       DiskSignature;
    uint16_t       Reserved;
    APEX_MBR_ENTRY Part[4];
} APEX_MBR_LAYOUT;

typedef struct __attribute__((packed)) _APEX_BOOT_CONFIG {
    uint32_t Magic;                /* 'BOT2' (0x32544F42U) */
    uint32_t Version;              /* 2U */
    uint32_t Generation;
    uint32_t BootPartLba;          /* 2048U */
    uint32_t BootPartSectors;      /* 532480U */
    uint32_t RootPartLba;          /* 534528U */
    uint32_t RootPartSectors;
    uint32_t RootFsType;
    uint32_t KernelFnv1a;
    uint32_t ConfigFnv1a;
    uint32_t LogoFnv1a;
    uint32_t KernelSize;
    uint32_t GrubBootFnv1a;
    uint32_t GrubCoreSectors;
    uint32_t GrubCoreBytes;
    uint32_t GrubCoreFnv1a;
    uint32_t GrubCfgFnv1a;
    uint32_t RuntimeFileCount;     /* 10U */
    uint32_t RuntimeManifestFnv1a;
    char     Hostname[32];
    char     KernelPath[64];
    uint32_t HeaderFnv1a;
} APEX_BOOT_CONFIG;

_Static_assert(sizeof(APEX_BOOT_CONFIG) == 176U, "APEX_BOOT_CONFIG v2 must be exactly 176 bytes");

typedef struct _APEX_INSTALL_SPEC {
    uint32_t                         RootFsType;          /* APEX_INSTALL_FS_EXT2 or APEX_INSTALL_FS_EXFAT */
    uint32_t                         Flags;               /* Must include APEX_INSTALL_FLAG_CONFIRM_WIPE */
    const char                      *Hostname;
    const void                      *KernelImage;         /* REQUIRED real ELF payload (no stub fallback) */
    uint32_t                         KernelSize;          /* REQUIRED >= APEX_INSTALL_MIN_KERNEL_BYTES */
    uint32_t                         ExpectedKernelFnv1a; /* Optional pre-write integrity check if != 0 */
    const void                      *GrubBootImg;         /* REQUIRED 440-byte MBR bootstrap code (no stub) */
    uint32_t                         GrubBootSize;        /* REQUIRED == APEX_GRUB_BOOT_BYTES (440) */
    uint32_t                         ExpectedGrubBootFnv1a;
    const void                      *GrubCoreImg;         /* In-memory GRUB core.img (or NULL with ReadAssetCb) */
    uint32_t                         GrubCoreSize;        /* 1..APEX_GRUB_CORE_MAX_BYTES when GrubCoreImg != NULL */
    uint32_t                         ExpectedGrubCoreFnv1a;
    const APEX_INSTALL_RUNTIME_FILE *RuntimeFiles;        /* Array of 10 files (or NULL with ReadAssetCb) */
    uint32_t                         RuntimeFileCount;    /* Must be 10 when RuntimeFiles != NULL */
    APEX_INSTALL_READ_ASSET_FN       ReadAssetCb;         /* Optional pull callback for core.img & runtime files */
    APEX_INSTALL_FREE_ASSET_FN       FreeAssetCb;         /* Optional release callback paired with ReadAssetCb */
    void                            *AssetCtx;            /* Opaque context passed to ReadAssetCb/FreeAssetCb */
    APEX_INSTALL_PROGRESS_FN         ProgressCb;          /* Optional real stage progress callback */
    void                            *ProgressCtx;         /* Opaque context passed to ProgressCb */
} APEX_INSTALL_SPEC;

typedef struct _APEX_INSTALL_RESULT {
    APEX_INSTALL_STATE        State;
    APEX_INSTALL_FAILURE_KIND FailureKind;
    APEX_INSTALL_STAGE        FailedStage;
    BOOLEAN                   TargetModified;
    BOOLEAN                   MbrInvalidated; /* TRUE strictly between Stage 1d confirmation and Stage 6a write */
    uint32_t                  Generation;
    uint32_t                  BootPartLba;
    uint32_t                  BootPartSectors;
    uint32_t                  RootPartLba;
    uint32_t                  RootPartSectors;
    uint32_t                  RootFsType;
    uint32_t                  FilesDeployed;
    uint32_t                  KernelFnv1a;
    uint32_t                  LogoFnv1a;
    uint32_t                  GrubBootFnv1a;
    uint32_t                  GrubCoreSectors;
    uint32_t                  GrubCoreBytes;
    uint32_t                  GrubCoreFnv1a;
    uint32_t                  GrubCfgFnv1a;
    uint32_t                  RuntimeManifestFnv1a;
} APEX_INSTALL_RESULT;

typedef struct _APEX_INSTALL_BOOT_CHECK {
    BOOLEAN  MbrValid;
    BOOLEAN  BootPartActive;
    BOOLEAN  GrubBootVerified;
    BOOLEAN  GrubCoreVerified;
    BOOLEAN  GrubGapTailZero;
    BOOLEAN  Fat32BpbValid;
    BOOLEAN  Fat32BackupMatches;
    BOOLEAN  RuntimeFilesVerified;
    BOOLEAN  BootConfigValid;
    BOOLEAN  RootMounted;
    BOOLEAN  KernelVerified;
    BOOLEAN  GrubCfgVerified;
    BOOLEAN  ConfigVerified;
    BOOLEAN  LogoVerified;
    uint32_t Generation;
    uint32_t RootFsType;
    uint32_t RuntimeFileCount;
    char     Hostname[32];
} APEX_INSTALL_BOOT_CHECK;

/* --- Public Installation Engine API --- */
const char *InstallGetRequiredRuntimeName(uint32_t index);
uint32_t InstallFnv1a32Init(void);
uint32_t InstallFnv1a32Update(uint32_t hash, const void *data, uint32_t len);
uint32_t InstallFnv1a32(const void *data, uint32_t len);
NTSTATUS InstallProbeDisk(APEX_BLOCK_DEV *bdev, APEX_INSTALL_DISK_INFO *out_info);
NTSTATUS InstallParseMbr(APEX_BLOCK_DEV *bdev, APEX_MBR_LAYOUT *out_layout);
NTSTATUS InstallRun(APEX_BLOCK_DEV *bdev, const APEX_INSTALL_SPEC *spec, APEX_INSTALL_RESULT *out_res);
NTSTATUS InstallVerifyBootTarget(APEX_BLOCK_DEV *bdev, APEX_INSTALL_BOOT_CHECK *out_check);
NTSTATUS InstallFat32WriteFileAtCluster(APEX_BLOCK_DEV *part_dev, uint32_t start_cluster,
                                        const char *name83, const void *data, uint32_t size,
                                        uint32_t *out_end_cluster);

#ifndef APEX_HOST_BUILD
BOOLEAN  M41RunKernelSelfTest(void);
#endif

#endif /* APEX_INSTALL_H */
