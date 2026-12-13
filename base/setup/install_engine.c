/* ============================================================================
 * Apex OS Milestone 41/44 - Installation Engine & Target Verification
 * Design Rev 2 (M44-04):
 *   - Independent MBR + GRUB 2.14 embedding gap (LBA 1..2047)
 *   - Partition 1 (0x0C): 260 MiB compliant FAT32 (LBA 2,048..534,527;
 *     532,480 sec, SPC=8, Rsvd=32, NumFATs=2, FATSz32=520, DataStartRel=1,072,
 *     CountOfClusters=66,426 [2..66,427]), byte-identical boot (0..2) and
 *     backup (6..8), packed 176 B APEX_BOOT_CONFIG v2 ('BOT2') at rel sector 16
 *     (abs LBA 2,064), and all 10 mandatory \APEX\* release runtime files.
 *   - Partition 2 (0x83 ext2 default bootable; 0x07 exFAT Experimental non-boot):
 *     LBA 534,528..end; ext2 aligned down to whole 4 KiB blocks (multiple of 8
 *     sectors) so MBR SectorCount equals s_blocks_count * 8 exactly.
 *   - Strict 8-stage ordering (0..7) with explicit MbrInvalidated tracking,
 *     read-only 4 KiB streaming Stage 5 PRE_ACTIVATE_VERIFY barrier (zero
 *     executable MBR writes on failure), and Stage 6a/6b/6c activation (zero
 *     writes after 6b, including on 6c read-back failure).
 * ============================================================================ */

#include "apex_types.h"
#include "apex_install.h"

#ifdef APEX_HOST_BUILD
extern void *ExAllocatePoolWithTag(SIZE_T size, ULONG tag);
extern void  ExFreePoolWithTag(void *ptr, ULONG tag);
#else
#include "apex_mm.h"
#include "apex_ke.h"
#endif

#define INST_POOL_TAG     0x54534E49U /* 'INST' */
#define INST_SECTOR_SIZE  512U
#define INST_CHUNK_SECS   8U          /* 4 KiB streaming buffer */
#define INST_DEFAULT_DATE 0x5821U     /* 2024-01-01 */

static const char *const k_RequiredRuntimeNames[APEX_INSTALL_RUNTIME_COUNT] = {
    "SYSTEM.HIV",
    "KERNEL32.DLL",
    "MSVCRT.DLL",
    "USER32.DLL",
    "GDI32.DLL",
    "EXTM28.EXE",
    "MD2HTML.EXE",
    "MINIGZIP.EXE",
    "XXD.EXE",
    "M27DOC.MD"
};

static const char k_InstalledGrubCfg[] =
    "serial --unit=0 --speed=115200 --word=8 --parity=no --stop=1\n"
    "terminal_input serial\n"
    "terminal_output serial\n"
    "set timeout=0\n"
    "set default=0\n"
    "echo \"[GRUB_APEX] installed_cfg_loaded root=$root prefix=$prefix\"\n"
    "menuentry \"Apex OS (Release)\" {\n"
    "    echo \"[GRUB_APEX] booting_kernel apex_mode=release\"\n"
    "    multiboot /apex/bin/apex64.elf apex_mode=release\n"
    "    boot\n"
    "}\n"
    "menuentry \"Apex OS (Diagnostic)\" {\n"
    "    echo \"[GRUB_APEX] booting_kernel apex_mode=diag\"\n"
    "    multiboot /apex/bin/apex64.elf apex_mode=diag\n"
    "    boot\n"
    "}\n";

const char *InstallGetRequiredRuntimeName(uint32_t index) {
    if (index >= APEX_INSTALL_RUNTIME_COUNT) return NULL;
    return k_RequiredRuntimeNames[index];
}

/* ============================================================================
 * Small freestanding helpers
 * ============================================================================ */
static void inst_zero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0; i < n; ++i) p[i] = 0U;
}

static void inst_copy(void *dst, const void *src, SIZE_T n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (SIZE_T i = 0; i < n; ++i) d[i] = s[i];
}

static BOOLEAN inst_mem_eq(const void *a, const void *b, SIZE_T n) {
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (SIZE_T i = 0; i < n; ++i) {
        if (pa[i] != pb[i]) return FALSE;
    }
    return TRUE;
}

static BOOLEAN inst_all_zero(const void *buf, SIZE_T n) {
    const uint8_t *p = (const uint8_t *)buf;
    for (SIZE_T i = 0; i < n; ++i) {
        if (p[i] != 0U) return FALSE;
    }
    return TRUE;
}

static uint32_t inst_strlen(const char *s) {
    uint32_t n = 0U;
    if (!s) return 0U;
    while (s[n] != '\0') n++;
    return n;
}

static char inst_upper(char c) {
    if (c >= 'a' && c <= 'z') return (char)(c - 'a' + 'A');
    return c;
}

static BOOLEAN inst_str_eq_ci(const char *a, const char *b) {
    if (!a || !b) return FALSE;
    SIZE_T i = 0;
    while (a[i] != '\0' && b[i] != '\0') {
        if (inst_upper(a[i]) != inst_upper(b[i])) return FALSE;
        i++;
    }
    return (a[i] == '\0' && b[i] == '\0') ? TRUE : FALSE;
}

static BOOLEAN inst_to_83(const char *name, uint8_t out11[11]) {
    if (!name || name[0] == '\0') return FALSE;
    for (int i = 0; i < 11; ++i) out11[i] = (uint8_t)' ';
    int pos = 0;
    int base_len = 0;
    while (name[pos] != '\0' && name[pos] != '.') {
        char c = inst_upper(name[pos]);
        if (base_len >= 8 || c == '/' || c == '\\' || (uint8_t)c <= 0x20U) return FALSE;
        out11[base_len++] = (uint8_t)c;
        pos++;
    }
    if (base_len == 0) return FALSE;
    if (name[pos] == '.') {
        pos++;
        int ext_len = 0;
        while (name[pos] != '\0') {
            char c = inst_upper(name[pos]);
            if (ext_len >= 3 || c == '.' || c == '/' || c == '\\' || (uint8_t)c <= 0x20U) return FALSE;
            out11[8 + ext_len++] = (uint8_t)c;
            pos++;
        }
        if (ext_len == 0) return FALSE;
    }
    return TRUE;
}

static void inst_str_copy_safe(char *dst, SIZE_T cap, const char *src, const char *fallback) {
    const char *use = (src && src[0] != '\0') ? src : fallback;
    SIZE_T i = 0;
    if (cap == 0) return;
    while (use && use[i] != '\0' && i + 1 < cap) {
        char c = use[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '/') {
            dst[i] = c;
        } else {
            dst[i] = '-';
        }
        i++;
    }
    dst[i] = '\0';
}

static void inst_append_str(char *dst, SIZE_T cap, SIZE_T *pos, const char *s) {
    while (s && *s && *pos + 1 < cap) dst[(*pos)++] = *s++;
    if (cap > 0) dst[*pos] = '\0';
}

static void inst_append_u32(char *dst, SIZE_T cap, SIZE_T *pos, uint32_t v) {
    char tmp[16];
    int n = 0;
    if (v == 0U) {
        tmp[n++] = '0';
    } else {
        while (v > 0U && n < 15) {
            tmp[n++] = (char)('0' + (v % 10U));
            v /= 10U;
        }
    }
    while (n > 0 && *pos + 1 < cap) dst[(*pos)++] = tmp[--n];
    if (cap > 0) dst[*pos] = '\0';
}

static void inst_append_hex32(char *dst, SIZE_T cap, SIZE_T *pos, uint32_t v) {
    static const char kHex[] = "0123456789ABCDEF";
    for (int sh = 28; sh >= 0; sh -= 4) {
        if (*pos + 1 < cap) dst[(*pos)++] = kHex[(v >> (unsigned)sh) & 0xFU];
    }
    if (cap > 0) dst[*pos] = '\0';
}

static uint16_t rd_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void wr_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

/* ============================================================================
 * Public FNV-1a 32-bit streaming API
 * ============================================================================ */
uint32_t InstallFnv1a32Init(void) {
    return 0x811C9DC5U;
}

uint32_t InstallFnv1a32Update(uint32_t hash, const void *data, uint32_t len) {
    const uint8_t *p = (const uint8_t *)data;
    if (!p && len > 0U) return hash;
    for (uint32_t i = 0; i < len; ++i) {
        hash ^= (uint32_t)p[i];
        hash *= 0x01000193U;
    }
    return hash;
}

uint32_t InstallFnv1a32(const void *data, uint32_t len) {
    return InstallFnv1a32Update(InstallFnv1a32Init(), data, len);
}

static uint32_t inst_bootcfg_hash(const APEX_BOOT_CONFIG *cfg) {
    return InstallFnv1a32(cfg, (uint32_t)(sizeof(APEX_BOOT_CONFIG) - sizeof(uint32_t)));
}

static BOOLEAN inst_valid_elf64_image(const uint8_t *img, uint32_t sz) {
    if (!img || sz < APEX_INSTALL_MIN_KERNEL_BYTES) return FALSE;
    if (img[0] != 0x7FU || img[1] != (uint8_t)'E' ||
        img[2] != (uint8_t)'L' || img[3] != (uint8_t)'F') {
        return FALSE;
    }
    if (img[4] != 2U || img[5] != 1U || img[6] != 1U) return FALSE;
    uint16_t e_machine = rd_le16(img + 18);
    if (e_machine != 0x003EU) return FALSE;
    return TRUE;
}

static void inst_report_progress(const APEX_INSTALL_SPEC *spec,
                                 APEX_INSTALL_STAGE stage,
                                 uint32_t pct,
                                 const char *detail) {
    if (spec && spec->ProgressCb) {
        spec->ProgressCb(spec->ProgressCtx, stage, pct, detail);
    }
}

static void inst_record_failure(APEX_INSTALL_RESULT *res,
                                APEX_INSTALL_FAILURE_KIND kind,
                                APEX_INSTALL_STAGE stage) {
    if (!res) return;
    res->State       = APEX_INSTALL_STATE_FAILED;
    res->FailureKind = kind;
    res->FailedStage = stage;
}

static BOOLEAN inst_compute_layout(uint64_t disk_sectors, uint32_t root_fs,
                                   uint32_t *out_boot_lba, uint32_t *out_boot_secs,
                                   uint32_t *out_root_lba, uint32_t *out_root_secs) {
    if (disk_sectors < APEX_INSTALL_MIN_SECTORS) return FALSE;
    if (disk_sectors > APEX_INSTALL_MAX_SECTORS_MBR) return FALSE;
    if (root_fs == APEX_INSTALL_FS_EXT2) {
        if (disk_sectors > APEX_INSTALL_MAX_SECTORS_EXT2) return FALSE;
    } else if (root_fs == APEX_INSTALL_FS_EXFAT) {
        /* 32-bit MBR ceiling already enforced above */
    } else {
        return FALSE;
    }
    uint64_t boot_lba  = (uint64_t)APEX_BOOT_PART_START_LBA;
    uint64_t boot_secs = (uint64_t)APEX_BOOT_PART_SECTORS;
    uint64_t root_lba  = boot_lba + boot_secs;
    if (root_lba >= disk_sectors) return FALSE;
    uint64_t root_secs = disk_sectors - root_lba;
    if (root_fs == APEX_INSTALL_FS_EXT2) {
        /* Align Partition 2 length down to whole 4 KiB blocks (8 sectors) so
         * MBR Partition 2 SectorCount == ext2 s_blocks_count * 8 identically. */
        root_secs &= ~7ULL;
        if (root_secs < APEX_ROOT_MIN_SECTORS_EXT2 ||
            root_secs > APEX_ROOT_MAX_SECTORS_EXT2) {
            return FALSE;
        }
    } else {
        if (root_secs < APEX_ROOT_MIN_SECTORS_EXT2) return FALSE;
    }
    if (root_lba > APEX_INSTALL_MAX_SECTORS_MBR ||
        root_secs > APEX_INSTALL_MAX_SECTORS_MBR ||
        root_lba + root_secs > disk_sectors) {
        return FALSE;
    }
    *out_boot_lba  = (uint32_t)boot_lba;
    *out_boot_secs = (uint32_t)boot_secs;
    *out_root_lba  = (uint32_t)root_lba;
    *out_root_secs = (uint32_t)root_secs;
    return TRUE;
}

static NTSTATUS inst_flush_dev(APEX_BLOCK_DEV *bdev) {
    if (!bdev) return STATUS_INVALID_PARAMETER;
    if (!bdev->Flush) return STATUS_SUCCESS;
    return bdev->Flush(bdev);
}

