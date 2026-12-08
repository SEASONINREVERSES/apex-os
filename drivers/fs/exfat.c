#include "apex_exfat.h"

#ifdef APEX_HOST_BUILD
extern void *ExAllocatePoolWithTag(SIZE_T size, ULONG tag);
extern void  ExFreePoolWithTag(void *ptr, ULONG tag);
#else
#include "apex_ke.h"
#include "apex_mm.h"
#endif

#define EXFAT_POOL_TAG 0x46584541U /* 'AEXF' */

static void exf_zero(void *p, size_t n) {
    uint8_t *b = (uint8_t *)p;
    for (size_t i = 0; i < n; ++i) b[i] = 0U;
}

static void exf_copy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
}

static uint16_t exf_rd16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t exf_rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t exf_rd64(const uint8_t *p) {
    return (uint64_t)exf_rd32(p) | ((uint64_t)exf_rd32(p + 4) << 32);
}

static void exf_wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void exf_wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static void exf_wr64(uint8_t *p, uint64_t v) {
    exf_wr32(p, (uint32_t)(v & 0xFFFFFFFFULL));
    exf_wr32(p + 4, (uint32_t)(v >> 32));
}

/* ============================================================================
 * Microsoft exFAT Specification Checksums & Upcase Hash
 * ============================================================================ */

uint32_t ExfatBootChecksum(const uint8_t *sectors_0_to_10, uint32_t bytes_per_sector) {
    uint32_t total = 11U * bytes_per_sector;
    uint32_t csum = 0U;
    for (uint32_t i = 0U; i < total; ++i) {
        if (i == 106U || i == 107U || i == 112U) continue;
        csum = ((csum & 1U) ? 0x80000000U : 0U) + (csum >> 1) + (uint32_t)sectors_0_to_10[i];
    }
    return csum;
}

uint32_t ExfatTableChecksum(const uint8_t *data, uint32_t len) {
    uint32_t csum = 0U;
    for (uint32_t i = 0U; i < len; ++i) {
        csum = ((csum & 1U) ? 0x80000000U : 0U) + (csum >> 1) + (uint32_t)data[i];
    }
    return csum;
}

uint16_t ExfatEntrySetChecksum(const uint8_t *entries, uint32_t entry_count) {
    uint32_t total = entry_count * 32U;
    uint16_t csum = 0U;
    for (uint32_t i = 0U; i < total; ++i) {
        if (i == 2U || i == 3U) continue;
        csum = (uint16_t)(((csum & 1U) ? 0x8000U : 0U) + (csum >> 1) + (uint16_t)entries[i]);
    }
    return csum;
}

static uint16_t exf_upcase_char(const EXFAT_VOLUME *vol, uint16_t ch) {
    if (vol && vol->UpcaseTable) {
        return vol->UpcaseTable[ch];
    }
    if (ch >= (uint16_t)'a' && ch <= (uint16_t)'z') {
        return (uint16_t)(ch - 32U);
    }
    return ch;
}

uint16_t ExfatNameHash(const EXFAT_VOLUME *vol, const uint16_t *name_u16, uint32_t name_len) {
    uint16_t hash = 0U;
    for (uint32_t i = 0U; i < name_len; ++i) {
        uint16_t up = exf_upcase_char(vol, name_u16[i]);
        uint8_t lo = (uint8_t)(up & 0xFFU);
        uint8_t hi = (uint8_t)((up >> 8) & 0xFFU);
        hash = (uint16_t)(((hash & 1U) ? 0x8000U : 0U) + (hash >> 1) + lo);
        hash = (uint16_t)(((hash & 1U) ? 0x8000U : 0U) + (hash >> 1) + hi);
    }
    return hash;
}

/* ============================================================================
 * Sector, Cluster, FAT & Bitmap I/O Helpers
 * ============================================================================ */

static NTSTATUS exf_read_sectors(EXFAT_VOLUME *vol, uint64_t lba, uint32_t count, void *buf) {
    uint32_t dev_sec = vol->BlockDev->SectorSize;
    uint64_t ratio = vol->BytesPerSector / dev_sec;
    return vol->BlockDev->ReadSectors(vol->BlockDev, lba * ratio, (uint32_t)(count * ratio), buf);
}

static NTSTATUS exf_write_sectors(EXFAT_VOLUME *vol, uint64_t lba, uint32_t count, const void *buf) {
    uint32_t dev_sec = vol->BlockDev->SectorSize;
    uint64_t ratio = vol->BytesPerSector / dev_sec;
    return vol->BlockDev->WriteSectors(vol->BlockDev, lba * ratio, (uint32_t)(count * ratio), buf);
}

static uint64_t exf_cluster_to_lba(const EXFAT_VOLUME *vol, uint32_t cluster) {
    return (uint64_t)vol->ClusterHeapOffset +
           ((uint64_t)(cluster - 2U) * (uint64_t)vol->SectorsPerCluster);
}

static BOOLEAN exf_valid_cluster(const EXFAT_VOLUME *vol, uint32_t cl) {
    return (cl >= 2U && cl < vol->ClusterCount + 2U) ? TRUE : FALSE;
}

static NTSTATUS exf_read_cluster(EXFAT_VOLUME *vol, uint32_t cl, void *buf) {
    if (!exf_valid_cluster(vol, cl)) return STATUS_DATA_ERROR;
    return exf_read_sectors(vol, exf_cluster_to_lba(vol, cl), vol->SectorsPerCluster, buf);
}

static NTSTATUS exf_write_cluster(EXFAT_VOLUME *vol, uint32_t cl, const void *buf) {
    if (!exf_valid_cluster(vol, cl)) return STATUS_DATA_ERROR;
    return exf_write_sectors(vol, exf_cluster_to_lba(vol, cl), vol->SectorsPerCluster, buf);
}

static NTSTATUS exf_fat_get(EXFAT_VOLUME *vol, uint32_t cl, uint32_t *out_val) {
    if (!exf_valid_cluster(vol, cl)) return STATUS_DATA_ERROR;
    uint32_t entries_per_sec = vol->BytesPerSector / 4U;
    uint32_t sec_idx = cl / entries_per_sec;
    uint32_t off_in_sec = (cl % entries_per_sec) * 4U;
    if (sec_idx >= vol->FatLength) return STATUS_DATA_ERROR;
    uint8_t *sec = (uint8_t *)ExAllocatePoolWithTag(vol->BytesPerSector, EXFAT_POOL_TAG);
    if (!sec) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = exf_read_sectors(vol, (uint64_t)vol->FatOffset + sec_idx, 1U, sec);
    if (NT_SUCCESS(st)) *out_val = exf_rd32(&sec[off_in_sec]);
    ExFreePoolWithTag(sec, EXFAT_POOL_TAG);
    return st;
}

static NTSTATUS exf_fat_set(EXFAT_VOLUME *vol, uint32_t cl, uint32_t val) {
    if (!exf_valid_cluster(vol, cl)) return STATUS_DATA_ERROR;
    uint32_t entries_per_sec = vol->BytesPerSector / 4U;
    uint32_t sec_idx = cl / entries_per_sec;
    uint32_t off_in_sec = (cl % entries_per_sec) * 4U;
    if (sec_idx >= vol->FatLength) return STATUS_DATA_ERROR;
    uint8_t *sec = (uint8_t *)ExAllocatePoolWithTag(vol->BytesPerSector, EXFAT_POOL_TAG);
    if (!sec) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = exf_read_sectors(vol, (uint64_t)vol->FatOffset + sec_idx, 1U, sec);
    if (NT_SUCCESS(st)) {
        exf_wr32(&sec[off_in_sec], val);
        st = exf_write_sectors(vol, (uint64_t)vol->FatOffset + sec_idx, 1U, sec);
    }
    ExFreePoolWithTag(sec, EXFAT_POOL_TAG);
    return st;
}

/* Persist VolumeFlags (Dirty bit) into Main (0..11) and Backup (12..23) boot regions */
static NTSTATUS exf_update_volume_dirty(EXFAT_VOLUME *vol, BOOLEAN dirty) {
    uint16_t new_flags = dirty ? (uint16_t)(vol->VolumeFlags | EXFAT_VOLUME_FLAG_DIRTY)
                               : (uint16_t)(vol->VolumeFlags & ~EXFAT_VOLUME_FLAG_DIRTY);
    uint32_t bps = vol->BytesPerSector;
    uint8_t *region = (uint8_t *)ExAllocatePoolWithTag(12U * bps, EXFAT_POOL_TAG);
    if (!region) return STATUS_INSUFFICIENT_RESOURCES;

    NTSTATUS st = exf_read_sectors(vol, 0ULL, 11U, region);
    if (NT_SUCCESS(st)) {
        exf_wr16(&region[106], new_flags);
        uint32_t csum = ExfatBootChecksum(region, bps);
        for (uint32_t off = 0U; off < bps; off += 4U) {
            exf_wr32(&region[11U * bps + off], csum);
        }
        /* Write sector 0 and checksum sector 11 for Main and Backup regions */
        st = exf_write_sectors(vol, 0ULL, 1U, region);
        if (NT_SUCCESS(st)) st = exf_write_sectors(vol, 11ULL, 1U, &region[11U * bps]);
        if (NT_SUCCESS(st)) st = exf_write_sectors(vol, 12ULL, 1U, region);
        if (NT_SUCCESS(st)) st = exf_write_sectors(vol, 23ULL, 1U, &region[11U * bps]);
        if (NT_SUCCESS(st) && vol->BlockDev->Flush) st = vol->BlockDev->Flush(vol->BlockDev);
        if (NT_SUCCESS(st)) {
            vol->VolumeFlags = new_flags;
            vol->DirtySet    = dirty;
        }
    }
    ExFreePoolWithTag(region, EXFAT_POOL_TAG);
    return st;
}

