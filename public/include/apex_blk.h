#ifndef APEX_BLK_H
#define APEX_BLK_H

#include "apex_types.h"
#include "apex_ext2.h"

/* ============================================================================
 * Apex OS Milestone 61: Unified Block Device, Volume & Partition Manager API
 * Original MIT C11 implementation shared by ATA PIO, ATAPI, USB MSC, AHCI,
 * NVMe, VirtIO-SCSI, GUI Installer, and Ring 3 DISKPART.EXE.
 * ============================================================================ */

#define APEX_BLK_MAX_DISKS          16U
#define APEX_BLK_MAX_VOLS           32U
#define APEX_BLK_MAX_PARTS_PER_DISK 16U

typedef enum _APEX_BLK_BUS_TYPE {
    APEX_BLK_BUS_UNKNOWN     = 0U,
    APEX_BLK_BUS_ATA_PIO     = 1U,
    APEX_BLK_BUS_ATAPI       = 2U,
    APEX_BLK_BUS_USB_MSC     = 3U,
    APEX_BLK_BUS_AHCI        = 4U,
    APEX_BLK_BUS_NVME        = 5U,
    APEX_BLK_BUS_VIRTIO_SCSI = 6U,
    APEX_BLK_BUS_RAMDISK     = 7U
} APEX_BLK_BUS_TYPE;

typedef enum _APEX_PART_SCHEME {
    APEX_SCHEME_RAW     = 0U,
    APEX_SCHEME_MBR     = 1U,
    APEX_SCHEME_GPT     = 2U,
    APEX_SCHEME_ISO9660 = 3U
} APEX_PART_SCHEME;

typedef enum _APEX_FS_TYPE {
    APEX_FS_UNKNOWN   = 0U,
    APEX_FS_FAT32     = 1U,
    APEX_FS_EXT2      = 2U,
    APEX_FS_ISO9660   = 3U,
    APEX_FS_EFI_SYS   = 4U,
    APEX_FS_BIOS_BOOT = 5U
} APEX_FS_TYPE;

typedef enum _APEX_PART_KIND {
    APEX_PART_KIND_FAT32     = 1U,
    APEX_PART_KIND_EXT2      = 2U,
    APEX_PART_KIND_ESP       = 3U,
    APEX_PART_KIND_BIOS_BOOT = 4U
} APEX_PART_KIND;

/* Shared Kernel <-> Ring 3 (DISKPART.EXE) ABI structures (fixed-width, packed-safe) */
typedef struct _APEX_BLK_DISK_INFO {
    uint32_t DiskId;
    uint32_t BusType;
    uint32_t SectorSize;
    uint32_t Scheme;
    uint32_t PartitionCount;
    uint32_t Flags;          /* bit0=ReadOnly, bit1=Removable, bit2=Present */
    uint64_t SectorCount;
    uint64_t TotalMiB;
    char     Name[16];       /* e.g. "ata0", "ata1", "atapi0", "usb0" */
    char     Model[40];
} APEX_BLK_DISK_INFO;

#define APEX_BLK_FLAG_READONLY   0x00000001U
#define APEX_BLK_FLAG_REMOVABLE  0x00000002U
#define APEX_BLK_FLAG_PRESENT    0x00000004U

typedef struct _APEX_PART_ENTRY_INFO {
    uint32_t DiskId;
    uint32_t PartIndex;      /* 1-based partition index */
    uint32_t Scheme;         /* APEX_PART_SCHEME */
    uint32_t MbrType;        /* MBR type byte (0 for GPT) */
    uint32_t Active;         /* 1 if MBR bootable or GPT Legacy BIOS Bootable */
    uint32_t FsType;         /* APEX_FS_TYPE */
    uint64_t StartLba;
    uint64_t SectorCount;
    uint64_t SizeMiB;
    uint8_t  TypeGuid[16];
    uint8_t  PartGuid[16];
    char     Name[36];
} APEX_PART_ENTRY_INFO;

typedef struct _APEX_VOL_INFO {
    uint32_t VolId;
    uint32_t DiskId;
    uint32_t PartIndex;      /* 0 for whole-disk raw/ISO9660 volume */
    uint32_t DriveLetter;    /* ASCII 'C'..'Z' or 0 if unassigned */
    uint32_t Scheme;         /* APEX_PART_SCHEME */
    uint32_t FsType;         /* APEX_FS_TYPE */
    uint32_t ReadOnly;
    uint32_t Reserved;
    uint64_t StartLba;
    uint64_t SectorCount;
    uint64_t SizeMiB;
    char     Label[32];
} APEX_VOL_INFO;

