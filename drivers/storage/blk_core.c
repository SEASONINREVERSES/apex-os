#include "apex_types.h"
#include "apex_hal.h"
#include "apex_blk.h"

/* ============================================================================
 * Apex OS Milestone 61: Unified Block Device & Volume Registry (apex_blk/vol)
 * ============================================================================ */

typedef struct _APEX_BLK_SLOT {
    BOOLEAN          InUse;
    APEX_BLK_BUS_TYPE BusType;
    BOOLEAN          Removable;
    APEX_BLOCK_DEV  *BlockDev;
    char             Name[16];
    char             Model[40];
    uint32_t         CachedScheme;
    uint32_t         CachedPartCount;
} APEX_BLK_SLOT;

static APEX_BLK_SLOT g_BlkDisks[APEX_BLK_MAX_DISKS];
static uint32_t      g_BlkDiskCount = 0U;
static APEX_VOL_INFO g_Vols[APEX_BLK_MAX_VOLS];
static uint32_t      g_VolCount = 0U;
static BOOLEAN       g_BlkInitialized = FALSE;

static void blk_copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0U) return;
    size_t i = 0U;
    if (src) {
        while (src[i] != '\0' && i + 1U < cap) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static BOOLEAN blk_str_eq(const char *a, const char *b) {
    if (!a || !b) return FALSE;
    while (*a && *b) {
        if (*a != *b) return FALSE;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0') ? TRUE : FALSE;
}

void ApexBlkInitialize(void) {
    if (g_BlkInitialized) return;
    for (uint32_t i = 0U; i < APEX_BLK_MAX_DISKS; ++i) {
        g_BlkDisks[i].InUse = FALSE;
        g_BlkDisks[i].BlockDev = NULL;
        g_BlkDisks[i].Name[0] = '\0';
        g_BlkDisks[i].Model[0] = '\0';
        g_BlkDisks[i].CachedScheme = APEX_SCHEME_RAW;
        g_BlkDisks[i].CachedPartCount = 0U;
    }
    g_BlkDiskCount = 0U;
    g_VolCount = 0U;
    g_BlkInitialized = TRUE;
}

const char *ApexBlkBusName(uint32_t bus_type) {
    switch (bus_type) {
        case APEX_BLK_BUS_ATA_PIO:     return "ATA-PIO";
        case APEX_BLK_BUS_ATAPI:       return "ATAPI";
        case APEX_BLK_BUS_USB_MSC:     return "USB-MSC";
        case APEX_BLK_BUS_AHCI:        return "AHCI";
        case APEX_BLK_BUS_NVME:        return "NVMe";
        case APEX_BLK_BUS_VIRTIO_SCSI: return "VirtIO-SCSI";
        case APEX_BLK_BUS_RAMDISK:     return "RAMDisk";
        default:                       return "Unknown";
    }
}

const char *ApexPartSchemeName(uint32_t scheme) {
    switch (scheme) {
        case APEX_SCHEME_MBR:     return "MBR";
        case APEX_SCHEME_GPT:     return "GPT";
        case APEX_SCHEME_ISO9660: return "ISO9660";
        default:                  return "RAW";
    }
}

const char *ApexFsTypeName(uint32_t fs_type) {
    switch (fs_type) {
        case APEX_FS_FAT32:     return "FAT32";
        case APEX_FS_EXT2:      return "EXT2";
        case APEX_FS_ISO9660:   return "ISO9660";
        case APEX_FS_EFI_SYS:   return "FAT32-ESP";
        case APEX_FS_BIOS_BOOT: return "BIOS-BOOT";
        default:                return "RAW";
    }
}

NTSTATUS ApexBlkRegisterDisk(const char *name,
                             const char *model,
                             APEX_BLK_BUS_TYPE bus,
                             BOOLEAN removable,
                             APEX_BLOCK_DEV *bdev,
                             uint32_t *out_disk_id) {
    if (!g_BlkInitialized) ApexBlkInitialize();
    if (!name || !bdev || !bdev->ReadSectors || bdev->SectorSize == 0U) {
        return STATUS_INVALID_PARAMETER;
    }

    /* Idempotent update if same device name already registered */
    for (uint32_t i = 0U; i < g_BlkDiskCount; ++i) {
        if (g_BlkDisks[i].InUse && blk_str_eq(g_BlkDisks[i].Name, name)) {
            g_BlkDisks[i].BusType = bus;
            g_BlkDisks[i].Removable = removable;
            g_BlkDisks[i].BlockDev = bdev;
            blk_copy_str(g_BlkDisks[i].Model, sizeof(g_BlkDisks[i].Model), model ? model : name);
            if (out_disk_id) *out_disk_id = i;
            return STATUS_SUCCESS;
        }
    }

    if (g_BlkDiskCount >= APEX_BLK_MAX_DISKS) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    uint32_t id = g_BlkDiskCount++;
    g_BlkDisks[id].InUse = TRUE;
    g_BlkDisks[id].BusType = bus;
    g_BlkDisks[id].Removable = removable;
    g_BlkDisks[id].BlockDev = bdev;
    blk_copy_str(g_BlkDisks[id].Name, sizeof(g_BlkDisks[id].Name), name);
    blk_copy_str(g_BlkDisks[id].Model, sizeof(g_BlkDisks[id].Model), model ? model : name);
    g_BlkDisks[id].CachedScheme = (bus == APEX_BLK_BUS_ATAPI) ? APEX_SCHEME_ISO9660 : APEX_SCHEME_RAW;
    g_BlkDisks[id].CachedPartCount = 0U;

    if (out_disk_id) *out_disk_id = id;
    return STATUS_SUCCESS;
}

uint32_t ApexBlkGetDiskCount(void) {
    if (!g_BlkInitialized) return 0U;
    return g_BlkDiskCount;
}

APEX_BLOCK_DEV *ApexBlkGetBlockDev(uint32_t disk_id) {
    if (!g_BlkInitialized || disk_id >= g_BlkDiskCount || !g_BlkDisks[disk_id].InUse) {
        return NULL;
    }
    return g_BlkDisks[disk_id].BlockDev;
}

NTSTATUS ApexBlkGetDiskInfo(uint32_t disk_id, APEX_BLK_DISK_INFO *out_info) {
    if (!g_BlkInitialized || !out_info || disk_id >= g_BlkDiskCount || !g_BlkDisks[disk_id].InUse) {
        return STATUS_INVALID_PARAMETER;
    }
    APEX_BLK_SLOT *s = &g_BlkDisks[disk_id];
    APEX_BLOCK_DEV *bd = s->BlockDev;
    uint32_t scheme = s->CachedScheme;
    uint32_t pcnt = s->CachedPartCount;

    if (s->BusType != APEX_BLK_BUS_ATAPI) {
        APEX_PART_ENTRY_INFO tmp[APEX_BLK_MAX_PARTS_PER_DISK];
        uint32_t c = 0U, sc = APEX_SCHEME_RAW;
        if (NT_SUCCESS(ApexPartInspectDisk(disk_id, tmp, APEX_BLK_MAX_PARTS_PER_DISK, &c, &sc))) {
            scheme = sc;
            pcnt = c;
            s->CachedScheme = sc;
            s->CachedPartCount = c;
        }
    }

    out_info->DiskId = disk_id;
    out_info->BusType = (uint32_t)s->BusType;
    out_info->SectorSize = bd->SectorSize;
    out_info->Scheme = scheme;
    out_info->PartitionCount = pcnt;
    out_info->Flags = APEX_BLK_FLAG_PRESENT;
    if (bd->ReadOnly) out_info->Flags |= APEX_BLK_FLAG_READONLY;
    if (s->Removable) out_info->Flags |= APEX_BLK_FLAG_REMOVABLE;
    out_info->SectorCount = bd->SectorCount;
    out_info->TotalMiB = (bd->SectorCount * (uint64_t)bd->SectorSize) / (1024ULL * 1024ULL);
    blk_copy_str(out_info->Name, sizeof(out_info->Name), s->Name);
    blk_copy_str(out_info->Model, sizeof(out_info->Model), s->Model);
    return STATUS_SUCCESS;
}

NTSTATUS ApexBlkReadSectors(uint32_t disk_id, uint64_t lba, uint32_t count, void *buf) {
    APEX_BLOCK_DEV *bd = ApexBlkGetBlockDev(disk_id);
    if (!bd || !bd->ReadSectors || !buf) return STATUS_INVALID_PARAMETER;
    if (count == 0U) return STATUS_SUCCESS;
    if (lba > bd->SectorCount || (uint64_t)count > bd->SectorCount - lba) {
        return STATUS_INVALID_PARAMETER;
    }
    return bd->ReadSectors(bd, lba, count, buf);
}

NTSTATUS ApexBlkWriteSectors(uint32_t disk_id, uint64_t lba, uint32_t count, const void *buf) {
    APEX_BLOCK_DEV *bd = ApexBlkGetBlockDev(disk_id);
    if (!bd || !bd->WriteSectors || !buf) return STATUS_INVALID_PARAMETER;
    if (bd->ReadOnly) return STATUS_ACCESS_DENIED;
    if (count == 0U) return STATUS_SUCCESS;
    if (lba > bd->SectorCount || (uint64_t)count > bd->SectorCount - lba) {
        return STATUS_INVALID_PARAMETER;
    }
    return bd->WriteSectors(bd, lba, count, buf);
}

NTSTATUS ApexBlkFlush(uint32_t disk_id) {
    APEX_BLOCK_DEV *bd = ApexBlkGetBlockDev(disk_id);
    if (!bd) return STATUS_INVALID_PARAMETER;
    if (bd->Flush) return bd->Flush(bd);
    return STATUS_SUCCESS;
}

static NTSTATUS blk_slice_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    if (!dev || !dev->Context || !buf) return STATUS_INVALID_PARAMETER;
    APEX_BLK_SLICE_CTX *ctx = (APEX_BLK_SLICE_CTX *)dev->Context;
    if (!ctx->Parent || !ctx->Parent->ReadSectors) return STATUS_INVALID_PARAMETER;
    if (count == 0U) return STATUS_SUCCESS;
    if (lba > ctx->SectorCount || (uint64_t)count > ctx->SectorCount - lba) {
        return STATUS_INVALID_PARAMETER;
    }
    dev->ReadOps++;
    return ctx->Parent->ReadSectors(ctx->Parent, ctx->StartLba + lba, count, buf);
}

static NTSTATUS blk_slice_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    if (!dev || !dev->Context || !buf) return STATUS_INVALID_PARAMETER;
    if (dev->ReadOnly) return STATUS_ACCESS_DENIED;
    APEX_BLK_SLICE_CTX *ctx = (APEX_BLK_SLICE_CTX *)dev->Context;
    if (!ctx->Parent || !ctx->Parent->WriteSectors) return STATUS_INVALID_PARAMETER;
    if (count == 0U) return STATUS_SUCCESS;
    if (lba > ctx->SectorCount || (uint64_t)count > ctx->SectorCount - lba) {
        return STATUS_INVALID_PARAMETER;
    }
    dev->WriteOps++;
    return ctx->Parent->WriteSectors(ctx->Parent, ctx->StartLba + lba, count, buf);
}