static NTSTATUS exf_mark_dirty(EXFAT_VOLUME *vol) {
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    if (vol->DirtySet) return STATUS_SUCCESS;
    return exf_update_volume_dirty(vol, TRUE);
}

/* Bitmap helpers: cluster c (c >= 2) maps to bit (c - 2) in BitmapFirstCluster */
static NTSTATUS exf_bitmap_get_set(EXFAT_VOLUME *vol, uint32_t cl, BOOLEAN write,
                                   BOOLEAN new_val, BOOLEAN *out_old) {
    if (!exf_valid_cluster(vol, cl)) return STATUS_DATA_ERROR;
    uint32_t bit_idx = cl - 2U;
    uint32_t byte_off = bit_idx / 8U;
    uint8_t  bit_mask = (uint8_t)(1U << (bit_idx % 8U));
    uint32_t sec_idx = byte_off / vol->BytesPerSector;
    uint32_t off_in_sec = byte_off % vol->BytesPerSector;
    uint64_t lba = exf_cluster_to_lba(vol, vol->BitmapFirstCluster) + sec_idx;

    uint8_t *sec = (uint8_t *)ExAllocatePoolWithTag(vol->BytesPerSector, EXFAT_POOL_TAG);
    if (!sec) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = exf_read_sectors(vol, lba, 1U, sec);
    if (NT_SUCCESS(st)) {
        if (out_old) *out_old = ((sec[off_in_sec] & bit_mask) != 0U) ? TRUE : FALSE;
        if (write) {
            if (new_val) sec[off_in_sec] |= bit_mask;
            else         sec[off_in_sec] &= (uint8_t)~bit_mask;
            st = exf_write_sectors(vol, lba, 1U, sec);
        }
    }
    ExFreePoolWithTag(sec, EXFAT_POOL_TAG);
    return st;
}

/* Allocate 1 free cluster, preferring hint_cl if free (keeps NoFatChain contiguous!) */
static NTSTATUS exf_alloc_cluster(EXFAT_VOLUME *vol, uint32_t hint_cl, uint32_t *out_cl) {
    if (exf_valid_cluster(vol, hint_cl)) {
        BOOLEAN used = TRUE;
        NTSTATUS st = exf_bitmap_get_set(vol, hint_cl, FALSE, FALSE, &used);
        if (!NT_SUCCESS(st)) return st;
        if (!used) {
            st = exf_bitmap_get_set(vol, hint_cl, TRUE, TRUE, NULL);
            if (!NT_SUCCESS(st)) return st;
            *out_cl = hint_cl;
            return STATUS_SUCCESS;
        }
    }
    uint32_t total_bytes = (vol->ClusterCount + 7U) / 8U;
    uint32_t bps = vol->BytesPerSector;
    uint32_t nsecs = (total_bytes + bps - 1U) / bps;
    uint8_t *sec = (uint8_t *)ExAllocatePoolWithTag(bps, EXFAT_POOL_TAG);
    if (!sec) return STATUS_INSUFFICIENT_RESOURCES;

    uint64_t base_lba = exf_cluster_to_lba(vol, vol->BitmapFirstCluster);
    for (uint32_t s = 0U; s < nsecs; ++s) {
        NTSTATUS st = exf_read_sectors(vol, base_lba + s, 1U, sec);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(sec, EXFAT_POOL_TAG);
            return st;
        }
        for (uint32_t b = 0U; b < bps; ++b) {
            if (sec[b] == 0xFFU) continue;
            for (uint32_t bit = 0U; bit < 8U; ++bit) {
                uint32_t cl = 2U + ((s * bps + b) * 8U) + bit;
                if (cl >= vol->ClusterCount + 2U) break;
                if ((sec[b] & (uint8_t)(1U << bit)) == 0U) {
                    sec[b] |= (uint8_t)(1U << bit);
                    st = exf_write_sectors(vol, base_lba + s, 1U, sec);
                    ExFreePoolWithTag(sec, EXFAT_POOL_TAG);
                    if (!NT_SUCCESS(st)) return st;
                    *out_cl = cl;
                    return STATUS_SUCCESS;
                }
            }
        }
    }
    ExFreePoolWithTag(sec, EXFAT_POOL_TAG);
    return STATUS_DISK_FULL;
}

static NTSTATUS exf_free_cluster_chain(EXFAT_VOLUME *vol, uint32_t first_cl,
                                       uint64_t data_len, BOOLEAN no_fat_chain) {
    if (first_cl < 2U || data_len == 0ULL) return STATUS_SUCCESS;
    uint32_t nclusters = (uint32_t)((data_len + vol->BytesPerCluster - 1ULL) / vol->BytesPerCluster);
    uint32_t cl = first_cl;
    for (uint32_t i = 0U; i < nclusters && exf_valid_cluster(vol, cl); ++i) {
        uint32_t next_cl = no_fat_chain ? (cl + 1U) : EXFAT_FAT_EOC;
        if (!no_fat_chain) {
            NTSTATUS st = exf_fat_get(vol, cl, &next_cl);
            if (!NT_SUCCESS(st)) return st;
            st = exf_fat_set(vol, cl, EXFAT_FAT_FREE);
            if (!NT_SUCCESS(st)) return st;
        }
        NTSTATUS st = exf_bitmap_get_set(vol, cl, TRUE, FALSE, NULL);
        if (!NT_SUCCESS(st)) return st;
        if (next_cl >= 0xFFFFFFF8U || next_cl < 2U) break;
        cl = next_cl;
    }
    return STATUS_SUCCESS;
}

