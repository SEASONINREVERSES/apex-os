#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_io.h"

#define FAT_POOL_TAG 0x33544146U /* 'FAT3' */

typedef struct __attribute__((packed)) _FAT32_BPB {
    uint8_t  JmpBoot[3];
    uint8_t  OemName[8];
    uint16_t BytesPerSector;
    uint8_t  SectorsPerCluster;
    uint16_t ReservedSectors;
    uint8_t  NumFats;
    uint16_t RootEntryCount;
    uint16_t TotalSectors16;
    uint8_t  Media;
    uint16_t FatSize16;
    uint16_t SectorsPerTrack;
    uint16_t NumHeads;
    uint32_t HiddenSectors;
    uint32_t TotalSectors32;
    uint32_t FatSize32;
    uint16_t ExtFlags;
    uint16_t FsVersion;
    uint32_t RootCluster;
    uint16_t FsInfo;
    uint16_t BackupBootSector;
    uint8_t  Reserved[12];
    uint8_t  DriveNumber;
    uint8_t  Reserved1;
    uint8_t  BootSig;
    uint32_t VolumeId;
    uint8_t  VolumeLabel[11];
    uint8_t  FsType[8];
} FAT32_BPB;

typedef struct __attribute__((packed)) _FAT32_DIR_ENTRY {
    uint8_t  Name[11];
    uint8_t  Attr;
    uint8_t  NtRes;
    uint8_t  CrtTimeTenth;
    uint16_t CrtTime;
    uint16_t CrtDate;
    uint16_t LstAccDate;
    uint16_t FirstClusterHigh;
    uint16_t WrtTime;
    uint16_t WrtDate;
    uint16_t FirstClusterLow;
    uint32_t FileSize;
} FAT32_DIR_ENTRY;

#define FAT_ATTR_DIRECTORY 0x10U
#define FAT_ATTR_VOLUME_ID 0x08U
#define FAT_ATTR_LFN       0x0FU

typedef struct _FAT32_VOLUME {
    PDEVICE_OBJECT StorageDevice;
    ULONG          BytesPerSector;
    ULONG          SectorsPerCluster;
    ULONG          ClusterBytes;
    ULONG          FatStartLba;
    ULONG          DataStartLba;
    ULONG          RootCluster;
    BOOLEAN        Mounted;
} FAT32_VOLUME;

static FAT32_VOLUME g_Vol;
static VPB          g_Fat32Vpb;

static char to_upper(char c) {
    if (c >= 'a' && c <= 'z') return (char)(c - 'a' + 'A');
    return c;
}

static void format_83_name(PCSTR seg, size_t len, uint8_t out[11]) {
    for (int i = 0; i < 11; ++i) out[i] = ' ';
    size_t i = 0, dst = 0;
    while (i < len && seg[i] != '.' && dst < 8) {
        out[dst++] = (uint8_t)to_upper(seg[i++]);
    }
    while (i < len && seg[i] != '.') i++;
    if (i < len && seg[i] == '.') {
        i++;
        dst = 8;
        while (i < len && dst < 11) {
            out[dst++] = (uint8_t)to_upper(seg[i++]);
        }
    }
}

static BOOLEAN name83_eq(const uint8_t a[11], const uint8_t b[11]) {
    for (int i = 0; i < 11; ++i) {
        if (a[i] != b[i]) return FALSE;
    }
    return TRUE;
}

static ULONG cluster_to_lba(ULONG cluster) {
    return g_Vol.DataStartLba + (cluster - 2U) * g_Vol.SectorsPerCluster;
}

static NTSTATUS read_cluster(ULONG cluster, uint8_t *buf) {
    ULONGLONG offset = (ULONGLONG)cluster_to_lba(cluster) * g_Vol.BytesPerSector;
    ULONG read_bytes = 0;
    return IoSynchronousRead(g_Vol.StorageDevice, offset, buf, g_Vol.ClusterBytes, &read_bytes);
}

static ULONG fat32_next_cluster(ULONG cluster) {
    ULONG fat_offset = cluster * 4U;
    ULONG fat_sector = g_Vol.FatStartLba + (fat_offset / g_Vol.BytesPerSector);
    ULONG entry_off  = fat_offset % g_Vol.BytesPerSector;

    uint8_t sector_buf[512];
    ULONG bytes_read = 0;
    if (!NT_SUCCESS(IoSynchronousRead(g_Vol.StorageDevice,
                                      (ULONGLONG)fat_sector * g_Vol.BytesPerSector,
                                      sector_buf, 512, &bytes_read))) {
        return 0x0FFFFFFFU;
    }
    ULONG next = *(const uint32_t *)(sector_buf + entry_off) & 0x0FFFFFFFU;
    return next;
}

