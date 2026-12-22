#include "apex_types.h"
#include "apex_hal.h"
#include "apex_mm.h"
#include "apex_ke.h"
#ifndef STATUS_CRC_ERROR
#define STATUS_CRC_ERROR            ((NTSTATUS)0xC000003FL)
#endif
#ifndef STATUS_INVALID_DEVICE_STATE
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184L)
#endif
#ifndef STATUS_DISK_FULL
#define STATUS_DISK_FULL            ((NTSTATUS)0xC000007FL)
#endif
#include "apex_csprng.h"
#include "apex_ext2.h"
#include "apex_blk.h"

/* ============================================================================
 * Apex OS Milestone 61: Full MBR + UEFI GPT Partition Manager & Formatters
 * Original MIT C11 implementation operating strictly through apex_blk.
 * ============================================================================ */

#define GPT_HEADER_SIG        0x5452415020494645ULL /* "EFI PART" */
#define GPT_REVISION_1_0      0x00010000U
#define GPT_HEADER_SIZE       92U
#define GPT_NUM_ENTRIES       128U
#define GPT_ENTRY_SIZE        128U
#define GPT_ARRAY_BYTES       (GPT_NUM_ENTRIES * GPT_ENTRY_SIZE) /* 16384 */
#define GPT_ARRAY_SECTORS     (GPT_ARRAY_BYTES / 512U)           /* 32 */

typedef struct __attribute__((packed)) _PM_MBR_ENTRY {
    uint8_t  Status;
    uint8_t  FirstChs[3];
    uint8_t  Type;
    uint8_t  LastChs[3];
    uint32_t StartLba;
    uint32_t SectorCount;
} PM_MBR_ENTRY;

typedef struct __attribute__((packed)) _PM_GPT_HEADER {
    uint64_t Signature;
    uint32_t Revision;
    uint32_t HeaderSize;
    uint32_t HeaderCrc32;
    uint32_t Reserved;
    uint64_t MyLba;
    uint64_t AlternateLba;
    uint64_t FirstUsableLba;
    uint64_t LastUsableLba;
    uint8_t  DiskGuid[16];
    uint64_t PartEntryLba;
    uint32_t NumPartEntries;
    uint32_t PartEntrySize;
    uint32_t PartArrayCrc32;
} PM_GPT_HEADER;

typedef struct __attribute__((packed)) _PM_GPT_ENTRY {
    uint8_t  TypeGuid[16];
    uint8_t  UniquePartGuid[16];
    uint64_t FirstLba;
    uint64_t LastLba;
    uint64_t Attributes;
    uint16_t Name[36];
} PM_GPT_ENTRY;

/* Standard UEFI / GPT Partition Type GUIDs (mixed-endian on-disk layout) */
static const uint8_t GUID_ESP[16] = {
    0x28, 0x73, 0x2A, 0xC1, 0x1F, 0xF8, 0xD2, 0x11,
    0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B
};
static const uint8_t GUID_BASIC_DATA[16] = {
    0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
    0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7
};
static const uint8_t GUID_LINUX_FS[16] = {
    0xAF, 0x3D, 0xC6, 0x0F, 0x83, 0x84, 0x72, 0x47,
    0x8E, 0x79, 0x3D, 0x69, 0xD8, 0x47, 0x7D, 0xE4
};
static const uint8_t GUID_BIOS_BOOT[16] = {
    0x48, 0x61, 0x68, 0x21, 0x49, 0x64, 0x6F, 0x6E,
    0x74, 0x4E, 0x65, 0x65, 0x64, 0x45, 0x46, 0x49
};

static void pm_zero(void *dst, size_t len) {
    uint8_t *p = (uint8_t *)dst;
    for (size_t i = 0U; i < len; ++i) p[i] = 0U;
}

static void pm_copy(void *dst, const void *src, size_t len) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0U; i < len; ++i) d[i] = s[i];
}

static BOOLEAN pm_mem_eq(const void *a, const void *b, size_t len) {
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (size_t i = 0U; i < len; ++i) {
        if (pa[i] != pb[i]) return FALSE;
    }
    return TRUE;
}

static BOOLEAN pm_guid_is_zero(const uint8_t g[16]) {
    for (uint32_t i = 0U; i < 16U; ++i) {
        if (g[i] != 0U) return FALSE;
    }
    return TRUE;
}

static void pm_gen_uuid_v4(uint8_t out[16]) {
    if (!NT_SUCCESS(CsprngGenerateBytes(out, 16U))) {
        /* Deterministic fallback only if CSPRNG not yet initialized */
        static uint32_t s_seed = 0x5A17C3E1U;
        for (uint32_t i = 0U; i < 16U; ++i) {
            s_seed = s_seed * 1664525U + 1013904223U;
            out[i] = (uint8_t)((s_seed >> 16) & 0xFFU);
        }
    }
    /* Set RFC 4122 version 4 and variant bits (mixed-endian fields) */
    out[7] = (uint8_t)((out[7] & 0x0FU) | 0x40U);
    out[8] = (uint8_t)((out[8] & 0x3FU) | 0x80U);
}

static void pm_put_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void pm_put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static uint16_t pm_get_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t pm_get_le32(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

uint32_t ApexCrc32(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0U; i < len; ++i) {
        crc ^= (uint32_t)p[i];
        for (uint32_t b = 0U; b < 8U; ++b) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1U));
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