/* Convert a NoFatChain contiguous file into an explicit FAT chain */
static NTSTATUS exf_materialize_fat_chain(EXFAT_VOLUME *vol, uint32_t first_cl, uint32_t count) {
    for (uint32_t i = 0U; i < count; ++i) {
        uint32_t next = (i + 1U < count) ? (first_cl + i + 1U) : EXFAT_FAT_EOC;
        NTSTATUS st = exf_fat_set(vol, first_cl + i, next);
        if (!NT_SUCCESS(st)) return st;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS exf_get_nth_cluster(EXFAT_VOLUME *vol, uint32_t first_cl,
                                    BOOLEAN no_fat_chain, uint32_t idx, uint32_t *out_cl) {
    if (!exf_valid_cluster(vol, first_cl)) return STATUS_DATA_ERROR;
    if (no_fat_chain) {
        uint32_t c = first_cl + idx;
        if (!exf_valid_cluster(vol, c)) return STATUS_DATA_ERROR;
        *out_cl = c;
        return STATUS_SUCCESS;
    }
    uint32_t cl = first_cl;
    for (uint32_t i = 0U; i < idx; ++i) {
        uint32_t next = 0U;
        NTSTATUS st = exf_fat_get(vol, cl, &next);
        if (!NT_SUCCESS(st)) return st;
        if (!exf_valid_cluster(vol, next)) return STATUS_DATA_ERROR;
        cl = next;
    }
    *out_cl = cl;
    return STATUS_SUCCESS;
}

/* ============================================================================
 * UTF-8 <-> UTF-16LE Filename Validation & Directory Entry Set Helpers
 * ============================================================================ */

static BOOLEAN exf_is_invalid_char(uint16_t ch) {
    if (ch < 0x20U) return TRUE;
    switch (ch) {
        case '"': case '*': case '/': case ':':
        case '<': case '>': case '?': case '\\': case '|':
            return TRUE;
        default:
            return FALSE;
    }
}

/* Decode UTF-8 segment into UTF-16LE (supports BMP up to U+FFFF) */
static NTSTATUS exf_utf8_to_utf16(const char *src, uint32_t src_len,
                                  uint16_t *dst, uint32_t *out_len) {
    uint32_t i = 0U, o = 0U;
    if (src_len == 0U) return STATUS_OBJECT_NAME_INVALID;
    while (i < src_len) {
        uint8_t b0 = (uint8_t)src[i];
        uint32_t cp = 0U;
        if (b0 < 0x80U) {
            cp = b0;
            i += 1U;
        } else if ((b0 & 0xE0U) == 0xC0U && i + 1U < src_len) {
            uint8_t b1 = (uint8_t)src[i + 1U];
            if ((b1 & 0xC0U) != 0x80U) return STATUS_OBJECT_NAME_INVALID;
            cp = ((uint32_t)(b0 & 0x1FU) << 6) | (uint32_t)(b1 & 0x3FU);
            i += 2U;
        } else if ((b0 & 0xF0U) == 0xE0U && i + 2U < src_len) {
            uint8_t b1 = (uint8_t)src[i + 1U];
            uint8_t b2 = (uint8_t)src[i + 2U];
            if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U) return STATUS_OBJECT_NAME_INVALID;
            cp = ((uint32_t)(b0 & 0x0FU) << 12) | ((uint32_t)(b1 & 0x3FU) << 6) | (uint32_t)(b2 & 0x3FU);
            i += 3U;
        } else {
            return STATUS_OBJECT_NAME_INVALID;
        }
        if (cp > 0xFFFFU || exf_is_invalid_char((uint16_t)cp) || o >= EXFAT_MAX_NAME_CHARS) {
            return STATUS_OBJECT_NAME_INVALID;
        }
        dst[o++] = (uint16_t)cp;
    }
    if (o == 0U || (o == 1U && dst[0] == '.') || (o == 2U && dst[0] == '.' && dst[1] == '.')) {
        return STATUS_OBJECT_NAME_INVALID;
    }
    if (dst[o - 1U] == ' ' || dst[o - 1U] == '.') {
        return STATUS_OBJECT_NAME_INVALID;
    }
    {
        uint32_t stem = o;
        for (uint32_t k = 0U; k < o; ++k) {
            if (dst[k] == '.') { stem = k; break; }
        }
        if (stem == 3U || stem == 4U) {
            uint16_t c0 = (dst[0] >= 'a' && dst[0] <= 'z') ? (uint16_t)(dst[0] - 32U) : dst[0];
            uint16_t c1 = (dst[1] >= 'a' && dst[1] <= 'z') ? (uint16_t)(dst[1] - 32U) : dst[1];
            uint16_t c2 = (dst[2] >= 'a' && dst[2] <= 'z') ? (uint16_t)(dst[2] - 32U) : dst[2];
            if (stem == 3U) {
                if ((c0 == 'C' && c1 == 'O' && c2 == 'N') ||
                    (c0 == 'P' && c1 == 'R' && c2 == 'N') ||
                    (c0 == 'A' && c1 == 'U' && c2 == 'X') ||
                    (c0 == 'N' && c1 == 'U' && c2 == 'L')) {
                    return STATUS_OBJECT_NAME_INVALID;
                }
            } else {
                uint16_t c3 = dst[3];
                if (((c0 == 'C' && c1 == 'O' && c2 == 'M') ||
                     (c0 == 'L' && c1 == 'P' && c2 == 'T')) &&
                    (c3 >= '1' && c3 <= '9')) {
                    return STATUS_OBJECT_NAME_INVALID;
                }
            }
        }
    }
    *out_len = o;
    return STATUS_SUCCESS;
}

static void exf_utf16_to_utf8(const uint16_t *src, uint32_t len, char *dst, uint32_t cap) {
    uint32_t o = 0U;
    for (uint32_t i = 0U; i < len && o + 1U < cap; ++i) {
        uint16_t cp = src[i];
        if (cp < 0x80U) {
            dst[o++] = (char)cp;
        } else if (cp < 0x800U && o + 2U < cap) {
            dst[o++] = (char)(0xC0U | (cp >> 6));
            dst[o++] = (char)(0x80U | (cp & 0x3FU));
        } else if (o + 3U < cap) {
            dst[o++] = (char)(0xE0U | (cp >> 12));
            dst[o++] = (char)(0x80U | ((cp >> 6) & 0x3FU));
            dst[o++] = (char)(0x80U | (cp & 0x3FU));
        } else {
            break;
        }
    }
    dst[o] = '\0';
}

typedef struct _EXFAT_ENTRY_LOC {
    uint32_t DirCluster;
    uint32_t EntryIndex;     /* Index of 0x85 primary entry within directory cluster */
    uint32_t SecondaryCount;
    uint16_t Attributes;
    uint8_t  SecFlags;
    uint32_t FirstCluster;
    uint64_t ValidDataLength;
    uint64_t DataLength;
} EXFAT_ENTRY_LOC;

/* Find a child entry set by UTF-16LE name inside a single-cluster or chained directory */
static NTSTATUS exf_dir_find(EXFAT_VOLUME *vol, uint32_t dir_cl,
                             const uint16_t *name_u16, uint32_t name_len,
                             EXFAT_ENTRY_LOC *out_loc) {
    uint16_t target_hash = ExfatNameHash(vol, name_u16, name_len);
    uint32_t bpc = vol->BytesPerCluster;
    uint32_t ents_per_cl = bpc / 32U;
    uint8_t *cl_buf = (uint8_t *)ExAllocatePoolWithTag(bpc, EXFAT_POOL_TAG);
    if (!cl_buf) return STATUS_INSUFFICIENT_RESOURCES;

    uint32_t cur_cl = dir_cl;
    for (uint32_t guard = 0U; guard < 1024U && exf_valid_cluster(vol, cur_cl); ++guard) {
        NTSTATUS st = exf_read_cluster(vol, cur_cl, cl_buf);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
            return st;
        }
        for (uint32_t i = 0U; i < ents_per_cl; ++i) {
            uint8_t etype = cl_buf[i * 32U];
            if (etype == EXFAT_ENTRY_EOD) {
                ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
                return STATUS_OBJECT_NAME_NOT_FOUND;
            }
            if (etype != EXFAT_ENTRY_FILE) continue;
            uint32_t sc = cl_buf[i * 32U + 1U];
            if (sc < 2U || i + 1U + sc > ents_per_cl) {
                ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
                return STATUS_DATA_ERROR;
            }
            /* Validate entry-set checksum */
            uint16_t exp_cs = exf_rd16(&cl_buf[i * 32U + 2U]);
            uint16_t got_cs = ExfatEntrySetChecksum(&cl_buf[i * 32U], 1U + sc);
            if (exp_cs != got_cs) {
                ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
                return STATUS_DATA_ERROR;
            }
            const uint8_t *stream = &cl_buf[(i + 1U) * 32U];
            if (stream[0] != EXFAT_ENTRY_STREAM) {
                ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
                return STATUS_DATA_ERROR;
            }
            uint32_t elen = stream[3];
            uint16_t ehash = exf_rd16(&stream[4]);
            if (elen == name_len && ehash == target_hash) {
                BOOLEAN match = TRUE;
                uint32_t pos = 0U;
                for (uint32_t k = 0U; k < sc - 1U && pos < name_len; ++k) {
                    const uint8_t *fn = &cl_buf[(i + 2U + k) * 32U];
                    if (fn[0] != EXFAT_ENTRY_NAME) {
                        ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
                        return STATUS_DATA_ERROR;
                    }
                    for (uint32_t c = 0U; c < 15U && pos < name_len; ++c, ++pos) {
                        uint16_t ch = exf_rd16(&fn[2U + c * 2U]);
                        if (exf_upcase_char(vol, ch) != exf_upcase_char(vol, name_u16[pos])) {
                            match = FALSE;
                            break;
                        }
                    }
                    if (!match) break;
                }
                if (match && pos == name_len) {
                    out_loc->DirCluster      = cur_cl;
                    out_loc->EntryIndex      = i;
                    out_loc->SecondaryCount  = sc;
                    out_loc->Attributes      = exf_rd16(&cl_buf[i * 32U + 4U]);
                    out_loc->SecFlags        = stream[1];
                    out_loc->ValidDataLength = exf_rd64(&stream[8]);
                    out_loc->FirstCluster    = exf_rd32(&stream[20]);
                    out_loc->DataLength      = exf_rd64(&stream[24]);
                    ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
                    return STATUS_SUCCESS;
                }
            }
            i += sc;
        }
        uint32_t next_cl = EXFAT_FAT_EOC;
        st = exf_fat_get(vol, cur_cl, &next_cl);
        if (!NT_SUCCESS(st) || next_cl >= 0xFFFFFFF8U || next_cl < 2U) break;
        cur_cl = next_cl;
    }
    ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

/* Split path into parent dir cluster + final UTF-16LE component */
static NTSTATUS exf_resolve_parent(EXFAT_VOLUME *vol, const char *path,
                                   uint32_t *out_parent_cl,
                                   uint16_t *out_leaf_u16, uint32_t *out_leaf_len) {
    if (!vol || !vol->Mounted || !path || path[0] == '\0') return STATUS_INVALID_PARAMETER;
    uint32_t p = 0U;
    while (path[p] == '/' || path[p] == '\\') p++;
    if (path[p] == '\0') return STATUS_OBJECT_NAME_INVALID;

    uint32_t cur_cl = vol->RootCluster;
    uint16_t *seg_u16 = (uint16_t *)ExAllocatePoolWithTag(EXFAT_MAX_NAME_CHARS * 2U, EXFAT_POOL_TAG);
    if (!seg_u16) return STATUS_INSUFFICIENT_RESOURCES;

    while (path[p] != '\0') {
        uint32_t start = p;
        while (path[p] != '\0' && path[p] != '/' && path[p] != '\\') p++;
        uint32_t slen = p - start;
        while (path[p] == '/' || path[p] == '\\') p++;

        uint32_t ulen = 0U;
        NTSTATUS st = exf_utf8_to_utf16(&path[start], slen, seg_u16, &ulen);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(seg_u16, EXFAT_POOL_TAG);
            return st;
        }
        if (path[p] == '\0') {
            *out_parent_cl = cur_cl;
            exf_copy(out_leaf_u16, seg_u16, ulen * 2U);
            *out_leaf_len = ulen;
            ExFreePoolWithTag(seg_u16, EXFAT_POOL_TAG);
            return STATUS_SUCCESS;
        }
        EXFAT_ENTRY_LOC loc;
        st = exf_dir_find(vol, cur_cl, seg_u16, ulen, &loc);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(seg_u16, EXFAT_POOL_TAG);
            return st;
        }
        if ((loc.Attributes & EXFAT_ATTR_DIRECTORY) == 0U) {
            ExFreePoolWithTag(seg_u16, EXFAT_POOL_TAG);
            return STATUS_NOT_A_DIRECTORY;
        }
        cur_cl = loc.FirstCluster;
    }
    ExFreePoolWithTag(seg_u16, EXFAT_POOL_TAG);
    return STATUS_OBJECT_NAME_INVALID;
}

static NTSTATUS exf_resolve_path(EXFAT_VOLUME *vol, const char *path, EXFAT_ENTRY_LOC *out_loc) {
    uint32_t parent_cl = 0U;
    uint32_t leaf_len = 0U;
    uint16_t *leaf_u16 = (uint16_t *)ExAllocatePoolWithTag(EXFAT_MAX_NAME_CHARS * 2U, EXFAT_POOL_TAG);
    if (!leaf_u16) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = exf_resolve_parent(vol, path, &parent_cl, leaf_u16, &leaf_len);
    if (NT_SUCCESS(st)) {
        st = exf_dir_find(vol, parent_cl, leaf_u16, leaf_len, out_loc);
    }
    ExFreePoolWithTag(leaf_u16, EXFAT_POOL_TAG);
    return st;
}

