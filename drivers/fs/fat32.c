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
    ULONG          NumFats;
    ULONG          FatSize32;
    ULONG          DataStartLba;
    ULONG          TotalSectors;
    ULONG          MaxCluster;
    ULONG          RootCluster;
    BOOLEAN        Mounted;
} FAT32_VOLUME;

static ULONG g_Fat32InjectWriteFailCountdown = 0U;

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
    g_Vol.NumFats           = bpb->NumFats;
    g_Vol.FatSize32         = bpb->FatSize32;
    g_Vol.DataStartLba      = bpb->ReservedSectors + ((ULONG)bpb->NumFats * bpb->FatSize32);
    g_Vol.TotalSectors      = bpb->TotalSectors32;
    {
        ULONG data_secs = (bpb->TotalSectors32 > g_Vol.DataStartLba)
                        ? (bpb->TotalSectors32 - g_Vol.DataStartLba) : 0U;
        ULONG total_clusters = data_secs / bpb->SectorsPerCluster;
        ULONG max_fat_entries = (bpb->FatSize32 * bpb->BytesPerSector) / 4U;
        ULONG max_c = total_clusters + 1U;
        if (max_fat_entries > 2U && max_c >= max_fat_entries) {
            max_c = max_fat_entries - 1U;
        }
        g_Vol.MaxCluster = max_c;
    }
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

/* =========================================================================
 * Milestone 18: Bounded Writable FAT32 Application Files
 * Scope: \APEX\<8.3> create, sequential write, overwrite/truncate, 0-byte,
 *        dual-FAT sync, and deterministic injected write-failure handling.
 * ========================================================================= */
#define FAT32_STATUS_OBJECT_NAME_COLLISION ((NTSTATUS)0xC0000035L)
#define FAT32_STATUS_OBJECT_PATH_NOT_FOUND ((NTSTATUS)0xC000003AL)
#define FAT32_STATUS_DATA_ERROR            ((NTSTATUS)0xC000003EL)
#define FAT32_STATUS_DISK_FULL             ((NTSTATUS)0xC000007FL)
#define FAT32_STATUS_NOT_SUPPORTED         ((NTSTATUS)0xC00000BBL)
#define FAT32_MAX_WRITE_FILE_BYTES         (256U * 1024U)
#define FAT32_MAX_CHAIN_CLUSTERS           ((FAT32_MAX_WRITE_FILE_BYTES / 4096U) + 4U)

void Fat32InjectWriteFailure(ULONG countdown) {
    g_Fat32InjectWriteFailCountdown = countdown;
}

static NTSTATUS fat32_write_sectors(ULONG lba, const void *buf, ULONG byte_len) {
    if (g_Fat32InjectWriteFailCountdown > 0U) {
        g_Fat32InjectWriteFailCountdown--;
        if (g_Fat32InjectWriteFailCountdown == 0U) {
            return FAT32_STATUS_DATA_ERROR;
        }
    }
    ULONG written = 0;
    return IoSynchronousWrite(g_Vol.StorageDevice,
                              (ULONGLONG)lba * g_Vol.BytesPerSector,
                              buf, byte_len, &written);
}

static NTSTATUS write_cluster(ULONG cluster, const uint8_t *buf) {
    return fat32_write_sectors(cluster_to_lba(cluster), buf, g_Vol.ClusterBytes);
}

