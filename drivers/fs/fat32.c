#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_io.h"
#include "apex_ext2.h"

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

typedef struct __attribute__((packed)) _FAT32_LFN_ENTRY {
    uint8_t  Order;
    uint16_t Name1[5];
    uint8_t  Attr;
    uint8_t  Type;
    uint8_t  Checksum;
    uint16_t Name2[6];
    uint16_t FirstClusterLow;
    uint16_t Name3[2];
} FAT32_LFN_ENTRY;

typedef char _fat32_lfn_entry_size_check[(sizeof(FAT32_LFN_ENTRY) == 32U) ? 1 : -1];

#define FAT_ATTR_DIRECTORY 0x10U
#define FAT_ATTR_VOLUME_ID 0x08U
#define FAT_ATTR_ARCHIVE   0x20U
#define FAT_ATTR_LFN       0x0FU

#define FAT32_STATUS_OBJECT_NAME_COLLISION ((NTSTATUS)0xC0000035L)
#define FAT32_STATUS_OBJECT_PATH_NOT_FOUND ((NTSTATUS)0xC000003AL)
#define FAT32_STATUS_DATA_ERROR            ((NTSTATUS)0xC000003EL)
#define FAT32_STATUS_DISK_FULL             ((NTSTATUS)0xC000007FL)
#define FAT32_STATUS_FILE_IS_A_DIRECTORY   ((NTSTATUS)0xC00000BAL)
#define FAT32_STATUS_NOT_SUPPORTED         ((NTSTATUS)0xC00000BBL)
#define FAT32_STATUS_DIRECTORY_NOT_EMPTY   ((NTSTATUS)0xC0000101L)
#define FAT32_STATUS_NOT_A_DIRECTORY       ((NTSTATUS)0xC0000103L)
#define FAT32_MAX_WRITE_FILE_BYTES         FAT32_MAX_WRITE_BYTES
#define FAT32_MAX_CHAIN_CLUSTERS           ((FAT32_MAX_WRITE_FILE_BYTES / 4096U) + 4U)
#define FAT32_DEFAULT_DATE                 0x5821U /* 2024-01-01 */

typedef struct _FAT32_VOLUME {
    PDEVICE_OBJECT  StorageDevice;
    APEX_BLOCK_DEV *ExtBdev;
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

typedef struct _FAT32_DIR_SCAN {
    BOOLEAN         Found;
    ULONG           FoundCluster;
    ULONG           FoundIdx;
    FAT32_DIR_ENTRY FoundEnt;
    BOOLEAN         HasFree;
    ULONG           FreeCluster;
    ULONG           FreeIdx;
    ULONG           LastCluster;
} FAT32_DIR_SCAN;

static ULONG        g_Fat32InjectWriteFailCountdown = 0U;
static FAT32_VOLUME g_Vol;
static FAT32_VOLUME g_SavedPrimaryVol;
static BOOLEAN      g_HasSavedPrimaryVol = FALSE;

static NTSTATUS fat_dev_read(ULONGLONG byte_offset, void *buf, ULONG len, ULONG *out_bytes) {
    if (g_Vol.ExtBdev != NULL && g_Vol.ExtBdev->ReadSectors != NULL) {
        if ((byte_offset % 512ULL) != 0ULL || (len % 512U) != 0U) {
            return STATUS_INVALID_PARAMETER;
        }
        NTSTATUS st = g_Vol.ExtBdev->ReadSectors(
            g_Vol.ExtBdev->Context, byte_offset / 512ULL, len / 512U, buf);
        if (out_bytes) *out_bytes = NT_SUCCESS(st) ? len : 0U;
        return st;
    }
    return IoSynchronousRead(g_Vol.StorageDevice, byte_offset, buf, len, out_bytes);
}

static NTSTATUS fat_dev_write(ULONGLONG byte_offset, const void *buf, ULONG len, ULONG *out_bytes) {
    if (g_Vol.ExtBdev != NULL && g_Vol.ExtBdev->WriteSectors != NULL) {
        if ((byte_offset % 512ULL) != 0ULL || (len % 512U) != 0U) {
            return STATUS_INVALID_PARAMETER;
        }
        NTSTATUS st = g_Vol.ExtBdev->WriteSectors(
            g_Vol.ExtBdev->Context, byte_offset / 512ULL, len / 512U, buf);
        if (out_bytes) *out_bytes = NT_SUCCESS(st) ? len : 0U;
        return st;
    }
    return IoSynchronousWrite(g_Vol.StorageDevice, byte_offset, buf, len, out_bytes);
}
static VPB          g_Fat32Vpb;

static char to_upper(char c) {
    if (c >= 'a' && c <= 'z') return (char)(c - 'a' + 'A');
    return c;
}

static BOOLEAN is_valid_83_char(char c) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return TRUE;
    if (c == '_' || c == '-') return TRUE;
    return FALSE;
}

BOOLEAN Fat32IsValid83Segment(PCSTR seg, SIZE_T len) {
    if (!seg || len == 0U || len > 12U) return FALSE;
    SIZE_T base_len = 0U, ext_len = 0U;
    BOOLEAN seen_dot = FALSE;
    for (SIZE_T i = 0; i < len; ++i) {
        char c = seg[i];
        if (c == '.') {
            if (seen_dot || base_len == 0U) return FALSE;
            seen_dot = TRUE;
            continue;
        }
        if (!is_valid_83_char(c)) return FALSE;
        if (!seen_dot) {
            base_len++;
            if (base_len > 8U) return FALSE;
        } else {
            ext_len++;
            if (ext_len > 3U) return FALSE;
        }
    }
    if (base_len == 0U) return FALSE;
    if (seen_dot && ext_len == 0U) return FALSE; /* Reject trailing bare dot "FOO." */
    return TRUE;
}

static void format_83_name(PCSTR seg, SIZE_T len, uint8_t out[11]) {
    for (int i = 0; i < 11; ++i) out[i] = ' ';
    SIZE_T i = 0, dst = 0;
    while (i < len && seg[i] != '.' && dst < 8U) {
        out[dst++] = (uint8_t)to_upper(seg[i++]);
    }
    while (i < len && seg[i] != '.') i++;
    if (i < len && seg[i] == '.') {
        i++;
        dst = 8U;
        while (i < len && dst < 11U) {
            out[dst++] = (uint8_t)to_upper(seg[i++]);
        }
    }
}

static void format_display_83(const uint8_t name83[11], char out[13]) {
    SIZE_T pos = 0U;
    int base_end = 7;
    while (base_end >= 0 && name83[base_end] == ' ') base_end--;
    for (int i = 0; i <= base_end; ++i) {
        out[pos++] = (char)name83[i];
    }
    int ext_end = 10;
    while (ext_end >= 8 && name83[ext_end] == ' ') ext_end--;
    if (ext_end >= 8) {
        out[pos++] = '.';
        for (int i = 8; i <= ext_end; ++i) {
            out[pos++] = (char)name83[i];
        }
    }
    out[pos] = '\0';
}

static BOOLEAN name83_eq(const uint8_t a[11], const uint8_t b[11]) {
    for (int i = 0; i < 11; ++i) {
        if (a[i] != b[i]) return FALSE;
    }
    return TRUE;
}

static BOOLEAN is_dot_or_dotdot_83(const uint8_t name83[11]) {
    if (name83[0] != '.') return FALSE;
    if (name83[1] == ' ') {
        for (int i = 2; i < 11; ++i) {
            if (name83[i] != ' ') return FALSE;
        }
        return TRUE;
    }
    if (name83[1] == '.') {
        for (int i = 2; i < 11; ++i) {
            if (name83[i] != ' ') return FALSE;
        }
        return TRUE;
    }
    return FALSE;
}

static ULONG entry_first_cluster(const FAT32_DIR_ENTRY *ent) {
    return ((ULONG)ent->FirstClusterHigh << 16) | (ULONG)ent->FirstClusterLow;
}

static void init_dir_entry(FAT32_DIR_ENTRY *ent, const uint8_t name83[11],
                           uint8_t attr, ULONG first_cluster, ULONG file_size) {
    for (int i = 0; i < 11; ++i) ent->Name[i] = name83[i];
    ent->Attr             = attr;
    ent->NtRes            = 0U;
    ent->CrtTimeTenth     = 0U;
    ent->CrtTime          = 0U;
    ent->CrtDate          = FAT32_DEFAULT_DATE;
    ent->LstAccDate       = FAT32_DEFAULT_DATE;
    ent->FirstClusterHigh = (uint16_t)((first_cluster >> 16) & 0xFFFFU);
    ent->WrtTime          = 0U;
    ent->WrtDate          = FAT32_DEFAULT_DATE;
    ent->FirstClusterLow  = (uint16_t)(first_cluster & 0xFFFFU);
    ent->FileSize         = (uint32_t)file_size;
}

static BOOLEAN match_glob_ci(PCSTR pat, PCSTR str) {
    PCSTR p = pat;
    PCSTR s = str;
    PCSTR star_p = NULL;
    PCSTR star_s = NULL;
    while (*s) {
        if (*p == '*') {
            star_p = p++;
            star_s = s;
        } else if (*p == '?' || to_upper(*p) == to_upper(*s)) {
            p++;
            s++;
        } else if (star_p) {
            p = star_p + 1;
            s = ++star_s;
        } else {
            return FALSE;
        }
    }
    while (*p == '*') p++;
    return (*p == '\0') ? TRUE : FALSE;
}

BOOLEAN Fat32MatchWildcard(PCSTR pattern, PCSTR name) {
    if (!pattern || !name || pattern[0] == '\0') return FALSE;
    if (pattern[0] == '*' && pattern[1] == '.' && pattern[2] == '*' && pattern[3] == '\0') {
        return TRUE; /* Win32 rule: *.* matches extensionless entries & dirs */
    }
    if (match_glob_ci(pattern, name)) return TRUE;
    /* Win32 8.3 rule: prefix.* also matches extensionless name matching prefix */
    SIZE_T plen = 0U;
    while (pattern[plen]) plen++;
    if (plen >= 3U && pattern[plen - 2U] == '.' && pattern[plen - 1U] == '*') {
        BOOLEAN has_dot = FALSE;
        for (SIZE_T i = 0; name[i]; ++i) {
            if (name[i] == '.') { has_dot = TRUE; break; }
        }
        if (!has_dot && plen - 2U < 32U) {
            char sub[32];
            for (SIZE_T i = 0; i < plen - 2U; ++i) sub[i] = pattern[i];
            sub[plen - 2U] = '\0';
            return match_glob_ci(sub, name);
        }
    }
    return FALSE;
}

static ULONG cluster_to_lba(ULONG cluster) {
    return g_Vol.DataStartLba + (cluster - 2U) * g_Vol.SectorsPerCluster;
}

static NTSTATUS read_cluster(ULONG cluster, uint8_t *buf) {
    ULONGLONG offset = (ULONGLONG)cluster_to_lba(cluster) * g_Vol.BytesPerSector;
    ULONG read_bytes = 0;
    return fat_dev_read(offset, buf, g_Vol.ClusterBytes, &read_bytes);
}