static NTSTATUS exf_write_entry_set(EXFAT_VOLUME *vol, uint32_t dir_cl,
                                    const uint16_t *name_u16, uint32_t name_len,
                                    uint16_t attrs, uint8_t sec_flags,
                                    uint32_t first_cl, uint64_t valid_len, uint64_t data_len) {
    uint32_t name_entries = (name_len + 14U) / 15U;
    uint32_t sc = 1U + name_entries;
    uint32_t total_ents = 1U + sc;
    uint32_t bpc = vol->BytesPerCluster;
    uint32_t ents_per_cl = bpc / 32U;
    if (total_ents > ents_per_cl) return STATUS_OBJECT_NAME_INVALID;

    uint8_t *cl_buf = (uint8_t *)ExAllocatePoolWithTag(bpc, EXFAT_POOL_TAG);
    if (!cl_buf) return STATUS_INSUFFICIENT_RESOURCES;

    uint32_t cur_cl = dir_cl;
    uint32_t found_cl = 0U, found_idx = 0U;
    BOOLEAN found = FALSE;

    for (uint32_t guard = 0U; guard < 1024U && exf_valid_cluster(vol, cur_cl); ++guard) {
        NTSTATUS st = exf_read_cluster(vol, cur_cl, cl_buf);
        if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG); return st; }
        uint32_t run = 0U;
        for (uint32_t i = 0U; i < ents_per_cl; ++i) {
            uint8_t et = cl_buf[i * 32U];
            if (et == EXFAT_ENTRY_EOD || (et & 0x80U) == 0U) {
                run++;
                if (run == total_ents) {
                    found_cl  = cur_cl;
                    found_idx = i + 1U - total_ents;
                    found     = TRUE;
                    break;
                }
            } else {
                run = 0U;
            }
        }
        if (found) break;
        uint32_t next_cl = EXFAT_FAT_EOC;
        st = exf_fat_get(vol, cur_cl, &next_cl);
        if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG); return st; }
        if (next_cl >= 0xFFFFFFF8U || next_cl < 2U) {
            /* Extend directory by 1 cluster */
            uint32_t new_cl = 0U;
            st = exf_alloc_cluster(vol, cur_cl + 1U, &new_cl);
            if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG); return st; }
            exf_zero(cl_buf, bpc);
            st = exf_write_cluster(vol, new_cl, cl_buf);
            if (NT_SUCCESS(st)) st = exf_fat_set(vol, cur_cl, new_cl);
            if (NT_SUCCESS(st)) st = exf_fat_set(vol, new_cl, EXFAT_FAT_EOC);
            if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG); return st; }
            found_cl  = new_cl;
            found_idx = 0U;
            found     = TRUE;
            break;
        }
        cur_cl = next_cl;
    }

    if (!found) {
        ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
        return STATUS_DISK_FULL;
    }

    /* Build entry set in place */
    uint8_t *base = &cl_buf[found_idx * 32U];
    exf_zero(base, total_ents * 32U);
    base[0] = EXFAT_ENTRY_FILE;
    base[1] = (uint8_t)sc;
    exf_wr16(&base[4], attrs);

    uint8_t *stream = &base[32];
    stream[0] = EXFAT_ENTRY_STREAM;
    stream[1] = (uint8_t)(EXFAT_FLAG_ALLOC_POSSIBLE | sec_flags);
    stream[3] = (uint8_t)name_len;
    exf_wr16(&stream[4], ExfatNameHash(vol, name_u16, name_len));
    exf_wr64(&stream[8], valid_len);
    exf_wr32(&stream[20], first_cl);
    exf_wr64(&stream[24], data_len);

    for (uint32_t k = 0U; k < name_entries; ++k) {
        uint8_t *fn = &base[(2U + k) * 32U];
        fn[0] = EXFAT_ENTRY_NAME;
        fn[1] = 0U;
        for (uint32_t c = 0U; c < 15U; ++c) {
            uint32_t pos = k * 15U + c;
            uint16_t ch = (pos < name_len) ? name_u16[pos] : 0U;
            exf_wr16(&fn[2U + c * 2U], ch);
        }
    }
    exf_wr16(&base[2], ExfatEntrySetChecksum(base, total_ents));

    NTSTATUS st = exf_write_cluster(vol, found_cl, cl_buf);
    ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
    return st;
}

static NTSTATUS exf_update_entry_loc(EXFAT_VOLUME *vol, const EXFAT_ENTRY_LOC *loc) {
    uint32_t bpc = vol->BytesPerCluster;
    uint8_t *cl_buf = (uint8_t *)ExAllocatePoolWithTag(bpc, EXFAT_POOL_TAG);
    if (!cl_buf) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = exf_read_cluster(vol, loc->DirCluster, cl_buf);
    if (NT_SUCCESS(st)) {
        uint8_t *base   = &cl_buf[loc->EntryIndex * 32U];
        uint8_t *stream = &base[32];
        exf_wr16(&base[4], loc->Attributes);
        stream[1] = (uint8_t)(EXFAT_FLAG_ALLOC_POSSIBLE | (loc->SecFlags & EXFAT_FLAG_NO_FAT_CHAIN));
        exf_wr64(&stream[8], loc->ValidDataLength);
        exf_wr32(&stream[20], loc->FirstCluster);
        exf_wr64(&stream[24], loc->DataLength);
        exf_wr16(&base[2], ExfatEntrySetChecksum(base, 1U + loc->SecondaryCount));
        st = exf_write_cluster(vol, loc->DirCluster, cl_buf);
    }
    ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
    return st;
}

static NTSTATUS exf_delete_entry_loc(EXFAT_VOLUME *vol, const EXFAT_ENTRY_LOC *loc) {
    uint32_t bpc = vol->BytesPerCluster;
    uint8_t *cl_buf = (uint8_t *)ExAllocatePoolWithTag(bpc, EXFAT_POOL_TAG);
    if (!cl_buf) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = exf_read_cluster(vol, loc->DirCluster, cl_buf);
    if (NT_SUCCESS(st)) {
        for (uint32_t k = 0U; k <= loc->SecondaryCount; ++k) {
            cl_buf[(loc->EntryIndex + k) * 32U] &= 0x7FU; /* Clear InUse bit */
        }
        st = exf_write_cluster(vol, loc->DirCluster, cl_buf);
    }
    ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
    return st;
}

/* ============================================================================
 * Public Format, Mount, Sync & Unmount
 * ============================================================================ */