static uint32_t pm_probe_fs_on_range(uint32_t disk_id, uint64_t start_lba, uint64_t sector_count) {
    if (sector_count < 8ULL) return APEX_FS_UNKNOWN;
    uint8_t sec[512];
    if (NT_SUCCESS(ApexBlkReadSectors(disk_id, start_lba, 1U, sec))) {
        if (sec[510] == 0x55U && sec[511] == 0xAAU &&
            sec[82] == 'F' && sec[83] == 'A' && sec[84] == 'T' &&
            sec[85] == '3' && sec[86] == '2') {
            return APEX_FS_FAT32;
        }
    }
    /* ext2 superblock sits at byte offset 1024 (LBA + 2), magic 0xEF53 at +56 */
    if (NT_SUCCESS(ApexBlkReadSectors(disk_id, start_lba + 2ULL, 1U, sec))) {
        if (pm_get_le16(&sec[56]) == 0xEF53U) {
            return APEX_FS_EXT2;
        }
    }
    return APEX_FS_UNKNOWN;
}

static NTSTATUS pm_write_gpt_pair(uint32_t disk_id,
                                  uint64_t total_sectors,
                                  const uint8_t disk_guid[16],
                                  const PM_GPT_ENTRY *entries) {
    if (total_sectors < 128ULL || !disk_guid || !entries) return STATUS_INVALID_PARAMETER;

    uint32_t array_crc = ApexCrc32(entries, GPT_ARRAY_BYTES);

    /* 1. Write Primary Partition Array at LBA 2..33 */
    NTSTATUS st = ApexBlkWriteSectors(disk_id, 2ULL, GPT_ARRAY_SECTORS, entries);
    if (!NT_SUCCESS(st)) return st;

    /* 2. Write Backup Partition Array at LBA (total - 33)..(total - 2) */
    uint64_t backup_arr_lba = total_sectors - 1ULL - (uint64_t)GPT_ARRAY_SECTORS;
    st = ApexBlkWriteSectors(disk_id, backup_arr_lba, GPT_ARRAY_SECTORS, entries);
    if (!NT_SUCCESS(st)) return st;

    /* 3. Build & write Primary GPT Header at LBA 1 */
    uint8_t hdr_sec[512];
    pm_zero(hdr_sec, sizeof(hdr_sec));
    PM_GPT_HEADER *hdr = (PM_GPT_HEADER *)hdr_sec;
    hdr->Signature      = GPT_HEADER_SIG;
    hdr->Revision       = GPT_REVISION_1_0;
    hdr->HeaderSize     = GPT_HEADER_SIZE;
    hdr->HeaderCrc32    = 0U;
    hdr->Reserved       = 0U;
    hdr->MyLba          = 1ULL;
    hdr->AlternateLba   = total_sectors - 1ULL;
    hdr->FirstUsableLba = 34ULL;
    hdr->LastUsableLba  = total_sectors - 34ULL;
    pm_copy(hdr->DiskGuid, disk_guid, 16U);
    hdr->PartEntryLba   = 2ULL;
    hdr->NumPartEntries = GPT_NUM_ENTRIES;
    hdr->PartEntrySize  = GPT_ENTRY_SIZE;
    hdr->PartArrayCrc32 = array_crc;
    hdr->HeaderCrc32    = ApexCrc32(hdr, GPT_HEADER_SIZE);

    st = ApexBlkWriteSectors(disk_id, 1ULL, 1U, hdr_sec);
    if (!NT_SUCCESS(st)) return st;

    /* 4. Build & write Backup GPT Header at LBA (total - 1) */
    hdr->MyLba          = total_sectors - 1ULL;
    hdr->AlternateLba   = 1ULL;
    hdr->PartEntryLba   = backup_arr_lba;
    hdr->HeaderCrc32    = 0U;
    hdr->HeaderCrc32    = ApexCrc32(hdr, GPT_HEADER_SIZE);

    st = ApexBlkWriteSectors(disk_id, total_sectors - 1ULL, 1U, hdr_sec);
    if (!NT_SUCCESS(st)) return st;

    return ApexBlkFlush(disk_id);
}

static BOOLEAN pm_validate_gpt_header(const uint8_t sec[512], uint64_t expected_lba, PM_GPT_HEADER *out_hdr) {
    PM_GPT_HEADER hdr;
    pm_copy(&hdr, sec, sizeof(hdr));
    if (hdr.Signature != GPT_HEADER_SIG) return FALSE;
    if (hdr.HeaderSize < GPT_HEADER_SIZE || hdr.HeaderSize > 512U) return FALSE;
    if (hdr.MyLba != expected_lba) return FALSE;
    if (hdr.PartEntrySize != GPT_ENTRY_SIZE || hdr.NumPartEntries == 0U || hdr.NumPartEntries > GPT_NUM_ENTRIES) {
        return FALSE;
    }
    uint8_t tmp[512];
    pm_copy(tmp, sec, hdr.HeaderSize);
    pm_put_le32(&tmp[16], 0U);
    uint32_t calc = ApexCrc32(tmp, hdr.HeaderSize);
    if (calc != hdr.HeaderCrc32) return FALSE;
    if (out_hdr) *out_hdr = hdr;
    return TRUE;
}