static ULONG fat32_next_cluster(ULONG cluster) {
    ULONG fat_offset = cluster * 4U;
    ULONG fat_sector = g_Vol.FatStartLba + (fat_offset / g_Vol.BytesPerSector);
    ULONG entry_off  = fat_offset % g_Vol.BytesPerSector;

    uint8_t sector_buf[512];
    ULONG bytes_read = 0;
    if (!NT_SUCCESS(fat_dev_read(
                                      (ULONGLONG)fat_sector * g_Vol.BytesPerSector,
                                      sector_buf, 512, &bytes_read))) {
        return 0x0FFFFFFFU;
    }
    ULONG next = *(const uint32_t *)(sector_buf + entry_off) & 0x0FFFFFFFU;
    return next;
}

static NTSTATUS scan_dir_for_name(ULONG dir_head, const uint8_t target83[11],
                                  uint8_t *cbuf, FAT32_DIR_SCAN *out) {
    out->Found        = FALSE;
    out->FoundCluster = 0U;
    out->FoundIdx     = 0U;
    out->HasFree      = FALSE;
    out->FreeCluster  = 0U;
    out->FreeIdx      = 0U;
    out->LastCluster  = dir_head;

    ULONG count_per_cluster = g_Vol.ClusterBytes / sizeof(FAT32_DIR_ENTRY);
    ULONG cur = dir_head;
    ULONG guard = 0U;
    while (cur >= 2U && cur <= g_Vol.MaxCluster && guard < 1024U) {
        out->LastCluster = cur;
        NTSTATUS st = read_cluster(cur, cbuf);
        if (!NT_SUCCESS(st)) return st;

        const FAT32_DIR_ENTRY *ents = (const FAT32_DIR_ENTRY *)cbuf;
        BOOLEAN end_of_dir = FALSE;
        for (ULONG i = 0; i < count_per_cluster; ++i) {
            if (ents[i].Name[0] == 0x00U) {
                if (!out->HasFree) {
                    out->HasFree     = TRUE;
                    out->FreeCluster = cur;
                    out->FreeIdx     = i;
                }
                end_of_dir = TRUE;
                break;
            }
            if (ents[i].Name[0] == 0xE5U) {
                if (!out->HasFree) {
                    out->HasFree     = TRUE;
                    out->FreeCluster = cur;
                    out->FreeIdx     = i;
                }
                continue;
            }
            if (ents[i].Attr == FAT_ATTR_LFN || (ents[i].Attr & FAT_ATTR_VOLUME_ID)) {
                continue;
            }
            if (name83_eq(ents[i].Name, target83)) {
                out->Found        = TRUE;
                out->FoundCluster = cur;
                out->FoundIdx     = i;
                out->FoundEnt     = ents[i];
                return STATUS_SUCCESS;
            }
        }
        if (end_of_dir) break;
        ULONG nxt = fat32_next_cluster(cur);
        if (nxt >= 0x0FFFFFF8U || nxt < 2U) break;
        cur = nxt;
        guard++;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS split_parent_and_leaf(PCSTR path, uint8_t *cbuf,
                                      ULONG *out_parent_cluster,
                                      uint8_t out_leaf83[11],
                                      BOOLEAN *out_is_root) {
    *out_is_root = FALSE;
    *out_parent_cluster = g_Vol.RootCluster;
    if (!g_Vol.Mounted || !path) return STATUS_INVALID_PARAMETER;

    while (*path == '\\' || *path == '/') path++;
    if (*path == '\0') {
        *out_is_root = TRUE;
        return STATUS_SUCCESS;
    }

    ULONG cur_cluster = g_Vol.RootCluster;
    ULONG depth = 0U;

    for (;;) {
        PCSTR seg = path;
        while (*path && *path != '\\' && *path != '/') path++;
        SIZE_T len = (SIZE_T)(path - seg);
        while (*path == '\\' || *path == '/') path++;

        if (len == 0U) {
            if (*path == '\0') break;
            continue;
        }
        depth++;
        if (depth > FAT32_MAX_PATH_DEPTH || !Fat32IsValid83Segment(seg, len)) {
            return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;
        }
        uint8_t seg83[11];
        format_83_name(seg, len, seg83);

        if (*path == '\0') {
            *out_parent_cluster = cur_cluster;
            for (int i = 0; i < 11; ++i) out_leaf83[i] = seg83[i];
            return STATUS_SUCCESS;
        }

        FAT32_DIR_SCAN scan;
        NTSTATUS st = scan_dir_for_name(cur_cluster, seg83, cbuf, &scan);
        if (!NT_SUCCESS(st)) return st;
        if (!scan.Found || !(scan.FoundEnt.Attr & FAT_ATTR_DIRECTORY)) {
            return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;
        }
        ULONG next_c = entry_first_cluster(&scan.FoundEnt);
        if (next_c == 0U) next_c = g_Vol.RootCluster;
        if (next_c < 2U || next_c > g_Vol.MaxCluster) {
            return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;
        }
        cur_cluster = next_c;
    }

    *out_is_root = TRUE;
    return STATUS_SUCCESS;
}

/* =========================================================================
 * Milestone 47: Read-Only VFAT LFN (0x0F) Resolution & Checksum Validation
 * ========================================================================= */
BOOLEAN Fat32IsValidLfnSegment(PCSTR seg, SIZE_T len) {
    if (!seg || len == 0U || len > FAT32_MAX_LFN_SEGMENT) return FALSE;
    if (len == 1U && seg[0] == '.') return FALSE;
    if (len == 2U && seg[0] == '.' && seg[1] == '.') return FALSE;
    if (seg[len - 1U] == ' ' || seg[len - 1U] == '.') return FALSE;
    for (SIZE_T i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)seg[i];
        if (c < 0x20U || c >= 0x7FU) return FALSE;
        if (c == '\\' || c == '/' || c == ':' || c == '*' ||
            c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            return FALSE;
        }
    }
    return TRUE;
}

static uint8_t fat32_lfn_checksum(const uint8_t name83[11]) {
    uint8_t sum = 0U;
    for (int i = 0; i < 11; ++i) {
        sum = (uint8_t)((((sum & 1U) != 0U) ? 0x80U : 0U) + (sum >> 1) + name83[i]);
    }
    return sum;
}

static BOOLEAN lfn_ci_eq_len(PCSTR a, PCSTR b, SIZE_T b_len) {
    SIZE_T i = 0U;
    for (; i < b_len; ++i) {
        if (a[i] == '\0') return FALSE;
        if (to_upper(a[i]) != to_upper(b[i])) return FALSE;
    }
    return (a[i] == '\0') ? TRUE : FALSE;
}

typedef struct _FAT32_LFN_ACCUM {
    BOOLEAN Active;
    BOOLEAN NonAscii;
    uint8_t ExpectedOrd;
    uint8_t Checksum;
    char    Name[261];
} FAT32_LFN_ACCUM;

static void lfn_accum_reset(FAT32_LFN_ACCUM *acc) {
    acc->Active      = FALSE;
    acc->NonAscii    = FALSE;
    acc->ExpectedOrd = 0U;
    acc->Checksum    = 0U;
    acc->Name[0]     = '\0';
}

static void lfn_accum_feed(FAT32_LFN_ACCUM *acc, const FAT32_LFN_ENTRY *lfn) {
    if (lfn->Type != 0U || lfn->FirstClusterLow != 0U) {
        lfn_accum_reset(acc);
        return;
    }
    uint8_t ord = (uint8_t)(lfn->Order & 0x1FU);
    BOOLEAN is_last = ((lfn->Order & 0x40U) != 0U) ? TRUE : FALSE;
    if (ord < 1U || ord > 20U) {
        lfn_accum_reset(acc);
        return;
    }
    if (is_last) {
        acc->Active      = TRUE;
        acc->NonAscii    = FALSE;
        acc->ExpectedOrd = (uint8_t)(ord - 1U);
        acc->Checksum    = lfn->Checksum;
        for (SIZE_T k = 0; k < sizeof(acc->Name); ++k) acc->Name[k] = '\0';
    } else {
        if (!acc->Active || ord != acc->ExpectedOrd || lfn->Checksum != acc->Checksum) {
            lfn_accum_reset(acc);
            return;
        }
        acc->ExpectedOrd = (uint8_t)(ord - 1U);
    }

    uint16_t chars[13];
    for (int j = 0; j < 5; ++j) chars[j]      = lfn->Name1[j];
    for (int j = 0; j < 6; ++j) chars[5 + j]  = lfn->Name2[j];
    for (int j = 0; j < 2; ++j) chars[11 + j] = lfn->Name3[j];

    SIZE_T base = (SIZE_T)(ord - 1U) * 13U;
    for (SIZE_T j = 0; j < 13U; ++j) {
        SIZE_T pos = base + j;
        if (pos >= 260U) break;
        uint16_t u = chars[j];
        if (u == 0x0000U) {
            acc->Name[pos] = '\0';
            break;
        }
        if (u == 0xFFFFU) {
            break;
        }
        if (u >= 0x0080U) {
            acc->NonAscii = TRUE;
            acc->Name[pos] = '?';
        } else {
            acc->Name[pos] = (char)u;
        }
    }
}

static BOOLEAN lfn_accum_finalize(FAT32_LFN_ACCUM *acc, const FAT32_DIR_ENTRY *ent) {
    BOOLEAN valid = (acc->Active &&
                     acc->ExpectedOrd == 0U &&
                     !acc->NonAscii &&
                     acc->Name[0] != '\0' &&
                     fat32_lfn_checksum(ent->Name) == acc->Checksum) ? TRUE : FALSE;
    acc->Active = FALSE;
    return valid;
}

static NTSTATUS scan_dir_for_lfn_or_83(ULONG dir_head, PCSTR target_seg, SIZE_T target_len,
                                       uint8_t *cbuf, FAT32_DIR_ENTRY *out_ent,
                                       BOOLEAN *out_found) {
    *out_found = FALSE;

    FAT32_LFN_ACCUM lfn_acc;
    lfn_accum_reset(&lfn_acc);

    ULONG count_per_cluster = g_Vol.ClusterBytes / sizeof(FAT32_DIR_ENTRY);
    ULONG cur = dir_head;
    ULONG guard = 0U;
    while (cur >= 2U && cur <= g_Vol.MaxCluster && guard < 1024U) {
        NTSTATUS st = read_cluster(cur, cbuf);
        if (!NT_SUCCESS(st)) return st;

        const FAT32_DIR_ENTRY *ents = (const FAT32_DIR_ENTRY *)cbuf;
        BOOLEAN end_of_dir = FALSE;
        for (ULONG i = 0; i < count_per_cluster; ++i) {
            if (ents[i].Name[0] == 0x00U) {
                end_of_dir = TRUE;
                break;
            }
            if (ents[i].Name[0] == 0xE5U) {
                lfn_accum_reset(&lfn_acc);
                continue;
            }
            if (ents[i].Attr == FAT_ATTR_LFN) {
                lfn_accum_feed(&lfn_acc, (const FAT32_LFN_ENTRY *)&ents[i]);
                continue;
            }
            BOOLEAN has_lfn = lfn_accum_finalize(&lfn_acc, &ents[i]);
            if (ents[i].Attr & FAT_ATTR_VOLUME_ID) {
                continue;
            }
            if (has_lfn && lfn_ci_eq_len(lfn_acc.Name, target_seg, target_len)) {
                *out_ent = ents[i];
                *out_found = TRUE;
                return STATUS_SUCCESS;
            }
            char disp83[13];
            format_display_83(ents[i].Name, disp83);
            if (lfn_ci_eq_len(disp83, target_seg, target_len)) {
                *out_ent = ents[i];
                *out_found = TRUE;
                return STATUS_SUCCESS;
            }
        }
        if (end_of_dir) break;
        ULONG nxt = fat32_next_cluster(cur);
        if (nxt >= 0x0FFFFFF8U || nxt < 2U) break;
        cur = nxt;
        guard++;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS resolve_path_lfn_buf(PCSTR path, uint8_t *cbuf,
                                     FAT32_DIR_ENTRY *out_ent, BOOLEAN *is_root) {
    *is_root = FALSE;
    if (!g_Vol.Mounted || !path) return STATUS_INVALID_PARAMETER;

    while (*path == '\\' || *path == '/') path++;
    if (*path == '\0') {
        *is_root = TRUE;
        return STATUS_SUCCESS;
    }

    ULONG cur_cluster = g_Vol.RootCluster;
    ULONG depth = 0U;

    for (;;) {
        PCSTR seg = path;
        while (*path && *path != '\\' && *path != '/') path++;
        SIZE_T len = (SIZE_T)(path - seg);
        while (*path == '\\' || *path == '/') path++;

        if (len == 0U) {
            if (*path == '\0') break;
            continue;
        }
        depth++;
        if (depth > FAT32_MAX_LFN_DEPTH || !Fat32IsValidLfnSegment(seg, len)) {
            return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;
        }

        FAT32_DIR_ENTRY ent;
        BOOLEAN found = FALSE;
        NTSTATUS st = scan_dir_for_lfn_or_83(cur_cluster, seg, len, cbuf, &ent, &found);
        if (!NT_SUCCESS(st)) return st;

        if (*path == '\0') {
            if (!found) return STATUS_OBJECT_NAME_NOT_FOUND;
            *out_ent = ent;
            return STATUS_SUCCESS;
        }

        if (!found || !(ent.Attr & FAT_ATTR_DIRECTORY)) {
            return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;
        }
        ULONG next_c = entry_first_cluster(&ent);
        if (next_c == 0U) next_c = g_Vol.RootCluster;
        if (next_c < 2U || next_c > g_Vol.MaxCluster) {
            return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;
        }
        cur_cluster = next_c;
    }

    *is_root = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS resolve_path_lfn(PCSTR path, FAT32_DIR_ENTRY *out_ent, BOOLEAN *is_root) {
    *is_root = FALSE;
    if (!g_Vol.Mounted || !path) return STATUS_INVALID_PARAMETER;
    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;
    NTSTATUS st = resolve_path_lfn_buf(path, cbuf, out_ent, is_root);
    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
    return st;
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
    g_Vol.ExtBdev           = NULL;
    g_Vol.BytesPerSector    = bpb->BytesPerSector;
    g_Vol.SectorsPerCluster = bpb->SectorsPerCluster;
    g_Vol.ClusterBytes      = bpb->BytesPerSector * bpb->SectorsPerCluster;
    g_Vol.FatStartLba       = bpb->ReservedSectors;
    g_Vol.NumFats           = bpb->NumFats;
    g_Vol.FatSize32         = bpb->FatSize32;
    g_Vol.DataStartLba      = bpb->ReservedSectors + ((ULONG)bpb->NumFats * bpb->FatSize32);
    ULONG vol_total_secs    = (bpb->TotalSectors32 != 0U) ? bpb->TotalSectors32 : (ULONG)bpb->TotalSectors16;
    g_Vol.TotalSectors      = vol_total_secs;
    {
        ULONG data_secs = (vol_total_secs > g_Vol.DataStartLba)
                        ? (vol_total_secs - g_Vol.DataStartLba) : 0U;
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

    g_Fat32Vpb.Flags        = 1;
    g_Fat32Vpb.DeviceObject = fs_dev;
    g_Fat32Vpb.RealDevice   = part;
    for (int i = 0; i < 11; ++i) g_Fat32Vpb.VolumeLabel[i] = (char)bpb->VolumeLabel[i];
    g_Fat32Vpb.VolumeLabel[11] = '\0';
    part->Vpb = &g_Fat32Vpb;

    HalDisplayString("[FAT32] Mounted FatSize32=");
    HalPrintDec(g_Vol.FatSize32);
    HalDisplayString(" DataStartLba=");
    HalPrintDec(g_Vol.DataStartLba);
    HalDisplayString(" MaxCluster=");
    HalPrintDec(g_Vol.MaxCluster);
    HalDisplayString("\n");

    return STATUS_SUCCESS;
}

BOOLEAN Fat32IsMounted(void) {
    return g_Vol.Mounted;
}

NTSTATUS Fat32ListDirectory(PCSTR path) {
    FAT32_DIR_ENTRY dir_ent;
    BOOLEAN is_root = FALSE;
    NTSTATUS st = resolve_path_lfn(path ? path : "\\", &dir_ent, &is_root);
    if (!NT_SUCCESS(st) || (!is_root && !(dir_ent.Attr & FAT_ATTR_DIRECTORY))) {
        HalDisplayString("  Directory not found.\n");
        return NT_SUCCESS(st) ? FAT32_STATUS_NOT_A_DIRECTORY : st;
    }

    ULONG cluster = is_root ? g_Vol.RootCluster : entry_first_cluster(&dir_ent);
    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;

    HalDisplayString("FAT32 Directory Listing [");
    HalDisplayString(path ? path : "\\");
    HalDisplayString("]:\n");

    FAT32_LFN_ACCUM lfn_acc;
    lfn_accum_reset(&lfn_acc);
    while (cluster >= 2U && cluster < 0x0FFFFFF8U) {
        if (!NT_SUCCESS(read_cluster(cluster, cbuf))) break;
        ULONG count = g_Vol.ClusterBytes / sizeof(FAT32_DIR_ENTRY);
        const FAT32_DIR_ENTRY *ents = (const FAT32_DIR_ENTRY *)cbuf;
        for (ULONG i = 0; i < count; ++i) {
            if (ents[i].Name[0] == 0x00U) goto done;
            if (ents[i].Name[0] == 0xE5U) {
                lfn_accum_reset(&lfn_acc);
                continue;
            }
            if (ents[i].Attr == FAT_ATTR_LFN) {
                lfn_accum_feed(&lfn_acc, (const FAT32_LFN_ENTRY *)&ents[i]);
                continue;
            }
            BOOLEAN has_lfn = lfn_accum_finalize(&lfn_acc, &ents[i]);
            if (ents[i].Attr & FAT_ATTR_VOLUME_ID) {
                continue;
            }
            char disp[13];
            format_display_83(ents[i].Name, disp);
            HalDisplayString("  ");
            HalDisplayString(has_lfn ? lfn_acc.Name : disp);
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
    if (!out_buffer || !out_size || !path) return STATUS_INVALID_PARAMETER;
    if (!g_Vol.Mounted) return STATUS_INVALID_PARAMETER;

    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;

    FAT32_DIR_ENTRY ent;
    BOOLEAN is_root = FALSE;
    NTSTATUS st = resolve_path_lfn_buf(path, cbuf, &ent, &is_root);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }
    if (is_root || (ent.Attr & FAT_ATTR_DIRECTORY)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return FAT32_STATUS_FILE_IS_A_DIRECTORY;
    }

    SIZE_T size = ent.FileSize;
    uint8_t *buf = (uint8_t *)ExAllocatePoolWithTag(size > 0 ? size : 1U, FAT_POOL_TAG);
    if (!buf) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return STATUS_NO_MEMORY;
    }

    ULONG cluster = entry_first_cluster(&ent);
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
 * Synchronous Write Helpers, Dual-FAT Sync, FSInfo & Fault Injection
 * ========================================================================= */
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
    return fat_dev_write(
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
    NTSTATUS st = fat_dev_read(
                                    (ULONGLONG)(g_Vol.FatStartLba + rel_sector) * g_Vol.BytesPerSector,
                                    sector_buf, 512, &bytes_read);
    if (!NT_SUCCESS(st)) return st;
    uint32_t old_val = *(const uint32_t *)(sector_buf + entry_off);
    uint32_t new_val = (old_val & 0xF0000000U) | ((uint32_t)value & 0x0FFFFFFFU);
    *(uint32_t *)(sector_buf + entry_off) = new_val;
    for (ULONG f = 0; f < g_Vol.NumFats; ++f) {
        ULONG lba = g_Vol.FatStartLba + (f * g_Vol.FatSize32) + rel_sector;
        st = fat32_write_sectors(lba, sector_buf, 512);
        if (!NT_SUCCESS(st)) {
            /* If FAT2 failed after FAT1 succeeded, restore FAT1 cleanly */
            if (f > 0U) {
                ULONG saved = g_Fat32InjectWriteFailCountdown;
                g_Fat32InjectWriteFailCountdown = 0U;
                *(uint32_t *)(sector_buf + entry_off) = old_val;
                for (ULONG rf = 0; rf < f; ++rf) {
                    ULONG rlba = g_Vol.FatStartLba + (rf * g_Vol.FatSize32) + rel_sector;
                    (void)fat32_write_sectors(rlba, sector_buf, 512);
                }
                g_Fat32InjectWriteFailCountdown = saved;
            }
            return st;
        }
    }
    return STATUS_SUCCESS;
}

static NTSTATUS fat32_update_fsinfo(void) {
    ULONG free_cnt = 0U;
    ULONG next_free = 0xFFFFFFFFU;
    uint8_t sec[512];
    for (ULONG s = 0; s < g_Vol.FatSize32; ++s) {
        ULONG br = 0;
        NTSTATUS rst = fat_dev_read(
                                         (ULONGLONG)(g_Vol.FatStartLba + s) * g_Vol.BytesPerSector,
                                         sec, 512, &br);
        if (!NT_SUCCESS(rst) || br != 512U) {
            return !NT_SUCCESS(rst) ? rst : STATUS_UNSUCCESSFUL;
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
    ULONG bw1 = 0, bw2 = 0;
    NTSTATUS wst1 = fat_dev_write((ULONGLONG)1U * g_Vol.BytesPerSector, sec, 512, &bw1);
    if (!NT_SUCCESS(wst1) || bw1 != 512U) {
        return !NT_SUCCESS(wst1) ? wst1 : STATUS_UNSUCCESSFUL;
    }
    NTSTATUS wst2 = fat_dev_write((ULONGLONG)7U * g_Vol.BytesPerSector, sec, 512, &bw2);
    if (!NT_SUCCESS(wst2) || bw2 != 512U) {
        return !NT_SUCCESS(wst2) ? wst2 : STATUS_UNSUCCESSFUL;
    }
    return STATUS_SUCCESS;
}

static void fat32_free_chain_nofault(ULONG start_cluster) {
    ULONG saved = g_Fat32InjectWriteFailCountdown;
    g_Fat32InjectWriteFailCountdown = 0U;
    ULONG cur = start_cluster;
    ULONG guard = 0U;
    while (cur >= 2U && cur <= g_Vol.MaxCluster && guard < g_Vol.MaxCluster) {
        ULONG nxt = fat32_next_cluster(cur);
        (void)fat32_set_entry(cur, 0U);
        if (nxt >= 0x0FFFFFF8U || nxt < 2U) break;
        cur = nxt;
        guard++;
    }
    g_Fat32InjectWriteFailCountdown = saved;
}

static NTSTATUS fat32_alloc_chain(ULONG count, ULONG *out_clusters) {
    if (count == 0U) return STATUS_SUCCESS;
    if (count > FAT32_MAX_CHAIN_CLUSTERS) return FAT32_STATUS_DISK_FULL;

    ULONG found = 0U;
    uint8_t sector_buf[512];
    for (ULONG s = 0; s < g_Vol.FatSize32 && found < count; ++s) {
        ULONG bytes_read = 0;
        NTSTATUS st = fat_dev_read(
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
            ULONG saved = g_Fat32InjectWriteFailCountdown;
            g_Fat32InjectWriteFailCountdown = 0U;
            for (ULONG j = 0; j < i; ++j) (void)fat32_set_entry(out_clusters[j], 0U);
            g_Fat32InjectWriteFailCountdown = saved;
            return st;
        }
    }
    return STATUS_SUCCESS;
}

static NTSTATUS fat32_extend_dir(ULONG last_dir_cluster, uint8_t *cbuf, ULONG *out_new_cluster) {
    ULONG ext_c[1];
    NTSTATUS st = fat32_alloc_chain(1U, ext_c);
    if (!NT_SUCCESS(st)) return st;
    for (ULONG b = 0; b < g_Vol.ClusterBytes; ++b) cbuf[b] = 0U;
    st = write_cluster(ext_c[0], cbuf);
    if (!NT_SUCCESS(st) || !NT_SUCCESS(fat32_set_entry(last_dir_cluster, ext_c[0]))) {
        fat32_free_chain_nofault(ext_c[0]);
        return FAT32_STATUS_DATA_ERROR;
    }
    *out_new_cluster = ext_c[0];
    return STATUS_SUCCESS;
}

static void fat32_unlink_dir_ext_nofault(ULONG prev_last_cluster, ULONG ext_cluster) {
    ULONG saved = g_Fat32InjectWriteFailCountdown;
    g_Fat32InjectWriteFailCountdown = 0U;
    (void)fat32_set_entry(prev_last_cluster, 0x0FFFFFFFU);
    (void)fat32_set_entry(ext_cluster, 0U);
    g_Fat32InjectWriteFailCountdown = saved;
}


/* =========================================================================
 * Milestone 52: Writable VFAT LFN (0x0F) Helpers (Alias, Contiguous Slots, Clean Unlink)
 * ========================================================================= */
#define FAT32_MAX_LFN_SLOTS 21U /* max 20 LFN entries (260 chars) + 1 8.3 entry */

typedef struct _FAT32_LFN_WRITE_SCAN {
    BOOLEAN         Found;
    ULONG           FoundAbsIdx;
    ULONG           FoundCluster;
    ULONG           FoundIdx;
    FAT32_DIR_ENTRY FoundEnt;
    ULONG           LfnStartAbsIdx;
    ULONG           LfnCount;
    BOOLEAN         HasFreeRun;
    ULONG           FreeRunStartAbsIdx;
    ULONG           TotalSlots;
    ULONG           LastCluster;
} FAT32_LFN_WRITE_SCAN;

static BOOLEAN fat32_needs_lfn_write(PCSTR seg, SIZE_T len) {
    if (!Fat32IsValid83Segment(seg, len)) return TRUE;
    for (SIZE_T i = 0U; i < len; ++i) {
        if (seg[i] >= 'a' && seg[i] <= 'z') return TRUE;
    }
    return FALSE;
}

static BOOLEAN is_valid_83_char_strict(char c) {
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return TRUE;
    switch (c) {
        case '_': case '-': case '$': case '!': case '#':
        case '%': case '&': case '\'': case '(': case ')':
        case '@': case '^': case '{': case '}': case '~':
            return TRUE;
        default:
            return FALSE;
    }
}

static NTSTATUS fat32_generate_unique_83(ULONG dir_head, PCSTR leaf, SIZE_T leaf_len,
                                         uint8_t *cbuf, uint8_t out_83[11]) {
    if (!fat32_needs_lfn_write(leaf, leaf_len)) {
        format_83_name(leaf, leaf_len, out_83);
        return STATUS_SUCCESS;
    }

    /* Split at last dot (ignoring leading dots) */
    SIZE_T last_dot = leaf_len;
    for (SIZE_T i = leaf_len; i > 0U; --i) {
        if (leaf[i - 1U] == '.') {
            if (i - 1U > 0U) last_dot = i - 1U;
            break;
        }
    }

    char base[8];
    SIZE_T base_len = 0U;
    for (SIZE_T i = 0U; i < last_dot && base_len < 8U; ++i) {
        char c = to_upper(leaf[i]);
        if (c == ' ' || c == '.') continue;
        if (!is_valid_83_char_strict(c)) c = '_';
        base[base_len++] = c;
    }
    if (base_len == 0U) {
        base[0] = '_';
        base_len = 1U;
    }

    char ext[3] = { ' ', ' ', ' ' };
    SIZE_T ext_len = 0U;
    if (last_dot < leaf_len) {
        for (SIZE_T i = last_dot + 1U; i < leaf_len && ext_len < 3U; ++i) {
            char c = to_upper(leaf[i]);
            if (c == ' ' || c == '.') continue;
            if (!is_valid_83_char_strict(c)) c = '_';
            ext[ext_len++] = c;
        }
    }

    for (ULONG n = 1U; n <= 999999U; ++n) {
        char num_buf[8];
        SIZE_T nlen = 0U;
        ULONG tmp = n;
        while (tmp > 0U && nlen < 7U) {
            num_buf[nlen++] = (char)('0' + (tmp % 10U));
            tmp /= 10U;
        }
        SIZE_T suffix_len = 1U + nlen; /* '~' + digits */
        SIZE_T keep = (base_len + suffix_len <= 8U) ? base_len : (8U - suffix_len);

        uint8_t cand[11];
        for (int k = 0; k < 11; ++k) cand[k] = ' ';
        for (SIZE_T k = 0U; k < keep; ++k) cand[k] = (uint8_t)base[k];
        cand[keep] = '~';
        for (SIZE_T k = 0U; k < nlen; ++k) {
            cand[keep + 1U + k] = (uint8_t)num_buf[nlen - 1U - k];
        }
        cand[8]  = (uint8_t)ext[0];
        cand[9]  = (uint8_t)ext[1];
        cand[10] = (uint8_t)ext[2];

        FAT32_DIR_SCAN chk;
        NTSTATUS st = scan_dir_for_name(dir_head, cand, cbuf, &chk);
        if (!NT_SUCCESS(st)) return st;
        if (!chk.Found) {
            for (int k = 0; k < 11; ++k) out_83[k] = cand[k];
            return STATUS_SUCCESS;
        }
    }
    return FAT32_STATUS_DISK_FULL;
}

static NTSTATUS split_parent_and_leaf_lfn(PCSTR path, uint8_t *cbuf,
                                          ULONG *out_parent_cluster,
                                          char out_leaf[FAT32_MAX_LFN_SEGMENT + 1U],
                                          SIZE_T *out_leaf_len,
                                          BOOLEAN *out_is_root) {
    *out_is_root = FALSE;
    *out_parent_cluster = g_Vol.RootCluster;
    *out_leaf_len = 0U;
    out_leaf[0] = '\0';
    if (!g_Vol.Mounted || !path) return STATUS_INVALID_PARAMETER;

    while (*path == '\\' || *path == '/') path++;
    if (*path == '\0') {
        *out_is_root = TRUE;
        return STATUS_SUCCESS;
    }

    ULONG cur_cluster = g_Vol.RootCluster;
    ULONG depth = 0U;

    for (;;) {
        PCSTR seg = path;
        while (*path && *path != '\\' && *path != '/') path++;
        SIZE_T len = (SIZE_T)(path - seg);
        while (*path == '\\' || *path == '/') path++;

        if (len == 0U) {
            if (*path == '\0') break;
            continue;
        }
        depth++;
        if (depth > FAT32_MAX_LFN_DEPTH || !Fat32IsValidLfnSegment(seg, len)) {
            return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;
        }

        if (*path == '\0') {
            *out_parent_cluster = cur_cluster;
            for (SIZE_T i = 0U; i < len; ++i) out_leaf[i] = seg[i];
            out_leaf[len] = '\0';
            *out_leaf_len = len;
            return STATUS_SUCCESS;
        }

        FAT32_DIR_ENTRY ent;
        BOOLEAN found = FALSE;
        NTSTATUS st = scan_dir_for_lfn_or_83(cur_cluster, seg, len, cbuf, &ent, &found);
        if (!NT_SUCCESS(st)) return st;
        if (!found || !(ent.Attr & FAT_ATTR_DIRECTORY)) {
            return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;
        }
        ULONG next_c = entry_first_cluster(&ent);
        if (next_c == 0U) next_c = g_Vol.RootCluster;
        if (next_c < 2U || next_c > g_Vol.MaxCluster) {
            return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;
        }
        cur_cluster = next_c;
    }

    *out_is_root = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS scan_dir_lfn_for_write(ULONG dir_head, PCSTR target, SIZE_T target_len,
                                       ULONG slots_needed, uint8_t *cbuf,
                                       FAT32_LFN_WRITE_SCAN *out) {
    out->Found              = FALSE;
    out->FoundAbsIdx        = 0U;
    out->FoundCluster       = 0U;
    out->FoundIdx           = 0U;
    out->LfnStartAbsIdx     = 0U;
    out->LfnCount           = 0U;
    out->HasFreeRun         = FALSE;
    out->FreeRunStartAbsIdx = 0U;
    out->TotalSlots         = 0U;
    out->LastCluster        = dir_head;

    BOOLEAN has_83_target = Fat32IsValid83Segment(target, target_len);
    uint8_t target83[11];
    if (has_83_target) format_83_name(target, target_len, target83);

    ULONG count_per_cluster = g_Vol.ClusterBytes / sizeof(FAT32_DIR_ENTRY);
    ULONG cur = dir_head;
    ULONG guard = 0U;
    ULONG abs_idx = 0U;
    ULONG run_start = 0U;
    ULONG run_len = 0U;

    FAT32_LFN_ACCUM lfn_acc;
    lfn_accum_reset(&lfn_acc);
    ULONG cur_lfn_start = 0U;
    ULONG cur_lfn_count = 0U;

    while (cur >= 2U && cur <= g_Vol.MaxCluster && guard < 1024U) {
        out->LastCluster = cur;
        NTSTATUS st = read_cluster(cur, cbuf);
        if (!NT_SUCCESS(st)) return st;

        const FAT32_DIR_ENTRY *ents = (const FAT32_DIR_ENTRY *)cbuf;
        BOOLEAN end_of_dir = FALSE;
        for (ULONG i = 0U; i < count_per_cluster; ++i, ++abs_idx) {
            if (ents[i].Name[0] == 0x00U) {
                if (run_len == 0U) run_start = abs_idx;
                ULONG rem_in_cluster = count_per_cluster - i;
                if (!out->HasFreeRun && run_len + rem_in_cluster >= slots_needed) {
                    out->HasFreeRun         = TRUE;
                    out->FreeRunStartAbsIdx = run_start;
                }
                if (!out->HasFreeRun) {
                    /* Record run_start so caller can extend directory and use run_start */
                    out->FreeRunStartAbsIdx = run_start;
                }
                out->TotalSlots = abs_idx + rem_in_cluster;
                end_of_dir = TRUE;
                break;
            }
            if (ents[i].Name[0] == 0xE5U) {
                lfn_accum_reset(&lfn_acc);
                cur_lfn_count = 0U;
                if (run_len == 0U) run_start = abs_idx;
                run_len++;
                if (!out->HasFreeRun && run_len >= slots_needed) {
                    out->HasFreeRun         = TRUE;
                    out->FreeRunStartAbsIdx = run_start;
                }
                continue;
            }
            run_len = 0U;
            if (ents[i].Attr == FAT_ATTR_LFN) {
                const FAT32_LFN_ENTRY *le = (const FAT32_LFN_ENTRY *)&ents[i];
                if (le->Order & 0x40U) {
                    cur_lfn_start = abs_idx;
                    cur_lfn_count = 1U;
                } else if (cur_lfn_count > 0U) {
                    cur_lfn_count++;
                }
                lfn_accum_feed(&lfn_acc, le);
                continue;
            }
            BOOLEAN has_lfn = lfn_accum_finalize(&lfn_acc, &ents[i]);
            ULONG matched_lfn_start = has_lfn ? cur_lfn_start : abs_idx;
            ULONG matched_lfn_count = has_lfn ? cur_lfn_count : 0U;
            cur_lfn_count = 0U;

            if (ents[i].Attr & FAT_ATTR_VOLUME_ID) {
                continue;
            }
            BOOLEAN matched = FALSE;
            if (has_lfn && lfn_ci_eq_len(lfn_acc.Name, target, target_len)) {
                matched = TRUE;
            } else if (has_83_target && name83_eq(ents[i].Name, target83)) {
                matched = TRUE;
            }
            if (matched) {
                out->Found          = TRUE;
                out->FoundAbsIdx    = abs_idx;
                out->FoundCluster   = cur;
                out->FoundIdx       = i;
                out->FoundEnt       = ents[i];
                out->LfnStartAbsIdx = matched_lfn_start;
                out->LfnCount       = matched_lfn_count;
                return STATUS_SUCCESS;
            }
        }
        if (end_of_dir) break;
        out->TotalSlots = abs_idx;
        ULONG nxt = fat32_next_cluster(cur);
        if (nxt >= 0x0FFFFFF8U || nxt < 2U) {
            if (!out->HasFreeRun) {
                out->FreeRunStartAbsIdx = (run_len > 0U) ? run_start : abs_idx;
            }
            break;
        }
        cur = nxt;
        guard++;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS fat32_locate_dir_slot(ULONG dir_head, ULONG abs_idx,
                                      ULONG *out_cluster, ULONG *out_idx) {
    ULONG count_per_cluster = g_Vol.ClusterBytes / sizeof(FAT32_DIR_ENTRY);
    ULONG step = abs_idx / count_per_cluster;
    ULONG idx  = abs_idx % count_per_cluster;
    ULONG cur  = dir_head;
    for (ULONG s = 0U; s < step; ++s) {
        ULONG nxt = fat32_next_cluster(cur);
        if (nxt >= 0x0FFFFFF8U || nxt < 2U || nxt > g_Vol.MaxCluster) {
            return FAT32_STATUS_DATA_ERROR;
        }
        cur = nxt;
    }
    *out_cluster = cur;
    *out_idx     = idx;
    return STATUS_SUCCESS;
}

static void fat32_build_lfn_entries(PCSTR leaf, SIZE_T leaf_len,
                                    const uint8_t name83[11],
                                    uint8_t out_entries[][32],
                                    ULONG *out_lfn_count) {
    if (!fat32_needs_lfn_write(leaf, leaf_len)) {
        *out_lfn_count = 0U;
        return;
    }
    ULONG lfn_cnt = (ULONG)((leaf_len + 12U) / 13U);
    if (lfn_cnt > 20U) lfn_cnt = 20U;
    uint8_t csum = fat32_lfn_checksum(name83);

    for (ULONG seq = lfn_cnt; seq >= 1U; --seq) {
        ULONG out_idx = lfn_cnt - seq;
        FAT32_LFN_ENTRY *le = (FAT32_LFN_ENTRY *)out_entries[out_idx];
        for (SIZE_T b = 0U; b < 32U; ++b) out_entries[out_idx][b] = 0U;

        le->Order          = (uint8_t)(seq | ((seq == lfn_cnt) ? 0x40U : 0x00U));
        le->Attr           = FAT_ATTR_LFN;
        le->Type           = 0x00U;
        le->Checksum       = csum;
        le->FirstClusterLow = 0x0000U;

        SIZE_T base_pos = (SIZE_T)(seq - 1U) * 13U;
        for (SIZE_T c = 0U; c < 13U; ++c) {
            SIZE_T pos = base_pos + c;
            uint16_t ch;
            if (pos < leaf_len)       ch = (uint16_t)(unsigned char)leaf[pos];
            else if (pos == leaf_len) ch = 0x0000U;
            else                      ch = 0xFFFFU;

            if (c < 5U)       le->Name1[c]       = ch;
            else if (c < 11U) le->Name2[c - 5U]  = ch;
            else              le->Name3[c - 11U] = ch;
        }
    }
    *out_lfn_count = lfn_cnt;
}

static NTSTATUS fat32_write_dir_slot_run(ULONG dir_head, ULONG start_abs_idx,
                                         const uint8_t entries[][32], ULONG count,
                                         uint8_t *cbuf) {
    ULONG count_per_cluster = g_Vol.ClusterBytes / sizeof(FAT32_DIR_ENTRY);
    ULONG written = 0U;
    while (written < count) {
        ULONG cur_c = 0U, cur_i = 0U;
        NTSTATUS st = fat32_locate_dir_slot(dir_head, start_abs_idx + written, &cur_c, &cur_i);
        if (!NT_SUCCESS(st)) return st;
        st = read_cluster(cur_c, cbuf);
        if (!NT_SUCCESS(st)) return st;

        while (written < count && cur_i < count_per_cluster) {
            uint8_t *dst = cbuf + cur_i * 32U;
            for (SIZE_T b = 0U; b < 32U; ++b) dst[b] = entries[written][b];
            written++;
            cur_i++;
        }
        st = write_cluster(cur_c, cbuf);
        if (!NT_SUCCESS(st)) return st;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS fat32_mark_dir_slot_run_deleted(ULONG dir_head, ULONG start_abs_idx,
                                                ULONG count, uint8_t *cbuf) {
    ULONG count_per_cluster = g_Vol.ClusterBytes / sizeof(FAT32_DIR_ENTRY);
    ULONG done = 0U;
    while (done < count) {
        ULONG cur_c = 0U, cur_i = 0U;
        NTSTATUS st = fat32_locate_dir_slot(dir_head, start_abs_idx + done, &cur_c, &cur_i);
        if (!NT_SUCCESS(st)) return st;
        st = read_cluster(cur_c, cbuf);
        if (!NT_SUCCESS(st)) return st;

        while (done < count && cur_i < count_per_cluster) {
            cbuf[cur_i * 32U] = 0xE5U;
            done++;
            cur_i++;
        }
        st = write_cluster(cur_c, cbuf);
        if (!NT_SUCCESS(st)) return st;
    }
    return STATUS_SUCCESS;
}

/* =========================================================================
 * Milestone 18 + 25: Full-Volume Bounded Writable FAT32 Operations
 * ========================================================================= */
NTSTATUS Fat32WriteWholeFile(PCSTR path, const uint8_t *data, SIZE_T size, ULONG disposition) {
    if (!g_Vol.Mounted || !path) return STATUS_INVALID_PARAMETER;
    if (size > 0U && !data) return STATUS_INVALID_PARAMETER;
    /* Dispositions: CREATE_NEW(1), CREATE_ALWAYS(2), OPEN_EXISTING(3), OPEN_ALWAYS(4), TRUNCATE_EXISTING(5) */
    if (disposition < 1U || disposition > 5U) {
        return FAT32_STATUS_NOT_SUPPORTED;
    }
    if (size > FAT32_MAX_WRITE_FILE_BYTES) {
        return FAT32_STATUS_DISK_FULL;
    }

    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;

    ULONG dir_head = 0U;
    char leaf[FAT32_MAX_LFN_SEGMENT + 1U];
    SIZE_T leaf_len = 0U;
    BOOLEAN is_root = FALSE;
    NTSTATUS st = split_parent_and_leaf_lfn(path, cbuf, &dir_head, leaf, &leaf_len, &is_root);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }
    if (is_root) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return STATUS_ACCESS_DENIED;
    }

    BOOLEAN needs_lfn = fat32_needs_lfn_write(leaf, leaf_len);
    ULONG slots_needed = needs_lfn ? (ULONG)((leaf_len + 12U) / 13U) + 1U : 1U;

    FAT32_LFN_WRITE_SCAN scan;
    st = scan_dir_lfn_for_write(dir_head, leaf, leaf_len, slots_needed, cbuf, &scan);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }
    if (scan.Found && (scan.FoundEnt.Attr & FAT_ATTR_DIRECTORY)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return STATUS_ACCESS_DENIED;
    }
    if (disposition == 1U && scan.Found) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return FAT32_STATUS_OBJECT_NAME_COLLISION;
    }
    if ((disposition == 3U || disposition == 5U) && !scan.Found) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    uint8_t name83[11];
    if (scan.Found) {
        for (int k = 0; k < 11; ++k) name83[k] = scan.FoundEnt.Name[k];
    } else {
        st = fat32_generate_unique_83(dir_head, leaf, leaf_len, cbuf, name83);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return st;
        }
    }

    ULONG old_first_cluster = scan.Found ? entry_first_cluster(&scan.FoundEnt) : 0U;

    /* Allocate and write new data chain BEFORE modifying directory entry */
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
                fat32_free_chain_nofault(new_clusters[0]);
                ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
                return st;
            }
        }
    }

    ULONG new_first = (needed_clusters > 0U) ? new_clusters[0] : 0U;
    ULONG ext_dir_cluster = 0U;

    if (scan.Found) {
        /* Overwrite existing 8.3 entry in place, preserving its LFN entries untouched */
        st = read_cluster(scan.FoundCluster, cbuf);
        if (!NT_SUCCESS(st)) {
            if (needed_clusters > 0U) fat32_free_chain_nofault(new_clusters[0]);
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return st;
        }
        FAT32_DIR_ENTRY *ents = (FAT32_DIR_ENTRY *)cbuf;
        init_dir_entry(&ents[scan.FoundIdx], name83, FAT_ATTR_ARCHIVE, new_first, (ULONG)size);
        st = write_cluster(scan.FoundCluster, cbuf);
        if (!NT_SUCCESS(st)) {
            if (needed_clusters > 0U) fat32_free_chain_nofault(new_clusters[0]);
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return st;
        }
    } else {
        if (!scan.HasFreeRun) {
            st = fat32_extend_dir(scan.LastCluster, cbuf, &ext_dir_cluster);
            if (!NT_SUCCESS(st)) {
                if (needed_clusters > 0U) fat32_free_chain_nofault(new_clusters[0]);
                ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
                return st;
            }
        }
        uint8_t slot_buf[FAT32_MAX_LFN_SLOTS][32];
        ULONG lfn_cnt = 0U;
        fat32_build_lfn_entries(leaf, leaf_len, name83, slot_buf, &lfn_cnt);
        init_dir_entry((FAT32_DIR_ENTRY *)slot_buf[lfn_cnt], name83, FAT_ATTR_ARCHIVE, new_first, (ULONG)size);

        st = fat32_write_dir_slot_run(dir_head, scan.FreeRunStartAbsIdx, slot_buf, lfn_cnt + 1U, cbuf);
        if (!NT_SUCCESS(st)) {
            if (ext_dir_cluster >= 2U) fat32_unlink_dir_ext_nofault(scan.LastCluster, ext_dir_cluster);
            if (needed_clusters > 0U) fat32_free_chain_nofault(new_clusters[0]);
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return st;
        }
    }

    if (scan.Found && old_first_cluster >= 2U) {
        fat32_free_chain_nofault(old_first_cluster);
    }

    st = fat32_update_fsinfo();
    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
    return st;
}

NTSTATUS Fat32GetAttributes(PCSTR path, ULONG *out_attr, ULONG *out_size) {
    if (!g_Vol.Mounted || !path) return STATUS_INVALID_PARAMETER;
    FAT32_DIR_ENTRY ent;
    BOOLEAN is_root = FALSE;
    NTSTATUS st = resolve_path_lfn(path, &ent, &is_root);
    if (!NT_SUCCESS(st)) return st;
    if (is_root) {
        if (out_attr) *out_attr = FAT32_ATTR_DIRECTORY;
        if (out_size) *out_size = 0U;
        return STATUS_SUCCESS;
    }
    if (out_attr) {
        ULONG a = (ULONG)(ent.Attr & 0x3FU);
        *out_attr = (a != 0U) ? a : 0x80U; /* FILE_ATTRIBUTE_NORMAL */
    }
    if (out_size) *out_size = ent.FileSize;
    return STATUS_SUCCESS;
}

NTSTATUS Fat32CreateDirectory(PCSTR path) {
    if (!g_Vol.Mounted || !path) return STATUS_INVALID_PARAMETER;
    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;

    ULONG parent_c = 0U;
    char leaf[FAT32_MAX_LFN_SEGMENT + 1U];
    SIZE_T leaf_len = 0U;
    BOOLEAN is_root = FALSE;
    NTSTATUS st = split_parent_and_leaf_lfn(path, cbuf, &parent_c, leaf, &leaf_len, &is_root);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }
    if (is_root) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return FAT32_STATUS_OBJECT_NAME_COLLISION;
    }

    BOOLEAN needs_lfn = fat32_needs_lfn_write(leaf, leaf_len);
    ULONG slots_needed = needs_lfn ? (ULONG)((leaf_len + 12U) / 13U) + 1U : 1U;

    FAT32_LFN_WRITE_SCAN scan;
    st = scan_dir_lfn_for_write(parent_c, leaf, leaf_len, slots_needed, cbuf, &scan);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }
    if (scan.Found) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return FAT32_STATUS_OBJECT_NAME_COLLISION;
    }

    uint8_t name83[11];
    st = fat32_generate_unique_83(parent_c, leaf, leaf_len, cbuf, name83);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }

    ULONG dir_c[1];
    st = fat32_alloc_chain(1U, dir_c);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }

    /* Initialize zeroed directory cluster with FAT32-compliant '.' and '..' entries */
    for (ULONG b = 0; b < g_Vol.ClusterBytes; ++b) cbuf[b] = 0U;
    FAT32_DIR_ENTRY *dents = (FAT32_DIR_ENTRY *)cbuf;
    static const uint8_t kDot83[11]    = { '.', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' };
    static const uint8_t kDotDot83[11] = { '.', '.', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' };
    /* Per FAT32 spec (enforced by fsck.fat): '..' FirstCluster MUST be 0 when parent is RootCluster */
    ULONG dotdot_c = (parent_c == g_Vol.RootCluster) ? 0U : parent_c;
    init_dir_entry(&dents[0], kDot83,    FAT_ATTR_DIRECTORY, dir_c[0], 0U);
    init_dir_entry(&dents[1], kDotDot83, FAT_ATTR_DIRECTORY, dotdot_c, 0U);

    st = write_cluster(dir_c[0], cbuf);
    if (!NT_SUCCESS(st)) {
        fat32_free_chain_nofault(dir_c[0]);
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }

    ULONG ext_cluster = 0U;
    if (!scan.HasFreeRun) {
        st = fat32_extend_dir(scan.LastCluster, cbuf, &ext_cluster);
        if (!NT_SUCCESS(st)) {
            fat32_free_chain_nofault(dir_c[0]);
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return st;
        }
    }

    uint8_t slot_buf[FAT32_MAX_LFN_SLOTS][32];
    ULONG lfn_cnt = 0U;
    fat32_build_lfn_entries(leaf, leaf_len, name83, slot_buf, &lfn_cnt);
    init_dir_entry((FAT32_DIR_ENTRY *)slot_buf[lfn_cnt], name83, FAT_ATTR_DIRECTORY, dir_c[0], 0U);

    st = fat32_write_dir_slot_run(parent_c, scan.FreeRunStartAbsIdx, slot_buf, lfn_cnt + 1U, cbuf);
    if (!NT_SUCCESS(st)) {
        if (ext_cluster >= 2U) fat32_unlink_dir_ext_nofault(scan.LastCluster, ext_cluster);
        fat32_free_chain_nofault(dir_c[0]);
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }

    st = fat32_update_fsinfo();
    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
    return st;
}

NTSTATUS Fat32RemoveDirectory(PCSTR path) {
    if (!g_Vol.Mounted || !path) return STATUS_INVALID_PARAMETER;
    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;

    ULONG parent_c = 0U;
    char leaf[FAT32_MAX_LFN_SEGMENT + 1U];
    SIZE_T leaf_len = 0U;
    BOOLEAN is_root = FALSE;
    NTSTATUS st = split_parent_and_leaf_lfn(path, cbuf, &parent_c, leaf, &leaf_len, &is_root);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }
    if (is_root) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return STATUS_ACCESS_DENIED;
    }

    FAT32_LFN_WRITE_SCAN scan;
    st = scan_dir_lfn_for_write(parent_c, leaf, leaf_len, 1U, cbuf, &scan);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }
    if (!scan.Found) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    if (!(scan.FoundEnt.Attr & FAT_ATTR_DIRECTORY)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return FAT32_STATUS_NOT_A_DIRECTORY;
    }

    /* Check that directory contains no active entries other than '.' and '..' */
    ULONG dir_head = entry_first_cluster(&scan.FoundEnt);
    ULONG count_per_cluster = g_Vol.ClusterBytes / sizeof(FAT32_DIR_ENTRY);
    ULONG cur = dir_head;
    ULONG guard = 0U;
    while (cur >= 2U && cur <= g_Vol.MaxCluster && guard < 1024U) {
        st = read_cluster(cur, cbuf);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return st;
        }
        const FAT32_DIR_ENTRY *ents = (const FAT32_DIR_ENTRY *)cbuf;
        BOOLEAN end_of_dir = FALSE;
        for (ULONG i = 0; i < count_per_cluster; ++i) {
            if (ents[i].Name[0] == 0x00U) { end_of_dir = TRUE; break; }
            if (ents[i].Name[0] == 0xE5U || ents[i].Attr == FAT_ATTR_LFN ||
                (ents[i].Attr & FAT_ATTR_VOLUME_ID)) {
                continue;
            }
            if (is_dot_or_dotdot_83(ents[i].Name)) continue;
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return FAT32_STATUS_DIRECTORY_NOT_EMPTY;
        }
        if (end_of_dir) break;
        ULONG nxt = fat32_next_cluster(cur);
        if (nxt >= 0x0FFFFFF8U || nxt < 2U) break;
        cur = nxt;
        guard++;
    }

    /* Mark parent LFN + 8.3 entries 0xE5 FIRST (zero orphaned LFN entries) */
    ULONG del_start = (scan.LfnCount > 0U) ? scan.LfnStartAbsIdx : scan.FoundAbsIdx;
    ULONG del_count = scan.LfnCount + 1U;
    st = fat32_mark_dir_slot_run_deleted(parent_c, del_start, del_count, cbuf);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }

    if (dir_head >= 2U && dir_head != g_Vol.RootCluster) {
        fat32_free_chain_nofault(dir_head);
    }
    st = fat32_update_fsinfo();
    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
    return st;
}