NTSTATUS ExfatFormat(APEX_BLOCK_DEV *bdev, uint32_t cluster_size, const char *volume_label) {
    if (!bdev || bdev->SectorSize < 512U || bdev->SectorCount < 128ULL) {
        return STATUS_INVALID_PARAMETER;
    }
    uint32_t bps = bdev->SectorSize;
    uint8_t bps_shift = 0U, spc_shift = 0U;
    while ((1U << bps_shift) < bps && bps_shift < 12U) bps_shift++;
    if ((1U << bps_shift) != bps || bps_shift < 9U || bps_shift > 12U) {
        return STATUS_INVALID_PARAMETER;
    }
    if (cluster_size < bps) cluster_size = bps;
    uint32_t spc = cluster_size / bps;
    while ((1U << spc_shift) < spc && spc_shift < 16U) spc_shift++;
    if ((1U << spc_shift) != spc) return STATUS_INVALID_PARAMETER;

    uint64_t vol_secs = bdev->SectorCount;
    uint32_t fat_offset = 24U;
    uint32_t est_clusters = (uint32_t)((vol_secs - 32ULL) / spc);
    uint32_t fat_len = (uint32_t)((((uint64_t)est_clusters + 2ULL) * 4ULL + bps - 1ULL) / bps);
    if (fat_len < 1U) fat_len = 1U;
    uint32_t heap_offset = fat_offset + fat_len;
    if (heap_offset + (uint64_t)spc * 8ULL > vol_secs) return STATUS_DISK_FULL;
    uint32_t cluster_count = (uint32_t)((vol_secs - heap_offset) / spc);

    /* Layout: cl 2 = Bitmap, cl 3 = Upcase (256B compact), cl 4 = Root Directory */
    uint32_t bmp_bytes = (cluster_count + 7U) / 8U;
    uint32_t bmp_clusters = (bmp_bytes + cluster_size - 1U) / cluster_size;
    if (bmp_clusters == 0U) bmp_clusters = 1U;
    uint32_t upcase_cl = 2U + bmp_clusters;
    uint32_t root_cl   = upcase_cl + 1U;
    if (root_cl >= cluster_count + 2U) return STATUS_DISK_FULL;

    /* 1. Build Main & Backup Boot Regions (sectors 0..11 and 12..23) */
    uint8_t *region = (uint8_t *)ExAllocatePoolWithTag(12U * bps, EXFAT_POOL_TAG);
    if (!region) return STATUS_INSUFFICIENT_RESOURCES;
    exf_zero(region, 12U * bps);

    EXFAT_BOOT_SECTOR *bs = (EXFAT_BOOT_SECTOR *)region;
    bs->JumpBoot[0] = 0xEBU; bs->JumpBoot[1] = 0x76U; bs->JumpBoot[2] = 0x90U;
    exf_copy(bs->FileSystemName, "EXFAT   ", 8);
    bs->PartitionOffset             = 0ULL;
    bs->VolumeLength                = vol_secs;
    bs->FatOffset                   = fat_offset;
    bs->FatLength                   = fat_len;
    bs->ClusterHeapOffset           = heap_offset;
    bs->ClusterCount                = cluster_count;
    bs->FirstClusterOfRootDirectory = root_cl;
    bs->VolumeSerialNumber          = 0x41504558U; /* 'APEX' */
    bs->FileSystemRevision          = 0x0100U;
    bs->VolumeFlags                 = 0U;
    bs->BytesPerSectorShift         = bps_shift;
    bs->SectorsPerClusterShift      = spc_shift;
    bs->NumberOfFats                = 1U;
    bs->DriveSelect                 = 0x80U;
    bs->PercentInUse                = 0xFFU;
    bs->BootSignature               = 0xAA55U;

    /* Extended Boot Sectors 1..8 signatures */
    for (uint32_t s = 1U; s <= 8U; ++s) {
        exf_wr32(&region[s * bps + bps - 4U], 0xAA550000U);
    }
    uint32_t csum = ExfatBootChecksum(region, bps);
    for (uint32_t off = 0U; off < bps; off += 4U) {
        exf_wr32(&region[11U * bps + off], csum);
    }

    NTSTATUS st = bdev->WriteSectors(bdev, 0ULL, 12U, region);
    if (NT_SUCCESS(st)) st = bdev->WriteSectors(bdev, 12ULL, 12U, region);
    ExFreePoolWithTag(region, EXFAT_POOL_TAG);
    if (!NT_SUCCESS(st)) return st;

    /* 2. Zero FAT and write reserved + metadata cluster chains */
    uint8_t *sec = (uint8_t *)ExAllocatePoolWithTag(bps, EXFAT_POOL_TAG);
    if (!sec) return STATUS_INSUFFICIENT_RESOURCES;
    exf_zero(sec, bps);
    for (uint32_t s = 0U; s < fat_len; ++s) {
        st = bdev->WriteSectors(bdev, (uint64_t)fat_offset + s, 1U, sec);
        if (!NT_SUCCESS(st)) { ExFreePoolWithTag(sec, EXFAT_POOL_TAG); return st; }
    }
    exf_wr32(&sec[0], 0xFFFFFFF8U);
    exf_wr32(&sec[4], EXFAT_FAT_EOC);
    for (uint32_t i = 0U; i < bmp_clusters; ++i) {
        uint32_t cl = 2U + i;
        if (cl * 4U + 4U <= bps) {
            exf_wr32(&sec[cl * 4U], (i + 1U < bmp_clusters) ? (cl + 1U) : EXFAT_FAT_EOC);
        }
    }
    if (upcase_cl * 4U + 4U <= bps) exf_wr32(&sec[upcase_cl * 4U], EXFAT_FAT_EOC);
    if (root_cl * 4U + 4U <= bps)   exf_wr32(&sec[root_cl * 4U], EXFAT_FAT_EOC);
    st = bdev->WriteSectors(bdev, (uint64_t)fat_offset, 1U, sec);
    ExFreePoolWithTag(sec, EXFAT_POOL_TAG);
    if (!NT_SUCCESS(st)) return st;

    /* 3. Write Allocation Bitmap (mark clusters 2..root_cl used) */
    uint8_t *cl_buf = (uint8_t *)ExAllocatePoolWithTag(cluster_size, EXFAT_POOL_TAG);
    if (!cl_buf) return STATUS_INSUFFICIENT_RESOURCES;
    for (uint32_t i = 0U; i < bmp_clusters; ++i) {
        exf_zero(cl_buf, cluster_size);
        if (i == 0U) {
            for (uint32_t cl = 2U; cl <= root_cl; ++cl) {
                uint32_t bi = cl - 2U;
                cl_buf[bi / 8U] |= (uint8_t)(1U << (bi % 8U));
            }
        }
        uint64_t lba = (uint64_t)heap_offset + (uint64_t)i * spc;
        st = bdev->WriteSectors(bdev, lba, spc, cl_buf);
        if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG); return st; }
    }

    /* 4. Write compact ASCII + Latin-1 Up-case Table (512 bytes = 256 UTF-16LE entries) */
    exf_zero(cl_buf, cluster_size);
    uint32_t upcase_bytes = 512U;
    for (uint32_t ch = 0U; ch < 256U; ++ch) {
        uint16_t up = (uint16_t)ch;
        if (ch >= (uint32_t)'a' && ch <= (uint32_t)'z') up = (uint16_t)(ch - 32U);
        else if (ch >= 0xE0U && ch <= 0xF6U)            up = (uint16_t)(ch - 32U);
        else if (ch >= 0xF8U && ch <= 0xFEU)            up = (uint16_t)(ch - 32U);
        exf_wr16(&cl_buf[ch * 2U], up);
    }
    uint32_t upcase_csum = ExfatTableChecksum(cl_buf, upcase_bytes);
    st = bdev->WriteSectors(bdev, (uint64_t)heap_offset + (uint64_t)(upcase_cl - 2U) * spc, spc, cl_buf);
    if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG); return st; }

    /* 5. Write Root Directory: VolumeLabel (0x83), Bitmap (0x81), Upcase (0x82) */
    exf_zero(cl_buf, cluster_size);
    uint32_t idx = 0U;
    if (volume_label && volume_label[0] != '\0') {
        uint8_t *e = &cl_buf[idx * 32U];
        e[0] = EXFAT_ENTRY_LABEL;
        uint32_t n = 0U;
        while (volume_label[n] != '\0' && n < 11U) {
            exf_wr16(&e[2U + n * 2U], (uint16_t)(unsigned char)volume_label[n]);
            n++;
        }
        e[1] = (uint8_t)n;
        idx++;
    }
    {
        uint8_t *e = &cl_buf[idx * 32U];
        e[0] = EXFAT_ENTRY_BITMAP;
        exf_wr32(&e[20], 2U);
        exf_wr64(&e[24], (uint64_t)bmp_bytes);
        idx++;
    }
    {
        uint8_t *e = &cl_buf[idx * 32U];
        e[0] = EXFAT_ENTRY_UPCASE;
        exf_wr32(&e[4], upcase_csum);
        exf_wr32(&e[20], upcase_cl);
        exf_wr64(&e[24], (uint64_t)upcase_bytes);
        idx++;
    }
    st = bdev->WriteSectors(bdev, (uint64_t)heap_offset + (uint64_t)(root_cl - 2U) * spc, spc, cl_buf);
    ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
    if (NT_SUCCESS(st) && bdev->Flush) st = bdev->Flush(bdev);
    return st;
}