NTSTATUS ApexPartInspectDisk(uint32_t disk_id,
                             APEX_PART_ENTRY_INFO *out_parts,
                             uint32_t max_parts,
                             uint32_t *out_count,
                             uint32_t *out_scheme) {
    if (out_count) *out_count = 0U;
    if (out_scheme) *out_scheme = APEX_SCHEME_RAW;

    APEX_BLOCK_DEV *bd = ApexBlkGetBlockDev(disk_id);
    if (!bd || bd->SectorSize != 512U || bd->SectorCount < 64ULL) {
        return STATUS_INVALID_PARAMETER;
    }

    uint8_t lba0[512];
    NTSTATUS st = ApexBlkReadSectors(disk_id, 0ULL, 1U, lba0);
    if (!NT_SUCCESS(st)) return st;

    if (lba0[510] != 0x55U || lba0[511] != 0xAAU) {
        return STATUS_SUCCESS; /* RAW unpartitioned disk */
    }

    /* Check for GPT protective MBR (type 0xEE) + valid LBA 1 GPT Header */
    BOOLEAN has_protective_ee = FALSE;
    for (uint32_t i = 0U; i < 4U; ++i) {
        PM_MBR_ENTRY me;
        pm_copy(&me, &lba0[446U + i * 16U], sizeof(me));
        if (me.Type == 0xEEU) {
            has_protective_ee = TRUE;
            break;
        }
    }

    if (has_protective_ee) {
        uint8_t lba1[512];
        PM_GPT_HEADER hdr;
        if (NT_SUCCESS(ApexBlkReadSectors(disk_id, 1ULL, 1U, lba1)) &&
            pm_validate_gpt_header(lba1, 1ULL, &hdr)) {
            PM_GPT_ENTRY *entries = (PM_GPT_ENTRY *)ExAllocatePoolWithTag(GPT_ARRAY_BYTES, 0x31364D50U);
            if (!entries) return STATUS_INSUFFICIENT_RESOURCES;
            pm_zero(entries, GPT_ARRAY_BYTES);
            st = ApexBlkReadSectors(disk_id, hdr.PartEntryLba, GPT_ARRAY_SECTORS, entries);
            if (!NT_SUCCESS(st)) {
                ExFreePoolWithTag(entries, 0x31364D50U);
                return st;
            }
            if (ApexCrc32(entries, GPT_ARRAY_BYTES) != hdr.PartArrayCrc32) {
                ExFreePoolWithTag(entries, 0x31364D50U);
                return STATUS_CRC_ERROR;
            }
            if (out_scheme) *out_scheme = APEX_SCHEME_GPT;
            uint32_t cnt = 0U;
            for (uint32_t i = 0U; i < hdr.NumPartEntries; ++i) {
                if (pm_guid_is_zero(entries[i].TypeGuid)) continue;
                if (entries[i].FirstLba == 0ULL || entries[i].LastLba < entries[i].FirstLba) continue;
                if (out_parts && cnt < max_parts) {
                    APEX_PART_ENTRY_INFO *pi = &out_parts[cnt];
                    pm_zero(pi, sizeof(*pi));
                    pi->DiskId = disk_id;
                    pi->PartIndex = i + 1U;
                    pi->Scheme = APEX_SCHEME_GPT;
                    pi->MbrType = 0U;
                    pi->Active = ((entries[i].Attributes & 0x04ULL) != 0ULL) ? 1U : 0U;
                    pi->StartLba = entries[i].FirstLba;
                    pi->SectorCount = (entries[i].LastLba - entries[i].FirstLba) + 1ULL;
                    pi->SizeMiB = (pi->SectorCount * 512ULL) / (1024ULL * 1024ULL);
                    pm_copy(pi->TypeGuid, entries[i].TypeGuid, 16U);
                    pm_copy(pi->PartGuid, entries[i].UniquePartGuid, 16U);
                    for (uint32_t c = 0U; c < 35U && entries[i].Name[c] != 0U; ++c) {
                        uint16_t ch = entries[i].Name[c];
                        pi->Name[c] = (ch >= 32U && ch < 127U) ? (char)ch : '?';
                    }
                    uint32_t probed = pm_probe_fs_on_range(disk_id, pi->StartLba, pi->SectorCount);
                    if (pm_mem_eq(entries[i].TypeGuid, GUID_ESP, 16U)) {
                        pi->FsType = (probed == APEX_FS_FAT32) ? APEX_FS_EFI_SYS : APEX_FS_EFI_SYS;
                    } else if (pm_mem_eq(entries[i].TypeGuid, GUID_BIOS_BOOT, 16U)) {
                        pi->FsType = APEX_FS_BIOS_BOOT;
                    } else {
                        pi->FsType = probed;
                    }
                }
                cnt++;
            }
            ExFreePoolWithTag(entries, 0x31364D50U);
            if (out_count) *out_count = cnt;
            return STATUS_SUCCESS;
        }
    }

    /* Standard MBR */
    if (out_scheme) *out_scheme = APEX_SCHEME_MBR;
    uint32_t cnt = 0U;
    for (uint32_t i = 0U; i < 4U; ++i) {
        PM_MBR_ENTRY me;
        pm_copy(&me, &lba0[446U + i * 16U], sizeof(me));
        if (me.Type == 0U || me.SectorCount == 0U) continue;
        if (out_parts && cnt < max_parts) {
            APEX_PART_ENTRY_INFO *pi = &out_parts[cnt];
            pm_zero(pi, sizeof(*pi));
            pi->DiskId = disk_id;
            pi->PartIndex = i + 1U;
            pi->Scheme = APEX_SCHEME_MBR;
            pi->MbrType = me.Type;
            pi->Active = (me.Status == 0x80U) ? 1U : 0U;
            pi->StartLba = (uint64_t)me.StartLba;
            pi->SectorCount = (uint64_t)me.SectorCount;
            pi->SizeMiB = (pi->SectorCount * 512ULL) / (1024ULL * 1024ULL);
            uint32_t probed = pm_probe_fs_on_range(disk_id, pi->StartLba, pi->SectorCount);
            if (probed != APEX_FS_UNKNOWN) {
                pi->FsType = probed;
            } else if (me.Type == 0x0BU || me.Type == 0x0CU) {
                pi->FsType = APEX_FS_FAT32;
            } else if (me.Type == 0x83U) {
                pi->FsType = APEX_FS_EXT2;
            } else if (me.Type == 0xEFU) {
                pi->FsType = APEX_FS_EFI_SYS;
            }
        }
        cnt++;
    }
    if (out_count) *out_count = cnt;
    return STATUS_SUCCESS;
}

