#ifndef APEX_EXFAT_H
#define APEX_EXFAT_H

#include "apex_types.h"
#include "apex_ext2.h" /* Reuse M34 64-bit APEX_BLOCK_DEV without forking */

/* ============================================================================
 * Apex OS Milestone 40 (0.4.11): exFAT Volume Support (M40-T01..T12)
 * Original MIT C11 implementation written from the published Microsoft exFAT
 * specification (https://learn.microsoft.com/en-us/windows/win32/fileio/exfat-specification).
 * Linux fs/exfat/ (GPL-2.0) was NOT read and NOT imported.
 *
 * M40.0 Patent & Licensing Gate:
 *   Marked RESOLVED by project owner (JW) on 2026-12-12 (superseding the prior
 *   0U hold). exFAT support is classified as Experimental until further notice
 *   and must not be presented as stable. While 1U, default ExfatMount(..., FALSE)
 *   permits read-write mounts on clean volumes; explicit EXFAT_MOUNT_READ_ONLY
 *   (read_only = TRUE) and VolumeDirty / VolumeMediaFail RW refusals remain
 *   enforced.
 * ============================================================================ */

#define EXFAT_LICENSE_GATE_RESOLVED    1U
#define APEX_EXFAT_STATUS_LABEL        "Experimental"

#define EXFAT_MOUNT_READ_ONLY          0x00000001U
#define EXFAT_MOUNT_RW_QUAL_TEST       0x00000002U /* For M40-T05..T10 CI qualification only */

#define EXFAT_VOLUME_FLAG_ACTIVE_FAT   0x0001U
#define EXFAT_VOLUME_FLAG_DIRTY        0x0002U
#define EXFAT_VOLUME_FLAG_MEDIA_FAIL   0x0004U
#define EXFAT_VOLUME_FLAG_CLEAR_TO_0   0x0008U

#define EXFAT_ATTR_READ_ONLY           0x0001U
#define EXFAT_ATTR_HIDDEN              0x0002U
#define EXFAT_ATTR_SYSTEM              0x0004U
#define EXFAT_ATTR_DIRECTORY           0x0010U
#define EXFAT_ATTR_ARCHIVE             0x0020U

#define EXFAT_FLAG_ALLOC_POSSIBLE      0x01U
#define EXFAT_FLAG_NO_FAT_CHAIN        0x02U

#define EXFAT_ENTRY_EOD                0x00U
#define EXFAT_ENTRY_BITMAP             0x81U
#define EXFAT_ENTRY_UPCASE             0x82U
#define EXFAT_ENTRY_LABEL              0x83U
#define EXFAT_ENTRY_FILE               0x85U
#define EXFAT_ENTRY_STREAM             0xC0U
#define EXFAT_ENTRY_NAME               0xC1U

#define EXFAT_FAT_FREE                 0x00000000U
#define EXFAT_FAT_BAD                  0xFFFFFFF7U
#define EXFAT_FAT_EOC                  0xFFFFFFFFU

#define EXFAT_MAX_NAME_CHARS           255U
#define EXFAT_MAX_UPCASE_CHARS         128U /* Compact default table; full 65536 supported on-disk */

#ifndef STATUS_MEDIA_WRITE_PROTECTED
#define STATUS_MEDIA_WRITE_PROTECTED   ((NTSTATUS)0xC00000A2U)
#endif
#ifndef STATUS_DISK_FULL
#define STATUS_DISK_FULL               ((NTSTATUS)0xC000007FU)
#endif
#ifndef STATUS_DATA_ERROR
#define STATUS_DATA_ERROR              ((NTSTATUS)0xC000003EU)
#endif
#ifndef STATUS_NOT_SUPPORTED
#define STATUS_NOT_SUPPORTED           ((NTSTATUS)0xC00000BBU)
#endif
#ifndef STATUS_OBJECT_NAME_NOT_FOUND
#define STATUS_OBJECT_NAME_NOT_FOUND   ((NTSTATUS)0xC0000034U)
#endif
#ifndef STATUS_OBJECT_NAME_COLLISION
#define STATUS_OBJECT_NAME_COLLISION   ((NTSTATUS)0xC0000035U)
#endif
#ifndef STATUS_DIRECTORY_NOT_EMPTY
#define STATUS_DIRECTORY_NOT_EMPTY     ((NTSTATUS)0xC0000101U)
#endif
#ifndef STATUS_OBJECT_NAME_INVALID
#define STATUS_OBJECT_NAME_INVALID     ((NTSTATUS)0xC0000033U)
#endif
#ifndef STATUS_FILE_IS_A_DIRECTORY
#define STATUS_FILE_IS_A_DIRECTORY     ((NTSTATUS)0xC00000BAU)
#endif
#ifndef STATUS_NOT_A_DIRECTORY
#define STATUS_NOT_A_DIRECTORY         ((NTSTATUS)0xC0000103U)
#endif