NTSTATUS ExfatMountEx(EXFAT_VOLUME *vol, APEX_BLOCK_DEV *bdev, uint32_t mount_flags) {
    if (!vol || !bdev || bdev->SectorSize < 512U || bdev->SectorCount < 24ULL) {
        return STATUS_INVALID_PARAMETER;
    }
    exf_zero(vol, sizeof(*vol));
    vol->BlockDev = bdev;

    /* Read sector 0 first to get BytesPerSectorShift */
    uint8_t *sec0 = (uint8_t *)ExAllocatePoolWithTag(bdev->SectorSize, EXFAT_POOL_TAG);
    if (!sec0) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = bdev->ReadSectors(bdev, 0ULL, 1U, sec0);
    if (!NT_SUCCESS(st)) { ExFreePoolWithTag(sec0, EXFAT_POOL_TAG); return st; }

    EXFAT_BOOT_SECTOR bs;
    exf_copy(&bs, sec0, sizeof(bs));
    ExFreePoolWithTag(sec0, EXFAT_POOL_TAG);

    /* Validate signature, OEM name, shifts, geometry, and supported feature profile */
    if (bs.BootSignature != 0xAA55U ||
        bs.FileSystemName[0] != 'E' || bs.FileSystemName[1] != 'X' ||
        bs.FileSystemName[2] != 'F' || bs.FileSystemName[3] != 'A' ||
        bs.FileSystemName[4] != 'T' || bs.FileSystemName[5] != ' ' ||
        bs.FileSystemName[6] != ' ' || bs.FileSystemName[7] != ' ') {
        return STATUS_DATA_ERROR;
    }
    if (bs.BytesPerSectorShift < 9U || bs.BytesPerSectorShift > 12U ||
        bs.SectorsPerClusterShift > 25U - bs.BytesPerSectorShift) {
        return STATUS_DATA_ERROR;
    }
    if (bs.NumberOfFats != 1U || bs.FileSystemRevision != 0x0100U) {
        return STATUS_NOT_SUPPORTED;
    }
    uint32_t bps = 1U << bs.BytesPerSectorShift;
    uint32_t spc = 1U << bs.SectorsPerClusterShift;
    if (bps < bdev->SectorSize || (bps % bdev->SectorSize) != 0U) {
        return STATUS_NOT_SUPPORTED;
    }
    uint64_t total_dev_bytes = bdev->SectorCount * (uint64_t)bdev->SectorSize;
    if (bs.VolumeLength < 24ULL || bs.VolumeLength * (uint64_t)bps > total_dev_bytes) {
        return STATUS_DATA_ERROR; /* Truncated image */
    }
    if (bs.FatOffset < 24U || bs.ClusterHeapOffset < bs.FatOffset + bs.FatLength ||
        bs.ClusterCount < 2U || bs.FirstClusterOfRootDirectory < 2U ||
        bs.FirstClusterOfRootDirectory >= bs.ClusterCount + 2U) {
        return STATUS_DATA_ERROR;
    }
    if ((uint64_t)bs.ClusterHeapOffset + (uint64_t)bs.ClusterCount * (uint64_t)spc > bs.VolumeLength) {
        return STATUS_DATA_ERROR;
    }

    vol->BytesPerSector    = bps;
    vol->SectorsPerCluster = spc;
    vol->BytesPerCluster   = bps * spc;
    vol->VolumeLength      = bs.VolumeLength;
    vol->FatOffset         = bs.FatOffset;
    vol->FatLength         = bs.FatLength;
    vol->ClusterHeapOffset = bs.ClusterHeapOffset;
    vol->ClusterCount      = bs.ClusterCount;
    vol->RootCluster       = bs.FirstClusterOfRootDirectory;
    vol->VolumeFlags       = bs.VolumeFlags;

    /* Validate Main Boot Region checksum (sectors 0..10 vs sector 11) */
    uint8_t *region = (uint8_t *)ExAllocatePoolWithTag(12U * bps, EXFAT_POOL_TAG);
    if (!region) return STATUS_INSUFFICIENT_RESOURCES;
    st = exf_read_sectors(vol, 0ULL, 12U, region);
    if (!NT_SUCCESS(st)) { ExFreePoolWithTag(region, EXFAT_POOL_TAG); return st; }
    uint32_t expected_csum = ExfatBootChecksum(region, bps);
    BOOLEAN csum_ok = TRUE;
    for (uint32_t off = 0U; off < bps; off += 4U) {
        if (exf_rd32(&region[11U * bps + off]) != expected_csum) {
            csum_ok = FALSE;
            break;
        }
    }
    ExFreePoolWithTag(region, EXFAT_POOL_TAG);
    if (!csum_ok) return STATUS_DATA_ERROR;

    /* Enforce M40-T09 (Dirty flag) & M40-T12 (License/Patent RW gate) */
    BOOLEAN want_ro = ((mount_flags & EXFAT_MOUNT_READ_ONLY) != 0U || bdev->ReadOnly) ? TRUE : FALSE;
    if (!want_ro) {
        if ((bs.VolumeFlags & EXFAT_VOLUME_FLAG_DIRTY) != 0U ||
            (bs.VolumeFlags & EXFAT_VOLUME_FLAG_MEDIA_FAIL) != 0U) {
            return STATUS_MEDIA_WRITE_PROTECTED;
        }
        if (EXFAT_LICENSE_GATE_RESOLVED == 0U && (mount_flags & EXFAT_MOUNT_RW_QUAL_TEST) == 0U) {
            return STATUS_MEDIA_WRITE_PROTECTED;
        }
    }
    vol->ReadOnly = want_ro;

    /* Scan root directory for Allocation Bitmap (0x81) and Up-case Table (0x82) */
    uint8_t *root_buf = (uint8_t *)ExAllocatePoolWithTag(vol->BytesPerCluster, EXFAT_POOL_TAG);
    if (!root_buf) return STATUS_INSUFFICIENT_RESOURCES;
    st = exf_read_cluster(vol, vol->RootCluster, root_buf);
    if (!NT_SUCCESS(st)) { ExFreePoolWithTag(root_buf, EXFAT_POOL_TAG); return st; }

    uint32_t ents = vol->BytesPerCluster / 32U;
    BOOLEAN found_bmp = FALSE, found_up = FALSE;
    for (uint32_t i = 0U; i < ents; ++i) {
        uint8_t et = root_buf[i * 32U];
        if (et == EXFAT_ENTRY_EOD) break;
        if (et == EXFAT_ENTRY_BITMAP && !found_bmp) {
            vol->BitmapFirstCluster = exf_rd32(&root_buf[i * 32U + 20U]);
            vol->BitmapDataLength   = exf_rd64(&root_buf[i * 32U + 24U]);
            found_bmp = TRUE;
        } else if (et == EXFAT_ENTRY_UPCASE && !found_up) {
            vol->UpcaseChecksum     = exf_rd32(&root_buf[i * 32U + 4U]);
            vol->UpcaseFirstCluster = exf_rd32(&root_buf[i * 32U + 20U]);
            vol->UpcaseDataLength   = exf_rd64(&root_buf[i * 32U + 24U]);
            found_up = TRUE;
        }
    }
    ExFreePoolWithTag(root_buf, EXFAT_POOL_TAG);

    if (!found_bmp || !found_up ||
        !exf_valid_cluster(vol, vol->BitmapFirstCluster) ||
        !exf_valid_cluster(vol, vol->UpcaseFirstCluster) ||
        vol->UpcaseDataLength == 0ULL || vol->UpcaseDataLength > 131072ULL) {
        return STATUS_DATA_ERROR;
    }

    /* Load & validate on-disk Up-case Table (supports compressed 0xFFFF runs) */
    uint32_t up_len = (uint32_t)vol->UpcaseDataLength;
    uint32_t up_clusters = (up_len + vol->BytesPerCluster - 1U) / vol->BytesPerCluster;
    uint8_t *raw_up = (uint8_t *)ExAllocatePoolWithTag(up_clusters * vol->BytesPerCluster, EXFAT_POOL_TAG);
    if (!raw_up) return STATUS_INSUFFICIENT_RESOURCES;

    uint32_t cur_cl = vol->UpcaseFirstCluster;
    for (uint32_t c = 0U; c < up_clusters; ++c) {
        st = exf_read_cluster(vol, cur_cl, &raw_up[c * vol->BytesPerCluster]);
        if (!NT_SUCCESS(st)) { ExFreePoolWithTag(raw_up, EXFAT_POOL_TAG); return st; }
        if (c + 1U < up_clusters) {
            uint32_t next_cl = cur_cl + 1U;
            uint32_t fat_val = 0U;
            if (NT_SUCCESS(exf_fat_get(vol, cur_cl, &fat_val)) && exf_valid_cluster(vol, fat_val)) {
                next_cl = fat_val;
            }
            cur_cl = next_cl;
        }
    }
    if (ExfatTableChecksum(raw_up, up_len) != vol->UpcaseChecksum) {
        ExFreePoolWithTag(raw_up, EXFAT_POOL_TAG);
        return STATUS_DATA_ERROR;
    }

    uint16_t *table = (uint16_t *)ExAllocatePoolWithTag(65536U * sizeof(uint16_t), EXFAT_POOL_TAG);
    if (!table) {
        ExFreePoolWithTag(raw_up, EXFAT_POOL_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    for (uint32_t i = 0U; i < 65536U; ++i) table[i] = (uint16_t)i;
    uint32_t out_cp = 0U;
    for (uint32_t pos = 0U; pos + 2U <= up_len && out_cp < 65536U; pos += 2U) {
        uint16_t v = exf_rd16(&raw_up[pos]);
        if (v == 0xFFFFU && pos + 4U <= up_len) {
            pos += 2U;
            uint16_t run = exf_rd16(&raw_up[pos]);
            out_cp += run;
        } else {
            table[out_cp++] = v;
        }
    }
    ExFreePoolWithTag(raw_up, EXFAT_POOL_TAG);

    vol->UpcaseTable = table;
    vol->Mounted     = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS ExfatMount(EXFAT_VOLUME *vol, APEX_BLOCK_DEV *bdev, BOOLEAN read_only) {
    return ExfatMountEx(vol, bdev, read_only ? EXFAT_MOUNT_READ_ONLY : 0U);
}

NTSTATUS ExfatSync(EXFAT_VOLUME *vol) {
    if (!vol || !vol->Mounted) return STATUS_INVALID_PARAMETER;
    if (!vol->ReadOnly && vol->DirtySet) {
        return exf_update_volume_dirty(vol, FALSE);
    }
    if (vol->BlockDev && vol->BlockDev->Flush) {
        return vol->BlockDev->Flush(vol->BlockDev);
    }
    return STATUS_SUCCESS;
}

NTSTATUS ExfatUnmount(EXFAT_VOLUME *vol) {
    if (!vol || !vol->Mounted) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = ExfatSync(vol);
    if (vol->UpcaseTable) {
        ExFreePoolWithTag(vol->UpcaseTable, EXFAT_POOL_TAG);
        vol->UpcaseTable = NULL;
    }
    vol->Mounted = FALSE;
    return st;
}

/* ============================================================================
 * Public Namespace, Directory & File Operations
 * ============================================================================ */

NTSTATUS ExfatStatPath(EXFAT_VOLUME *vol, const char *path, EXFAT_STAT *out_stat) {
    if (!vol || !vol->Mounted || !path || !out_stat) return STATUS_INVALID_PARAMETER;
    if ((path[0] == '/' || path[0] == '\\') && path[1] == '\0') {
        out_stat->Attributes      = EXFAT_ATTR_DIRECTORY;
        out_stat->SecondaryFlags  = 0U;
        out_stat->FirstCluster    = vol->RootCluster;
        out_stat->ValidDataLength = vol->BytesPerCluster;
        out_stat->DataLength      = vol->BytesPerCluster;
        return STATUS_SUCCESS;
    }
    EXFAT_ENTRY_LOC loc;
    NTSTATUS st = exf_resolve_path(vol, path, &loc);
    if (!NT_SUCCESS(st)) return st;
    out_stat->Attributes      = loc.Attributes;
    out_stat->SecondaryFlags  = loc.SecFlags;
    out_stat->FirstCluster    = loc.FirstCluster;
    out_stat->ValidDataLength = loc.ValidDataLength;
    out_stat->DataLength      = loc.DataLength;
    return STATUS_SUCCESS;
}

NTSTATUS ExfatCreateFile(EXFAT_VOLUME *vol, const char *path) {
    if (!vol || !vol->Mounted || !path) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    uint32_t parent_cl = 0U, leaf_len = 0U;
    uint16_t *leaf_u16 = (uint16_t *)ExAllocatePoolWithTag(EXFAT_MAX_NAME_CHARS * 2U, EXFAT_POOL_TAG);
    if (!leaf_u16) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = exf_resolve_parent(vol, path, &parent_cl, leaf_u16, &leaf_len);
    if (NT_SUCCESS(st)) {
        EXFAT_ENTRY_LOC existing;
        if (NT_SUCCESS(exf_dir_find(vol, parent_cl, leaf_u16, leaf_len, &existing))) {
            st = STATUS_OBJECT_NAME_COLLISION;
        } else {
            st = exf_mark_dirty(vol);
            if (NT_SUCCESS(st)) {
                st = exf_write_entry_set(vol, parent_cl, leaf_u16, leaf_len,
                                         EXFAT_ATTR_ARCHIVE, EXFAT_FLAG_NO_FAT_CHAIN,
                                         0U, 0ULL, 0ULL);
            }
        }
    }
    ExFreePoolWithTag(leaf_u16, EXFAT_POOL_TAG);
    return st;
}

NTSTATUS ExfatMkdir(EXFAT_VOLUME *vol, const char *path) {
    if (!vol || !vol->Mounted || !path) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    uint32_t parent_cl = 0U, leaf_len = 0U;
    uint16_t *leaf_u16 = (uint16_t *)ExAllocatePoolWithTag(EXFAT_MAX_NAME_CHARS * 2U, EXFAT_POOL_TAG);
    if (!leaf_u16) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = exf_resolve_parent(vol, path, &parent_cl, leaf_u16, &leaf_len);
    if (NT_SUCCESS(st)) {
        EXFAT_ENTRY_LOC existing;
        if (NT_SUCCESS(exf_dir_find(vol, parent_cl, leaf_u16, leaf_len, &existing))) {
            st = STATUS_OBJECT_NAME_COLLISION;
        } else {
            st = exf_mark_dirty(vol);
            uint32_t new_cl = 0U;
            if (NT_SUCCESS(st)) st = exf_alloc_cluster(vol, parent_cl + 1U, &new_cl);
            if (NT_SUCCESS(st)) {
                uint8_t *z = (uint8_t *)ExAllocatePoolWithTag(vol->BytesPerCluster, EXFAT_POOL_TAG);
                if (!z) {
                    exf_bitmap_get_set(vol, new_cl, TRUE, FALSE, NULL);
                    st = STATUS_INSUFFICIENT_RESOURCES;
                } else {
                    exf_zero(z, vol->BytesPerCluster);
                    st = exf_write_cluster(vol, new_cl, z);
                    ExFreePoolWithTag(z, EXFAT_POOL_TAG);
                    if (NT_SUCCESS(st)) st = exf_fat_set(vol, new_cl, EXFAT_FAT_EOC);
                    if (NT_SUCCESS(st)) {
                        st = exf_write_entry_set(vol, parent_cl, leaf_u16, leaf_len,
                                                 EXFAT_ATTR_DIRECTORY, 0U, new_cl,
                                                 vol->BytesPerCluster, vol->BytesPerCluster);
                    }
                    if (!NT_SUCCESS(st)) {
                        exf_fat_set(vol, new_cl, EXFAT_FAT_FREE);
                        exf_bitmap_get_set(vol, new_cl, TRUE, FALSE, NULL);
                    }
                }
            }
        }
    }
    ExFreePoolWithTag(leaf_u16, EXFAT_POOL_TAG);
    return st;
}

NTSTATUS ExfatUnlink(EXFAT_VOLUME *vol, const char *path) {
    if (!vol || !vol->Mounted || !path) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    EXFAT_ENTRY_LOC loc;
    NTSTATUS st = exf_resolve_path(vol, path, &loc);
    if (!NT_SUCCESS(st)) return st;
    if ((loc.Attributes & EXFAT_ATTR_DIRECTORY) != 0U) return STATUS_FILE_IS_A_DIRECTORY;
    st = exf_mark_dirty(vol);
    if (!NT_SUCCESS(st)) return st;
    st = exf_free_cluster_chain(vol, loc.FirstCluster, loc.DataLength,
                                (loc.SecFlags & EXFAT_FLAG_NO_FAT_CHAIN) != 0U);
    if (!NT_SUCCESS(st)) return st;
    return exf_delete_entry_loc(vol, &loc);
}

NTSTATUS ExfatRmdir(EXFAT_VOLUME *vol, const char *path) {
    if (!vol || !vol->Mounted || !path) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    EXFAT_ENTRY_LOC loc;
    NTSTATUS st = exf_resolve_path(vol, path, &loc);
    if (!NT_SUCCESS(st)) return st;
    if ((loc.Attributes & EXFAT_ATTR_DIRECTORY) == 0U) return STATUS_NOT_A_DIRECTORY;

    /* Ensure directory is empty */
    EXFAT_DIRENT probe;
    uint32_t cnt = 0U;
    st = ExfatReadDir(vol, path, &probe, 1U, &cnt);
    if (!NT_SUCCESS(st)) return st;
    if (cnt > 0U) return STATUS_DIRECTORY_NOT_EMPTY;

    st = exf_mark_dirty(vol);
    if (!NT_SUCCESS(st)) return st;
    st = exf_free_cluster_chain(vol, loc.FirstCluster, loc.DataLength,
                                (loc.SecFlags & EXFAT_FLAG_NO_FAT_CHAIN) != 0U);
    if (!NT_SUCCESS(st)) return st;
    return exf_delete_entry_loc(vol, &loc);
}

NTSTATUS ExfatRename(EXFAT_VOLUME *vol, const char *old_path, const char *new_path) {
    if (!vol || !vol->Mounted || !old_path || !new_path) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    EXFAT_ENTRY_LOC old_loc;
    NTSTATUS st = exf_resolve_path(vol, old_path, &old_loc);
    if (!NT_SUCCESS(st)) return st;

    uint32_t new_parent = 0U, new_len = 0U;
    uint16_t *new_u16 = (uint16_t *)ExAllocatePoolWithTag(EXFAT_MAX_NAME_CHARS * 2U, EXFAT_POOL_TAG);
    if (!new_u16) return STATUS_INSUFFICIENT_RESOURCES;
    st = exf_resolve_parent(vol, new_path, &new_parent, new_u16, &new_len);
    if (NT_SUCCESS(st)) {
        EXFAT_ENTRY_LOC coll;
        if (NT_SUCCESS(exf_dir_find(vol, new_parent, new_u16, new_len, &coll))) {
            st = STATUS_OBJECT_NAME_COLLISION;
        } else {
            st = exf_mark_dirty(vol);
            if (NT_SUCCESS(st)) {
                st = exf_write_entry_set(vol, new_parent, new_u16, new_len,
                                         old_loc.Attributes,
                                         (uint8_t)(old_loc.SecFlags & EXFAT_FLAG_NO_FAT_CHAIN),
                                         old_loc.FirstCluster, old_loc.ValidDataLength,
                                         old_loc.DataLength);
                if (NT_SUCCESS(st)) {
                    st = exf_delete_entry_loc(vol, &old_loc);
                }
            }
        }
    }
    ExFreePoolWithTag(new_u16, EXFAT_POOL_TAG);
    return st;
}

NTSTATUS ExfatRead(EXFAT_VOLUME *vol, const char *path, uint64_t offset,
                   void *buf, uint32_t len, uint32_t *out_read) {
    if (out_read) *out_read = 0U;
    if (!vol || !vol->Mounted || !path || (!buf && len > 0U)) return STATUS_INVALID_PARAMETER;
    EXFAT_ENTRY_LOC loc;
    NTSTATUS st = exf_resolve_path(vol, path, &loc);
    if (!NT_SUCCESS(st)) return st;
    if ((loc.Attributes & EXFAT_ATTR_DIRECTORY) != 0U) return STATUS_FILE_IS_A_DIRECTORY;
    if (offset >= loc.DataLength || len == 0U) return STATUS_SUCCESS;

    uint64_t avail = loc.DataLength - offset;
    uint32_t to_read = (avail < (uint64_t)len) ? (uint32_t)avail : len;
    uint32_t bpc = vol->BytesPerCluster;
    uint8_t *cl_buf = (uint8_t *)ExAllocatePoolWithTag(bpc, EXFAT_POOL_TAG);
    if (!cl_buf) return STATUS_INSUFFICIENT_RESOURCES;

    BOOLEAN no_fat = ((loc.SecFlags & EXFAT_FLAG_NO_FAT_CHAIN) != 0U) ? TRUE : FALSE;
    uint32_t done = 0U;
    while (done < to_read) {
        uint64_t cur_off = offset + done;
        uint32_t cl_idx = (uint32_t)(cur_off / bpc);
        uint32_t in_cl  = (uint32_t)(cur_off % bpc);
        uint32_t chunk  = bpc - in_cl;
        if (chunk > to_read - done) chunk = to_read - done;

        if (cur_off >= loc.ValidDataLength) {
            exf_zero((uint8_t *)buf + done, chunk);
        } else {
            uint32_t cl = 0U;
            st = exf_get_nth_cluster(vol, loc.FirstCluster, no_fat, cl_idx, &cl);
            if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG); return st; }
            st = exf_read_cluster(vol, cl, cl_buf);
            if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG); return st; }
            exf_copy((uint8_t *)buf + done, &cl_buf[in_cl], chunk);
        }
        done += chunk;
    }
    ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
    if (out_read) *out_read = done;
    return STATUS_SUCCESS;
}