NTSTATUS ApexPartClean(uint32_t disk_id) {
    APEX_BLOCK_DEV *bd = ApexBlkGetBlockDev(disk_id);
    if (!bd || bd->ReadOnly || bd->SectorSize != 512U || bd->SectorCount < 128ULL) {
        return STATUS_INVALID_PARAMETER;
    }
    uint8_t zero_sec[512];
    pm_zero(zero_sec, sizeof(zero_sec));

    for (uint64_t lba = 0ULL; lba < 34ULL; ++lba) {
        NTSTATUS st = ApexBlkWriteSectors(disk_id, lba, 1U, zero_sec);
        if (!NT_SUCCESS(st)) return st;
    }
    uint64_t tail_start = bd->SectorCount - 34ULL;
    for (uint64_t lba = tail_start; lba < bd->SectorCount; ++lba) {
        NTSTATUS st = ApexBlkWriteSectors(disk_id, lba, 1U, zero_sec);
        if (!NT_SUCCESS(st)) return st;
    }
    NTSTATUS st = ApexBlkFlush(disk_id);
    if (!NT_SUCCESS(st)) return st;
    (void)ApexVolRescanAll();
    return STATUS_SUCCESS;
}

NTSTATUS ApexPartConvertMbr(uint32_t disk_id) {
    NTSTATUS st = ApexPartClean(disk_id);
    if (!NT_SUCCESS(st)) return st;

    uint8_t mbr[512];
    pm_zero(mbr, sizeof(mbr));
    uint8_t rnd[16];
    pm_gen_uuid_v4(rnd);
    pm_copy(&mbr[440], rnd, 4U); /* 32-bit NT disk signature */
    mbr[510] = 0x55U;
    mbr[511] = 0xAAU;

    st = ApexBlkWriteSectors(disk_id, 0ULL, 1U, mbr);
    if (!NT_SUCCESS(st)) return st;
    st = ApexBlkFlush(disk_id);
    if (!NT_SUCCESS(st)) return st;
    (void)ApexVolRescanAll();
    return STATUS_SUCCESS;
}

NTSTATUS ApexPartConvertGpt(uint32_t disk_id) {
    APEX_BLOCK_DEV *bd = ApexBlkGetBlockDev(disk_id);
    if (!bd || bd->ReadOnly || bd->SectorSize != 512U || bd->SectorCount < 256ULL) {
        return STATUS_INVALID_PARAMETER;
    }
    NTSTATUS st = ApexPartClean(disk_id);
    if (!NT_SUCCESS(st)) return st;

    /* 1. Write Protective MBR (type 0xEE) at LBA 0 */
    uint8_t mbr[512];
    pm_zero(mbr, sizeof(mbr));
    PM_MBR_ENTRY prot;
    pm_zero(&prot, sizeof(prot));
    prot.Status = 0x00U;
    prot.FirstChs[0] = 0x00U;
    prot.FirstChs[1] = 0x02U;
    prot.FirstChs[2] = 0x00U;
    prot.Type = 0xEEU;
    prot.LastChs[0] = 0xFFU;
    prot.LastChs[1] = 0xFFU;
    prot.LastChs[2] = 0xFFU;
    prot.StartLba = 1U;
    uint64_t prot_len = bd->SectorCount - 1ULL;
    prot.SectorCount = (prot_len > 0xFFFFFFFFULL) ? 0xFFFFFFFFU : (uint32_t)prot_len;
    pm_copy(&mbr[446], &prot, sizeof(prot));
    mbr[510] = 0x55U;
    mbr[511] = 0xAAU;

    st = ApexBlkWriteSectors(disk_id, 0ULL, 1U, mbr);
    if (!NT_SUCCESS(st)) return st;

    /* 2. Write empty Primary + Backup GPT headers & 128-entry arrays */
    PM_GPT_ENTRY *entries = (PM_GPT_ENTRY *)ExAllocatePoolWithTag(GPT_ARRAY_BYTES, 0x31364D50U);
    if (!entries) return STATUS_INSUFFICIENT_RESOURCES;
    pm_zero(entries, GPT_ARRAY_BYTES);

    uint8_t disk_guid[16];
    pm_gen_uuid_v4(disk_guid);
    st = pm_write_gpt_pair(disk_id, bd->SectorCount, disk_guid, entries);
    ExFreePoolWithTag(entries, 0x31364D50U);
    if (!NT_SUCCESS(st)) return st;

    (void)ApexVolRescanAll();
    return STATUS_SUCCESS;
}

static uint64_t pm_align_up(uint64_t val, uint64_t align) {
    if (align == 0ULL) return val;
    return ((val + align - 1ULL) / align) * align;
}