NTSTATUS Fat32DeleteFile(PCSTR path) {
    if (!g_Vol.Mounted || !path) return STATUS_INVALID_PARAMETER;
    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;

    ULONG parent_c = 0U;
    char leaf[FAT32_MAX_LFN_SEGMENT + 1U];
    SIZE_T leaf_len = 0U;
    BOOLEAN is_root = FALSE;
    NTSTATUS st = split_parent_and_leaf_lfn(path, cbuf, &parent_c, leaf, &leaf_len, &is_root);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }
    if (is_root) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return STATUS_ACCESS_DENIED;
    }

    FAT32_LFN_WRITE_SCAN scan;
    st = scan_dir_lfn_for_write(parent_c, leaf, leaf_len, 1U, cbuf, &scan);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }
    if (!scan.Found) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    if (scan.FoundEnt.Attr & FAT_ATTR_DIRECTORY) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return STATUS_ACCESS_DENIED;
    }

    ULONG file_head = entry_first_cluster(&scan.FoundEnt);

    /* Unlink LFN + 8.3 entries FIRST (zero orphaned LFN entries); free chain after persist */
    ULONG del_start = (scan.LfnCount > 0U) ? scan.LfnStartAbsIdx : scan.FoundAbsIdx;
    ULONG del_count = scan.LfnCount + 1U;
    st = fat32_mark_dir_slot_run_deleted(parent_c, del_start, del_count, cbuf);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }

    if (file_head >= 2U) {
        fat32_free_chain_nofault(file_head);
    }
    st = fat32_update_fsinfo();
    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
    return st;
}