static NTSTATUS inst_zero_lba_range(APEX_BLOCK_DEV *bdev, uint64_t start_lba,
                                    uint64_t sector_count, uint8_t *zero_4k) {
    inst_zero(zero_4k, APEX_INSTALL_VERIFY_CHUNK);
    uint64_t done = 0ULL;
    while (done < sector_count) {
        uint64_t rem = sector_count - done;
        uint32_t chunk = (rem > (uint64_t)INST_CHUNK_SECS) ? INST_CHUNK_SECS : (uint32_t)rem;
        NTSTATUS st = bdev->WriteSectors(bdev, start_lba + done, chunk, zero_4k);
        if (!NT_SUCCESS(st)) return st;
        done += (uint64_t)chunk;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS inst_verify_lba_zero_range(APEX_BLOCK_DEV *bdev, uint64_t start_lba,
                                           uint64_t sector_count, uint8_t *buf_4k) {
    uint64_t done = 0ULL;
    while (done < sector_count) {
        uint64_t rem = sector_count - done;
        uint32_t chunk = (rem > (uint64_t)INST_CHUNK_SECS) ? INST_CHUNK_SECS : (uint32_t)rem;
        NTSTATUS st = bdev->ReadSectors(bdev, start_lba + done, chunk, buf_4k);
        if (!NT_SUCCESS(st)) return st;
        if (!inst_all_zero(buf_4k, (SIZE_T)chunk * INST_SECTOR_SIZE)) {
            return STATUS_DATA_ERROR;
        }
        done += (uint64_t)chunk;
    }
    return STATUS_SUCCESS;
}

/* ============================================================================
 * Partition Slice APEX_BLOCK_DEV Wrapper (reuses M34 ext2 & M40 exFAT verbatim)
 * ============================================================================ */
typedef struct _INST_SLICE_CTX {
    APEX_BLOCK_DEV *Parent;
    uint64_t        BaseLba;
    uint64_t        Length;
} INST_SLICE_CTX;

static NTSTATUS slice_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    INST_SLICE_CTX *sc = (INST_SLICE_CTX *)dev->Context;
    if (!sc || !sc->Parent || !sc->Parent->ReadSectors) return STATUS_INVALID_PARAMETER;
    if (lba > sc->Length || (uint64_t)count > sc->Length - lba) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = sc->Parent->ReadSectors(sc->Parent, sc->BaseLba + lba, count, buf);
    if (NT_SUCCESS(st)) dev->ReadOps++;
    return st;
}

static NTSTATUS slice_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    INST_SLICE_CTX *sc = (INST_SLICE_CTX *)dev->Context;
    if (!sc || !sc->Parent || !sc->Parent->WriteSectors || dev->ReadOnly) return STATUS_INVALID_PARAMETER;
    if (lba > sc->Length || (uint64_t)count > sc->Length - lba) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = sc->Parent->WriteSectors(sc->Parent, sc->BaseLba + lba, count, buf);
    if (NT_SUCCESS(st)) dev->WriteOps++;
    return st;
}

static NTSTATUS slice_flush(APEX_BLOCK_DEV *dev) {
    INST_SLICE_CTX *sc = (INST_SLICE_CTX *)dev->Context;
    if (!sc || !sc->Parent) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = sc->Parent->Flush ? sc->Parent->Flush(sc->Parent) : STATUS_SUCCESS;
    if (NT_SUCCESS(st)) dev->FlushOps++;
    return st;
}

static void slice_init(APEX_BLOCK_DEV *out, INST_SLICE_CTX *ctx,
                       APEX_BLOCK_DEV *parent, uint64_t base, uint64_t len, BOOLEAN ro) {
    inst_zero(out, sizeof(*out));
    ctx->Parent       = parent;
    ctx->BaseLba      = base;
    ctx->Length       = len;
    out->SectorCount  = len;
    out->SectorSize   = INST_SECTOR_SIZE;
    out->ReadOnly     = (ro || parent->ReadOnly) ? TRUE : FALSE;
    out->Context      = ctx;
    out->ReadSectors  = slice_read;
    out->WriteSectors = slice_write;
    out->Flush        = slice_flush;
}

/* ============================================================================
 * Compliant 260 MiB FAT32 Partition 1 Formatting, Writer & Read-Back Verifier
 * ============================================================================ */
static void fat32_build_bpb_sector(uint8_t sec[512]) {
    inst_zero(sec, 512U);
    sec[0] = 0xEBU; sec[1] = 0x58U; sec[2] = 0x90U;
    inst_copy(sec + 3,  "APEXOS  ", 8U);
    wr_le16(sec + 11, INST_SECTOR_SIZE);
    sec[13] = (uint8_t)APEX_FAT32_SPC;
    wr_le16(sec + 14, (uint16_t)APEX_FAT32_RESERVED_SECTORS);
    sec[16] = (uint8_t)APEX_FAT32_NUM_FATS;
    wr_le16(sec + 17, 0U);
    wr_le16(sec + 19, 0U);
    sec[21] = 0xF8U;
    wr_le16(sec + 22, 0U);
    wr_le16(sec + 24, 63U);
    wr_le16(sec + 26, 255U);
    wr_le32(sec + 28, APEX_BOOT_PART_START_LBA);
    wr_le32(sec + 32, APEX_BOOT_PART_SECTORS);
    wr_le32(sec + 36, APEX_FAT32_FAT_SECTORS);
    wr_le16(sec + 40, 0U);
    wr_le16(sec + 42, 0U);
    wr_le32(sec + 44, 2U); /* RootClus */
    wr_le16(sec + 48, (uint16_t)APEX_FAT32_FSINFO_REL);
    wr_le16(sec + 50, (uint16_t)APEX_FAT32_BACKUP_BOOT_REL);
    sec[64] = 0x80U;
    sec[65] = 0x00U;
    sec[66] = 0x29U;
    wr_le32(sec + 67, APEX_FAT32_VOL_ID);
    inst_copy(sec + 71, "APEX_SYS   ", 11U);
    inst_copy(sec + 82, "FAT32   ", 8U);
    sec[510] = 0x55U;
    sec[511] = 0xAAU;
}

static void fat32_build_fsinfo_sector(uint8_t sec[512], uint32_t free_cnt, uint32_t next_free) {
    inst_zero(sec, 512U);
    wr_le32(sec + 0,   0x41615252U);
    wr_le32(sec + 484, 0x61417272U);
    wr_le32(sec + 488, free_cnt);
    wr_le32(sec + 492, next_free);
    wr_le32(sec + 508, 0xAA550000U);
}

static void fat32_build_boot2_sector(uint8_t sec[512]) {
    inst_zero(sec, 512U);
    sec[510] = 0x55U;
    sec[511] = 0xAAU;
}

static void fat32_make_dirent(uint8_t ent[32], const uint8_t name11[11],
                              uint8_t attr, uint32_t first_cluster, uint32_t file_size) {
    inst_zero(ent, 32U);
    inst_copy(ent, name11, 11U);
    ent[11] = attr;
    wr_le16(ent + 16, INST_DEFAULT_DATE);
    wr_le16(ent + 18, INST_DEFAULT_DATE);
    wr_le16(ent + 20, (uint16_t)((first_cluster >> 16) & 0xFFFFU));
    wr_le16(ent + 24, INST_DEFAULT_DATE);
    wr_le16(ent + 26, (uint16_t)(first_cluster & 0xFFFFU));
    wr_le32(ent + 28, file_size);
}

static NTSTATUS fat32_write_dual_fat_sector(APEX_BLOCK_DEV *part_dev, uint32_t fat_sec_idx,
                                            const uint8_t sec[512]) {
    if (fat_sec_idx >= APEX_FAT32_FAT_SECTORS) return STATUS_INVALID_PARAMETER;
    uint64_t lba1 = (uint64_t)APEX_FAT32_RESERVED_SECTORS + (uint64_t)fat_sec_idx;
    uint64_t lba2 = lba1 + (uint64_t)APEX_FAT32_FAT_SECTORS;
    NTSTATUS st = part_dev->WriteSectors(part_dev, lba1, 1U, sec);
    if (!NT_SUCCESS(st)) return st;
    return part_dev->WriteSectors(part_dev, lba2, 1U, sec);
}

typedef struct _FAT32_SEQ_WRITER {
    APEX_BLOCK_DEV *PartDev;
    uint32_t        CurFatSec;
    BOOLEAN         Dirty;
    uint8_t         FatBuf[512];
} FAT32_SEQ_WRITER;

static void fat32_seq_init(FAT32_SEQ_WRITER *fw, APEX_BLOCK_DEV *part_dev) {
    inst_zero(fw, sizeof(*fw));
    fw->PartDev   = part_dev;
    fw->CurFatSec = 0xFFFFFFFFU;
    fw->Dirty     = FALSE;
}

static NTSTATUS fat32_seq_flush(FAT32_SEQ_WRITER *fw) {
    if (!fw->Dirty || fw->CurFatSec == 0xFFFFFFFFU) return STATUS_SUCCESS;
    NTSTATUS st = fat32_write_dual_fat_sector(fw->PartDev, fw->CurFatSec, fw->FatBuf);
    if (!NT_SUCCESS(st)) return st;
    fw->Dirty = FALSE;
    return STATUS_SUCCESS;
}