NTSTATUS ApexPartCreate(uint32_t disk_id,
                        uint32_t part_kind,
                        uint64_t size_mib,
                        uint32_t *out_part_index) {
    APEX_BLOCK_DEV *bd = ApexBlkGetBlockDev(disk_id);
    if (!bd || bd->ReadOnly || bd->SectorSize != 512U || bd->SectorCount < 256ULL) {
        return STATUS_INVALID_PARAMETER;
    }

    APEX_PART_ENTRY_INFO cur[APEX_BLK_MAX_PARTS_PER_DISK];
    uint32_t cur_cnt = 0U, scheme = APEX_SCHEME_RAW;
    NTSTATUS st = ApexPartInspectDisk(disk_id, cur, APEX_BLK_MAX_PARTS_PER_DISK, &cur_cnt, &scheme);
    if (!NT_SUCCESS(st)) return st;

    if (scheme != APEX_SCHEME_MBR && scheme != APEX_SCHEME_GPT) {
        return STATUS_INVALID_DEVICE_STATE;
    }

    uint64_t align = (bd->SectorCount >= 8192ULL) ? 2048ULL : 64ULL;
    uint64_t first_usable = (scheme == APEX_SCHEME_GPT) ? 34ULL : 2048ULL;
    uint64_t last_usable  = (scheme == APEX_SCHEME_GPT) ? (bd->SectorCount - 34ULL) : (bd->SectorCount - 1ULL);
    if (bd->SectorCount < 8192ULL && scheme == APEX_SCHEME_MBR) first_usable = 64ULL;

    /* Find highest end LBA among existing partitions */
    uint64_t next_start = pm_align_up(first_usable, align);
    for (uint32_t i = 0U; i < cur_cnt; ++i) {
        uint64_t end_excl = cur[i].StartLba + cur[i].SectorCount;
        if (end_excl > next_start) {
            next_start = pm_align_up(end_excl, align);
        }
    }

    if (next_start > last_usable) return STATUS_DISK_FULL;
    uint64_t avail_sectors = (last_usable - next_start) + 1ULL;
    uint64_t req_sectors = (size_mib == 0ULL) ? avail_sectors : (size_mib * 2048ULL);
    if (req_sectors > avail_sectors) req_sectors = avail_sectors;
    if (req_sectors < 64ULL) return STATUS_DISK_FULL;

    if (scheme == APEX_SCHEME_MBR) {
        uint8_t mbr[512];
        st = ApexBlkReadSectors(disk_id, 0ULL, 1U, mbr);
        if (!NT_SUCCESS(st)) return st;

        int free_slot = -1;
        for (int i = 0; i < 4; ++i) {
            PM_MBR_ENTRY me;
            pm_copy(&me, &mbr[446U + (uint32_t)i * 16U], sizeof(me));
            if (me.Type == 0U && me.SectorCount == 0U) {
                free_slot = i;
                break;
            }
        }
        if (free_slot < 0) return STATUS_INSUFFICIENT_RESOURCES;

        PM_MBR_ENTRY me;
        pm_zero(&me, sizeof(me));
        me.Status = 0x00U;
        me.FirstChs[0] = 0xFEU; me.FirstChs[1] = 0xFFU; me.FirstChs[2] = 0xFFU;
        me.LastChs[0]  = 0xFEU; me.LastChs[1]  = 0xFFU; me.LastChs[2]  = 0xFFU;
        if (part_kind == APEX_PART_KIND_EXT2) me.Type = 0x83U;
        else if (part_kind == APEX_PART_KIND_ESP) me.Type = 0xEFU;
        else me.Type = 0x0CU; /* FAT32 LBA */
        me.StartLba = (uint32_t)next_start;
        me.SectorCount = (uint32_t)req_sectors;
        pm_copy(&mbr[446U + (uint32_t)free_slot * 16U], &me, sizeof(me));

        st = ApexBlkWriteSectors(disk_id, 0ULL, 1U, mbr);
        if (!NT_SUCCESS(st)) return st;
        st = ApexBlkFlush(disk_id);
        if (!NT_SUCCESS(st)) return st;
        if (out_part_index) *out_part_index = (uint32_t)(free_slot + 1);
        (void)ApexVolRescanAll();
        return STATUS_SUCCESS;
    }

    /* GPT partition creation */
    uint8_t lba1[512];
    PM_GPT_HEADER hdr;
    st = ApexBlkReadSectors(disk_id, 1ULL, 1U, lba1);
    if (!NT_SUCCESS(st)) return st;
    if (!pm_validate_gpt_header(lba1, 1ULL, &hdr)) return STATUS_CRC_ERROR;

    PM_GPT_ENTRY *entries = (PM_GPT_ENTRY *)ExAllocatePoolWithTag(GPT_ARRAY_BYTES, 0x31364D50U);
    if (!entries) return STATUS_INSUFFICIENT_RESOURCES;
    st = ApexBlkReadSectors(disk_id, hdr.PartEntryLba, GPT_ARRAY_SECTORS, entries);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(entries, 0x31364D50U);
        return st;
    }

    int free_slot = -1;
    for (int i = 0; i < (int)GPT_NUM_ENTRIES; ++i) {
        if (pm_guid_is_zero(entries[i].TypeGuid)) {
            free_slot = i;
            break;
        }
    }
    if (free_slot < 0) {
        ExFreePoolWithTag(entries, 0x31364D50U);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    PM_GPT_ENTRY *pe = &entries[free_slot];
    pm_zero(pe, sizeof(*pe));
    const char *pname = "Apex Data";
    if (part_kind == APEX_PART_KIND_ESP) {
        pm_copy(pe->TypeGuid, GUID_ESP, 16U);
        pname = "EFI System";
    } else if (part_kind == APEX_PART_KIND_EXT2) {
        pm_copy(pe->TypeGuid, GUID_LINUX_FS, 16U);
        pname = "Apex Root";
    } else if (part_kind == APEX_PART_KIND_BIOS_BOOT) {
        pm_copy(pe->TypeGuid, GUID_BIOS_BOOT, 16U);
        pname = "BIOS Boot";
    } else {
        pm_copy(pe->TypeGuid, GUID_BASIC_DATA, 16U);
        pname = "Apex FAT32";
    }
    pm_gen_uuid_v4(pe->UniquePartGuid);
    pe->FirstLba = next_start;
    pe->LastLba  = next_start + req_sectors - 1ULL;
    pe->Attributes = 0ULL;
    for (uint32_t c = 0U; pname[c] != '\0' && c < 35U; ++c) {
        pe->Name[c] = (uint16_t)(uint8_t)pname[c];
    }

    st = pm_write_gpt_pair(disk_id, bd->SectorCount, hdr.DiskGuid, entries);
    ExFreePoolWithTag(entries, 0x31364D50U);
    if (!NT_SUCCESS(st)) return st;

    if (out_part_index) *out_part_index = (uint32_t)(free_slot + 1);
    (void)ApexVolRescanAll();
    return STATUS_SUCCESS;
}