static NTSTATUS fat32_set_entry(ULONG cluster, ULONG value) {
    if (cluster < 2U || cluster > g_Vol.MaxCluster) return STATUS_INVALID_PARAMETER;
    ULONG fat_offset = cluster * 4U;
    ULONG rel_sector = fat_offset / g_Vol.BytesPerSector;
    ULONG entry_off  = fat_offset % g_Vol.BytesPerSector;
    uint8_t sector_buf[512];
    ULONG bytes_read = 0;
    NTSTATUS st = IoSynchronousRead(g_Vol.StorageDevice,
                                    (ULONGLONG)(g_Vol.FatStartLba + rel_sector) * g_Vol.BytesPerSector,
                                    sector_buf, 512, &bytes_read);
    if (!NT_SUCCESS(st)) return st;
    uint32_t old_val = *(const uint32_t *)(sector_buf + entry_off);
    uint32_t new_val = (old_val & 0xF0000000U) | ((uint32_t)value & 0x0FFFFFFFU);
    *(uint32_t *)(sector_buf + entry_off) = new_val;
    for (ULONG f = 0; f < g_Vol.NumFats; ++f) {
        ULONG lba = g_Vol.FatStartLba + (f * g_Vol.FatSize32) + rel_sector;
        st = fat32_write_sectors(lba, sector_buf, 512);
        if (!NT_SUCCESS(st)) return st;
    }
    return STATUS_SUCCESS;
}

static void fat32_update_fsinfo(void) {
    ULONG free_cnt = 0U;
    ULONG next_free = 0xFFFFFFFFU;
    uint8_t sec[512];
    for (ULONG s = 0; s < g_Vol.FatSize32; ++s) {
        ULONG br = 0;
        if (!NT_SUCCESS(IoSynchronousRead(g_Vol.StorageDevice,
                                          (ULONGLONG)(g_Vol.FatStartLba + s) * g_Vol.BytesPerSector,
                                          sec, 512, &br))) {
            return;
        }
        const uint32_t *ents = (const uint32_t *)sec;
        for (ULONG e = 0; e < 128U; ++e) {
            ULONG c = s * 128U + e;
            if (c < 2U) continue;
            if (c > g_Vol.MaxCluster) break;
            if ((ents[e] & 0x0FFFFFFFU) == 0U) {
                free_cnt++;
                if (next_free == 0xFFFFFFFFU) next_free = c;
            }
        }
    }
    for (ULONG i = 0; i < 512U; ++i) sec[i] = 0U;
    *(uint32_t *)(sec + 0)   = 0x41615252U;
    *(uint32_t *)(sec + 484) = 0x61417272U;
    *(uint32_t *)(sec + 488) = (uint32_t)free_cnt;
    *(uint32_t *)(sec + 492) = (uint32_t)next_free;
    *(uint32_t *)(sec + 508) = 0xAA550000U;
    ULONG bw = 0;
    (void)IoSynchronousWrite(g_Vol.StorageDevice, (ULONGLONG)1U * g_Vol.BytesPerSector, sec, 512, &bw);
    (void)IoSynchronousWrite(g_Vol.StorageDevice, (ULONGLONG)7U * g_Vol.BytesPerSector, sec, 512, &bw);
}

static void fat32_free_chain(ULONG start_cluster) {
    ULONG cur = start_cluster;
    ULONG guard = 0;
    while (cur >= 2U && cur <= g_Vol.MaxCluster && guard < g_Vol.MaxCluster) {
        ULONG nxt = fat32_next_cluster(cur);
        (void)fat32_set_entry(cur, 0U);
        if (nxt >= 0x0FFFFFF8U || nxt < 2U) break;
        cur = nxt;
        guard++;
    }
}