static BOOLEAN path_is_same_ci(PCSTR a, PCSTR b) {
    while (*a && *b) {
        char ca = (*a == '/') ? '\\' : to_upper(*a);
        char cb = (*b == '/') ? '\\' : to_upper(*b);
        if (ca != cb) return FALSE;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0') ? TRUE : FALSE;
}

static BOOLEAN path_is_descendant_ci(PCSTR ancestor, PCSTR candidate) {
    while (*ancestor && *candidate) {
        char ca = (*ancestor == '/') ? '\\' : to_upper(*ancestor);
        char cb = (*candidate == '/') ? '\\' : to_upper(*candidate);
        if (ca != cb) return FALSE;
        ancestor++; candidate++;
    }
    if (*ancestor != '\0') return FALSE;
    return (*candidate == '\\' || *candidate == '/') ? TRUE : FALSE;
}

static NTSTATUS fat32_update_dotdot(ULONG dir_cluster, ULONG new_parent_cluster, uint8_t *cbuf) {
    NTSTATUS st = read_cluster(dir_cluster, cbuf);
    if (!NT_SUCCESS(st)) return st;
    FAT32_DIR_ENTRY *ents = (FAT32_DIR_ENTRY *)cbuf;
    ULONG count = g_Vol.ClusterBytes / sizeof(FAT32_DIR_ENTRY);
    static const uint8_t kDotDot83[11] = { '.', '.', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' };
    ULONG val = (new_parent_cluster == g_Vol.RootCluster) ? 0U : new_parent_cluster;
    for (ULONG i = 0; i < count && i < 4U; ++i) {
        if (name83_eq(ents[i].Name, kDotDot83) && (ents[i].Attr & FAT_ATTR_DIRECTORY)) {
            ents[i].FirstClusterHigh = (uint16_t)((val >> 16) & 0xFFFFU);
            ents[i].FirstClusterLow  = (uint16_t)(val & 0xFFFFU);
            return write_cluster(dir_cluster, cbuf);
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS Fat32MovePath(PCSTR src_path, PCSTR dst_path, ULONG flags) {
    if (!g_Vol.Mounted || !src_path || !dst_path) return STATUS_INVALID_PARAMETER;
    if ((flags & ~FAT32_MOVE_REPLACE_EXISTING) != 0U) return FAT32_STATUS_NOT_SUPPORTED;

    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;

    ULONG src_parent = 0U, dst_parent = 0U;
    uint8_t src_leaf[11], dst_leaf[11];
    BOOLEAN src_root = FALSE, dst_root = FALSE;

    NTSTATUS st = split_parent_and_leaf(src_path, cbuf, &src_parent, src_leaf, &src_root);
    if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cbuf, FAT_POOL_TAG); return st; }
    st = split_parent_and_leaf(dst_path, cbuf, &dst_parent, dst_leaf, &dst_root);
    if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cbuf, FAT_POOL_TAG); return st; }
    if (src_root || dst_root) { ExFreePoolWithTag(cbuf, FAT_POOL_TAG); return STATUS_ACCESS_DENIED; }

    FAT32_DIR_SCAN src_scan;
    st = scan_dir_for_name(src_parent, src_leaf, cbuf, &src_scan);
    if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cbuf, FAT_POOL_TAG); return st; }
    if (!src_scan.Found) { ExFreePoolWithTag(cbuf, FAT_POOL_TAG); return STATUS_OBJECT_NAME_NOT_FOUND; }

    /* Same canonical path: verify source exists (done) and succeed as no-op */
    if (path_is_same_ci(src_path, dst_path) ||
        (src_parent == dst_parent && name83_eq(src_leaf, dst_leaf))) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return STATUS_SUCCESS;
    }

    BOOLEAN src_is_dir = ((src_scan.FoundEnt.Attr & FAT_ATTR_DIRECTORY) != 0U) ? TRUE : FALSE;
    if (src_is_dir && path_is_descendant_ci(src_path, dst_path)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return STATUS_INVALID_PARAMETER;
    }

    FAT32_DIR_SCAN dst_scan;
    st = scan_dir_for_name(dst_parent, dst_leaf, cbuf, &dst_scan);
    if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cbuf, FAT_POOL_TAG); return st; }

    if (dst_scan.Found) {
        if ((flags & FAT32_MOVE_REPLACE_EXISTING) == 0U) {
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return FAT32_STATUS_OBJECT_NAME_COLLISION;
        }
        /* Standard Win32: never overwrite a directory or replace a file with a directory */
        if (src_is_dir || (dst_scan.FoundEnt.Attr & FAT_ATTR_DIRECTORY)) {
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return STATUS_ACCESS_DENIED;
        }
    }

    ULONG src_head     = entry_first_cluster(&src_scan.FoundEnt);
    ULONG old_dst_head = dst_scan.Found ? entry_first_cluster(&dst_scan.FoundEnt) : 0U;

    /* Fast atomic path 1: same directory rename with no collision */
    if (src_parent == dst_parent && !dst_scan.Found) {
        st = read_cluster(src_scan.FoundCluster, cbuf);
        if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cbuf, FAT_POOL_TAG); return st; }
        FAT32_DIR_ENTRY *ents = (FAT32_DIR_ENTRY *)cbuf;
        for (int i = 0; i < 11; ++i) ents[src_scan.FoundIdx].Name[i] = dst_leaf[i];
        st = write_cluster(src_scan.FoundCluster, cbuf);
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }

    /* Fast atomic path 2: same directory & same cluster replace-existing */
    if (src_parent == dst_parent && dst_scan.Found && src_scan.FoundCluster == dst_scan.FoundCluster) {
        st = read_cluster(src_scan.FoundCluster, cbuf);
        if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cbuf, FAT_POOL_TAG); return st; }
        FAT32_DIR_ENTRY *ents = (FAT32_DIR_ENTRY *)cbuf;
        FAT32_DIR_ENTRY moved = src_scan.FoundEnt;
        for (int i = 0; i < 11; ++i) moved.Name[i] = dst_leaf[i];
        ents[dst_scan.FoundIdx] = moved;
        ents[src_scan.FoundIdx].Name[0] = 0xE5U;
        st = write_cluster(src_scan.FoundCluster, cbuf);
        if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cbuf, FAT_POOL_TAG); return st; }
        NTSTATUS fst = STATUS_SUCCESS;
        if (old_dst_head >= 2U && old_dst_head != src_head) {
            fat32_free_chain_nofault(old_dst_head);
            fst = fat32_update_fsinfo();
        }
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return fst;
    }

    /* General path: different cluster or cross-directory move (with full rollback) */
    ULONG target_cluster = dst_scan.Found ? dst_scan.FoundCluster : dst_scan.FreeCluster;
    ULONG target_idx     = dst_scan.Found ? dst_scan.FoundIdx     : dst_scan.FreeIdx;
    ULONG ext_cluster    = 0U;
    if (!dst_scan.Found && !dst_scan.HasFree) {
        st = fat32_extend_dir(dst_scan.LastCluster, cbuf, &ext_cluster);
        if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cbuf, FAT_POOL_TAG); return st; }
        target_cluster = ext_cluster;
        target_idx     = 0U;
    }

    st = read_cluster(target_cluster, cbuf);
    if (!NT_SUCCESS(st)) {
        if (ext_cluster >= 2U) fat32_unlink_dir_ext_nofault(dst_scan.LastCluster, ext_cluster);
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }
    FAT32_DIR_ENTRY *dents = (FAT32_DIR_ENTRY *)cbuf;
    FAT32_DIR_ENTRY saved_dst_slot = dents[target_idx];
    FAT32_DIR_ENTRY moved = src_scan.FoundEnt;
    for (int i = 0; i < 11; ++i) moved.Name[i] = dst_leaf[i];
    dents[target_idx] = moved;
    st = write_cluster(target_cluster, cbuf);
    if (!NT_SUCCESS(st)) {
        if (ext_cluster >= 2U) fat32_unlink_dir_ext_nofault(dst_scan.LastCluster, ext_cluster);
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }

    /* Update '..' inside moved subdirectory when parent changes */
    BOOLEAN updated_dotdot = FALSE;
    if (src_is_dir && src_parent != dst_parent && src_head >= 2U) {
        st = fat32_update_dotdot(src_head, dst_parent, cbuf);
        if (!NT_SUCCESS(st)) {
            ULONG saved_fi = g_Fat32InjectWriteFailCountdown;
            g_Fat32InjectWriteFailCountdown = 0U;
            if (NT_SUCCESS(read_cluster(target_cluster, cbuf))) {
                ((FAT32_DIR_ENTRY *)cbuf)[target_idx] = saved_dst_slot;
                (void)write_cluster(target_cluster, cbuf);
            }
            if (ext_cluster >= 2U) fat32_unlink_dir_ext_nofault(dst_scan.LastCluster, ext_cluster);
            g_Fat32InjectWriteFailCountdown = saved_fi;
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return st;
        }
        updated_dotdot = TRUE;
    }

    /* Unlink source entry */
    st = read_cluster(src_scan.FoundCluster, cbuf);
    if (NT_SUCCESS(st)) {
        ((FAT32_DIR_ENTRY *)cbuf)[src_scan.FoundIdx].Name[0] = 0xE5U;
        st = write_cluster(src_scan.FoundCluster, cbuf);
    }
    if (!NT_SUCCESS(st)) {
        ULONG saved_fi = g_Fat32InjectWriteFailCountdown;
        g_Fat32InjectWriteFailCountdown = 0U;
        if (updated_dotdot) (void)fat32_update_dotdot(src_head, src_parent, cbuf);
        if (NT_SUCCESS(read_cluster(target_cluster, cbuf))) {
            ((FAT32_DIR_ENTRY *)cbuf)[target_idx] = saved_dst_slot;
            (void)write_cluster(target_cluster, cbuf);
        }
        if (ext_cluster >= 2U) fat32_unlink_dir_ext_nofault(dst_scan.LastCluster, ext_cluster);
        g_Fat32InjectWriteFailCountdown = saved_fi;
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return st;
    }

    if (dst_scan.Found && old_dst_head >= 2U && old_dst_head != src_head) {
        fat32_free_chain_nofault(old_dst_head);
    }
    NTSTATUS fst = STATUS_SUCCESS;
    if (dst_scan.Found || ext_cluster >= 2U) {
        fst = fat32_update_fsinfo();
    }
    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
    return fst;
}