NTSTATUS ApexPartDelete(uint32_t disk_id, uint32_t part_index) {
    if (part_index == 0U) return STATUS_INVALID_PARAMETER;
    APEX_BLOCK_DEV *bd = ApexBlkGetBlockDev(disk_id);
    if (!bd || bd->ReadOnly || bd->SectorSize != 512U) return STATUS_INVALID_PARAMETER;

    uint32_t cnt = 0U, scheme = APEX_SCHEME_RAW;
    NTSTATUS st = ApexPartInspectDisk(disk_id, NULL, 0U, &cnt, &scheme);
    if (!NT_SUCCESS(st)) return st;

    if (scheme == APEX_SCHEME_MBR) {
        if (part_index > 4U) return STATUS_INVALID_PARAMETER;
        uint8_t mbr[512];
        st = ApexBlkReadSectors(disk_id, 0ULL, 1U, mbr);
        if (!NT_SUCCESS(st)) return st;
        pm_zero(&mbr[446U + (part_index - 1U) * 16U], 16U);
        st = ApexBlkWriteSectors(disk_id, 0ULL, 1U, mbr);
        if (!NT_SUCCESS(st)) return st;
        st = ApexBlkFlush(disk_id);
        if (NT_SUCCESS(st)) (void)ApexVolRescanAll();
        return st;
    }

    if (scheme == APEX_SCHEME_GPT) {
        if (part_index > GPT_NUM_ENTRIES) return STATUS_INVALID_PARAMETER;
        uint8_t lba1[512];
        PM_GPT_HEADER hdr;
        st = ApexBlkReadSectors(disk_id, 1ULL, 1U, lba1);
        if (!NT_SUCCESS(st)) return st;
        if (!pm_validate_gpt_header(lba1, 1ULL, &hdr)) return STATUS_CRC_ERROR;

        PM_GPT_ENTRY *entries = (PM_GPT_ENTRY *)ExAllocatePoolWithTag(GPT_ARRAY_BYTES, 0x31364D50U);
        if (!entries) return STATUS_INSUFFICIENT_RESOURCES;
        st = ApexBlkReadSectors(disk_id, hdr.PartEntryLba, GPT_ARRAY_SECTORS, entries);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(entries, 0x31364D50U);
            return st;
        }
        pm_zero(&entries[part_index - 1U], sizeof(PM_GPT_ENTRY));
        st = pm_write_gpt_pair(disk_id, bd->SectorCount, hdr.DiskGuid, entries);
        ExFreePoolWithTag(entries, 0x31364D50U);
        if (NT_SUCCESS(st)) (void)ApexVolRescanAll();
        return st;
    }

    return STATUS_INVALID_DEVICE_STATE;
}

NTSTATUS ApexPartSetActive(uint32_t disk_id, uint32_t part_index) {
    if (part_index == 0U) return STATUS_INVALID_PARAMETER;
    APEX_BLOCK_DEV *bd = ApexBlkGetBlockDev(disk_id);
    if (!bd || bd->ReadOnly || bd->SectorSize != 512U) return STATUS_INVALID_PARAMETER;

    uint32_t cnt = 0U, scheme = APEX_SCHEME_RAW;
    NTSTATUS st = ApexPartInspectDisk(disk_id, NULL, 0U, &cnt, &scheme);
    if (!NT_SUCCESS(st)) return st;

    if (scheme == APEX_SCHEME_MBR) {
        if (part_index > 4U) return STATUS_INVALID_PARAMETER;
        uint8_t mbr[512];
        st = ApexBlkReadSectors(disk_id, 0ULL, 1U, mbr);
        if (!NT_SUCCESS(st)) return st;
        for (uint32_t i = 0U; i < 4U; ++i) {
            mbr[446U + i * 16U] = (i == (part_index - 1U)) ? 0x80U : 0x00U;
        }
        st = ApexBlkWriteSectors(disk_id, 0ULL, 1U, mbr);
        if (!NT_SUCCESS(st)) return st;
        st = ApexBlkFlush(disk_id);
        if (NT_SUCCESS(st)) (void)ApexVolRescanAll();
        return st;
    }

    if (scheme == APEX_SCHEME_GPT) {
        if (part_index > GPT_NUM_ENTRIES) return STATUS_INVALID_PARAMETER;
        uint8_t lba1[512];
        PM_GPT_HEADER hdr;
        st = ApexBlkReadSectors(disk_id, 1ULL, 1U, lba1);
        if (!NT_SUCCESS(st)) return st;
        if (!pm_validate_gpt_header(lba1, 1ULL, &hdr)) return STATUS_CRC_ERROR;

        PM_GPT_ENTRY *entries = (PM_GPT_ENTRY *)ExAllocatePoolWithTag(GPT_ARRAY_BYTES, 0x31364D50U);
        if (!entries) return STATUS_INSUFFICIENT_RESOURCES;
        st = ApexBlkReadSectors(disk_id, hdr.PartEntryLba, GPT_ARRAY_SECTORS, entries);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(entries, 0x31364D50U);
            return st;
        }
        if (pm_guid_is_zero(entries[part_index - 1U].TypeGuid)) {
            ExFreePoolWithTag(entries, 0x31364D50U);
            return STATUS_OBJECT_NAME_NOT_FOUND;
        }
        entries[part_index - 1U].Attributes |= 0x04ULL; /* Legacy BIOS Bootable */
        st = pm_write_gpt_pair(disk_id, bd->SectorCount, hdr.DiskGuid, entries);
        ExFreePoolWithTag(entries, 0x31364D50U);
        if (NT_SUCCESS(st)) (void)ApexVolRescanAll();
        return st;
    }

    return STATUS_INVALID_DEVICE_STATE;
}