static NTSTATUS fat32_seq_set(FAT32_SEQ_WRITER *fw, uint32_t cluster, uint32_t val) {
    uint32_t sec_idx = cluster / 128U;
    uint32_t ent_idx = cluster % 128U;
    if (sec_idx >= APEX_FAT32_FAT_SECTORS) return STATUS_DISK_FULL;
    if (fw->CurFatSec != sec_idx) {
        NTSTATUS st = fat32_seq_flush(fw);
        if (!NT_SUCCESS(st)) return st;
        uint64_t lba1 = (uint64_t)APEX_FAT32_RESERVED_SECTORS + (uint64_t)sec_idx;
        st = fw->PartDev->ReadSectors(fw->PartDev, lba1, 1U, fw->FatBuf);
        if (!NT_SUCCESS(st)) return st;
        fw->CurFatSec = sec_idx;
    }
    wr_le32(fw->FatBuf + ent_idx * 4U, val & 0x0FFFFFFFU);
    fw->Dirty = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS fat32_read_entry_checked(APEX_BLOCK_DEV *part_dev, uint32_t cluster,
                                         uint32_t *out_val) {
    if (cluster < 2U || cluster > APEX_FAT32_MAX_CLUSTER) return STATUS_DATA_ERROR;
    uint32_t sec_idx = cluster / 128U;
    uint32_t ent_idx = cluster % 128U;
    uint64_t lba1 = (uint64_t)APEX_FAT32_RESERVED_SECTORS + (uint64_t)sec_idx;
    uint64_t lba2 = lba1 + (uint64_t)APEX_FAT32_FAT_SECTORS;
    uint8_t s1[512], s2[512];
    NTSTATUS st = part_dev->ReadSectors(part_dev, lba1, 1U, s1);
    if (!NT_SUCCESS(st)) return st;
    st = part_dev->ReadSectors(part_dev, lba2, 1U, s2);
    if (!NT_SUCCESS(st)) return st;
    uint32_t v1 = rd_le32(s1 + ent_idx * 4U) & 0x0FFFFFFFU;
    uint32_t v2 = rd_le32(s2 + ent_idx * 4U) & 0x0FFFFFFFU;
    if (v1 != v2) return STATUS_DATA_ERROR;
    *out_val = v1;
    return STATUS_SUCCESS;
}

static uint64_t fat32_cluster_to_rel_lba(uint32_t cluster) {
    return (uint64_t)APEX_FAT32_DATA_START_REL + (uint64_t)(cluster - 2U) * (uint64_t)APEX_FAT32_SPC;
}

static NTSTATUS fat32_write_cluster_chain(FAT32_SEQ_WRITER *fw, uint32_t start_cluster,
                                          const uint8_t *data, uint32_t size,
                                          uint8_t *clus_buf, uint32_t *out_next_cluster) {
    if (size == 0U) {
        *out_next_cluster = start_cluster;
        return STATUS_SUCCESS;
    }
    uint32_t n_clus = (size + APEX_FAT32_CLUSTER_BYTES - 1U) / APEX_FAT32_CLUSTER_BYTES;
    if (start_cluster < 2U || n_clus > (APEX_FAT32_MAX_CLUSTER - start_cluster + 1U)) {
        return STATUS_DISK_FULL;
    }
    for (uint32_t i = 0U; i < n_clus; ++i) {
        uint32_t cl = start_cluster + i;
        uint32_t off = i * APEX_FAT32_CLUSTER_BYTES;
        uint32_t take = (size - off > APEX_FAT32_CLUSTER_BYTES)
                        ? APEX_FAT32_CLUSTER_BYTES : (size - off);
        inst_zero(clus_buf, APEX_FAT32_CLUSTER_BYTES);
        if (take > 0U) inst_copy(clus_buf, data + off, take);
        NTSTATUS st = fw->PartDev->WriteSectors(fw->PartDev,
                                                fat32_cluster_to_rel_lba(cl),
                                                APEX_FAT32_SPC, clus_buf);
        if (!NT_SUCCESS(st)) return st;
        uint32_t next_val = (i + 1U < n_clus) ? (cl + 1U) : 0x0FFFFFFFU;
        st = fat32_seq_set(fw, cl, next_val);
        if (!NT_SUCCESS(st)) return st;
    }
    *out_next_cluster = start_cluster + n_clus;
    return STATUS_SUCCESS;
}

/* Public helper for verifying FAT32 high-16-bit cluster allocation (> 65,535) in host tests */
NTSTATUS InstallFat32WriteFileAtCluster(APEX_BLOCK_DEV *part_dev, uint32_t start_cluster,
                                        const char *name83, const void *data, uint32_t size,
                                        uint32_t *out_end_cluster) {
    if (!part_dev || part_dev->ReadOnly || !name83 || !out_end_cluster) return STATUS_INVALID_PARAMETER;
    if (part_dev->SectorCount != APEX_BOOT_PART_SECTORS) return STATUS_INVALID_PARAMETER;
    if (size > 0U && !data) return STATUS_INVALID_PARAMETER;
    if (start_cluster < 4U || start_cluster > APEX_FAT32_MAX_CLUSTER) return STATUS_INVALID_PARAMETER;

    uint8_t name11[11];
    if (!inst_to_83(name83, name11)) return STATUS_INVALID_PARAMETER;

    uint8_t *clus_buf = (uint8_t *)ExAllocatePoolWithTag(APEX_FAT32_CLUSTER_BYTES, INST_POOL_TAG);
    if (!clus_buf) return STATUS_INSUFFICIENT_RESOURCES;

    /* Read \APEX directory (cluster 3) and find first free entry slot */
    NTSTATUS st = part_dev->ReadSectors(part_dev, fat32_cluster_to_rel_lba(3U),
                                        APEX_FAT32_SPC, clus_buf);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(clus_buf, INST_POOL_TAG);
        return st;
    }
    int free_slot = -1;
    for (int s = 2; s < (int)(APEX_FAT32_CLUSTER_BYTES / 32U); ++s) {
        uint8_t lead = clus_buf[s * 32];
        if (lead == 0x00U || lead == 0xE5U) {
            free_slot = s;
            break;
        }
        if (inst_mem_eq(clus_buf + s * 32, name11, 11U)) {
            ExFreePoolWithTag(clus_buf, INST_POOL_TAG);
            return STATUS_INVALID_PARAMETER;
        }
    }
    if (free_slot < 0) {
        ExFreePoolWithTag(clus_buf, INST_POOL_TAG);
        return STATUS_DISK_FULL;
    }

    uint8_t *dir_copy = (uint8_t *)ExAllocatePoolWithTag(APEX_FAT32_CLUSTER_BYTES, INST_POOL_TAG);
    if (!dir_copy) {
        ExFreePoolWithTag(clus_buf, INST_POOL_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    inst_copy(dir_copy, clus_buf, APEX_FAT32_CLUSTER_BYTES);

    FAT32_SEQ_WRITER fw;
    fat32_seq_init(&fw, part_dev);
    uint32_t next_cl = start_cluster;
    uint32_t first_cl = (size > 0U) ? start_cluster : 0U;
    st = fat32_write_cluster_chain(&fw, start_cluster, (const uint8_t *)data, size, clus_buf, &next_cl);
    if (NT_SUCCESS(st)) st = fat32_seq_flush(&fw);
    if (NT_SUCCESS(st)) {
        fat32_make_dirent(dir_copy + free_slot * 32, name11, 0x20U, first_cl, size);
        st = part_dev->WriteSectors(part_dev, fat32_cluster_to_rel_lba(3U),
                                    APEX_FAT32_SPC, dir_copy);
    }
    if (NT_SUCCESS(st)) {
        /* Recompute exact FSInfo free_cnt and next_free and write both copies (rel 1 and 7) */
        uint32_t free_cnt = 0U;
        uint32_t next_free = 0xFFFFFFFFU;
        uint8_t fsec[512];
        for (uint32_t s = 0U; s < APEX_FAT32_FAT_SECTORS; ++s) {
            st = part_dev->ReadSectors(part_dev, (uint64_t)APEX_FAT32_RESERVED_SECTORS + (uint64_t)s, 1U, fsec);
            if (!NT_SUCCESS(st)) break;
            for (uint32_t e = 0U; e < 128U; ++e) {
                uint32_t c = s * 128U + e;
                if (c < 2U) continue;
                if (c > APEX_FAT32_MAX_CLUSTER) break;
                if ((rd_le32(fsec + e * 4U) & 0x0FFFFFFFU) == 0U) {
                    free_cnt++;
                    if (next_free == 0xFFFFFFFFU) next_free = c;
                }
            }
        }
        if (NT_SUCCESS(st)) {
            uint8_t fsinfo[512];
            fat32_build_fsinfo_sector(fsinfo, free_cnt, next_free);
            st = part_dev->WriteSectors(part_dev, APEX_FAT32_FSINFO_REL, 1U, fsinfo);
            if (NT_SUCCESS(st)) {
                st = part_dev->WriteSectors(part_dev, APEX_FAT32_BACKUP_BOOT_REL + APEX_FAT32_FSINFO_REL, 1U, fsinfo);
            }
        }
    }

    ExFreePoolWithTag(dir_copy, INST_POOL_TAG);
    ExFreePoolWithTag(clus_buf, INST_POOL_TAG);
    if (NT_SUCCESS(st)) {
        *out_end_cluster = (next_cl > start_cluster) ? (next_cl - 1U) : start_cluster;
    }
    return st;
}

/* ============================================================================
 * Asset Acquisition Helpers (in-memory array OR sequential pull callback)
 * ============================================================================ */
static NTSTATUS inst_acquire_grub_core(const APEX_INSTALL_SPEC *spec,
                                       const void **out_data,
                                       uint32_t *out_size,
                                       uint32_t *out_exp_fnv,
                                       BOOLEAN *out_needs_free) {
    *out_data = NULL;
    *out_size = 0U;
    *out_exp_fnv = spec->ExpectedGrubCoreFnv1a;
    *out_needs_free = FALSE;

    if (spec->GrubCoreImg) {
        if (spec->GrubCoreSize == 0U || spec->GrubCoreSize > APEX_GRUB_CORE_MAX_BYTES) {
            return STATUS_INVALID_PARAMETER;
        }
        *out_data = spec->GrubCoreImg;
        *out_size = spec->GrubCoreSize;
        return STATUS_SUCCESS;
    }
    if (spec->ReadAssetCb) {
        const void *ptr = NULL;
        uint32_t sz = 0U;
        uint32_t exp = 0U;
        NTSTATUS st = spec->ReadAssetCb(spec->AssetCtx, APEX_INSTALL_ASSET_GRUB_CORE,
                                        0U, "GRUBCORE.IMG", &ptr, &sz, &exp);
        if (!NT_SUCCESS(st)) return st;
        if (!ptr || sz == 0U || sz > APEX_GRUB_CORE_MAX_BYTES) {
            if (ptr && spec->FreeAssetCb) spec->FreeAssetCb(spec->AssetCtx, APEX_INSTALL_ASSET_GRUB_CORE, ptr);
            return STATUS_INVALID_PARAMETER;
        }
        *out_data = ptr;
        *out_size = sz;
        if (exp != 0U) *out_exp_fnv = exp;
        *out_needs_free = TRUE;
        return STATUS_SUCCESS;
    }
    return STATUS_INVALID_PARAMETER;
}

static void inst_release_asset(const APEX_INSTALL_SPEC *spec,
                               APEX_INSTALL_ASSET_KIND kind,
                               const void *data,
                               BOOLEAN needs_free) {
    if (needs_free && data && spec && spec->FreeAssetCb) {
        spec->FreeAssetCb(spec->AssetCtx, kind, data);
    }
}

static NTSTATUS inst_acquire_runtime_file(const APEX_INSTALL_SPEC *spec,
                                          uint32_t req_index,
                                          const void **out_data,
                                          uint32_t *out_size,
                                          uint32_t *out_exp_fnv,
                                          BOOLEAN *out_needs_free) {
    *out_data = NULL;
    *out_size = 0U;
    *out_exp_fnv = 0U;
    *out_needs_free = FALSE;
    if (req_index >= APEX_INSTALL_RUNTIME_COUNT) return STATUS_INVALID_PARAMETER;
    const char *req_name = k_RequiredRuntimeNames[req_index];

    if (spec->RuntimeFiles) {
        if (spec->RuntimeFileCount != APEX_INSTALL_RUNTIME_COUNT) return STATUS_INVALID_PARAMETER;
        for (uint32_t i = 0U; i < spec->RuntimeFileCount; ++i) {
            if (inst_str_eq_ci(spec->RuntimeFiles[i].Name83, req_name)) {
                if (!spec->RuntimeFiles[i].Data || spec->RuntimeFiles[i].Size == 0U) {
                    return STATUS_INVALID_PARAMETER;
                }
                *out_data    = spec->RuntimeFiles[i].Data;
                *out_size    = spec->RuntimeFiles[i].Size;
                *out_exp_fnv = spec->RuntimeFiles[i].ExpectedFnv1a;
                return STATUS_SUCCESS;
            }
        }
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    if (spec->ReadAssetCb) {
        const void *ptr = NULL;
        uint32_t sz = 0U;
        uint32_t exp = 0U;
        NTSTATUS st = spec->ReadAssetCb(spec->AssetCtx, APEX_INSTALL_ASSET_RUNTIME_FILE,
                                        req_index, req_name, &ptr, &sz, &exp);
        if (!NT_SUCCESS(st)) return st;
        if (!ptr || sz == 0U) {
            if (ptr && spec->FreeAssetCb) spec->FreeAssetCb(spec->AssetCtx, APEX_INSTALL_ASSET_RUNTIME_FILE, ptr);
            return STATUS_INVALID_PARAMETER;
        }
        *out_data       = ptr;
        *out_size       = sz;
        *out_exp_fnv    = exp;
        *out_needs_free = TRUE;
        return STATUS_SUCCESS;
    }
    return STATUS_INVALID_PARAMETER;
}

static uint32_t inst_manifest_hash_update(uint32_t h, const char *name83, uint32_t sz, uint32_t fnv) {
    uint8_t meta[8];
    wr_le32(meta + 0, sz);
    wr_le32(meta + 4, fnv);
    h = InstallFnv1a32Update(h, name83, inst_strlen(name83) + 1U);
    h = InstallFnv1a32Update(h, meta, 8U);
    return h;
}

/* ============================================================================
 * MBR Builder & Parser
 * ============================================================================ */
static void inst_build_mbr(uint8_t mbr[512], const uint8_t *boot_code_440,
                           BOOLEAN active_p1, BOOLEAN valid_sig,
                           uint32_t boot_lba, uint32_t boot_secs,
                           uint32_t root_lba, uint32_t root_secs,
                           uint8_t root_ptype) {
    inst_zero(mbr, 512U);
    if (boot_code_440) {
        inst_copy(mbr, boot_code_440, APEX_GRUB_BOOT_BYTES);
    }
    wr_le32(mbr + 440, APEX_MBR_DISK_SIGNATURE);
    wr_le16(mbr + 444, 0x0000U);

    uint8_t *p1 = mbr + 446;
    p1[0] = active_p1 ? 0x80U : 0x00U;
    p1[1] = 0xFEU; p1[2] = 0xFFU; p1[3] = 0xFFU;
    p1[4] = APEX_MBR_PART_TYPE_FAT32_LBA;
    p1[5] = 0xFEU; p1[6] = 0xFFU; p1[7] = 0xFFU;
    wr_le32(p1 + 8, boot_lba);
    wr_le32(p1 + 12, boot_secs);

    uint8_t *p2 = mbr + 462;
    p2[0] = 0x00U;
    p2[1] = 0xFEU; p2[2] = 0xFFU; p2[3] = 0xFFU;
    p2[4] = root_ptype;
    p2[5] = 0xFEU; p2[6] = 0xFFU; p2[7] = 0xFFU;
    wr_le32(p2 + 8, root_lba);
    wr_le32(p2 + 12, root_secs);

    if (valid_sig) {
        mbr[510] = 0x55U;
        mbr[511] = 0xAAU;
    }
}

NTSTATUS InstallParseMbr(APEX_BLOCK_DEV *bdev, APEX_MBR_LAYOUT *out_layout) {
    if (!bdev || !bdev->ReadSectors || !out_layout || bdev->SectorSize != INST_SECTOR_SIZE || bdev->SectorCount == 0ULL) {
        return STATUS_INVALID_PARAMETER;
    }
    uint8_t mbr[512];
    NTSTATUS st = bdev->ReadSectors(bdev, 0ULL, 1U, mbr);
    if (!NT_SUCCESS(st)) return st;

    inst_zero(out_layout, sizeof(*out_layout));
    out_layout->ValidSignature = (mbr[510] == 0x55U && mbr[511] == 0xAAU) ? TRUE : FALSE;
    out_layout->DiskSignature  = rd_le32(mbr + 440);
    out_layout->Reserved       = rd_le16(mbr + 444);
    for (int i = 0; i < 4; ++i) {
        const uint8_t *e = mbr + 446 + (i * 16);
        out_layout->Part[i].BootIndicator = e[0];
        out_layout->Part[i].PartitionType = e[4];
        out_layout->Part[i].StartLba      = rd_le32(e + 8);
        out_layout->Part[i].SectorCount   = rd_le32(e + 12);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS inst_read_boot_config(APEX_BLOCK_DEV *bdev, uint32_t boot_lba, uint32_t boot_secs,
                                      APEX_BOOT_CONFIG *out_cfg) {
    if (boot_secs <= APEX_BOOT_CFG_REL_SECTOR) return STATUS_INVALID_PARAMETER;
    uint64_t cfg_lba = (uint64_t)boot_lba + (uint64_t)APEX_BOOT_CFG_REL_SECTOR;
    if (cfg_lba >= bdev->SectorCount) return STATUS_INVALID_PARAMETER;

    uint8_t sec[512];
    NTSTATUS st = bdev->ReadSectors(bdev, cfg_lba, 1U, sec);
    if (!NT_SUCCESS(st)) return st;

    APEX_BOOT_CONFIG cfg;
    inst_copy(&cfg, sec, sizeof(cfg));
    if (cfg.Magic != APEX_BOOT_CFG_MAGIC || cfg.Version != APEX_BOOT_CFG_VERSION) {
        return STATUS_DATA_ERROR;
    }
    if (inst_bootcfg_hash(&cfg) != cfg.HeaderFnv1a) {
        return STATUS_DATA_ERROR;
    }
    *out_cfg = cfg;
    return STATUS_SUCCESS;
}

NTSTATUS InstallProbeDisk(APEX_BLOCK_DEV *bdev, APEX_INSTALL_DISK_INFO *out_info) {
    if (!bdev || !out_info || bdev->SectorSize != INST_SECTOR_SIZE) {
        return STATUS_INVALID_PARAMETER;
    }
    inst_zero(out_info, sizeof(*out_info));
    out_info->SectorCount = bdev->SectorCount;
    out_info->SectorSize  = bdev->SectorSize;
    out_info->TotalBytes  = bdev->SectorCount * (uint64_t)bdev->SectorSize;
    out_info->ReadOnly    = bdev->ReadOnly;

    if (bdev->SectorCount == 0ULL) return STATUS_SUCCESS;
    APEX_MBR_LAYOUT mbr;
    NTSTATUS st = InstallParseMbr(bdev, &mbr);
    if (!NT_SUCCESS(st)) return st;
    out_info->HasExistingMbr = mbr.ValidSignature;

    if (mbr.Part[0].PartitionType == APEX_MBR_PART_TYPE_FAT32_LBA &&
        mbr.Part[0].StartLba == APEX_BOOT_PART_START_LBA &&
        mbr.Part[0].SectorCount == APEX_BOOT_PART_SECTORS) {
        APEX_BOOT_CONFIG cfg;
        if (NT_SUCCESS(inst_read_boot_config(bdev, mbr.Part[0].StartLba, mbr.Part[0].SectorCount, &cfg))) {
            out_info->HasExistingApexInstall = TRUE;
            out_info->ExistingGeneration     = cfg.Generation;
        }
    }
    return STATUS_SUCCESS;
}

/* ============================================================================
 * Bounded 4 KiB Streaming Verification Helpers (ext2 / exFAT / FAT32 / gap)
 * ============================================================================ */
static NTSTATUS inst_hash_ext2_file(EXT2_VOLUME *vol, const char *path, uint8_t *chunk,
                                    uint32_t *out_size, uint32_t *out_fnv) {
    uint32_t ino = 0U;
    NTSTATUS st = Ext2Lookup(vol, path, &ino);
    if (!NT_SUCCESS(st)) return STATUS_DATA_ERROR;
    EXT2_STAT st_info;
    st = Ext2Stat(vol, ino, &st_info);
    if (!NT_SUCCESS(st) || st_info.Size > 0xFFFFFFFFULL) return STATUS_DATA_ERROR;

    uint32_t total = (uint32_t)st_info.Size;
    uint32_t h = InstallFnv1a32Init();
    uint32_t off = 0U;
    while (off < total) {
        uint32_t want = (total - off > APEX_INSTALL_VERIFY_CHUNK)
                        ? APEX_INSTALL_VERIFY_CHUNK : (total - off);
        uint32_t got = 0U;
        st = Ext2Read(vol, ino, (uint64_t)off, chunk, want, &got);
        if (!NT_SUCCESS(st) || got != want) return STATUS_DATA_ERROR;
        h = InstallFnv1a32Update(h, chunk, got);
        off += got;
    }
    *out_size = total;
    *out_fnv  = h;
    return STATUS_SUCCESS;
}

static NTSTATUS inst_hash_exfat_file(EXFAT_VOLUME *vol, const char *path, uint8_t *chunk,
                                     uint32_t *out_size, uint32_t *out_fnv) {
    EXFAT_STAT st_info;
    NTSTATUS st = ExfatStatPath(vol, path, &st_info);
    if (!NT_SUCCESS(st) || st_info.DataLength > 0xFFFFFFFFULL) return STATUS_DATA_ERROR;

    uint32_t total = (uint32_t)st_info.DataLength;
    uint32_t h = InstallFnv1a32Init();
    uint32_t off = 0U;
    while (off < total) {
        uint32_t want = (total - off > APEX_INSTALL_VERIFY_CHUNK)
                        ? APEX_INSTALL_VERIFY_CHUNK : (total - off);
        uint32_t got = 0U;
        st = ExfatRead(vol, path, (uint64_t)off, chunk, want, &got);
        if (!NT_SUCCESS(st) || got != want) return STATUS_DATA_ERROR;
        h = InstallFnv1a32Update(h, chunk, got);
        off += got;
    }
    *out_size = total;
    *out_fnv  = h;
    return STATUS_SUCCESS;
}

static NTSTATUS inst_verify_fat32_system(APEX_BLOCK_DEV *bdev,
                                         const APEX_BOOT_CONFIG *cfg,
                                         const uint32_t *exp_rt_sizes,
                                         const uint32_t *exp_rt_fnvs,
                                         uint8_t *chunk_4k,
                                         APEX_INSTALL_BOOT_CHECK *chk) {
    APEX_BLOCK_DEV part_dev;
    INST_SLICE_CTX part_ctx;
    slice_init(&part_dev, &part_ctx, bdev, cfg->BootPartLba, cfg->BootPartSectors, TRUE);

    /* 1. Verify boot region (rel 0..2) matches BPB parameters and backup region (rel 6..8) */
    uint8_t pri[3 * 512];
    uint8_t bak[3 * 512];
    NTSTATUS st = part_dev.ReadSectors(&part_dev, 0ULL, 3U, pri);
    if (!NT_SUCCESS(st)) return st;
    st = part_dev.ReadSectors(&part_dev, APEX_FAT32_BACKUP_BOOT_REL, 3U, bak);
    if (!NT_SUCCESS(st)) return st;

    uint8_t exp_bpb[512];
    uint8_t exp_boot2[512];
    fat32_build_bpb_sector(exp_bpb);
    fat32_build_boot2_sector(exp_boot2);
    if (!inst_mem_eq(pri, exp_bpb, 512U) || !inst_mem_eq(pri + 1024, exp_boot2, 512U)) {
        return STATUS_DATA_ERROR;
    }
    const uint8_t *fsi = pri + 512;
    if (rd_le32(fsi + 0) != 0x41615252U ||
        rd_le32(fsi + 484) != 0x61417272U ||
        rd_le32(fsi + 508) != 0xAA550000U) {
        return STATUS_DATA_ERROR;
    }
    uint32_t free_cnt = rd_le32(fsi + 488);
    uint32_t next_free = rd_le32(fsi + 492);
    if (free_cnt >= APEX_FAT32_CLUSTER_COUNT || next_free < 4U || next_free > APEX_FAT32_MAX_CLUSTER) {
        return STATUS_DATA_ERROR;
    }
    chk->Fat32BpbValid = TRUE;

    if (!inst_mem_eq(pri, bak, sizeof(pri))) {
        return STATUS_DATA_ERROR;
    }
    chk->Fat32BackupMatches = TRUE;

    /* 2. Verify root dir has APEX subdirectory at cluster 3 */
    st = part_dev.ReadSectors(&part_dev, fat32_cluster_to_rel_lba(2U), APEX_FAT32_SPC, chunk_4k);
    if (!NT_SUCCESS(st)) return st;
    static const uint8_t kApexDir11[11] = { 'A','P','E','X',' ',' ',' ',' ',' ',' ',' ' };
    BOOLEAN found_apex_dir = FALSE;
    uint32_t apex_dir_clus = 0U;
    for (uint32_t s = 0U; s < APEX_FAT32_CLUSTER_BYTES / 32U; ++s) {
        const uint8_t *e = chunk_4k + s * 32U;
        if (e[0] == 0x00U) break;
        if (e[0] == 0xE5U) continue;
        if (inst_mem_eq(e, kApexDir11, 11U) && (e[11] & 0x10U) != 0U) {
            apex_dir_clus = ((uint32_t)rd_le16(e + 20) << 16) | (uint32_t)rd_le16(e + 26);
            found_apex_dir = TRUE;
            break;
        }
    }
    if (!found_apex_dir || apex_dir_clus != 3U) return STATUS_DATA_ERROR;

    /* Verify FAT entries 2 and 3 are EOC in both FAT copies */
    uint32_t e2 = 0U, e3 = 0U;
    if (!NT_SUCCESS(fat32_read_entry_checked(&part_dev, 2U, &e2)) || e2 < 0x0FFFFFF8U ||
        !NT_SUCCESS(fat32_read_entry_checked(&part_dev, 3U, &e3)) || e3 < 0x0FFFFFF8U) {
        return STATUS_DATA_ERROR;
    }

    uint8_t *dir_buf = (uint8_t *)ExAllocatePoolWithTag(APEX_FAT32_CLUSTER_BYTES, INST_POOL_TAG);
    if (!dir_buf) return STATUS_INSUFFICIENT_RESOURCES;
    st = part_dev.ReadSectors(&part_dev, fat32_cluster_to_rel_lba(apex_dir_clus),
                              APEX_FAT32_SPC, dir_buf);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(dir_buf, INST_POOL_TAG);
        return st;
    }

    /* 3. Verify all 10 mandatory \APEX\* runtime files streaming cluster-by-cluster */
    uint32_t manifest_h = InstallFnv1a32Init();
    uint32_t verified_cnt = 0U;
    for (uint32_t i = 0U; i < APEX_INSTALL_RUNTIME_COUNT; ++i) {
        uint8_t want11[11];
        if (!inst_to_83(k_RequiredRuntimeNames[i], want11)) {
            ExFreePoolWithTag(dir_buf, INST_POOL_TAG);
            return STATUS_DATA_ERROR;
        }
        BOOLEAN found = FALSE;
        uint32_t fclus = 0U, fsize = 0U;
        for (uint32_t s = 2U; s < APEX_FAT32_CLUSTER_BYTES / 32U; ++s) {
            const uint8_t *e = dir_buf + s * 32U;
            if (e[0] == 0x00U) break;
            if (e[0] == 0xE5U || (e[11] & 0x18U) != 0U) continue;
            if (inst_mem_eq(e, want11, 11U)) {
                fclus = ((uint32_t)rd_le16(e + 20) << 16) | (uint32_t)rd_le16(e + 26);
                fsize = rd_le32(e + 28);
                found = TRUE;
                break;
            }
        }
        if (!found || fsize == 0U || fclus < 4U || fclus > APEX_FAT32_MAX_CLUSTER) {
            ExFreePoolWithTag(dir_buf, INST_POOL_TAG);
            return STATUS_DATA_ERROR;
        }
        if (exp_rt_sizes && fsize != exp_rt_sizes[i]) {
            ExFreePoolWithTag(dir_buf, INST_POOL_TAG);
            return STATUS_DATA_ERROR;
        }
        uint32_t fh = InstallFnv1a32Init();
        uint32_t rem = fsize;
        uint32_t cur = fclus;
        uint32_t n_clus = (fsize + APEX_FAT32_CLUSTER_BYTES - 1U) / APEX_FAT32_CLUSTER_BYTES;
        for (uint32_t c = 0U; c < n_clus; ++c) {
            if (cur < 2U || cur > APEX_FAT32_MAX_CLUSTER) {
                ExFreePoolWithTag(dir_buf, INST_POOL_TAG);
                return STATUS_DATA_ERROR;
            }
            st = part_dev.ReadSectors(&part_dev, fat32_cluster_to_rel_lba(cur),
                                      APEX_FAT32_SPC, chunk_4k);
            if (!NT_SUCCESS(st)) {
                ExFreePoolWithTag(dir_buf, INST_POOL_TAG);
                return st;
            }
            uint32_t take = (rem > APEX_FAT32_CLUSTER_BYTES) ? APEX_FAT32_CLUSTER_BYTES : rem;
            fh = InstallFnv1a32Update(fh, chunk_4k, take);
            rem -= take;
            uint32_t nxt = 0U;
            st = fat32_read_entry_checked(&part_dev, cur, &nxt);
            if (!NT_SUCCESS(st)) {
                ExFreePoolWithTag(dir_buf, INST_POOL_TAG);
                return st;
            }
            if (c + 1U < n_clus) {
                cur = nxt;
            } else if (nxt < 0x0FFFFFF8U) {
                ExFreePoolWithTag(dir_buf, INST_POOL_TAG);
                return STATUS_DATA_ERROR;
            }
        }
        if (exp_rt_fnvs && fh != exp_rt_fnvs[i]) {
            ExFreePoolWithTag(dir_buf, INST_POOL_TAG);
            return STATUS_DATA_ERROR;
        }
        manifest_h = inst_manifest_hash_update(manifest_h, k_RequiredRuntimeNames[i], fsize, fh);
        verified_cnt++;
    }

    ExFreePoolWithTag(dir_buf, INST_POOL_TAG);
    if (verified_cnt != cfg->RuntimeFileCount || manifest_h != cfg->RuntimeManifestFnv1a) {
        return STATUS_DATA_ERROR;
    }
    chk->RuntimeFileCount     = verified_cnt;
    chk->RuntimeFilesVerified = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS inst_verify_grub_gap(APEX_BLOCK_DEV *bdev, const APEX_BOOT_CONFIG *cfg,
                                     uint8_t *chunk_4k, APEX_INSTALL_BOOT_CHECK *chk) {
    if (cfg->GrubCoreBytes == 0U || cfg->GrubCoreBytes > APEX_GRUB_CORE_MAX_BYTES) {
        return STATUS_DATA_ERROR;
    }
    uint32_t exp_secs = (cfg->GrubCoreBytes + INST_SECTOR_SIZE - 1U) / INST_SECTOR_SIZE;
    if (cfg->GrubCoreSectors != exp_secs || exp_secs > APEX_GRUB_GAP_MAX_SECTORS) {
        return STATUS_DATA_ERROR;
    }
    uint32_t h = InstallFnv1a32Init();
    uint32_t done_secs = 0U;
    uint32_t rem_bytes = cfg->GrubCoreBytes;
    while (done_secs < exp_secs) {
        uint32_t want = (exp_secs - done_secs > INST_CHUNK_SECS)
                        ? INST_CHUNK_SECS : (exp_secs - done_secs);
        NTSTATUS st = bdev->ReadSectors(bdev, (uint64_t)APEX_GRUB_GAP_START_LBA + (uint64_t)done_secs,
                                        want, chunk_4k);
        if (!NT_SUCCESS(st)) return st;
        uint32_t chunk_bytes = want * INST_SECTOR_SIZE;
        uint32_t take = (rem_bytes < chunk_bytes) ? rem_bytes : chunk_bytes;
        h = InstallFnv1a32Update(h, chunk_4k, take);
        if (take < chunk_bytes && !inst_all_zero(chunk_4k + take, chunk_bytes - take)) {
            return STATUS_DATA_ERROR;
        }
        rem_bytes -= take;
        done_secs += want;
    }
    if (h != cfg->GrubCoreFnv1a) return STATUS_DATA_ERROR;
    chk->GrubCoreVerified = TRUE;

    uint64_t tail_start = (uint64_t)APEX_GRUB_GAP_START_LBA + (uint64_t)exp_secs;
    uint64_t tail_secs  = (uint64_t)APEX_BOOT_PART_START_LBA - tail_start;
    if (tail_secs > 0ULL) {
        NTSTATUS st = inst_verify_lba_zero_range(bdev, tail_start, tail_secs, chunk_4k);
        if (!NT_SUCCESS(st)) return st;
    }
    chk->GrubGapTailZero = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS inst_verify_target_internal(APEX_BLOCK_DEV *bdev,
                                            BOOLEAN expect_activated_mbr,
                                            const APEX_BOOT_CONFIG *expected_cfg,
                                            const uint32_t *exp_rt_sizes,
                                            const uint32_t *exp_rt_fnvs,
                                            APEX_INSTALL_BOOT_CHECK *out_check) {
    if (!bdev || !bdev->ReadSectors || !out_check || bdev->SectorSize != INST_SECTOR_SIZE) {
        return STATUS_INVALID_PARAMETER;
    }
    inst_zero(out_check, sizeof(*out_check));

    uint8_t mbr_raw[512];
    NTSTATUS st = bdev->ReadSectors(bdev, 0ULL, 1U, mbr_raw);
    if (!NT_SUCCESS(st)) return st;

    APEX_MBR_LAYOUT mbr;
    st = InstallParseMbr(bdev, &mbr);
    if (!NT_SUCCESS(st)) return st;
    if (mbr.DiskSignature != APEX_MBR_DISK_SIGNATURE || mbr.Reserved != 0U) {
        return STATUS_DATA_ERROR;
    }
    if (mbr.Part[0].PartitionType != APEX_MBR_PART_TYPE_FAT32_LBA ||
        mbr.Part[0].StartLba != APEX_BOOT_PART_START_LBA ||
        mbr.Part[0].SectorCount != APEX_BOOT_PART_SECTORS) {
        return STATUS_DATA_ERROR;
    }
    if (mbr.Part[1].StartLba != APEX_ROOT_PART_START_LBA ||
        mbr.Part[1].SectorCount < APEX_ROOT_MIN_SECTORS_EXT2 ||
        (uint64_t)mbr.Part[1].StartLba + (uint64_t)mbr.Part[1].SectorCount > bdev->SectorCount) {
        return STATUS_DATA_ERROR;
    }

    APEX_BOOT_CONFIG cfg;
    st = inst_read_boot_config(bdev, mbr.Part[0].StartLba, mbr.Part[0].SectorCount, &cfg);
    if (!NT_SUCCESS(st)) return st;
    if (cfg.BootPartLba != mbr.Part[0].StartLba ||
        cfg.BootPartSectors != mbr.Part[0].SectorCount ||
        cfg.RootPartLba != mbr.Part[1].StartLba ||
        cfg.RootPartSectors != mbr.Part[1].SectorCount ||
        cfg.RuntimeFileCount != APEX_INSTALL_RUNTIME_COUNT) {
        return STATUS_DATA_ERROR;
    }
    if (cfg.RootFsType == APEX_INSTALL_FS_EXT2) {
        if (mbr.Part[1].PartitionType != APEX_MBR_PART_TYPE_EXT2 ||
            (cfg.RootPartSectors & 7U) != 0U ||
            cfg.RootPartSectors > APEX_ROOT_MAX_SECTORS_EXT2) {
            return STATUS_DATA_ERROR;
        }
    } else if (cfg.RootFsType == APEX_INSTALL_FS_EXFAT) {
        if (mbr.Part[1].PartitionType != APEX_MBR_PART_TYPE_EXFAT) {
            return STATUS_DATA_ERROR;
        }
    } else {
        return STATUS_DATA_ERROR;
    }
    if (expected_cfg && !inst_mem_eq(&cfg, expected_cfg, sizeof(cfg))) {
        return STATUS_DATA_ERROR;
    }
    out_check->BootConfigValid = TRUE;
    out_check->Generation      = cfg.Generation;
    out_check->RootFsType      = cfg.RootFsType;
    inst_str_copy_safe(out_check->Hostname, sizeof(out_check->Hostname), cfg.Hostname, "APEX-OS");

    if (expect_activated_mbr) {
        BOOLEAN exp_active = (cfg.RootFsType == APEX_INSTALL_FS_EXT2) ? TRUE : FALSE;
        if (!mbr.ValidSignature) return STATUS_DATA_ERROR;
        out_check->MbrValid       = TRUE;
        out_check->BootPartActive = (mbr.Part[0].BootIndicator == 0x80U) ? TRUE : FALSE;
        if (out_check->BootPartActive != exp_active) return STATUS_DATA_ERROR;
        if (inst_all_zero(mbr_raw, APEX_GRUB_BOOT_BYTES) ||
            InstallFnv1a32(mbr_raw, APEX_GRUB_BOOT_BYTES) != cfg.GrubBootFnv1a) {
            return STATUS_DATA_ERROR;
        }
        out_check->GrubBootVerified = TRUE;
    } else {
        /* Stage 5 barrier MUST observe non-executable, inactive MBR */
        if (mbr.ValidSignature || mbr.Part[0].BootIndicator != 0x00U ||
            !inst_all_zero(mbr_raw, APEX_GRUB_BOOT_BYTES)) {
            return STATUS_DATA_ERROR;
        }
    }

    uint8_t *chunk = (uint8_t *)ExAllocatePoolWithTag(APEX_INSTALL_VERIFY_CHUNK, INST_POOL_TAG);
    if (!chunk) return STATUS_INSUFFICIENT_RESOURCES;

    st = inst_verify_fat32_system(bdev, &cfg, exp_rt_sizes, exp_rt_fnvs, chunk, out_check);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(chunk, INST_POOL_TAG);
        return st;
    }

    st = inst_verify_grub_gap(bdev, &cfg, chunk, out_check);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(chunk, INST_POOL_TAG);
        return st;
    }

    APEX_BLOCK_DEV root_dev;
    INST_SLICE_CTX root_ctx;
    slice_init(&root_dev, &root_ctx, bdev, cfg.RootPartLba, cfg.RootPartSectors, TRUE);

    if (cfg.RootFsType == APEX_INSTALL_FS_EXT2) {
        EXT2_VOLUME *vol = (EXT2_VOLUME *)ExAllocatePoolWithTag(sizeof(EXT2_VOLUME), INST_POOL_TAG);
        if (!vol) {
            ExFreePoolWithTag(chunk, INST_POOL_TAG);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        inst_zero(vol, sizeof(EXT2_VOLUME));
        st = Ext2Mount(vol, &root_dev, TRUE);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(vol, INST_POOL_TAG);
            ExFreePoolWithTag(chunk, INST_POOL_TAG);
            return st;
        }
        out_check->RootMounted = TRUE;
        uint32_t ksz = 0U, kfnv = 0U, csz = 0U, cfnv = 0U, lsz = 0U, lfnv = 0U;
        uint32_t log_sz = 0U, log_fnv = 0U, gsz = 0U, gfnv = 0U;
        BOOLEAN ok = TRUE;

        if (NT_SUCCESS(inst_hash_ext2_file(vol, "/apex/bin/apex64.elf", chunk, &ksz, &kfnv)) &&
            ksz == cfg.KernelSize && kfnv == cfg.KernelFnv1a) {
            out_check->KernelVerified = TRUE;
        } else {
            ok = FALSE;
        }
        if (NT_SUCCESS(inst_hash_ext2_file(vol, "/boot/grub/grub.cfg", chunk, &gsz, &gfnv)) &&
            gsz > 0U && gfnv == cfg.GrubCfgFnv1a) {
            out_check->GrubCfgVerified = TRUE;
        } else {
            ok = FALSE;
        }
        if (NT_SUCCESS(inst_hash_ext2_file(vol, "/apex/etc/install.cfg", chunk, &csz, &cfnv)) &&
            csz > 0U && cfnv == cfg.ConfigFnv1a &&
            NT_SUCCESS(inst_hash_ext2_file(vol, "/apex/var/install.log", chunk, &log_sz, &log_fnv)) &&
            log_sz > 0U) {
            out_check->ConfigVerified = TRUE;
        } else {
            ok = FALSE;
        }
        if (NT_SUCCESS(inst_hash_ext2_file(vol, "/apex/brand/apex_logo.rle", chunk, &lsz, &lfnv)) &&
            lsz == APEX_INSTALLER_LOGO_RLE_LEN && lfnv == cfg.LogoFnv1a) {
            out_check->LogoVerified = TRUE;
        } else {
            ok = FALSE;
        }
        (void)Ext2Unmount(vol);
        ExFreePoolWithTag(vol, INST_POOL_TAG);
        ExFreePoolWithTag(chunk, INST_POOL_TAG);
        return ok ? STATUS_SUCCESS : STATUS_DATA_ERROR;
    }

    if (cfg.RootFsType == APEX_INSTALL_FS_EXFAT) {
        EXFAT_VOLUME *vol = (EXFAT_VOLUME *)ExAllocatePoolWithTag(sizeof(EXFAT_VOLUME), INST_POOL_TAG);
        if (!vol) {
            ExFreePoolWithTag(chunk, INST_POOL_TAG);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        inst_zero(vol, sizeof(EXFAT_VOLUME));
        st = ExfatMountEx(vol, &root_dev, EXFAT_MOUNT_READ_ONLY);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(vol, INST_POOL_TAG);
            ExFreePoolWithTag(chunk, INST_POOL_TAG);
            return st;
        }
        out_check->RootMounted = TRUE;
        uint32_t ksz = 0U, kfnv = 0U, csz = 0U, cfnv = 0U, lsz = 0U, lfnv = 0U;
        uint32_t log_sz = 0U, log_fnv = 0U;
        BOOLEAN ok = TRUE;

        if (NT_SUCCESS(inst_hash_exfat_file(vol, "/apex/bin/apex64.elf", chunk, &ksz, &kfnv)) &&
            ksz == cfg.KernelSize && kfnv == cfg.KernelFnv1a) {
            out_check->KernelVerified = TRUE;
        } else {
            ok = FALSE;
        }
        if (NT_SUCCESS(inst_hash_exfat_file(vol, "/apex/etc/install.cfg", chunk, &csz, &cfnv)) &&
            csz > 0U && cfnv == cfg.ConfigFnv1a &&
            NT_SUCCESS(inst_hash_exfat_file(vol, "/apex/var/install.log", chunk, &log_sz, &log_fnv)) &&
            log_sz > 0U) {
            out_check->ConfigVerified = TRUE;
        } else {
            ok = FALSE;
        }
        if (NT_SUCCESS(inst_hash_exfat_file(vol, "/apex/brand/apex_logo.rle", chunk, &lsz, &lfnv)) &&
            lsz == APEX_INSTALLER_LOGO_RLE_LEN && lfnv == cfg.LogoFnv1a) {
            out_check->LogoVerified = TRUE;
        } else {
            ok = FALSE;
        }
        /* exFAT is non-boot (no /boot/grub/grub.cfg deployed) */
        out_check->GrubCfgVerified = FALSE;
        (void)ExfatUnmount(vol);
        ExFreePoolWithTag(vol, INST_POOL_TAG);
        ExFreePoolWithTag(chunk, INST_POOL_TAG);
        return ok ? STATUS_SUCCESS : STATUS_DATA_ERROR;
    }

    ExFreePoolWithTag(chunk, INST_POOL_TAG);
    return STATUS_DATA_ERROR;
}

NTSTATUS InstallVerifyBootTarget(APEX_BLOCK_DEV *bdev, APEX_INSTALL_BOOT_CHECK *out_check) {
    return inst_verify_target_internal(bdev, TRUE, NULL, NULL, NULL, out_check);
}

/* ============================================================================
 * Public Installation Runner (Strict 8-Stage Design Rev 2 Order)
 * ============================================================================ */
NTSTATUS InstallRun(APEX_BLOCK_DEV *bdev, const APEX_INSTALL_SPEC *spec, APEX_INSTALL_RESULT *out_res) {
    if (out_res) {
        inst_zero(out_res, sizeof(*out_res));
        out_res->State          = APEX_INSTALL_STATE_FAILED;
        out_res->FailureKind    = APEX_INSTALL_FAIL_BEFORE_WRITES;
        out_res->FailedStage    = APEX_INSTALL_STAGE_VALIDATE;
        out_res->TargetModified = FALSE;
        out_res->MbrInvalidated = FALSE;
    }
    if (!bdev || !spec || !out_res || !bdev->ReadSectors || !bdev->WriteSectors) {
        return STATUS_INVALID_PARAMETER;
    }
    if (bdev->SectorSize != INST_SECTOR_SIZE) {
        return STATUS_INVALID_PARAMETER;
    }
    if (bdev->ReadOnly) {
        return STATUS_MEDIA_WRITE_PROTECTED;
    }
    if ((spec->Flags & APEX_INSTALL_FLAG_CONFIRM_WIPE) == 0U) {
        return STATUS_ACCESS_DENIED;
    }
    if (spec->RootFsType != APEX_INSTALL_FS_EXT2 && spec->RootFsType != APEX_INSTALL_FS_EXFAT) {
        return STATUS_INVALID_PARAMETER;
    }
    if (spec->RootFsType == APEX_INSTALL_FS_EXFAT &&
        EXFAT_LICENSE_GATE_RESOLVED == 0U &&
        (spec->Flags & APEX_INSTALL_FLAG_EXFAT_QUAL) == 0U) {
        return STATUS_MEDIA_WRITE_PROTECTED;
    }

    /* Stage 0: VALIDATE (strictly read-only; zero disk writes!) */
    inst_report_progress(spec, APEX_INSTALL_STAGE_VALIDATE, 5U,
                         "Validating disk bounds, payload, and GRUB stages...");

    uint32_t boot_lba = 0U, boot_secs = 0U, root_lba = 0U, root_secs = 0U;
    if (!inst_compute_layout(bdev->SectorCount, spec->RootFsType,
                             &boot_lba, &boot_secs, &root_lba, &root_secs)) {
        return STATUS_INVALID_PARAMETER;
    }

    /* Validate ELF64 kernel payload */
    const uint8_t *kimg = (const uint8_t *)spec->KernelImage;
    uint32_t ksz = spec->KernelSize;
    if (!inst_valid_elf64_image(kimg, ksz)) {
        return STATUS_INVALID_PARAMETER;
    }
    uint32_t kfnv = InstallFnv1a32(kimg, ksz);
    if (spec->ExpectedKernelFnv1a != 0U && kfnv != spec->ExpectedKernelFnv1a) {
        return STATUS_DATA_ERROR;
    }

    /* Validate 440-byte GRUB boot stage */
    const uint8_t *gboot = (const uint8_t *)spec->GrubBootImg;
    if (!gboot || spec->GrubBootSize != APEX_GRUB_BOOT_BYTES ||
        inst_all_zero(gboot, APEX_GRUB_BOOT_BYTES)) {
        return STATUS_INVALID_PARAMETER;
    }
    uint32_t gboot_fnv = InstallFnv1a32(gboot, APEX_GRUB_BOOT_BYTES);
    if (spec->ExpectedGrubBootFnv1a != 0U && gboot_fnv != spec->ExpectedGrubBootFnv1a) {
        return STATUS_DATA_ERROR;
    }

    /* Validate GRUB core.img sequentially (release immediately if streamed) */
    uint32_t gcore_sz = 0U;
    uint32_t gcore_secs = 0U;
    uint32_t gcore_fnv = 0U;
    {
        const void *gc_ptr = NULL;
        uint32_t gc_exp = 0U;
        BOOLEAN gc_free = FALSE;
        NTSTATUS gst = inst_acquire_grub_core(spec, &gc_ptr, &gcore_sz, &gc_exp, &gc_free);
        if (!NT_SUCCESS(gst)) return gst;
        if (inst_all_zero(gc_ptr, gcore_sz)) {
            inst_release_asset(spec, APEX_INSTALL_ASSET_GRUB_CORE, gc_ptr, gc_free);
            return STATUS_INVALID_PARAMETER;
        }
        gcore_fnv = InstallFnv1a32(gc_ptr, gcore_sz);
        inst_release_asset(spec, APEX_INSTALL_ASSET_GRUB_CORE, gc_ptr, gc_free);
        if (gc_exp != 0U && gcore_fnv != gc_exp) return STATUS_DATA_ERROR;
        gcore_secs = (gcore_sz + INST_SECTOR_SIZE - 1U) / INST_SECTOR_SIZE;
        if (gcore_secs == 0U || gcore_secs > APEX_GRUB_GAP_MAX_SECTORS) {
            return STATUS_INVALID_PARAMETER;
        }
    }

    /* Validate all 10 mandatory \APEX\* runtime files sequentially */
    uint32_t rt_sizes[APEX_INSTALL_RUNTIME_COUNT];
    uint32_t rt_fnvs[APEX_INSTALL_RUNTIME_COUNT];
    uint32_t rt_manifest_fnv = InstallFnv1a32Init();
    uint64_t total_rt_clusters = 0ULL;
    for (uint32_t i = 0U; i < APEX_INSTALL_RUNTIME_COUNT; ++i) {
        const void *rf_ptr = NULL;
        uint32_t rf_sz = 0U, rf_exp = 0U;
        BOOLEAN rf_free = FALSE;
        NTSTATUS rst = inst_acquire_runtime_file(spec, i, &rf_ptr, &rf_sz, &rf_exp, &rf_free);
        if (!NT_SUCCESS(rst)) return rst;
        uint32_t rf_fnv = InstallFnv1a32(rf_ptr, rf_sz);
        inst_release_asset(spec, APEX_INSTALL_ASSET_RUNTIME_FILE, rf_ptr, rf_free);
        if (rf_exp != 0U && rf_fnv != rf_exp) return STATUS_DATA_ERROR;
        rt_sizes[i] = rf_sz;
        rt_fnvs[i]  = rf_fnv;
        rt_manifest_fnv = inst_manifest_hash_update(rt_manifest_fnv, k_RequiredRuntimeNames[i], rf_sz, rf_fnv);
        total_rt_clusters += (uint64_t)((rf_sz + APEX_FAT32_CLUSTER_BYTES - 1U) / APEX_FAT32_CLUSTER_BYTES);
    }
    if (2ULL + total_rt_clusters > (uint64_t)APEX_FAT32_CLUSTER_COUNT) {
        return STATUS_DISK_FULL;
    }

    if (ApexInstallerLogoChecksum() != APEX_INSTALLER_LOGO_FNV1A) {
        return STATUS_DATA_ERROR;
    }

    /* Probe prior generation strictly read-only */
    APEX_INSTALL_DISK_INFO prior;
    NTSTATUS st = InstallProbeDisk(bdev, &prior);
    if (!NT_SUCCESS(st)) return st;
    uint32_t gen = prior.HasExistingApexInstall ? (prior.ExistingGeneration + 1U) : 1U;
    if (gen == 0U) gen = 1U;

    char host[32];
    inst_str_copy_safe(host, sizeof(host), spec->Hostname, "APEX-OS");
    uint8_t root_ptype = (spec->RootFsType == APEX_INSTALL_FS_EXT2)
                         ? APEX_MBR_PART_TYPE_EXT2 : APEX_MBR_PART_TYPE_EXFAT;

    const uint8_t *logo_rle = g_ApexInstallerLogoRle;
    uint32_t logo_sz = APEX_INSTALLER_LOGO_RLE_LEN;
    uint32_t logo_fnv = InstallFnv1a32(logo_rle, logo_sz);

    uint32_t gcfg_sz = (spec->RootFsType == APEX_INSTALL_FS_EXT2) ? inst_strlen(k_InstalledGrubCfg) : 0U;
    uint32_t gcfg_fnv = (gcfg_sz > 0U) ? InstallFnv1a32(k_InstalledGrubCfg, gcfg_sz) : 0U;

    /* Allocate single reusable 4 KiB scratch buffer before touching disk */
    uint8_t *buf_4k = (uint8_t *)ExAllocatePoolWithTag(APEX_INSTALL_VERIFY_CHUNK, INST_POOL_TAG);
    if (!buf_4k) return STATUS_INSUFFICIENT_RESOURCES;

    /* Stage 1: PREPARE_MBR (invalidate LBA 0 + LBA 1, flush, read-back confirm) */
    inst_report_progress(spec, APEX_INSTALL_STAGE_PREPARE_MBR, 15U,
                         "Invalidating MBR and writing inactive partitions...");
    uint8_t mbr_inactive[512];
    uint8_t sec_zero[512];
    uint8_t rb0[512];
    uint8_t rb1[512];
    inst_build_mbr(mbr_inactive, NULL, FALSE, FALSE,
                   boot_lba, boot_secs, root_lba, root_secs, root_ptype);
    inst_zero(sec_zero, sizeof(sec_zero));

    /* 1a: Write non-executable inactive MBR (sig = 0x0000, bytes 0..439 = 0x00) */
    st = bdev->WriteSectors(bdev, 0ULL, 1U, mbr_inactive);
    if (!NT_SUCCESS(st)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_BEFORE_WRITES, APEX_INSTALL_STAGE_PREPARE_MBR);
        ExFreePoolWithTag(buf_4k, INST_POOL_TAG);
        return st;
    }
    out_res->TargetModified = TRUE;

    /* 1b: Zero LBA 1 so any prior embedded GRUB core.img is invalidated */
    st = bdev->WriteSectors(bdev, 1ULL, 1U, sec_zero);
    if (!NT_SUCCESS(st)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_AFTER_WRITES, APEX_INSTALL_STAGE_PREPARE_MBR);
        ExFreePoolWithTag(buf_4k, INST_POOL_TAG);
        return st;
    }

    /* 1c: Flush */
    st = inst_flush_dev(bdev);
    if (!NT_SUCCESS(st)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_AFTER_WRITES, APEX_INSTALL_STAGE_PREPARE_MBR);
        ExFreePoolWithTag(buf_4k, INST_POOL_TAG);
        return st;
    }

    /* 1d: Read-back confirm LBA 0 and LBA 1 before asserting MbrInvalidated = TRUE */
    st = bdev->ReadSectors(bdev, 0ULL, 1U, rb0);
    if (!NT_SUCCESS(st) || !inst_mem_eq(rb0, mbr_inactive, 512U)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_AFTER_WRITES, APEX_INSTALL_STAGE_PREPARE_MBR);
        ExFreePoolWithTag(buf_4k, INST_POOL_TAG);
        return !NT_SUCCESS(st) ? st : STATUS_DATA_ERROR;
    }
    st = bdev->ReadSectors(bdev, 1ULL, 1U, rb1);
    if (!NT_SUCCESS(st) || !inst_all_zero(rb1, 512U)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_AFTER_WRITES, APEX_INSTALL_STAGE_PREPARE_MBR);
        ExFreePoolWithTag(buf_4k, INST_POOL_TAG);
        return !NT_SUCCESS(st) ? st : STATUS_DATA_ERROR;
    }
    out_res->MbrInvalidated = TRUE;

    /* Stage 2: FORMAT_ROOT (zero Part 1 reserved + all 1,040 FAT sectors; format Part 2) */
    inst_report_progress(spec, APEX_INSTALL_STAGE_FORMAT_ROOT, 30U,
                         (spec->RootFsType == APEX_INSTALL_FS_EXT2)
                         ? "Formatting FAT32 boot and ext2 root partitions..."
                         : "Formatting FAT32 boot and exFAT root partitions...");

    APEX_BLOCK_DEV part1_dev, root_dev;
    INST_SLICE_CTX part1_ctx, root_ctx;
    slice_init(&part1_dev, &part1_ctx, bdev, boot_lba, boot_secs, FALSE);
    slice_init(&root_dev,  &root_ctx,  bdev, root_lba, root_secs, FALSE);

    /* Explicit zero writes to Part 1 reserved area (32 sec) + FAT1 (520) + FAT2 (520) = 1,072 sec */
    st = inst_zero_lba_range(&part1_dev, 0ULL, (uint64_t)APEX_FAT32_DATA_START_REL, buf_4k);
    if (!NT_SUCCESS(st)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_AFTER_WRITES, APEX_INSTALL_STAGE_FORMAT_ROOT);
        ExFreePoolWithTag(buf_4k, INST_POOL_TAG);
        return st;
    }

    if (spec->RootFsType == APEX_INSTALL_FS_EXT2) {
        st = Ext2Format(&root_dev, 4096U, "APEX_ROOT");
    } else {
        st = ExfatFormat(&root_dev, 4096U, "APEX_ROOT");
    }
    if (!NT_SUCCESS(st)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_AFTER_WRITES, APEX_INSTALL_STAGE_FORMAT_ROOT);
        ExFreePoolWithTag(buf_4k, INST_POOL_TAG);
        return st;
    }

    /* Stage 3: COPY_PAYLOAD (10 runtime files to Part 1 FAT32; kernel/cfg/log/logo/grub.cfg to Part 2) */
    inst_report_progress(spec, APEX_INSTALL_STAGE_COPY_PAYLOAD, 55U,
                         "Copying kernel, GRUB config, and runtime files...");

    uint8_t *apex_dir_buf = (uint8_t *)ExAllocatePoolWithTag(APEX_FAT32_CLUSTER_BYTES, INST_POOL_TAG);
    if (!apex_dir_buf) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_AFTER_WRITES, APEX_INSTALL_STAGE_COPY_PAYLOAD);
        ExFreePoolWithTag(buf_4k, INST_POOL_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    inst_zero(apex_dir_buf, APEX_FAT32_CLUSTER_BYTES);
    static const uint8_t kDot11[11]    = { '.',' ',' ',' ',' ',' ',' ',' ',' ',' ',' ' };
    static const uint8_t kDotDot11[11] = { '.','.',' ',' ',' ',' ',' ',' ',' ',' ',' ' };
    static const uint8_t kVolLab11[11] = { 'A','P','E','X','_','S','Y','S',' ',' ',' ' };
    static const uint8_t kApex11[11]   = { 'A','P','E','X',' ',' ',' ',' ',' ',' ',' ' };
    fat32_make_dirent(apex_dir_buf + 0,  kDot11,    0x10U, 3U, 0U);
    fat32_make_dirent(apex_dir_buf + 32, kDotDot11, 0x10U, 0U, 0U); /* fatgen103: root parent = 0 */

    FAT32_SEQ_WRITER fw;
    fat32_seq_init(&fw, &part1_dev);
    st = fat32_seq_set(&fw, 0U, 0x0FFFFFF8U);
    if (NT_SUCCESS(st)) st = fat32_seq_set(&fw, 1U, 0x0FFFFFFFU);
    if (NT_SUCCESS(st)) st = fat32_seq_set(&fw, 2U, 0x0FFFFFFFU); /* root dir cluster */
    if (NT_SUCCESS(st)) st = fat32_seq_set(&fw, 3U, 0x0FFFFFFFU); /* \APEX dir cluster */

    uint32_t next_clus = 4U;
    for (uint32_t i = 0U; NT_SUCCESS(st) && i < APEX_INSTALL_RUNTIME_COUNT; ++i) {
        const void *rf_ptr = NULL;
        uint32_t rf_sz = 0U, rf_exp = 0U;
        BOOLEAN rf_free = FALSE;
        st = inst_acquire_runtime_file(spec, i, &rf_ptr, &rf_sz, &rf_exp, &rf_free);
        if (!NT_SUCCESS(st)) break;
        (void)rf_exp;
        if (rf_sz != rt_sizes[i] || InstallFnv1a32(rf_ptr, rf_sz) != rt_fnvs[i]) {
            inst_release_asset(spec, APEX_INSTALL_ASSET_RUNTIME_FILE, rf_ptr, rf_free);
            st = STATUS_DATA_ERROR;
            break;
        }
        uint32_t first_cl = next_clus;
        st = fat32_write_cluster_chain(&fw, first_cl, (const uint8_t *)rf_ptr, rf_sz, buf_4k, &next_clus);
        inst_release_asset(spec, APEX_INSTALL_ASSET_RUNTIME_FILE, rf_ptr, rf_free);
        if (!NT_SUCCESS(st)) break;
        uint8_t name11[11];
        (void)inst_to_83(k_RequiredRuntimeNames[i], name11);
        fat32_make_dirent(apex_dir_buf + (2U + i) * 32U, name11, 0x20U, first_cl, rf_sz);
    }
    if (NT_SUCCESS(st)) st = fat32_seq_flush(&fw);
    if (NT_SUCCESS(st)) {
        /* Write root directory cluster 2 */
        inst_zero(buf_4k, APEX_FAT32_CLUSTER_BYTES);
        fat32_make_dirent(buf_4k + 0,  kVolLab11, 0x08U, 0U, 0U);
        fat32_make_dirent(buf_4k + 32, kApex11,   0x10U, 3U, 0U);
        st = part1_dev.WriteSectors(&part1_dev, fat32_cluster_to_rel_lba(2U), APEX_FAT32_SPC, buf_4k);
    }
    if (NT_SUCCESS(st)) {
        /* Write \APEX directory cluster 3 */
        st = part1_dev.WriteSectors(&part1_dev, fat32_cluster_to_rel_lba(3U), APEX_FAT32_SPC, apex_dir_buf);
    }
    ExFreePoolWithTag(apex_dir_buf, INST_POOL_TAG);
    if (!NT_SUCCESS(st)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_AFTER_WRITES, APEX_INSTALL_STAGE_COPY_PAYLOAD);
        ExFreePoolWithTag(buf_4k, INST_POOL_TAG);
        return st;
    }

    /* Write Part 1 FAT32 primary boot region (rel 0..2) and identical backup (rel 6..8) */
    uint32_t used_clus = next_clus - 2U;
    uint32_t free_clus = APEX_FAT32_CLUSTER_COUNT - used_clus;
    uint32_t fsi_next  = (free_clus > 0U) ? next_clus : 0xFFFFFFFFU;
    inst_zero(buf_4k, 3U * INST_SECTOR_SIZE);
    fat32_build_bpb_sector(buf_4k + 0);
    fat32_build_fsinfo_sector(buf_4k + 512, free_clus, fsi_next);
    fat32_build_boot2_sector(buf_4k + 1024);
    st = part1_dev.WriteSectors(&part1_dev, 0ULL, 3U, buf_4k);
    if (NT_SUCCESS(st)) {
        st = part1_dev.WriteSectors(&part1_dev, APEX_FAT32_BACKUP_BOOT_REL, 3U, buf_4k);
    }
    if (!NT_SUCCESS(st)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_AFTER_WRITES, APEX_INSTALL_STAGE_COPY_PAYLOAD);
        ExFreePoolWithTag(buf_4k, INST_POOL_TAG);
        return st;
    }

    /* Build install.cfg and install.log text */
    char cfg_txt[384];
    SIZE_T cpos = 0;
    inst_zero(cfg_txt, sizeof(cfg_txt));
    inst_append_str(cfg_txt, sizeof(cfg_txt), &cpos, "version=2\nhostname=");
    inst_append_str(cfg_txt, sizeof(cfg_txt), &cpos, host);
    inst_append_str(cfg_txt, sizeof(cfg_txt), &cpos, "\nroot_fs=");
    inst_append_str(cfg_txt, sizeof(cfg_txt), &cpos, (spec->RootFsType == APEX_INSTALL_FS_EXT2) ? "ext2" : "exfat");
    inst_append_str(cfg_txt, sizeof(cfg_txt), &cpos, "\ngeneration=");
    inst_append_u32(cfg_txt, sizeof(cfg_txt), &cpos, gen);
    inst_append_str(cfg_txt, sizeof(cfg_txt), &cpos, "\nkernel=/apex/bin/apex64.elf\nkernel_size=");
    inst_append_u32(cfg_txt, sizeof(cfg_txt), &cpos, ksz);
    inst_append_str(cfg_txt, sizeof(cfg_txt), &cpos, "\nkernel_fnv1a=0x");
    inst_append_hex32(cfg_txt, sizeof(cfg_txt), &cpos, kfnv);
    inst_append_str(cfg_txt, sizeof(cfg_txt), &cpos, "\ngrub_boot_fnv1a=0x");
    inst_append_hex32(cfg_txt, sizeof(cfg_txt), &cpos, gboot_fnv);
    inst_append_str(cfg_txt, sizeof(cfg_txt), &cpos, "\ngrub_core_fnv1a=0x");
    inst_append_hex32(cfg_txt, sizeof(cfg_txt), &cpos, gcore_fnv);
    inst_append_str(cfg_txt, sizeof(cfg_txt), &cpos, "\nruntime_manifest_fnv1a=0x");
    inst_append_hex32(cfg_txt, sizeof(cfg_txt), &cpos, rt_manifest_fnv);
    inst_append_str(cfg_txt, sizeof(cfg_txt), &cpos, "\nlogo_fnv1a=0x");
    inst_append_hex32(cfg_txt, sizeof(cfg_txt), &cpos, logo_fnv);
    inst_append_str(cfg_txt, sizeof(cfg_txt), &cpos, "\n");
    uint32_t cfg_fnv = InstallFnv1a32(cfg_txt, (uint32_t)cpos);

    char log_txt[256];
    SIZE_T lpos = 0;
    inst_zero(log_txt, sizeof(log_txt));
    inst_append_str(log_txt, sizeof(log_txt), &lpos, "[APEX_INSTALL] gen=");
    inst_append_u32(log_txt, sizeof(log_txt), &lpos, gen);
    inst_append_str(log_txt, sizeof(log_txt), &lpos, " fs=");
    inst_append_str(log_txt, sizeof(log_txt), &lpos, (spec->RootFsType == APEX_INSTALL_FS_EXT2) ? "ext2" : "exfat");
    inst_append_str(log_txt, sizeof(log_txt), &lpos, " boot_lba=");
    inst_append_u32(log_txt, sizeof(log_txt), &lpos, boot_lba);
    inst_append_str(log_txt, sizeof(log_txt), &lpos, " root_lba=");
    inst_append_u32(log_txt, sizeof(log_txt), &lpos, root_lba);
    inst_append_str(log_txt, sizeof(log_txt), &lpos, " root_secs=");
    inst_append_u32(log_txt, sizeof(log_txt), &lpos, root_secs);
    inst_append_str(log_txt, sizeof(log_txt), &lpos, " core_secs=");
    inst_append_u32(log_txt, sizeof(log_txt), &lpos, gcore_secs);
    inst_append_str(log_txt, sizeof(log_txt), &lpos, "\n");

    uint32_t files_deployed = APEX_INSTALL_RUNTIME_COUNT;
    if (spec->RootFsType == APEX_INSTALL_FS_EXT2) {
        EXT2_VOLUME *vol = (EXT2_VOLUME *)ExAllocatePoolWithTag(sizeof(EXT2_VOLUME), INST_POOL_TAG);
        if (!vol) {
            st = STATUS_INSUFFICIENT_RESOURCES;
        } else {
            inst_zero(vol, sizeof(EXT2_VOLUME));
            st = Ext2Mount(vol, &root_dev, FALSE);
            if (NT_SUCCESS(st)) {
                uint32_t wr = 0U, ino = 0U;
                if (NT_SUCCESS(st)) st = Ext2Mkdir(vol, "/boot", 0755U, &ino);
                if (NT_SUCCESS(st)) st = Ext2Mkdir(vol, "/boot/grub", 0755U, &ino);
                if (NT_SUCCESS(st)) st = Ext2Mkdir(vol, "/apex", 0755U, &ino);
                if (NT_SUCCESS(st)) st = Ext2Mkdir(vol, "/apex/bin", 0755U, &ino);
                if (NT_SUCCESS(st)) st = Ext2Mkdir(vol, "/apex/etc", 0755U, &ino);
                if (NT_SUCCESS(st)) st = Ext2Mkdir(vol, "/apex/var", 0755U, &ino);
                if (NT_SUCCESS(st)) st = Ext2Mkdir(vol, "/apex/brand", 0755U, &ino);
                if (NT_SUCCESS(st)) {
                    st = Ext2CreateFile(vol, "/boot/grub/grub.cfg", 0644U, &ino);
                    if (NT_SUCCESS(st)) st = Ext2Write(vol, ino, 0ULL, k_InstalledGrubCfg, gcfg_sz, &wr);
                    if (NT_SUCCESS(st) && wr != gcfg_sz) st = STATUS_DATA_ERROR;
                    if (NT_SUCCESS(st)) files_deployed++;
                }
                if (NT_SUCCESS(st)) {
                    st = Ext2CreateFile(vol, "/apex/bin/apex64.elf", 0755U, &ino);
                    if (NT_SUCCESS(st)) st = Ext2Write(vol, ino, 0ULL, kimg, ksz, &wr);
                    if (NT_SUCCESS(st) && wr != ksz) st = STATUS_DATA_ERROR;
                    if (NT_SUCCESS(st)) files_deployed++;
                }
                if (NT_SUCCESS(st)) {
                    st = Ext2CreateFile(vol, "/apex/etc/install.cfg", 0644U, &ino);
                    if (NT_SUCCESS(st)) st = Ext2Write(vol, ino, 0ULL, cfg_txt, (uint32_t)cpos, &wr);
                    if (NT_SUCCESS(st) && wr != (uint32_t)cpos) st = STATUS_DATA_ERROR;
                    if (NT_SUCCESS(st)) files_deployed++;
                }
                if (NT_SUCCESS(st)) {
                    st = Ext2CreateFile(vol, "/apex/var/install.log", 0644U, &ino);
                    if (NT_SUCCESS(st)) st = Ext2Write(vol, ino, 0ULL, log_txt, (uint32_t)lpos, &wr);
                    if (NT_SUCCESS(st) && wr != (uint32_t)lpos) st = STATUS_DATA_ERROR;
                    if (NT_SUCCESS(st)) files_deployed++;
                }
                if (NT_SUCCESS(st)) {
                    st = Ext2CreateFile(vol, "/apex/brand/apex_logo.rle", 0644U, &ino);
                    if (NT_SUCCESS(st)) st = Ext2Write(vol, ino, 0ULL, logo_rle, logo_sz, &wr);
                    if (NT_SUCCESS(st) && wr != logo_sz) st = STATUS_DATA_ERROR;
                    if (NT_SUCCESS(st)) files_deployed++;
                }
                if (NT_SUCCESS(st)) st = Ext2Sync(vol);
                NTSTATUS ust = Ext2Unmount(vol);
                if (NT_SUCCESS(st) && !NT_SUCCESS(ust)) st = ust;
            }
            ExFreePoolWithTag(vol, INST_POOL_TAG);
        }
    } else {
        uint32_t mflags = (EXFAT_LICENSE_GATE_RESOLVED != 0U) ? 0U : EXFAT_MOUNT_RW_QUAL_TEST;
        EXFAT_VOLUME *vol = (EXFAT_VOLUME *)ExAllocatePoolWithTag(sizeof(EXFAT_VOLUME), INST_POOL_TAG);
        if (!vol) {
            st = STATUS_INSUFFICIENT_RESOURCES;
        } else {
            inst_zero(vol, sizeof(EXFAT_VOLUME));
            st = ExfatMountEx(vol, &root_dev, mflags);
            if (NT_SUCCESS(st)) {
                uint32_t wr = 0U;
                if (NT_SUCCESS(st)) st = ExfatMkdir(vol, "/apex");
                if (NT_SUCCESS(st)) st = ExfatMkdir(vol, "/apex/bin");
                if (NT_SUCCESS(st)) st = ExfatMkdir(vol, "/apex/etc");
                if (NT_SUCCESS(st)) st = ExfatMkdir(vol, "/apex/var");
                if (NT_SUCCESS(st)) st = ExfatMkdir(vol, "/apex/brand");
                if (NT_SUCCESS(st)) {
                    st = ExfatCreateFile(vol, "/apex/bin/apex64.elf");
                    if (NT_SUCCESS(st)) st = ExfatWrite(vol, "/apex/bin/apex64.elf", 0ULL, kimg, ksz, &wr);
                    if (NT_SUCCESS(st) && wr != ksz) st = STATUS_DATA_ERROR;
                    if (NT_SUCCESS(st)) files_deployed++;
                }
                if (NT_SUCCESS(st)) {
                    st = ExfatCreateFile(vol, "/apex/etc/install.cfg");
                    if (NT_SUCCESS(st)) st = ExfatWrite(vol, "/apex/etc/install.cfg", 0ULL, cfg_txt, (uint32_t)cpos, &wr);
                    if (NT_SUCCESS(st) && wr != (uint32_t)cpos) st = STATUS_DATA_ERROR;
                    if (NT_SUCCESS(st)) files_deployed++;
                }
                if (NT_SUCCESS(st)) {
                    st = ExfatCreateFile(vol, "/apex/var/install.log");
                    if (NT_SUCCESS(st)) st = ExfatWrite(vol, "/apex/var/install.log", 0ULL, log_txt, (uint32_t)lpos, &wr);
                    if (NT_SUCCESS(st) && wr != (uint32_t)lpos) st = STATUS_DATA_ERROR;
                    if (NT_SUCCESS(st)) files_deployed++;
                }
                if (NT_SUCCESS(st)) {
                    st = ExfatCreateFile(vol, "/apex/brand/apex_logo.rle");
                    if (NT_SUCCESS(st)) st = ExfatWrite(vol, "/apex/brand/apex_logo.rle", 0ULL, logo_rle, logo_sz, &wr);
                    if (NT_SUCCESS(st) && wr != logo_sz) st = STATUS_DATA_ERROR;
                    if (NT_SUCCESS(st)) files_deployed++;
                }
                if (NT_SUCCESS(st)) st = ExfatSync(vol);
                NTSTATUS ust = ExfatUnmount(vol);
                if (NT_SUCCESS(st) && !NT_SUCCESS(ust)) st = ust;
            }
            ExFreePoolWithTag(vol, INST_POOL_TAG);
        }
    }
    if (!NT_SUCCESS(st)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_AFTER_WRITES, APEX_INSTALL_STAGE_COPY_PAYLOAD);
        ExFreePoolWithTag(buf_4k, INST_POOL_TAG);
        return st;
    }

    /* Stage 4: WRITE_BOOT (GRUB core.img -> LBA 1..embed_end_lba, zero gap tail, write BOT2 @ LBA 2,064) */
    inst_report_progress(spec, APEX_INSTALL_STAGE_WRITE_BOOT, 75U,
                         "Embedding GRUB core.img and boot metadata...");
    {
        const void *gc_ptr = NULL;
        uint32_t gc_sz = 0U, gc_exp = 0U;
        BOOLEAN gc_free = FALSE;
        st = inst_acquire_grub_core(spec, &gc_ptr, &gc_sz, &gc_exp, &gc_free);
        (void)gc_exp;
        if (NT_SUCCESS(st) && (gc_sz != gcore_sz || InstallFnv1a32(gc_ptr, gc_sz) != gcore_fnv)) {
            st = STATUS_DATA_ERROR;
        }
        const uint8_t *gc_bytes = (const uint8_t *)gc_ptr;
        uint32_t done_secs = 0U;
        while (NT_SUCCESS(st) && done_secs < gcore_secs) {
            uint32_t want = (gcore_secs - done_secs > INST_CHUNK_SECS)
                            ? INST_CHUNK_SECS : (gcore_secs - done_secs);
            uint32_t byte_off = done_secs * INST_SECTOR_SIZE;
            uint32_t chunk_bytes = want * INST_SECTOR_SIZE;
            uint32_t take = (gcore_sz > byte_off)
                            ? ((gcore_sz - byte_off < chunk_bytes) ? (gcore_sz - byte_off) : chunk_bytes)
                            : 0U;
            inst_zero(buf_4k, chunk_bytes);
            if (take > 0U) inst_copy(buf_4k, gc_bytes + byte_off, take);
            st = bdev->WriteSectors(bdev, (uint64_t)APEX_GRUB_GAP_START_LBA + (uint64_t)done_secs,
                                    want, buf_4k);
            done_secs += want;
        }
        inst_release_asset(spec, APEX_INSTALL_ASSET_GRUB_CORE, gc_ptr, gc_free);
    }
    if (NT_SUCCESS(st)) {
        uint64_t tail_start = (uint64_t)APEX_GRUB_GAP_START_LBA + (uint64_t)gcore_secs;
        uint64_t tail_secs  = (uint64_t)APEX_BOOT_PART_START_LBA - tail_start;
        if (tail_secs > 0ULL) {
            st = inst_zero_lba_range(bdev, tail_start, tail_secs, buf_4k);
        }
    }

    APEX_BOOT_CONFIG bcfg;
    inst_zero(&bcfg, sizeof(bcfg));
    bcfg.Magic                = APEX_BOOT_CFG_MAGIC;
    bcfg.Version              = APEX_BOOT_CFG_VERSION;
    bcfg.Generation           = gen;
    bcfg.BootPartLba          = boot_lba;
    bcfg.BootPartSectors      = boot_secs;
    bcfg.RootPartLba          = root_lba;
    bcfg.RootPartSectors      = root_secs;
    bcfg.RootFsType           = spec->RootFsType;
    bcfg.KernelFnv1a          = kfnv;
    bcfg.ConfigFnv1a          = cfg_fnv;
    bcfg.LogoFnv1a            = logo_fnv;
    bcfg.KernelSize           = ksz;
    bcfg.GrubBootFnv1a        = gboot_fnv;
    bcfg.GrubCoreSectors      = gcore_secs;
    bcfg.GrubCoreBytes        = gcore_sz;
    bcfg.GrubCoreFnv1a        = gcore_fnv;
    bcfg.GrubCfgFnv1a         = gcfg_fnv;
    bcfg.RuntimeFileCount     = APEX_INSTALL_RUNTIME_COUNT;
    bcfg.RuntimeManifestFnv1a = rt_manifest_fnv;
    inst_str_copy_safe(bcfg.Hostname, sizeof(bcfg.Hostname), host, "APEX-OS");
    inst_str_copy_safe(bcfg.KernelPath, sizeof(bcfg.KernelPath), "/apex/bin/apex64.elf", "/apex/bin/apex64.elf");
    bcfg.HeaderFnv1a          = inst_bootcfg_hash(&bcfg);

    if (NT_SUCCESS(st)) {
        inst_zero(buf_4k, INST_SECTOR_SIZE);
        inst_copy(buf_4k, &bcfg, sizeof(bcfg));
        st = part1_dev.WriteSectors(&part1_dev, APEX_BOOT_CFG_REL_SECTOR, 1U, buf_4k);
    }
    if (NT_SUCCESS(st)) {
        st = inst_flush_dev(bdev);
    }
    ExFreePoolWithTag(buf_4k, INST_POOL_TAG);
    if (!NT_SUCCESS(st)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_AFTER_WRITES, APEX_INSTALL_STAGE_WRITE_BOOT);
        return st;
    }

    /* Stage 5: PRE_ACTIVATE_VERIFY (pure read-only 4 KiB streaming barrier BEFORE executable MBR write) */
    inst_report_progress(spec, APEX_INSTALL_STAGE_PRE_ACTIVATE_VERIFY, 88U,
                         "Verifying FAT32, GRUB gap, and root payload...");
    APEX_INSTALL_BOOT_CHECK pre_chk;
    st = inst_verify_target_internal(bdev, FALSE, &bcfg, rt_sizes, rt_fnvs, &pre_chk);
    if (!NT_SUCCESS(st)) {
        /* MBR remains non-executable (0x0000), MbrInvalidated stays TRUE */
        inst_record_failure(out_res, APEX_INSTALL_FAIL_VERIFY, APEX_INSTALL_STAGE_PRE_ACTIVATE_VERIFY);
        return st;
    }

    /* Stage 6: ACTIVATE (LAST WRITE — zero writes permitted after Stage 6b) */
    inst_report_progress(spec, APEX_INSTALL_STAGE_ACTIVATE, 95U,
                         "Activating MBR boot sector...");
    BOOLEAN active_p1 = (spec->RootFsType == APEX_INSTALL_FS_EXT2) ? TRUE : FALSE;
    uint8_t mbr_final[512];
    inst_build_mbr(mbr_final, gboot, active_p1, TRUE,
                   boot_lba, boot_secs, root_lba, root_secs, root_ptype);

    /* 6a: Clear MbrInvalidated immediately BEFORE executable MBR write */
    out_res->MbrInvalidated = FALSE;
    st = bdev->WriteSectors(bdev, 0ULL, 1U, mbr_final);
    if (!NT_SUCCESS(st)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_AFTER_WRITES, APEX_INSTALL_STAGE_ACTIVATE);
        return st;
    }

    /* 6b: Flush */
    st = inst_flush_dev(bdev);
    if (!NT_SUCCESS(st)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_AFTER_WRITES, APEX_INSTALL_STAGE_ACTIVATE);
        return st;
    }

    /* 6c: Read-back exact 512-byte compare; ZERO speculative cleanup writes on mismatch/error */
    uint8_t mbr_rb[512];
    st = bdev->ReadSectors(bdev, 0ULL, 1U, mbr_rb);
    if (!NT_SUCCESS(st) || !inst_mem_eq(mbr_rb, mbr_final, 512U)) {
        inst_record_failure(out_res, APEX_INSTALL_FAIL_VERIFY, APEX_INSTALL_STAGE_ACTIVATE);
        return !NT_SUCCESS(st) ? st : STATUS_DATA_ERROR;
    }

    /* Stage 7: COMPLETE */
    out_res->State                = APEX_INSTALL_STATE_COMPLETE;
    out_res->FailureKind          = APEX_INSTALL_FAIL_NONE;
    out_res->FailedStage          = APEX_INSTALL_STAGE_COMPLETE;
    out_res->TargetModified       = TRUE;
    out_res->MbrInvalidated       = FALSE;
    out_res->Generation           = gen;
    out_res->BootPartLba          = boot_lba;
    out_res->BootPartSectors      = boot_secs;
    out_res->RootPartLba          = root_lba;
    out_res->RootPartSectors      = root_secs;
    out_res->RootFsType           = spec->RootFsType;
    out_res->FilesDeployed        = files_deployed;
    out_res->KernelFnv1a          = kfnv;
    out_res->LogoFnv1a            = logo_fnv;
    out_res->GrubBootFnv1a        = gboot_fnv;
    out_res->GrubCoreSectors      = gcore_secs;
    out_res->GrubCoreBytes        = gcore_sz;
    out_res->GrubCoreFnv1a        = gcore_fnv;
    out_res->GrubCfgFnv1a         = gcfg_fnv;
    out_res->RuntimeManifestFnv1a = rt_manifest_fnv;
    inst_report_progress(spec, APEX_INSTALL_STAGE_COMPLETE, 100U,
                         "Installation completed and pre-activation verified.");
    return STATUS_SUCCESS;
}