NTSTATUS ExfatWrite(EXFAT_VOLUME *vol, const char *path, uint64_t offset,
                    const void *buf, uint32_t len, uint32_t *out_written) {
    if (out_written) *out_written = 0U;
    if (!vol || !vol->Mounted || !path || (!buf && len > 0U)) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    if (len == 0U) return STATUS_SUCCESS;

    EXFAT_ENTRY_LOC loc;
    NTSTATUS st = exf_resolve_path(vol, path, &loc);
    if (!NT_SUCCESS(st)) return st;
    if ((loc.Attributes & EXFAT_ATTR_DIRECTORY) != 0U) return STATUS_FILE_IS_A_DIRECTORY;

    st = exf_mark_dirty(vol);
    if (!NT_SUCCESS(st)) return st;

    uint32_t bpc = vol->BytesPerCluster;
    uint64_t end_off = offset + (uint64_t)len;
    uint32_t cur_clusters = (loc.DataLength == 0ULL) ? 0U
                            : (uint32_t)((loc.DataLength + bpc - 1ULL) / bpc);
    uint32_t need_clusters = (uint32_t)((end_off + bpc - 1ULL) / bpc);
    BOOLEAN no_fat = ((loc.SecFlags & EXFAT_FLAG_NO_FAT_CHAIN) != 0U) ? TRUE : FALSE;

    /* Extend cluster allocation if needed (honoring NoFatChain & transitioning to FAT on fragmentation) */
    if (need_clusters > cur_clusters) {
        uint32_t last_cl = 0U;
        if (cur_clusters > 0U) {
            st = exf_get_nth_cluster(vol, loc.FirstCluster, no_fat, cur_clusters - 1U, &last_cl);
            if (!NT_SUCCESS(st)) return st;
        }
        for (uint32_t c = cur_clusters; c < need_clusters; ++c) {
            uint32_t hint = (c == 0U) ? (vol->RootCluster + 1U) : (last_cl + 1U);
            uint32_t new_cl = 0U;
            st = exf_alloc_cluster(vol, hint, &new_cl);
            if (!NT_SUCCESS(st)) {
                /* Keep existing metadata valid on disk-full */
                return st;
            }
            if (c == 0U) {
                loc.FirstCluster = new_cl;
                no_fat = TRUE;
                loc.SecFlags |= EXFAT_FLAG_NO_FAT_CHAIN;
            } else if (no_fat) {
                if (new_cl != last_cl + 1U) {
                    /* Transition from NoFatChain to explicit FAT chain! */
                    st = exf_materialize_fat_chain(vol, loc.FirstCluster, c);
                    if (!NT_SUCCESS(st)) return st;
                    st = exf_fat_set(vol, last_cl, new_cl);
                    if (!NT_SUCCESS(st)) return st;
                    st = exf_fat_set(vol, new_cl, EXFAT_FAT_EOC);
                    if (!NT_SUCCESS(st)) return st;
                    no_fat = FALSE;
                    loc.SecFlags &= (uint8_t)~EXFAT_FLAG_NO_FAT_CHAIN;
                }
            } else {
                st = exf_fat_set(vol, last_cl, new_cl);
                if (!NT_SUCCESS(st)) return st;
                st = exf_fat_set(vol, new_cl, EXFAT_FAT_EOC);
                if (!NT_SUCCESS(st)) return st;
            }
            last_cl = new_cl;
        }
    }

    uint8_t *cl_buf = (uint8_t *)ExAllocatePoolWithTag(bpc, EXFAT_POOL_TAG);
    if (!cl_buf) return STATUS_INSUFFICIENT_RESOURCES;

    uint32_t done = 0U;
    while (done < len) {
        uint64_t cur_off = offset + done;
        uint32_t cl_idx = (uint32_t)(cur_off / bpc);
        uint32_t in_cl  = (uint32_t)(cur_off % bpc);
        uint32_t chunk  = bpc - in_cl;
        if (chunk > len - done) chunk = len - done;

        uint32_t cl = 0U;
        st = exf_get_nth_cluster(vol, loc.FirstCluster, no_fat, cl_idx, &cl);
        if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG); return st; }

        if (in_cl != 0U || chunk < bpc) {
            st = exf_read_cluster(vol, cl, cl_buf);
            if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG); return st; }
        }
        exf_copy(&cl_buf[in_cl], (const uint8_t *)buf + done, chunk);
        st = exf_write_cluster(vol, cl, cl_buf);
        if (!NT_SUCCESS(st)) { ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG); return st; }
        done += chunk;
    }
    ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);

    if (end_off > loc.DataLength)      loc.DataLength      = end_off;
    if (end_off > loc.ValidDataLength) loc.ValidDataLength = end_off;
    st = exf_update_entry_loc(vol, &loc);
    if (!NT_SUCCESS(st)) return st;
    if (out_written) *out_written = done;
    return STATUS_SUCCESS;
}