NTSTATUS Fat32EnumDirectory(PCSTR dir_path, PCSTR pattern,
                            FAT32_ENUM_ENTRY *out_entries, ULONG max_entries,
                            ULONG *out_count) {
    if (!g_Vol.Mounted || !dir_path || !pattern || !out_count) return STATUS_INVALID_PARAMETER;
    *out_count = 0U;

    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;

    FAT32_DIR_ENTRY dir_ent;
    BOOLEAN is_root = FALSE;
    NTSTATUS st = resolve_path_lfn_buf(dir_path, cbuf, &dir_ent, &is_root);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;
    }
    if (!is_root && !(dir_ent.Attr & FAT_ATTR_DIRECTORY)) {
        ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
        return FAT32_STATUS_OBJECT_PATH_NOT_FOUND;
    }

    ULONG cluster = is_root ? g_Vol.RootCluster : entry_first_cluster(&dir_ent);
    ULONG count_per_cluster = g_Vol.ClusterBytes / sizeof(FAT32_DIR_ENTRY);
    ULONG found = 0U;
    ULONG guard = 0U;

    FAT32_LFN_ACCUM lfn_acc;
    lfn_accum_reset(&lfn_acc);

    while (cluster >= 2U && cluster <= g_Vol.MaxCluster && guard < 1024U) {
        st = read_cluster(cluster, cbuf);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return st;
        }
        const FAT32_DIR_ENTRY *ents = (const FAT32_DIR_ENTRY *)cbuf;
        BOOLEAN end_of_dir = FALSE;
        for (ULONG i = 0; i < count_per_cluster; ++i) {
            if (ents[i].Name[0] == 0x00U) { end_of_dir = TRUE; break; }
            if (ents[i].Name[0] == 0xE5U) {
                lfn_accum_reset(&lfn_acc);
                continue;
            }
            if (ents[i].Attr == FAT_ATTR_LFN) {
                lfn_accum_feed(&lfn_acc, (const FAT32_LFN_ENTRY *)&ents[i]);
                continue;
            }
            BOOLEAN has_lfn = lfn_accum_finalize(&lfn_acc, &ents[i]);
            if (ents[i].Attr & FAT_ATTR_VOLUME_ID) {
                continue;
            }
            char disp[13];
            format_display_83(ents[i].Name, disp);
            const char *long_disp = has_lfn ? lfn_acc.Name : disp;
            if (!Fat32MatchWildcard(pattern, long_disp) && !Fat32MatchWildcard(pattern, disp)) {
                continue;
            }
            if (out_entries && found < max_entries) {
                SIZE_T k = 0U;
                while (disp[k] && k < 12U) {
                    out_entries[found].Name[k] = disp[k];
                    k++;
                }
                out_entries[found].Name[k] = '\0';
                SIZE_T lk = 0U;
                while (long_disp[lk] && lk < 255U) {
                    out_entries[found].LongName[lk] = long_disp[lk];
                    lk++;
                }
                out_entries[found].LongName[lk] = '\0';
                uint8_t a = (uint8_t)(ents[i].Attr & 0x3FU);
                out_entries[found].Attr     = (a != 0U) ? a : 0x80U;
                out_entries[found].Reserved = 0U;
                out_entries[found].FileSize = (ents[i].Attr & FAT_ATTR_DIRECTORY) ? 0U : ents[i].FileSize;
                found++;
            }
        }
        if (end_of_dir || found >= max_entries) break;
        ULONG nxt = fat32_next_cluster(cluster);
        if (nxt >= 0x0FFFFFF8U || nxt < 2U) break;
        cluster = nxt;
        guard++;
    }

    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
    *out_count = found;
    return STATUS_SUCCESS;
}