typedef struct _APEX_BLK_SLICE_CTX {
    APEX_BLOCK_DEV *Parent;
    uint64_t        StartLba;
    uint64_t        SectorCount;
} APEX_BLK_SLICE_CTX;

/* Unified Block & Volume Registry API (drivers/storage/blk_core.c) */
void            ApexBlkInitialize(void);
NTSTATUS        ApexBlkRegisterDisk(const char *name,
                                    const char *model,
                                    APEX_BLK_BUS_TYPE bus,
                                    BOOLEAN removable,
                                    APEX_BLOCK_DEV *bdev,
                                    uint32_t *out_disk_id);
uint32_t        ApexBlkGetDiskCount(void);
NTSTATUS        ApexBlkGetDiskInfo(uint32_t disk_id, APEX_BLK_DISK_INFO *out_info);
APEX_BLOCK_DEV *ApexBlkGetBlockDev(uint32_t disk_id);
NTSTATUS        ApexBlkReadSectors(uint32_t disk_id, uint64_t lba, uint32_t count, void *buf);
NTSTATUS        ApexBlkWriteSectors(uint32_t disk_id, uint64_t lba, uint32_t count, const void *buf);
NTSTATUS        ApexBlkFlush(uint32_t disk_id);
void            ApexBlkInitSlice(APEX_BLOCK_DEV *out_slice,
                                 APEX_BLK_SLICE_CTX *ctx,
                                 APEX_BLOCK_DEV *parent,
                                 uint64_t start_lba,
                                 uint64_t sector_count,
                                 BOOLEAN read_only);
const char     *ApexBlkBusName(uint32_t bus_type);
const char     *ApexPartSchemeName(uint32_t scheme);
const char     *ApexFsTypeName(uint32_t fs_type);

/* Volume Enumeration API */
NTSTATUS        ApexVolRescanAll(void);
uint32_t        ApexVolGetCount(void);
NTSTATUS        ApexVolGetInfo(uint32_t vol_id, APEX_VOL_INFO *out_info);
NTSTATUS        ApexVolFindByLetter(char letter, APEX_VOL_INFO *out_info);

/* Partitioning & Formatting API (drivers/storage/part_mgr.c) */
uint32_t        ApexCrc32(const void *data, size_t len);
NTSTATUS        ApexPartInspectDisk(uint32_t disk_id,
                                    APEX_PART_ENTRY_INFO *out_parts,
                                    uint32_t max_parts,
                                    uint32_t *out_count,
                                    uint32_t *out_scheme);
NTSTATUS        ApexPartClean(uint32_t disk_id);
NTSTATUS        ApexPartConvertMbr(uint32_t disk_id);
NTSTATUS        ApexPartConvertGpt(uint32_t disk_id);
NTSTATUS        ApexPartCreate(uint32_t disk_id,
                               uint32_t part_kind,
                               uint64_t size_mib,
                               uint32_t *out_part_index);
NTSTATUS        ApexPartDelete(uint32_t disk_id, uint32_t part_index);
NTSTATUS        ApexPartSetActive(uint32_t disk_id, uint32_t part_index);
NTSTATUS        ApexPartFormat(uint32_t disk_id,
                               uint32_t part_index,
                               uint32_t fs_type,
                               const char *label);

/* SSDT Table 2 Storage Syscall Dispatcher (base/ntos/ke/amd64/ssdt2_blk64.c) */
NTSTATUS        ApexDispatchBlkSyscall64(uint64_t ordinal,
                                         uint64_t a0,
                                         uint64_t a1,
                                         uint64_t a2,
                                         uint64_t a3);

/* Kernel user-memory copy helpers exported by arch64.c for ssdt2 modules */
BOOLEAN         ApexCopyFromUser64(uint64_t user_va, void *kdst, size_t len);
BOOLEAN         ApexCopyToUser64(uint64_t user_va, const void *ksrc, size_t len);
BOOLEAN         ApexCopyUserCStr64(uint64_t user_va, char *kdst, size_t cap);

/* Serial shell storage/boot command handler (base/ntos/init/shell64_storage.c) */
BOOLEAN         ApexShellHandleStorageCmd(const char *line);

#endif /* APEX_BLK_H */