NTSTATUS ExfatTruncate(EXFAT_VOLUME *vol, const char *path, uint64_t new_size) {
    if (!vol || !vol->Mounted || !path) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    EXFAT_ENTRY_LOC loc;
    NTSTATUS st = exf_resolve_path(vol, path, &loc);
    if (!NT_SUCCESS(st)) return st;
    if ((loc.Attributes & EXFAT_ATTR_DIRECTORY) != 0U) return STATUS_FILE_IS_A_DIRECTORY;

    st = exf_mark_dirty(vol);
    if (!NT_SUCCESS(st)) return st;

    uint32_t bpc = vol->BytesPerCluster;
    uint32_t old_cls = (loc.DataLength == 0ULL) ? 0U : (uint32_t)((loc.DataLength + bpc - 1ULL) / bpc);
    uint32_t new_cls = (new_size == 0ULL) ? 0U : (uint32_t)((new_size + bpc - 1ULL) / bpc);
    BOOLEAN no_fat = ((loc.SecFlags & EXFAT_FLAG_NO_FAT_CHAIN) != 0U) ? TRUE : FALSE;

    if (new_cls < old_cls) {
        if (new_cls == 0U) {
            st = exf_free_cluster_chain(vol, loc.FirstCluster, loc.DataLength, no_fat);
            if (!NT_SUCCESS(st)) return st;
            loc.FirstCluster = 0U;
            loc.SecFlags |= EXFAT_FLAG_NO_FAT_CHAIN;
        } else {
            uint32_t tail_cl = 0U, free_start = 0U;
            st = exf_get_nth_cluster(vol, loc.FirstCluster, no_fat, new_cls - 1U, &tail_cl);
            if (!NT_SUCCESS(st)) return st;
            if (no_fat) {
                free_start = tail_cl + 1U;
            } else {
                st = exf_fat_get(vol, tail_cl, &free_start);
                if (!NT_SUCCESS(st)) return st;
                st = exf_fat_set(vol, tail_cl, EXFAT_FAT_EOC);
                if (!NT_SUCCESS(st)) return st;
            }
            st = exf_free_cluster_chain(vol, free_start, (uint64_t)(old_cls - new_cls) * bpc, no_fat);
            if (!NT_SUCCESS(st)) return st;
        }
    }
    loc.DataLength = new_size;
    if (loc.ValidDataLength > new_size) loc.ValidDataLength = new_size;
    return exf_update_entry_loc(vol, &loc);
}

NTSTATUS ExfatReadDir(EXFAT_VOLUME *vol, const char *dir_path,
                      EXFAT_DIRENT *out_entries, uint32_t max_entries, uint32_t *out_count) {
    if (out_count) *out_count = 0U;
    if (!vol || !vol->Mounted || !dir_path) return STATUS_INVALID_PARAMETER;

    uint32_t dir_cl = vol->RootCluster;
    if (!((dir_path[0] == '/' || dir_path[0] == '\\') && dir_path[1] == '\0')) {
        EXFAT_ENTRY_LOC loc;
        NTSTATUS st = exf_resolve_path(vol, dir_path, &loc);
        if (!NT_SUCCESS(st)) return st;
        if ((loc.Attributes & EXFAT_ATTR_DIRECTORY) == 0U) return STATUS_NOT_A_DIRECTORY;
        dir_cl = loc.FirstCluster;
    }

    uint32_t bpc = vol->BytesPerCluster;
    uint32_t ents_per_cl = bpc / 32U;
    uint8_t *cl_buf = (uint8_t *)ExAllocatePoolWithTag(bpc, EXFAT_POOL_TAG);
    uint16_t *name_u16 = (uint16_t *)ExAllocatePoolWithTag(EXFAT_MAX_NAME_CHARS * 2U, EXFAT_POOL_TAG);
    if (!cl_buf || !name_u16) {
        if (cl_buf) ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
        if (name_u16) ExFreePoolWithTag(name_u16, EXFAT_POOL_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    uint32_t count = 0U;
    uint32_t cur_cl = dir_cl;
    for (uint32_t guard = 0U; guard < 1024U && exf_valid_cluster(vol, cur_cl); ++guard) {
        NTSTATUS st = exf_read_cluster(vol, cur_cl, cl_buf);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
            ExFreePoolWithTag(name_u16, EXFAT_POOL_TAG);
            return st;
        }
        for (uint32_t i = 0U; i < ents_per_cl; ++i) {
            uint8_t et = cl_buf[i * 32U];
            if (et == EXFAT_ENTRY_EOD) goto done;
            if (et != EXFAT_ENTRY_FILE) continue;
            uint32_t sc = cl_buf[i * 32U + 1U];
            if (sc < 2U || i + 1U + sc > ents_per_cl) {
                ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
                ExFreePoolWithTag(name_u16, EXFAT_POOL_TAG);
                return STATUS_DATA_ERROR;
            }
            const uint8_t *stream = &cl_buf[(i + 1U) * 32U];
            uint32_t nlen = stream[3];
            uint32_t pos = 0U;
            for (uint32_t k = 0U; k < sc - 1U && pos < nlen && pos < EXFAT_MAX_NAME_CHARS; ++k) {
                const uint8_t *fn = &cl_buf[(i + 2U + k) * 32U];
                for (uint32_t c = 0U; c < 15U && pos < nlen && pos < EXFAT_MAX_NAME_CHARS; ++c) {
                    name_u16[pos++] = exf_rd16(&fn[2U + c * 2U]);
                }
            }
            if (out_entries && count < max_entries) {
                out_entries[count].Attributes = exf_rd16(&cl_buf[i * 32U + 4U]);
                out_entries[count].DataLength = exf_rd64(&stream[24]);
                exf_utf16_to_utf8(name_u16, pos, out_entries[count].Name, EXFAT_MAX_NAME_CHARS + 1U);
            }
            count++;
            i += sc;
        }
        uint32_t next_cl = EXFAT_FAT_EOC;
        if (!NT_SUCCESS(exf_fat_get(vol, cur_cl, &next_cl)) ||
            next_cl >= 0xFFFFFFF8U || next_cl < 2U) {
            break;
        }
        cur_cl = next_cl;
    }
done:
    ExFreePoolWithTag(cl_buf, EXFAT_POOL_TAG);
    ExFreePoolWithTag(name_u16, EXFAT_POOL_TAG);
    if (out_count) *out_count = count;
    return STATUS_SUCCESS;
}