static NTSTATUS fat32_alloc_chain(ULONG count, ULONG *out_clusters) {
    if (count == 0U) return STATUS_SUCCESS;
    if (count > FAT32_MAX_CHAIN_CLUSTERS) return FAT32_STATUS_DISK_FULL;

    ULONG found = 0U;
    uint8_t sector_buf[512];
    for (ULONG s = 0; s < g_Vol.FatSize32 && found < count; ++s) {
        ULONG bytes_read = 0;
        NTSTATUS st = IoSynchronousRead(g_Vol.StorageDevice,
                                        (ULONGLONG)(g_Vol.FatStartLba + s) * g_Vol.BytesPerSector,
                                        sector_buf, 512, &bytes_read);
        if (!NT_SUCCESS(st)) return st;
        const uint32_t *entries = (const uint32_t *)sector_buf;
        for (ULONG e = 0; e < 128U && found < count; ++e) {
            ULONG c = s * 128U + e;
            if (c < 2U) continue;
            if (c > g_Vol.MaxCluster) break;
            if ((entries[e] & 0x0FFFFFFFU) == 0U) {
                out_clusters[found++] = c;
            }
        }
    }
    if (found < count) return FAT32_STATUS_DISK_FULL;

    for (ULONG i = 0; i < count; ++i) {
        ULONG val = (i + 1U < count) ? out_clusters[i + 1U] : 0x0FFFFFFFU;
        NTSTATUS st = fat32_set_entry(out_clusters[i], val);
        if (!NT_SUCCESS(st)) {
            /* Roll back any partially linked entries (disable fault injection during rollback) */
            ULONG saved = g_Fat32InjectWriteFailCountdown;
            g_Fat32InjectWriteFailCountdown = 0U;
            for (ULONG j = 0; j < i; ++j) (void)fat32_set_entry(out_clusters[j], 0U);
            g_Fat32InjectWriteFailCountdown = saved;
            return st;
        }
    }
    return STATUS_SUCCESS;
}

static BOOLEAN is_valid_83_char(char c) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return TRUE;
    if (c == '_' || c == '-') return TRUE;
    return FALSE;
}

/* Strictly enforce bounded M18 scope: \APEX\<1..8>[.<1..3>] */
static BOOLEAN parse_apex_83_path(PCSTR path, uint8_t out_name83[11]) {
    if (!path) return FALSE;
    if (path[0] == '\\' || path[0] == '/') path++;
    /* Must start with APEX\ */
    if (to_upper(path[0]) != 'A' || to_upper(path[1]) != 'P' ||
        to_upper(path[2]) != 'E' || to_upper(path[3]) != 'X' ||
        (path[4] != '\\' && path[4] != '/')) {
        return FALSE;
    }
    PCSTR fn = path + 5;
    if (*fn == '\0') return FALSE;

    size_t base_len = 0, ext_len = 0;
    BOOLEAN seen_dot = FALSE;
    for (PCSTR p = fn; *p; ++p) {
        if (*p == '\\' || *p == '/') return FALSE; /* No subdirectories in M18 */
        if (*p == '.') {
            if (seen_dot || base_len == 0) return FALSE;
            seen_dot = TRUE;
            continue;
        }
        if (!is_valid_83_char(*p)) return FALSE;
        if (!seen_dot) {
            base_len++;
            if (base_len > 8U) return FALSE;
        } else {
            ext_len++;
            if (ext_len > 3U) return FALSE;
        }
    }
    if (base_len == 0U) return FALSE;
    size_t fn_len = 0;
    while (fn[fn_len]) fn_len++;
    format_83_name(fn, fn_len, out_name83);
    return TRUE;
}