static NTSTATUS blk_slice_flush(APEX_BLOCK_DEV *dev) {
    if (!dev || !dev->Context) return STATUS_INVALID_PARAMETER;
    APEX_BLK_SLICE_CTX *ctx = (APEX_BLK_SLICE_CTX *)dev->Context;
    dev->FlushOps++;
    if (ctx->Parent && ctx->Parent->Flush) {
        return ctx->Parent->Flush(ctx->Parent);
    }
    return STATUS_SUCCESS;
}

void ApexBlkInitSlice(APEX_BLOCK_DEV *out_slice,
                      APEX_BLK_SLICE_CTX *ctx,
                      APEX_BLOCK_DEV *parent,
                      uint64_t start_lba,
                      uint64_t sector_count,
                      BOOLEAN read_only) {
    if (!out_slice || !ctx || !parent) return;
    ctx->Parent = parent;
    ctx->StartLba = start_lba;
    ctx->SectorCount = sector_count;
    out_slice->SectorCount = sector_count;
    out_slice->SectorSize = parent->SectorSize;
    out_slice->ReadOnly = (read_only || parent->ReadOnly) ? TRUE : FALSE;
    out_slice->Context = ctx;
    out_slice->ReadSectors = blk_slice_read;
    out_slice->WriteSectors = blk_slice_write;
    out_slice->Flush = blk_slice_flush;
    out_slice->ReadOps = 0ULL;
    out_slice->WriteOps = 0ULL;
    out_slice->FlushOps = 0ULL;
    out_slice->FaultEnabled = FALSE;
    out_slice->FailAfterWrites = 0U;
}