/* =========================================================================
 * Milestone 47: Streaming Range Reader for Large (>2 MiB .. >=34 MiB) Files
 * ========================================================================= */
NTSTATUS Fat32OpenReadFile(PCSTR path, FAT32_READ_HANDLE *out_handle) {
    if (!g_Vol.Mounted || !path || !out_handle) return STATUS_INVALID_PARAMETER;

    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;

    FAT32_DIR_ENTRY ent;
    BOOLEAN is_root = FALSE;
    NTSTATUS st = resolve_path_lfn_buf(path, cbuf, &ent, &is_root);
    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
    if (!NT_SUCCESS(st)) return st;
    if (is_root || (ent.Attr & FAT_ATTR_DIRECTORY)) {
        return FAT32_STATUS_FILE_IS_A_DIRECTORY;
    }

    ULONG first_c = entry_first_cluster(&ent);
    if (ent.FileSize > 0U && (first_c < 2U || first_c > g_Vol.MaxCluster)) {
        return FAT32_STATUS_DATA_ERROR;
    }

    out_handle->FirstCluster    = first_c;
    out_handle->FileSize        = ent.FileSize;
    out_handle->CurCluster      = first_c;
    out_handle->CurClusterIndex = 0U;
    out_handle->ClusterBytes    = g_Vol.ClusterBytes;
    return STATUS_SUCCESS;
}