NTSTATUS Fat32WriteWholeFile(PCSTR path, const uint8_t *data, SIZE_T size, ULONG disposition) {
    if (!g_Vol.Mounted || !path) return STATUS_INVALID_PARAMETER;
    if (size > 0U && !data) return STATUS_INVALID_PARAMETER;
    /* Supported dispositions: CREATE_NEW(1), CREATE_ALWAYS(2), OPEN_EXISTING(3), TRUNCATE_EXISTING(5) */
    if (disposition != 1U && disposition != 2U && disposition != 3U && disposition != 5U) {
        return FAT32_STATUS_NOT_SUPPORTED;
    }
    uint8_t name83[11];
    if (!parse_apex_83_path(path, name83)) {
        return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;
    }
    if (size > FAT32_MAX_WRITE_FILE_BYTES) {
        return FAT32_STATUS_DISK_FULL;
    }

    /* Locate \APEX directory cluster */
    FAT32_DIR_ENTRY apex_ent;
    BOOLEAN is_root = FALSE;
    NTSTATUS st = resolve_path("\\APEX", &apex_ent, &is_root);
    if (!NT_SUCCESS(st) || !(apex_ent.Attr & FAT_ATTR_DIRECTORY)) {
        return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;
    }
    ULONG dir_head = ((ULONG)apex_ent.FirstClusterHigh << 16) | (ULONG)apex_ent.FirstClusterLow;
    if (dir_head < 2U) return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;

    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;

    ULONG count_per_cluster = g_Vol.ClusterBytes / sizeof(FAT32_DIR_ENTRY);
    BOOLEAN found = FALSE;
    ULONG found_cluster = 0U, found_idx = 0U;
    FAT32_DIR_ENTRY found_ent;
    BOOLEAN has_free = FALSE;
    ULONG free_cluster = 0U, free_idx = 0U;
    ULONG last_dir_cluster = dir_head;

    ULONG cur = dir_head;
    while (cur >= 2U && cur <= g_Vol.MaxCluster) {
        last_dir_cluster = cur;
        st = read_cluster(cur, cbuf);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return st;
        }
        const FAT32_DIR_ENTRY *ents = (const FAT32_DIR_ENTRY *)cbuf;
        BOOLEAN end_of_dir = FALSE;
        for (ULONG i = 0; i < count_per_cluster; ++i) {
            if (ents[i].Name[0] == 0x00U) {
                if (!has_free) { has_free = TRUE; free_cluster = cur; free_idx = i; }
                end_of_dir = TRUE;
                break;
            }
            if (ents[i].Name[0] == 0xE5U) {
                if (!has_free) { has_free = TRUE; free_cluster = cur; free_idx = i; }
                continue;
            }
            if (ents[i].Attr == FAT_ATTR_LFN || (ents[i].Attr & FAT_ATTR_VOLUME_ID)) continue;
            if (name83_eq(ents[i].Name, name83)) {
                if (ents[i].Attr & FAT_ATTR_DIRECTORY) {
                    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
                    return STATUS_ACCESS_DENIED;
                }
                found = TRUE;
                found_cluster = cur;
                found_idx = i;
                found_ent = ents[i];
                break;
            }
        }
        if (found || end_of_dir) break;
        ULONG nxt = fat32_next_cluster(cur);
        if (nxt >= 0x0FFFFFF8U || nxt < 2U) break;
        cur = nxt;
    }

    if (disposition == 1U && found) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return FAT32_STATUS_OBJECT_NAME_COLLISION;
    }
    if ((disposition == 3U || disposition == 5U) && !found) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    ULONG old_first_cluster = found
        ? (((ULONG)found_ent.FirstClusterHigh << 16) | (ULONG)found_ent.FirstClusterLow)
        : 0U;

    /* Allocate new data cluster chain first (leaving existing file intact on error) */
    ULONG needed_clusters = (size > 0U) ? (ULONG)((size + g_Vol.ClusterBytes - 1U) / g_Vol.ClusterBytes) : 0U;
    ULONG new_clusters[FAT32_MAX_CHAIN_CLUSTERS];
    if (needed_clusters > 0U) {
        st = fat32_alloc_chain(needed_clusters, new_clusters);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return st;
        }
        for (ULONG ci = 0; ci < needed_clusters; ++ci) {
            for (ULONG b = 0; b < g_Vol.ClusterBytes; ++b) cbuf[b] = 0U;
            SIZE_T off = (SIZE_T)ci * g_Vol.ClusterBytes;
            SIZE_T chunk = (size - off >= g_Vol.ClusterBytes) ? g_Vol.ClusterBytes : (size - off);
            for (SIZE_T b = 0; b < chunk; ++b) cbuf[b] = data[off + b];
            st = write_cluster(new_clusters[ci], cbuf);
            if (!NT_SUCCESS(st)) {
                ULONG saved = g_Fat32InjectWriteFailCountdown;
                g_Fat32InjectWriteFailCountdown = 0U;
                fat32_free_chain(new_clusters[0]);
                g_Fat32InjectWriteFailCountdown = saved;
                ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
                return st;
            }
        }
    }

    ULONG target_dir_cluster = found ? found_cluster : free_cluster;
    ULONG target_dir_idx     = found ? found_idx     : free_idx;
    if (!found && !has_free) {
        /* Extend \APEX directory by one zeroed cluster */
        ULONG ext_c[1];
        st = fat32_alloc_chain(1U, ext_c);
        if (!NT_SUCCESS(st)) {
            if (needed_clusters > 0U) {
                ULONG saved = g_Fat32InjectWriteFailCountdown;
                g_Fat32InjectWriteFailCountdown = 0U;
                fat32_free_chain(new_clusters[0]);
                g_Fat32InjectWriteFailCountdown = saved;
            }
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return st;
        }
        for (ULONG b = 0; b < g_Vol.ClusterBytes; ++b) cbuf[b] = 0U;
        st = write_cluster(ext_c[0], cbuf);
        if (!NT_SUCCESS(st) || !NT_SUCCESS(fat32_set_entry(last_dir_cluster, ext_c[0]))) {
            ULONG saved = g_Fat32InjectWriteFailCountdown;
            g_Fat32InjectWriteFailCountdown = 0U;
            fat32_free_chain(ext_c[0]);
            if (needed_clusters > 0U) fat32_free_chain(new_clusters[0]);
            g_Fat32InjectWriteFailCountdown = saved;
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return FAT32_STATUS_DATA_ERROR;
        }
        target_dir_cluster = ext_c[0];
        target_dir_idx     = 0U;
    }

    /* Update directory entry atomically after all data clusters are written */
    st = read_cluster(target_dir_cluster, cbuf);
    if (!NT_SUCCESS(st)) {
        if (needed_clusters > 0U) {
            ULONG saved = g_Fat32InjectWriteFailCountdown;
            g_Fat32InjectWriteFailCountdown = 0U;
            fat32_free_chain(new_clusters[0]);
            g_Fat32InjectWriteFailCountdown = saved;
        }
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }
    FAT32_DIR_ENTRY *ents = (FAT32_DIR_ENTRY *)cbuf;
    FAT32_DIR_ENTRY new_ent;
    for (int i = 0; i < 11; ++i) new_ent.Name[i] = name83[i];
    new_ent.Attr             = 0x20U; /* ARCHIVE */
    new_ent.NtRes            = 0U;
    new_ent.CrtTimeTenth     = 0U;
    new_ent.CrtTime          = 0U;
    new_ent.CrtDate          = 0x5821U;
    new_ent.LstAccDate       = 0x5821U;
    ULONG new_first          = (needed_clusters > 0U) ? new_clusters[0] : 0U;
    new_ent.FirstClusterHigh = (uint16_t)((new_first >> 16) & 0xFFFFU);
    new_ent.WrtTime          = 0U;
    new_ent.WrtDate          = 0x5821U;
    new_ent.FirstClusterLow  = (uint16_t)(new_first & 0xFFFFU);
    new_ent.FileSize         = (uint32_t)size;
    ents[target_dir_idx]     = new_ent;

    st = write_cluster(target_dir_cluster, cbuf);
    if (!NT_SUCCESS(st)) {
        if (needed_clusters > 0U) {
            ULONG saved = g_Fat32InjectWriteFailCountdown;
            g_Fat32InjectWriteFailCountdown = 0U;
            fat32_free_chain(new_clusters[0]);
            g_Fat32InjectWriteFailCountdown = saved;
        }
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }

    /* Reclaim superseded cluster chain only after new data & dir entry are committed */
    if (found && old_first_cluster >= 2U) {
        ULONG saved = g_Fat32InjectWriteFailCountdown;
        g_Fat32InjectWriteFailCountdown = 0U;
        fat32_free_chain(old_first_cluster);
        g_Fat32InjectWriteFailCountdown = saved;
    }

    fat32_update_fsinfo();
    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
    return STATUS_SUCCESS;
}