typedef struct __attribute__((packed)) _EXFAT_BOOT_SECTOR {
    uint8_t  JumpBoot[3];
    char     FileSystemName[8]; /* "EXFAT   " */
    uint8_t  MustBeZero[53];
    uint64_t PartitionOffset;
    uint64_t VolumeLength;
    uint32_t FatOffset;
    uint32_t FatLength;
    uint32_t ClusterHeapOffset;
    uint32_t ClusterCount;
    uint32_t FirstClusterOfRootDirectory;
    uint32_t VolumeSerialNumber;
    uint16_t FileSystemRevision;
    uint16_t VolumeFlags;
    uint8_t  BytesPerSectorShift;
    uint8_t  SectorsPerClusterShift;
    uint8_t  NumberOfFats;
    uint8_t  DriveSelect;
    uint8_t  PercentInUse;
    uint8_t  Reserved[7];
    uint8_t  BootCode[390];
    uint16_t BootSignature; /* 0xAA55 */
} EXFAT_BOOT_SECTOR;

typedef struct _EXFAT_VOLUME {
    APEX_BLOCK_DEV *BlockDev;
    uint32_t        BytesPerSector;
    uint32_t        SectorsPerCluster;
    uint32_t        BytesPerCluster;
    uint64_t        VolumeLength;
    uint32_t        FatOffset;
    uint32_t        FatLength;
    uint32_t        ClusterHeapOffset;
    uint32_t        ClusterCount;
    uint32_t        RootCluster;
    uint16_t        VolumeFlags;

    uint32_t        BitmapFirstCluster;
    uint64_t        BitmapDataLength;
    uint32_t        UpcaseFirstCluster;
    uint64_t        UpcaseDataLength;
    uint32_t        UpcaseChecksum;
    uint16_t       *UpcaseTable;      /* 65536-entry UTF-16LE upcase map (pool-allocated) */

    BOOLEAN         Mounted;
    BOOLEAN         ReadOnly;
    BOOLEAN         DirtySet;
} EXFAT_VOLUME;

typedef struct _EXFAT_STAT {
    uint16_t Attributes;
    uint8_t  SecondaryFlags; /* bit 1 = EXFAT_FLAG_NO_FAT_CHAIN */
    uint32_t FirstCluster;
    uint64_t ValidDataLength;
    uint64_t DataLength;
} EXFAT_STAT;

typedef struct _EXFAT_DIRENT {
    uint16_t Attributes;
    uint64_t DataLength;
    char     Name[EXFAT_MAX_NAME_CHARS + 1U];
} EXFAT_DIRENT;

/* --- Public API --- */
uint32_t ExfatBootChecksum(const uint8_t *sectors_0_to_10, uint32_t bytes_per_sector);
uint32_t ExfatTableChecksum(const uint8_t *data, uint32_t len);
uint16_t ExfatEntrySetChecksum(const uint8_t *entries, uint32_t entry_count);
uint16_t ExfatNameHash(const EXFAT_VOLUME *vol, const uint16_t *name_u16, uint32_t name_len);

NTSTATUS ExfatFormat(APEX_BLOCK_DEV *bdev, uint32_t cluster_size, const char *volume_label);
NTSTATUS ExfatMount(EXFAT_VOLUME *vol, APEX_BLOCK_DEV *bdev, BOOLEAN read_only);
NTSTATUS ExfatMountEx(EXFAT_VOLUME *vol, APEX_BLOCK_DEV *bdev, uint32_t mount_flags);
NTSTATUS ExfatSync(EXFAT_VOLUME *vol);
NTSTATUS ExfatUnmount(EXFAT_VOLUME *vol);

NTSTATUS ExfatStatPath(EXFAT_VOLUME *vol, const char *path, EXFAT_STAT *out_stat);
NTSTATUS ExfatCreateFile(EXFAT_VOLUME *vol, const char *path);
NTSTATUS ExfatMkdir(EXFAT_VOLUME *vol, const char *path);
NTSTATUS ExfatUnlink(EXFAT_VOLUME *vol, const char *path);
NTSTATUS ExfatRmdir(EXFAT_VOLUME *vol, const char *path);
NTSTATUS ExfatRename(EXFAT_VOLUME *vol, const char *old_path, const char *new_path);

NTSTATUS ExfatRead(EXFAT_VOLUME *vol, const char *path, uint64_t offset,
                   void *buf, uint32_t len, uint32_t *out_read);
NTSTATUS ExfatWrite(EXFAT_VOLUME *vol, const char *path, uint64_t offset,
                    const void *buf, uint32_t len, uint32_t *out_written);
NTSTATUS ExfatTruncate(EXFAT_VOLUME *vol, const char *path, uint64_t new_size);
NTSTATUS ExfatReadDir(EXFAT_VOLUME *vol, const char *dir_path,
                      EXFAT_DIRENT *out_entries, uint32_t max_entries, uint32_t *out_count);

#ifndef APEX_HOST_BUILD
BOOLEAN  M40RunKernelSelfTest(void);
#endif

#endif /* APEX_EXFAT_H */