NTSTATUS Fat32ReadFileRange(FAT32_READ_HANDLE *handle, ULONG offset,
                            void *dst, ULONG length, ULONG *out_read) {
    if (!g_Vol.Mounted || !handle || !out_read) return STATUS_INVALID_PARAMETER;
    *out_read = 0U;
    if (length == 0U || offset >= handle->FileSize) {
        return STATUS_SUCCESS;
    }
    if (!dst) return STATUS_INVALID_PARAMETER;

    ULONG to_read = handle->FileSize - offset;
    if (to_read > length) to_read = length;
    if (to_read == 0U) return STATUS_SUCCESS;

    if (handle->FirstCluster < 2U || handle->FirstCluster > g_Vol.MaxCluster ||
        g_Vol.ClusterBytes == 0U) {
        return FAT32_STATUS_DATA_ERROR;
    }

    ULONG target_idx = offset / g_Vol.ClusterBytes;
    ULONG in_cluster_off = offset % g_Vol.ClusterBytes;

    if (handle->CurCluster < 2U || handle->CurCluster > g_Vol.MaxCluster ||
        target_idx < handle->CurClusterIndex) {
        handle->CurCluster      = handle->FirstCluster;
        handle->CurClusterIndex = 0U;
    }

    while (handle->CurClusterIndex < target_idx) {
        ULONG nxt = fat32_next_cluster(handle->CurCluster);
        if (nxt >= 0x0FFFFFF8U || nxt < 2U || nxt > g_Vol.MaxCluster) {
            return FAT32_STATUS_DATA_ERROR;
        }
        handle->CurCluster = nxt;
        handle->CurClusterIndex++;
    }

    uint8_t *cbuf = (uint8_t *)ExAllocatePoolWithTag(g_Vol.ClusterBytes, FAT_POOL_TAG);
    if (!cbuf) return STATUS_NO_MEMORY;

    uint8_t *out = (uint8_t *)dst;
    ULONG copied = 0U;
    while (copied < to_read) {
        if (handle->CurCluster < 2U || handle->CurCluster > g_Vol.MaxCluster) {
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return FAT32_STATUS_DATA_ERROR;
        }
        NTSTATUS st = read_cluster(handle->CurCluster, cbuf);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
            return st;
        }
        ULONG avail = g_Vol.ClusterBytes - in_cluster_off;
        ULONG chunk = (to_read - copied < avail) ? (to_read - copied) : avail;
        for (ULONG i = 0; i < chunk; ++i) {
            out[copied + i] = cbuf[in_cluster_off + i];
        }
        copied += chunk;
        in_cluster_off = 0U;
        if (copied < to_read) {
            ULONG nxt = fat32_next_cluster(handle->CurCluster);
            if (nxt >= 0x0FFFFFF8U || nxt < 2U || nxt > g_Vol.MaxCluster) {
                ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
                return FAT32_STATUS_DATA_ERROR;
            }
            handle->CurCluster = nxt;
            handle->CurClusterIndex++;
        }
    }

    ExFreePoolWithTag(cbuf, FAT_POOL_TAG);
    *out_read = copied;
    return STATUS_SUCCESS;
}