static NTSTATUS pm_format_fat32_slice(APEX_BLOCK_DEV *slice, uint64_t hidden_lba, const char *label) {
    if (!slice || slice->ReadOnly || slice->SectorSize != 512U || slice->SectorCount < 66600ULL) {
        /* FAT32 spec requires >= 65525 clusters; at 1 sector/cluster that requires >= ~33 MiB */
        return STATUS_INVALID_PARAMETER;
    }

    uint32_t total_sec = (uint32_t)slice->SectorCount;
    uint32_t reserved  = 32U;
    uint32_t num_fats  = 2U;
    uint32_t spc       = (total_sec < 524288U) ? 1U : ((total_sec < 16777216U) ? 8U : 16U);

    uint32_t fat_sz = 1U;
    uint32_t clusters = 0U;
    for (uint32_t it = 0U; it < 8U; ++it) {
        if (total_sec <= reserved + num_fats * fat_sz) return STATUS_INVALID_PARAMETER;
        uint32_t data_sec = total_sec - reserved - (num_fats * fat_sz);
        clusters = data_sec / spc;
        uint32_t next_fat = ((clusters + 2U) * 4U + 511U) / 512U;
        if (next_fat == fat_sz) break;
        fat_sz = next_fat;
    }
    if (clusters < 65525U) return STATUS_INVALID_PARAMETER;

    /* Format 11-char uppercase FAT volume label */
    char vol_lbl[11];
    for (uint32_t i = 0U; i < 11U; ++i) vol_lbl[i] = ' ';
    if (label && label[0] != '\0') {
        for (uint32_t i = 0U; i < 11U && label[i] != '\0'; ++i) {
            char c = label[i];
            if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
            vol_lbl[i] = c;
        }
    } else {
        const char *def = "APEXOS     ";
        pm_copy(vol_lbl, def, 11U);
    }

    uint8_t bpb[512];
    pm_zero(bpb, sizeof(bpb));
    bpb[0] = 0xEBU; bpb[1] = 0x58U; bpb[2] = 0x90U;
    pm_copy(&bpb[3], "MSDOS5.0", 8U);
    pm_put_le16(&bpb[11], 512U);            /* BytesPerSec */
    bpb[13] = (uint8_t)spc;                 /* SecPerClus */
    pm_put_le16(&bpb[14], (uint16_t)reserved);
    bpb[16] = (uint8_t)num_fats;
    pm_put_le16(&bpb[17], 0U);              /* RootEntCnt = 0 for FAT32 */
    pm_put_le16(&bpb[19], 0U);              /* TotSec16 = 0 */
    bpb[21] = 0xF8U;                        /* Media */
    pm_put_le16(&bpb[22], 0U);              /* FATSz16 = 0 */
    pm_put_le16(&bpb[24], 63U);             /* SecPerTrk */
    pm_put_le16(&bpb[26], 255U);            /* NumHeads */
    pm_put_le32(&bpb[28], (uint32_t)hidden_lba);
    pm_put_le32(&bpb[32], total_sec);       /* TotSec32 */
    pm_put_le32(&bpb[36], fat_sz);          /* FATSz32 */
    pm_put_le16(&bpb[40], 0U);              /* ExtFlags */
    pm_put_le16(&bpb[42], 0U);              /* FSVer */
    pm_put_le32(&bpb[44], 2U);              /* RootClus */
    pm_put_le16(&bpb[48], 1U);              /* FSInfo */
    pm_put_le16(&bpb[50], 6U);              /* BkBootSec */
    bpb[64] = 0x80U;                        /* DrvNum */
    bpb[66] = 0x29U;                        /* BootSig */
    uint8_t vid[16];
    pm_gen_uuid_v4(vid);
    pm_copy(&bpb[67], vid, 4U);             /* VolID */
    pm_copy(&bpb[71], vol_lbl, 11U);        /* VolLab */
    pm_copy(&bpb[82], "FAT32   ", 8U);      /* FilSysType */
    bpb[510] = 0x55U;
    bpb[511] = 0xAAU;

    uint8_t fsinfo[512];
    pm_zero(fsinfo, sizeof(fsinfo));
    pm_put_le32(&fsinfo[0],   0x41615252U);
    pm_put_le32(&fsinfo[484], 0x61417272U);
    pm_put_le32(&fsinfo[488], clusters - 1U); /* Free_Count (root cluster 2 allocated) */
    pm_put_le32(&fsinfo[492], 3U);            /* Nxt_Free */
    pm_put_le32(&fsinfo[508], 0xAA550000U);

    uint8_t zero_sec[512];
    pm_zero(zero_sec, sizeof(zero_sec));

    /* Zero reserved region, then write BPB (0 & 6) and FSInfo (1 & 7) */
    for (uint32_t s = 0U; s < reserved; ++s) {
        NTSTATUS st = slice->WriteSectors(slice, (uint64_t)s, 1U, zero_sec);
        if (!NT_SUCCESS(st)) return st;
    }
    NTSTATUS st = slice->WriteSectors(slice, 0ULL, 1U, bpb);
    if (!NT_SUCCESS(st)) return st;
    st = slice->WriteSectors(slice, 1ULL, 1U, fsinfo);
    if (!NT_SUCCESS(st)) return st;
    st = slice->WriteSectors(slice, 6ULL, 1U, bpb);
    if (!NT_SUCCESS(st)) return st;
    st = slice->WriteSectors(slice, 7ULL, 1U, fsinfo);
    if (!NT_SUCCESS(st)) return st;

    /* Zero FAT1 + FAT2 in 16-sector chunks */
    uint8_t *zchunk = (uint8_t *)ExAllocatePoolWithTag(8192U, 0x31364D50U);
    if (!zchunk) return STATUS_INSUFFICIENT_RESOURCES;
    pm_zero(zchunk, 8192U);

    uint32_t total_fat_secs = num_fats * fat_sz;
    uint32_t written = 0U;
    while (written < total_fat_secs) {
        uint32_t n = total_fat_secs - written;
        if (n > 16U) n = 16U;
        st = slice->WriteSectors(slice, (uint64_t)(reserved + written), n, zchunk);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(zchunk, 0x31364D50U);
            return st;
        }
        written += n;
    }
    ExFreePoolWithTag(zchunk, 0x31364D50U);

    /* Write FAT1[0] and FAT2[0] reserved entries + Root Cluster 2 EOC */
    uint8_t fat0[512];
    pm_zero(fat0, sizeof(fat0));
    pm_put_le32(&fat0[0], 0x0FFFFFF8U);
    pm_put_le32(&fat0[4], 0x0FFFFFFFU);
    pm_put_le32(&fat0[8], 0x0FFFFFFFU);

    st = slice->WriteSectors(slice, (uint64_t)reserved, 1U, fat0);
    if (!NT_SUCCESS(st)) return st;
    st = slice->WriteSectors(slice, (uint64_t)(reserved + fat_sz), 1U, fat0);
    if (!NT_SUCCESS(st)) return st;

    /* Zero Root Directory Cluster 2 and place matching Volume Label entry */
    uint64_t root_lba = (uint64_t)(reserved + num_fats * fat_sz);
    uint8_t root0[512];
    pm_zero(root0, sizeof(root0));
    pm_copy(&root0[0], vol_lbl, 11U);
    root0[11] = 0x08U; /* ATTR_VOLUME_ID */
    st = slice->WriteSectors(slice, root_lba, 1U, root0);
    if (!NT_SUCCESS(st)) return st;
    for (uint32_t s = 1U; s < spc; ++s) {
        st = slice->WriteSectors(slice, root_lba + (uint64_t)s, 1U, zero_sec);
        if (!NT_SUCCESS(st)) return st;
    }

    return slice->Flush ? slice->Flush(slice) : STATUS_SUCCESS;
}