static uint32_t vol_alloc_letter(BOOLEAN used[26], uint32_t preferred_idx) {
    if (preferred_idx < 26U && !used[preferred_idx]) {
        used[preferred_idx] = TRUE;
        return (uint32_t)('A' + preferred_idx);
    }
    for (uint32_t i = 4U; i < 26U; ++i) { /* E..Z */
        if (!used[i]) {
            used[i] = TRUE;
            return (uint32_t)('A' + i);
        }
    }
    return 0U;
}

NTSTATUS ApexVolRescanAll(void) {
    if (!g_BlkInitialized) ApexBlkInitialize();
    g_VolCount = 0U;

    BOOLEAN letter_used[26];
    for (uint32_t i = 0U; i < 26U; ++i) letter_used[i] = FALSE;

    for (uint32_t d = 0U; d < g_BlkDiskCount; ++d) {
        if (!g_BlkDisks[d].InUse || !g_BlkDisks[d].BlockDev) continue;
        APEX_BLK_SLOT *slot = &g_BlkDisks[d];
        APEX_BLOCK_DEV *bd = slot->BlockDev;

        if (slot->BusType == APEX_BLK_BUS_ATAPI) {
            slot->CachedScheme = APEX_SCHEME_ISO9660;
            slot->CachedPartCount = 0U;
            if (g_VolCount < APEX_BLK_MAX_VOLS) {
                APEX_VOL_INFO *v = &g_Vols[g_VolCount];
                v->VolId = g_VolCount;
                v->DiskId = d;
                v->PartIndex = 0U;
                v->DriveLetter = vol_alloc_letter(letter_used, 3U); /* D: */
                v->Scheme = APEX_SCHEME_ISO9660;
                v->FsType = APEX_FS_ISO9660;
                v->ReadOnly = 1U;
                v->Reserved = 0U;
                v->StartLba = 0ULL;
                v->SectorCount = bd->SectorCount;
                v->SizeMiB = (bd->SectorCount * (uint64_t)bd->SectorSize) / (1024ULL * 1024ULL);
                blk_copy_str(v->Label, sizeof(v->Label), "APEX_CDROM");
                g_VolCount++;
            }
            continue;
        }

        APEX_PART_ENTRY_INFO parts[APEX_BLK_MAX_PARTS_PER_DISK];
        uint32_t pcnt = 0U, scheme = APEX_SCHEME_RAW;
        NTSTATUS st = ApexPartInspectDisk(d, parts, APEX_BLK_MAX_PARTS_PER_DISK, &pcnt, &scheme);
        if (!NT_SUCCESS(st)) {
            slot->CachedScheme = APEX_SCHEME_RAW;
            slot->CachedPartCount = 0U;
            continue;
        }
        slot->CachedScheme = scheme;
        slot->CachedPartCount = pcnt;

        for (uint32_t p = 0U; p < pcnt && g_VolCount < APEX_BLK_MAX_VOLS; ++p) {
            APEX_VOL_INFO *v = &g_Vols[g_VolCount];
            v->VolId = g_VolCount;
            v->DiskId = d;
            v->PartIndex = parts[p].PartIndex;
            if (d == 0U && p == 0U && !letter_used[2U]) {
                v->DriveLetter = vol_alloc_letter(letter_used, 2U); /* C: */
            } else {
                v->DriveLetter = vol_alloc_letter(letter_used, 26U);
            }
            v->Scheme = scheme;
            v->FsType = parts[p].FsType;
            v->ReadOnly = bd->ReadOnly ? 1U : 0U;
            v->Reserved = 0U;
            v->StartLba = parts[p].StartLba;
            v->SectorCount = parts[p].SectorCount;
            v->SizeMiB = parts[p].SizeMiB;
            blk_copy_str(v->Label, sizeof(v->Label),
                         parts[p].Name[0] != '\0' ? parts[p].Name : ApexFsTypeName(parts[p].FsType));
            g_VolCount++;
        }
    }
    return STATUS_SUCCESS;
}

uint32_t ApexVolGetCount(void) {
    return g_VolCount;
}

NTSTATUS ApexVolGetInfo(uint32_t vol_id, APEX_VOL_INFO *out_info) {
    if (!out_info || vol_id >= g_VolCount) return STATUS_INVALID_PARAMETER;
    *out_info = g_Vols[vol_id];
    return STATUS_SUCCESS;
}

NTSTATUS ApexVolFindByLetter(char letter, APEX_VOL_INFO *out_info) {
    if (!out_info) return STATUS_INVALID_PARAMETER;
    if (letter >= 'a' && letter <= 'z') letter = (char)(letter - 'a' + 'A');
    for (uint32_t i = 0U; i < g_VolCount; ++i) {
        if ((char)g_Vols[i].DriveLetter == letter) {
            *out_info = g_Vols[i];
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}