NTSTATUS Fat32MountBlockDev(APEX_BLOCK_DEV *bdev) {
    if (!bdev || !bdev->ReadSectors || bdev->SectorSize != 512U) {
        return STATUS_INVALID_PARAMETER;
    }
    uint8_t boot_sec[512];
    NTSTATUS st = bdev->ReadSectors(bdev->Context, 0ULL, 1U, boot_sec);
    if (!NT_SUCCESS(st) || boot_sec[510] != 0x55U || boot_sec[511] != 0xAAU) {
        return STATUS_UNSUCCESSFUL;
    }
    const FAT32_BPB *bpb = (const FAT32_BPB *)boot_sec;
    if (bpb->BytesPerSector != 512U || bpb->FatSize32 == 0U || bpb->SectorsPerCluster == 0U) {
        return STATUS_UNSUCCESSFUL;
    }
    if (!g_HasSavedPrimaryVol) {
        g_SavedPrimaryVol = g_Vol;
        g_HasSavedPrimaryVol = TRUE;
    }
    g_Vol.StorageDevice     = NULL;
    g_Vol.ExtBdev           = bdev;
    g_Vol.BytesPerSector    = bpb->BytesPerSector;
    g_Vol.SectorsPerCluster = bpb->SectorsPerCluster;
    g_Vol.ClusterBytes      = bpb->BytesPerSector * bpb->SectorsPerCluster;
    g_Vol.FatStartLba       = bpb->ReservedSectors;
    g_Vol.NumFats           = bpb->NumFats;
    g_Vol.FatSize32         = bpb->FatSize32;
    g_Vol.DataStartLba      = bpb->ReservedSectors + ((ULONG)bpb->NumFats * bpb->FatSize32);
    ULONG vol_total_secs    = (bpb->TotalSectors32 != 0U) ? bpb->TotalSectors32 : (ULONG)bpb->TotalSectors16;
    g_Vol.TotalSectors      = vol_total_secs;
    {
        ULONG data_secs = (vol_total_secs > g_Vol.DataStartLba)
                        ? (vol_total_secs - g_Vol.DataStartLba) : 0U;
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
    return STATUS_SUCCESS;
}

void Fat32RestorePrimaryVolume(void) {
    if (g_Vol.ExtBdev != NULL && g_Vol.ExtBdev->Flush != NULL) {
        (void)g_Vol.ExtBdev->Flush(g_Vol.ExtBdev->Context);
    }
    if (g_HasSavedPrimaryVol) {
        g_Vol = g_SavedPrimaryVol;
        g_HasSavedPrimaryVol = FALSE;
    }
}