static NTSTATUS find_entry_in_dir(ULONG dir_cluster, const uint8_t target83[11], FAT32_DIR_ENTRY *out_ent) {
    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;

    ULONG cur = dir_cluster;
    while (cur >= 2U && cur < 0x0FFFFFF8U) {
        if (!NT_SUCCESS(read_cluster(cur, cbuf))) {
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return STATUS_UNSUCCESSFUL;
        }
        ULONG count = g_Vol.ClusterBytes / sizeof(FAT32_DIR_ENTRY);
        const FAT32_DIR_ENTRY *ents = (const FAT32_DIR_ENTRY *)cbuf;
        for (ULONG i = 0; i < count; ++i) {
            if (ents[i].Name[0] == 0x00U) {
                ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
                return STATUS_UNSUCCESSFUL;
            }
            if (ents[i].Name[0] == 0xE5U || ents[i].Attr == FAT_ATTR_LFN ||
                (ents[i].Attr & FAT_ATTR_VOLUME_ID)) {
                continue;
            }
            if (name83_eq(ents[i].Name, target83)) {
                *out_ent = ents[i];
                ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
                return STATUS_SUCCESS;
            }
        }
        cur = fat32_next_cluster(cur);
    }

    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
    return STATUS_UNSUCCESSFUL;
}

static NTSTATUS resolve_path(PCSTR path, FAT32_DIR_ENTRY *out_ent, BOOLEAN *is_root) {
    *is_root = FALSE;
    if (!g_Vol.Mounted || !path) return STATUS_INVALID_PARAMETER;
    if (path[0] == '\\' || path[0] == '/') path++;
    if (*path == '\0') {
        *is_root = TRUE;
        return STATUS_SUCCESS;
    }

    ULONG cur_cluster = g_Vol.RootCluster;
    FAT32_DIR_ENTRY ent;

    while (*path) {
        PCSTR seg = path;
        while (*path && *path != '\\' && *path != '/') path++;
        size_t len = (size_t)(path - seg);
        if (*path == '\\' || *path == '/') path++;
        if (len == 0) continue;

        uint8_t name83[11];
        format_83_name(seg, len, name83);
        NTSTATUS st = find_entry_in_dir(cur_cluster, name83, &ent);
        if (!NT_SUCCESS(st)) {
            return st;
        }
        cur_cluster = ((ULONG)ent.FirstClusterHigh << 16) | (ULONG)ent.FirstClusterLow;
    }

    *out_ent = ent;
    return STATUS_SUCCESS;
}

NTSTATUS Fat32DriverEntry(void) {
    PDEVICE_OBJECT part = IoGetDeviceByName("\\Device\\Harddisk0\\Partition1");
    if (!part) {
        HalDisplayString("[FAT32] \\Device\\Harddisk0\\Partition1 not found; skipping mount.\n");
        return STATUS_UNSUCCESSFUL;
    }

    uint8_t boot_sec[512];
    ULONG bytes_read = 0;
    NTSTATUS st = IoSynchronousRead(part, 0, boot_sec, 512, &bytes_read);
    if (!NT_SUCCESS(st) || boot_sec[510] != 0x55U || boot_sec[511] != 0xAAU) {
        HalDisplayString("[FAT32] Invalid BPB signature on Partition1.\n");
        return STATUS_UNSUCCESSFUL;
    }

    const FAT32_BPB *bpb = (const FAT32_BPB *)boot_sec;
    if (bpb->BytesPerSector != 512U || bpb->FatSize32 == 0 || bpb->SectorsPerCluster == 0) {
        HalDisplayString("[FAT32] Partition1 is not a valid FAT32 volume.\n");
        return STATUS_UNSUCCESSFUL;
    }

    g_Vol.StorageDevice     = part;
    g_Vol.BytesPerSector    = bpb->BytesPerSector;
    g_Vol.SectorsPerCluster = bpb->SectorsPerCluster;
    g_Vol.ClusterBytes      = bpb->BytesPerSector * bpb->SectorsPerCluster;
    g_Vol.FatStartLba       = bpb->ReservedSectors;
    g_Vol.DataStartLba      = bpb->ReservedSectors + ((ULONG)bpb->NumFats * bpb->FatSize32);
    g_Vol.RootCluster       = bpb->RootCluster;
    g_Vol.Mounted           = TRUE;

    PDRIVER_OBJECT drv = IoCreateDriver("fastfat.sys");
    if (!drv) return STATUS_NO_MEMORY;

    PDEVICE_OBJECT fs_dev = NULL;
    st = IoCreateDevice(drv, 0, "\\Device\\Fat32Volume0", DO_BUFFERED_IO, &fs_dev);
    if (!NT_SUCCESS(st)) return st;

    /* Bind VPB linking storage partition to mounted FAT32 filesystem (Contract Section 14.5) */
    g_Fat32Vpb.Flags        = 1;
    g_Fat32Vpb.DeviceObject = fs_dev;
    g_Fat32Vpb.RealDevice   = part;
    for (int i = 0; i < 11; ++i) g_Fat32Vpb.VolumeLabel[i] = (char)bpb->VolumeLabel[i];
    g_Fat32Vpb.VolumeLabel[11] = '\0';
    part->Vpb = &g_Fat32Vpb;

    return STATUS_SUCCESS;
}