NTSTATUS ApexPartFormat(uint32_t disk_id,
                        uint32_t part_index,
                        uint32_t fs_type,
                        const char *label) {
    if (part_index == 0U) return STATUS_INVALID_PARAMETER;
    APEX_BLOCK_DEV *bd = ApexBlkGetBlockDev(disk_id);
    if (!bd || bd->ReadOnly || bd->SectorSize != 512U) return STATUS_INVALID_PARAMETER;

    APEX_PART_ENTRY_INFO parts[APEX_BLK_MAX_PARTS_PER_DISK];
    uint32_t cnt = 0U, scheme = APEX_SCHEME_RAW;
    NTSTATUS st = ApexPartInspectDisk(disk_id, parts, APEX_BLK_MAX_PARTS_PER_DISK, &cnt, &scheme);
    if (!NT_SUCCESS(st)) return st;

    const APEX_PART_ENTRY_INFO *target = NULL;
    for (uint32_t i = 0U; i < cnt; ++i) {
        if (parts[i].PartIndex == part_index) {
            target = &parts[i];
            break;
        }
    }
    if (!target) return STATUS_OBJECT_NAME_NOT_FOUND;

    APEX_BLOCK_DEV slice;
    APEX_BLK_SLICE_CTX sctx;
    ApexBlkInitSlice(&slice, &sctx, bd, target->StartLba, target->SectorCount, FALSE);

    if (fs_type == APEX_FS_FAT32 || fs_type == APEX_FS_EFI_SYS) {
        st = pm_format_fat32_slice(&slice, target->StartLba, label);
    } else if (fs_type == APEX_FS_EXT2) {
        st = Ext2Format(&slice, 1024U, (label && label[0] != '\0') ? label : "APEXROOT");
    } else {
        return STATUS_NOT_SUPPORTED;
    }

    if (NT_SUCCESS(st)) {
        (void)ApexVolRescanAll();
    }
    return st;
}