BOOLEAN Fat32IsMounted(void) {
    return g_Vol.Mounted;
}

NTSTATUS Fat32ListDirectory(PCSTR path) {
    FAT32_DIR_ENTRY dir_ent;
    BOOLEAN is_root = FALSE;
    NTSTATUS st = resolve_path(path ? path : "\\", &dir_ent, &is_root);
    if (!NT_SUCCESS(st)) {
        HalDisplayString("  Directory not found.\n");
        return st;
    }

    ULONG cluster = is_root ? g_Vol.RootCluster
                            : (((ULONG)dir_ent.FirstClusterHigh << 16) | (ULONG)dir_ent.FirstClusterLow);

    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;

    HalDisplayString("FAT32 Directory Listing [");
    HalDisplayString(path ? path : "\\");
    HalDisplayString("]:\n");

    while (cluster >= 2U && cluster < 0x0FFFFFF8U) {
        if (!NT_SUCCESS(read_cluster(cluster, cbuf))) break;
        ULONG count = g_Vol.ClusterBytes / sizeof(FAT32_DIR_ENTRY);
        const FAT32_DIR_ENTRY *ents = (const FAT32_DIR_ENTRY *)cbuf;
        for (ULONG i = 0; i < count; ++i) {
            if (ents[i].Name[0] == 0x00U) goto done;
            if (ents[i].Name[0] == 0xE5U || ents[i].Attr == FAT_ATTR_LFN ||
                (ents[i].Attr & FAT_ATTR_VOLUME_ID)) {
                continue;
            }
            HalDisplayString("  ");
            for (int j = 0; j < 8; ++j) {
                if (ents[i].Name[j] != ' ') HalPutChar((char)ents[i].Name[j]);
            }
            if (ents[i].Name[8] != ' ') {
                HalPutChar('.');
                for (int j = 8; j < 11; ++j) {
                    if (ents[i].Name[j] != ' ') HalPutChar((char)ents[i].Name[j]);
                }
            }
            if (ents[i].Attr & FAT_ATTR_DIRECTORY) {
                HalDisplayString("  <DIR>\n");
            } else {
                HalDisplayString("  ");
                HalPrintDec(ents[i].FileSize);
                HalDisplayString(" bytes\n");
            }
        }
        cluster = fat32_next_cluster(cluster);
    }

done:
    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
    return STATUS_SUCCESS;
}

NTSTATUS Fat32ReadWholeFile(PCSTR path, uint8_t **out_buffer, SIZE_T *out_size) {
    if (!out_buffer || !out_size) return STATUS_INVALID_PARAMETER;
    FAT32_DIR_ENTRY ent;
    BOOLEAN is_root = FALSE;
    NTSTATUS st = resolve_path(path, &ent, &is_root);
    if (!NT_SUCCESS(st) || is_root || (ent.Attr & FAT_ATTR_DIRECTORY)) {
        return STATUS_UNSUCCESSFUL;
    }

    SIZE_T size = ent.FileSize;
    uint8_t *buf = (uint8_t *)ExAllocatePoolWithTag(size > 0 ? size : 1U, FAT_POOL_TAG);
    if (!buf) return STATUS_NO_MEMORY;

    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) {
        ExFreePoolWithTag(buf, FAT_POOL_TAG);
        return STATUS_NO_MEMORY;
    }

    ULONG cluster = ((ULONG)ent.FirstClusterHigh << 16) | (ULONG)ent.FirstClusterLow;
    SIZE_T copied = 0;

    while (copied < size && cluster >= 2U && cluster < 0x0FFFFFF8U) {
        st = read_cluster(cluster, cbuf);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            ExFreePoolWithTag(buf, FAT_POOL_TAG);
            return st;
        }
        SIZE_T chunk = (size - copied >= g_Vol.ClusterBytes) ? g_Vol.ClusterBytes : (size - copied);
        for (SIZE_T i = 0; i < chunk; ++i) {
            buf[copied + i] = cbuf[i];
        }
        copied += chunk;
        cluster = fat32_next_cluster(cluster);
    }

    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
    *out_buffer = buf;
    *out_size   = copied;
    return STATUS_SUCCESS;
}
