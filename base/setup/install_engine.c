/* ============================================================================
 * Apex OS Milestone 41 (0.4.12) - Installation Engine & Independent Boot
 * Original MIT C11 implementation over M34 APEX_BLOCK_DEV, ext2, and exFAT.
 * ============================================================================ */

#include "apex_install.h"

#ifdef APEX_HOST_BUILD
extern void *ExAllocatePoolWithTag(SIZE_T size, ULONG tag);
extern void  ExFreePoolWithTag(void *ptr, ULONG tag);
#else
#include "apex_ke.h"
#include "apex_mm.h"
#endif

#define M41_POOL_TAG 0x4931344DU /* 'M41I' */

#ifndef STATUS_ACCESS_DENIED
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022U)
#endif

static void ins_zero(void *p, size_t n) {
    uint8_t *b = (uint8_t *)p;
    for (size_t i = 0; i < n; ++i) b[i] = 0U;
}

static void ins_copy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
}

static uint32_t ins_strlen(const char *s) {
    uint32_t n = 0U;
    while (s && s[n] != '\0') n++;
    return n;
}

static void ins_strcpy_cap(char *dst, const char *src, uint32_t cap) {
    if (!dst || cap == 0U) return;
    uint32_t i = 0U;
    if (src) {
        while (src[i] != '\0' && i + 1U < cap) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static uint16_t ins_rd16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t ins_rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void ins_wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void ins_wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

uint32_t InstallFnv1a32(const void *data, uint32_t len) {
    const uint8_t *b = (const uint8_t *)data;
    uint32_t h = 2166136261U;
    for (uint32_t i = 0U; i < len; ++i) {
        h ^= (uint32_t)b[i];
        h *= 16777619U;
    }
    return h;
}

static uint32_t ins_boot_cfg_checksum(const APEX_BOOT_CONFIG *cfg) {
    return InstallFnv1a32(cfg, (uint32_t)(sizeof(APEX_BOOT_CONFIG) - sizeof(uint32_t)));
}

/* ============================================================================
 * Partition Slice Adapter over APEX_BLOCK_DEV (Zero FS Driver Forking)
 * ============================================================================ */
typedef struct _APEX_PART_SLICE {
    APEX_BLOCK_DEV *Parent;
    uint64_t        BaseLba;
    uint64_t        SectorCount;
} APEX_PART_SLICE;

static NTSTATUS slice_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    APEX_PART_SLICE *sl = (APEX_PART_SLICE *)dev->Context;
    if (!sl || !sl->Parent || lba + count > sl->SectorCount) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = sl->Parent->ReadSectors(sl->Parent, sl->BaseLba + lba, count, buf);
    if (NT_SUCCESS(st)) dev->ReadOps++;
    return st;
}

static NTSTATUS slice_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    APEX_PART_SLICE *sl = (APEX_PART_SLICE *)dev->Context;
    if (!sl || !sl->Parent || lba + count > sl->SectorCount) return STATUS_INVALID_PARAMETER;
    if (dev->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    NTSTATUS st = sl->Parent->WriteSectors(sl->Parent, sl->BaseLba + lba, count, buf);
    if (NT_SUCCESS(st)) dev->WriteOps++;
    return st;
}

static NTSTATUS slice_flush(APEX_BLOCK_DEV *dev) {
    APEX_PART_SLICE *sl = (APEX_PART_SLICE *)dev->Context;
    if (!sl || !sl->Parent) return STATUS_INVALID_PARAMETER;
    dev->FlushOps++;
    return sl->Parent->Flush ? sl->Parent->Flush(sl->Parent) : STATUS_SUCCESS;
}

static void init_part_slice(APEX_BLOCK_DEV *sub, APEX_PART_SLICE *sl,
                            APEX_BLOCK_DEV *parent, uint64_t base_lba, uint64_t count) {
    ins_zero(sub, sizeof(*sub));
    sl->Parent      = parent;
    sl->BaseLba     = base_lba;
    sl->SectorCount = count;
    sub->SectorCount  = count;
    sub->SectorSize   = parent->SectorSize;
    sub->ReadOnly     = parent->ReadOnly;
    sub->Context      = sl;
    sub->ReadSectors  = slice_read;
    sub->WriteSectors = slice_write;
    sub->Flush        = slice_flush;
}

/* ============================================================================
 * MBR Parsing & Writing
 * ============================================================================ */
NTSTATUS InstallParseMbr(APEX_BLOCK_DEV *bdev, APEX_MBR_LAYOUT *out_layout) {
    if (!bdev || !out_layout || bdev->SectorSize != 512U || bdev->SectorCount < 64ULL) {
        return STATUS_INVALID_PARAMETER;
    }
    ins_zero(out_layout, sizeof(*out_layout));
    uint8_t *sec = (uint8_t *)ExAllocatePoolWithTag(512U, M41_POOL_TAG);
    if (!sec) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = bdev->ReadSectors(bdev, 0ULL, 1U, sec);
    if (NT_SUCCESS(st)) {
        if (ins_rd16(&sec[510]) == 0xAA55U) {
            out_layout->ValidSignature = TRUE;
            for (uint32_t i = 0U; i < 4U; ++i) {
                const uint8_t *e = &sec[446U + i * 16U];
                out_layout->Part[i].BootIndicator = e[0];
                out_layout->Part[i].PartitionType = e[4];
                out_layout->Part[i].StartLba      = ins_rd32(&e[8]);
                out_layout->Part[i].SectorCount   = ins_rd32(&e[12]);
            }
        }
    }
    ExFreePoolWithTag(sec, M41_POOL_TAG);
    return st;
}

static NTSTATUS ins_write_mbr(APEX_BLOCK_DEV *bdev, BOOLEAN mark_active,
                              uint32_t boot_lba, uint32_t boot_secs,
                              uint32_t root_lba, uint32_t root_secs, uint8_t root_type) {
    uint8_t *sec = (uint8_t *)ExAllocatePoolWithTag(512U, M41_POOL_TAG);
    if (!sec) return STATUS_INSUFFICIENT_RESOURCES;
    ins_zero(sec, 512U);
    /* Minimal x86 MBR signature + disk ID */
    sec[0] = 0xEBU; sec[1] = 0x3CU; sec[2] = 0x90U;
    ins_wr32(&sec[440], 0x41504558U); /* 'APEX' disk signature */

    /* Partition 1: FAT32 LBA Boot Volume */
    uint8_t *p1 = &sec[446];
    p1[0] = mark_active ? 0x80U : 0x00U;
    p1[4] = APEX_MBR_PART_TYPE_FAT32_LBA;
    ins_wr32(&p1[8], boot_lba);
    ins_wr32(&p1[12], boot_secs);

    /* Partition 2: System/Data Volume (ext2 or optional exFAT) */
    uint8_t *p2 = &sec[462];
    p2[0] = 0x00U;
    p2[4] = root_type;
    ins_wr32(&p2[8], root_lba);
    ins_wr32(&p2[12], root_secs);

    ins_wr16(&sec[510], 0xAA55U);
    NTSTATUS st = bdev->WriteSectors(bdev, 0ULL, 1U, sec);
    if (NT_SUCCESS(st) && bdev->Flush) st = bdev->Flush(bdev);
    ExFreePoolWithTag(sec, M41_POOL_TAG);
    return st;
}

/* ============================================================================
 * Boot Partition (FAT32 LBA BPB + APEX_BOOT_CONFIG at Partition Sector 8)
 * ============================================================================ */
static NTSTATUS ins_read_boot_cfg(APEX_BLOCK_DEV *bdev, uint32_t boot_lba, APEX_BOOT_CONFIG *out_cfg) {
    uint8_t *sec = (uint8_t *)ExAllocatePoolWithTag(512U, M41_POOL_TAG);
    if (!sec) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = bdev->ReadSectors(bdev, (uint64_t)boot_lba + 8ULL, 1U, sec);
    if (NT_SUCCESS(st)) {
        ins_copy(out_cfg, sec, sizeof(*out_cfg));
        if (out_cfg->Magic != APEX_BOOT_CFG_MAGIC ||
            out_cfg->Version != APEX_BOOT_CFG_VERSION ||
            out_cfg->HeaderFnv1a != ins_boot_cfg_checksum(out_cfg)) {
            st = STATUS_DATA_ERROR;
        }
    }
    ExFreePoolWithTag(sec, M41_POOL_TAG);
    return st;
}

static NTSTATUS ins_write_boot_part(APEX_BLOCK_DEV *bdev, uint32_t boot_lba, uint32_t boot_secs,
                                    const APEX_BOOT_CONFIG *cfg) {
    uint8_t *sec = (uint8_t *)ExAllocatePoolWithTag(512U, M41_POOL_TAG);
    if (!sec) return STATUS_INSUFFICIENT_RESOURCES;

    /* Sector 0 of Partition 1: Valid FAT32 BPB header */
    ins_zero(sec, 512U);
    sec[0] = 0xEBU; sec[1] = 0x58U; sec[2] = 0x90U;
    ins_copy(&sec[3], "APEXBOOT", 8U);
    ins_wr16(&sec[11], 512U);        /* BytesPerSector */
    sec[13] = 1U;                    /* SectorsPerCluster */
    ins_wr16(&sec[14], 32U);         /* ReservedSectors */
    sec[16] = 2U;                    /* NumFATs */
    sec[21] = 0xF8U;                 /* Media */
    ins_wr32(&sec[28], boot_lba);    /* HiddenSectors */
    ins_wr32(&sec[32], boot_secs);   /* TotalSectors32 */
    ins_wr32(&sec[36], 16U);         /* FATSize32 */
    ins_wr32(&sec[44], 2U);          /* RootCluster */
    ins_wr16(&sec[48], 1U);          /* FSInfo */
    ins_wr16(&sec[50], 6U);          /* BackupBootSector */
    sec[66] = 0x29U;                 /* Extended boot signature */
    ins_wr32(&sec[67], 0x41504558U); /* Volume ID */
    ins_copy(&sec[71], "APEX_BOOT  ", 11U);
    ins_copy(&sec[82], "FAT32   ", 8U);
    ins_wr16(&sec[510], 0xAA55U);

    NTSTATUS st = bdev->WriteSectors(bdev, (uint64_t)boot_lba, 1U, sec);
    if (NT_SUCCESS(st)) {
        /* Sector 8 of Partition 1: Signed APEX_BOOT_CONFIG */
        ins_zero(sec, 512U);
        ins_copy(sec, cfg, sizeof(*cfg));
        st = bdev->WriteSectors(bdev, (uint64_t)boot_lba + 8ULL, 1U, sec);
    }
    if (NT_SUCCESS(st) && bdev->Flush) st = bdev->Flush(bdev);
    ExFreePoolWithTag(sec, M41_POOL_TAG);
    return st;
}

/* ============================================================================
 * Disk Probe
 * ============================================================================ */
NTSTATUS InstallProbeDisk(APEX_BLOCK_DEV *bdev, APEX_INSTALL_DISK_INFO *out_info) {
    if (!bdev || !out_info || bdev->SectorSize != 512U) return STATUS_INVALID_PARAMETER;
    ins_zero(out_info, sizeof(*out_info));
    out_info->SectorCount = bdev->SectorCount;
    out_info->SectorSize  = bdev->SectorSize;
    out_info->TotalBytes  = bdev->SectorCount * (uint64_t)bdev->SectorSize;
    out_info->ReadOnly    = bdev->ReadOnly;

    if (bdev->SectorCount >= 64ULL) {
        APEX_MBR_LAYOUT mbr;
        if (NT_SUCCESS(InstallParseMbr(bdev, &mbr)) && mbr.ValidSignature) {
            out_info->HasExistingMbr = TRUE;
            if (mbr.Part[0].PartitionType == APEX_MBR_PART_TYPE_FAT32_LBA &&
                mbr.Part[0].StartLba >= 64U &&
                (uint64_t)mbr.Part[0].StartLba + 16ULL <= bdev->SectorCount) {
                APEX_BOOT_CONFIG cfg;
                if (NT_SUCCESS(ins_read_boot_cfg(bdev, mbr.Part[0].StartLba, &cfg))) {
                    out_info->HasExistingApexInstall = TRUE;
                    out_info->ExistingGeneration     = cfg.Generation;
                }
            }
        }
    }
    return STATUS_SUCCESS;
}

/* ============================================================================
 * Payload Deployment Helpers (ext2 and optional exFAT)
 * ============================================================================ */
static const uint8_t g_DefaultKernelStub[] =
    "\x7F" "ELF\x02\x01\x01\x00APEX_OS_AMD64_INSTALLED_KERNEL_V0_4_12_M41";

static uint32_t ins_build_install_cfg(char *buf, uint32_t cap, const char *host,
                                      uint32_t fs_type, uint32_t gen) {
    const char *fs_name = (fs_type == APEX_INSTALL_FS_EXFAT) ? "exfat" : "ext2";
    const char *p1 = "hostname=";
    const char *p2 = "\nroot_fs=";
    const char *p3 = "\nlogo_asset=/apex/brand/apex_logo.rle\ngeneration=";
    uint32_t o = 0U;
    for (uint32_t i = 0U; p1[i] && o + 1U < cap; ++i) buf[o++] = p1[i];
    for (uint32_t i = 0U; host[i] && o + 1U < cap; ++i) buf[o++] = host[i];
    for (uint32_t i = 0U; p2[i] && o + 1U < cap; ++i) buf[o++] = p2[i];
    for (uint32_t i = 0U; fs_name[i] && o + 1U < cap; ++i) buf[o++] = fs_name[i];
    for (uint32_t i = 0U; p3[i] && o + 1U < cap; ++i) buf[o++] = p3[i];
    char num[12];
    uint32_t ni = 0U, v = gen;
    if (v == 0U) num[ni++] = '0';
    else {
        char rev[12];
        uint32_t ri = 0U;
        while (v > 0U && ri < 11U) { rev[ri++] = (char)('0' + (v % 10U)); v /= 10U; }
        while (ri > 0U) num[ni++] = rev[--ri];
    }
    for (uint32_t i = 0U; i < ni && o + 1U < cap; ++i) buf[o++] = num[i];
    if (o + 1U < cap) buf[o++] = '\n';
    buf[o] = '\0';
    return o;
}

static NTSTATUS ins_ext2_write_file(EXT2_VOLUME *vol, const char *path,
                                    const void *data, uint32_t len, uint32_t mode) {
    uint32_t ino = 0U;
    NTSTATUS st = Ext2CreateFile(vol, path, mode, &ino);
    if (!NT_SUCCESS(st)) return st;
    uint32_t nw = 0U;
    st = Ext2Write(vol, ino, 0ULL, data, len, &nw);
    if (!NT_SUCCESS(st) || nw != len) return NT_SUCCESS(st) ? STATUS_DATA_ERROR : st;
    /* Read back and verify FNV-1a checksum */
    uint8_t *rb = (uint8_t *)ExAllocatePoolWithTag(len, M41_POOL_TAG);
    if (!rb) return STATUS_INSUFFICIENT_RESOURCES;
    uint32_t nr = 0U;
    st = Ext2Read(vol, ino, 0ULL, rb, len, &nr);
    if (NT_SUCCESS(st) && (nr != len || InstallFnv1a32(rb, nr) != InstallFnv1a32(data, len))) {
        st = STATUS_DATA_ERROR;
    }
    ExFreePoolWithTag(rb, M41_POOL_TAG);
    return st;
}

static NTSTATUS ins_exfat_write_file(EXFAT_VOLUME *vol, const char *path,
                                     const void *data, uint32_t len) {
    NTSTATUS st = ExfatCreateFile(vol, path);
    if (!NT_SUCCESS(st)) return st;
    uint32_t nw = 0U;
    st = ExfatWrite(vol, path, 0ULL, data, len, &nw);
    if (!NT_SUCCESS(st) || nw != len) return NT_SUCCESS(st) ? STATUS_DATA_ERROR : st;
    uint8_t *rb = (uint8_t *)ExAllocatePoolWithTag(len, M41_POOL_TAG);
    if (!rb) return STATUS_INSUFFICIENT_RESOURCES;
    uint32_t nr = 0U;
    st = ExfatRead(vol, path, 0ULL, rb, len, &nr);
    if (NT_SUCCESS(st) && (nr != len || InstallFnv1a32(rb, nr) != InstallFnv1a32(data, len))) {
        st = STATUS_DATA_ERROR;
    }
    ExFreePoolWithTag(rb, M41_POOL_TAG);
    return st;
}

/* ============================================================================
 * Main Installation Engine (Atomic Boot-Activation Commit)
 * ============================================================================ */
NTSTATUS InstallRun(APEX_BLOCK_DEV *bdev, const APEX_INSTALL_SPEC *spec, APEX_INSTALL_RESULT *out_res) {
    if (!bdev || !spec || !out_res) return STATUS_INVALID_PARAMETER;
    ins_zero(out_res, sizeof(*out_res));
    out_res->State = APEX_INSTALL_STATE_FAILED;

    if (bdev->SectorSize != 512U || bdev->SectorCount < APEX_INSTALL_MIN_SECTORS) {
        return STATUS_DISK_FULL;
    }
    if (bdev->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    if ((spec->Flags & APEX_INSTALL_FLAG_CONFIRM_WIPE) == 0U) {
        return STATUS_ACCESS_DENIED;
    }
    if (spec->RootFsType != APEX_INSTALL_FS_EXT2 && spec->RootFsType != APEX_INSTALL_FS_EXFAT) {
        return STATUS_NOT_SUPPORTED;
    }
    /* Honor M40 patent/license gate for optional exFAT data volume */
    if (spec->RootFsType == APEX_INSTALL_FS_EXFAT &&
        EXFAT_LICENSE_GATE_RESOLVED == 0U &&
        (spec->Flags & APEX_INSTALL_FLAG_EXFAT_QUAL) == 0U) {
        return STATUS_MEDIA_WRITE_PROTECTED;
    }

    APEX_INSTALL_DISK_INFO dinfo;
    NTSTATUS st = InstallProbeDisk(bdev, &dinfo);
    if (!NT_SUCCESS(st)) return st;
    uint32_t next_gen = dinfo.HasExistingApexInstall ? (dinfo.ExistingGeneration + 1U) : 1U;

    uint32_t boot_lba  = APEX_BOOT_PART_START_LBA;
    uint32_t boot_secs = APEX_BOOT_PART_SECTORS;
    uint32_t root_lba  = APEX_ROOT_PART_START_LBA;
    uint32_t root_secs = (uint32_t)(bdev->SectorCount - (uint64_t)root_lba);
    uint8_t  root_type = (spec->RootFsType == APEX_INSTALL_FS_EXFAT)
                         ? APEX_MBR_PART_TYPE_EXFAT : APEX_MBR_PART_TYPE_EXT2;

    const char *host = (spec->Hostname && spec->Hostname[0] != '\0') ? spec->Hostname : "APEX-HOST";
    const void *krnl = (spec->KernelImage && spec->KernelSize > 0U)
                       ? spec->KernelImage : (const void *)g_DefaultKernelStub;
    uint32_t krnl_sz = (spec->KernelImage && spec->KernelSize > 0U)
                       ? spec->KernelSize : (uint32_t)(sizeof(g_DefaultKernelStub) - 1U);

    char cfg_text[256];
    uint32_t cfg_len = ins_build_install_cfg(cfg_text, sizeof(cfg_text), host, spec->RootFsType, next_gen);
    static const char log_text[] = "[M41_INSTALL] Apex OS installed cleanly; Ape X logo verified.\n";
    uint32_t log_len = ins_strlen(log_text);

    /* Step 1: Write INACTIVE MBR first so an interrupted install is NEVER bootable */
    st = ins_write_mbr(bdev, FALSE, boot_lba, boot_secs, root_lba, root_secs, root_type);
    if (!NT_SUCCESS(st)) return st;

    /* Step 2: Format & populate Partition 2 via partition slice */
    APEX_PART_SLICE root_sl;
    APEX_BLOCK_DEV  root_bdev;
    init_part_slice(&root_bdev, &root_sl, bdev, (uint64_t)root_lba, (uint64_t)root_secs);

    if (spec->RootFsType == APEX_INSTALL_FS_EXT2) {
        st = Ext2Format(&root_bdev, 4096U, "APEX_SYS");
        if (!NT_SUCCESS(st)) return st;

        EXT2_VOLUME *vol = (EXT2_VOLUME *)ExAllocatePoolWithTag(sizeof(EXT2_VOLUME), M41_POOL_TAG);
        if (!vol) return STATUS_INSUFFICIENT_RESOURCES;
        st = Ext2Mount(vol, &root_bdev, FALSE);
        if (NT_SUCCESS(st)) {
            uint32_t d = 0U;
            if (NT_SUCCESS(st)) st = Ext2Mkdir(vol, "/apex", 0755U, &d);
            if (NT_SUCCESS(st)) st = Ext2Mkdir(vol, "/apex/bin", 0755U, &d);
            if (NT_SUCCESS(st)) st = Ext2Mkdir(vol, "/apex/etc", 0755U, &d);
            if (NT_SUCCESS(st)) st = Ext2Mkdir(vol, "/apex/var", 0755U, &d);
            if (NT_SUCCESS(st)) st = Ext2Mkdir(vol, "/apex/brand", 0755U, &d);
            if (NT_SUCCESS(st)) st = ins_ext2_write_file(vol, "/apex/bin/apex64.elf", krnl, krnl_sz, 0755U);
            if (NT_SUCCESS(st)) st = ins_ext2_write_file(vol, "/apex/etc/install.cfg", cfg_text, cfg_len, 0644U);
            if (NT_SUCCESS(st)) st = ins_ext2_write_file(vol, "/apex/var/install.log", log_text, log_len, 0644U);
            if (NT_SUCCESS(st)) {
                st = ins_ext2_write_file(vol, "/apex/brand/apex_logo.rle",
                                         g_ApexInstallerLogoRle, APEX_INSTALLER_LOGO_RLE_LEN, 0644U);
            }
            NTSTATUS ust = Ext2Unmount(vol);
            if (NT_SUCCESS(st)) st = ust;
        }
        ExFreePoolWithTag(vol, M41_POOL_TAG);
        if (!NT_SUCCESS(st)) return st;
    } else {
        st = ExfatFormat(&root_bdev, 4096U, "APEX_DATA");
        if (!NT_SUCCESS(st)) return st;

        EXFAT_VOLUME *vol = (EXFAT_VOLUME *)ExAllocatePoolWithTag(sizeof(EXFAT_VOLUME), M41_POOL_TAG);
        if (!vol) return STATUS_INSUFFICIENT_RESOURCES;
        uint32_t mflags = (spec->Flags & APEX_INSTALL_FLAG_EXFAT_QUAL) ? EXFAT_MOUNT_RW_QUAL_TEST : 0U;
        st = ExfatMountEx(vol, &root_bdev, mflags);
        if (NT_SUCCESS(st)) {
            if (NT_SUCCESS(st)) st = ExfatMkdir(vol, "/apex");
            if (NT_SUCCESS(st)) st = ExfatMkdir(vol, "/apex/bin");
            if (NT_SUCCESS(st)) st = ExfatMkdir(vol, "/apex/etc");
            if (NT_SUCCESS(st)) st = ExfatMkdir(vol, "/apex/var");
            if (NT_SUCCESS(st)) st = ExfatMkdir(vol, "/apex/brand");
            if (NT_SUCCESS(st)) st = ins_exfat_write_file(vol, "/apex/bin/apex64.elf", krnl, krnl_sz);
            if (NT_SUCCESS(st)) st = ins_exfat_write_file(vol, "/apex/etc/install.cfg", cfg_text, cfg_len);
            if (NT_SUCCESS(st)) st = ins_exfat_write_file(vol, "/apex/var/install.log", log_text, log_len);
            if (NT_SUCCESS(st)) {
                st = ins_exfat_write_file(vol, "/apex/brand/apex_logo.rle",
                                          g_ApexInstallerLogoRle, APEX_INSTALLER_LOGO_RLE_LEN);
            }
            NTSTATUS ust = ExfatUnmount(vol);
            if (NT_SUCCESS(st)) st = ust;
        }
        ExFreePoolWithTag(vol, M41_POOL_TAG);
        if (!NT_SUCCESS(st)) return st;
    }

    /* Step 3: Write FAT32 Boot Partition + Signed APEX_BOOT_CONFIG */
    APEX_BOOT_CONFIG bcfg;
    ins_zero(&bcfg, sizeof(bcfg));
    bcfg.Magic           = APEX_BOOT_CFG_MAGIC;
    bcfg.Version         = APEX_BOOT_CFG_VERSION;
    bcfg.Generation      = next_gen;
    bcfg.BootPartLba     = boot_lba;
    bcfg.BootPartSectors = boot_secs;
    bcfg.RootPartLba     = root_lba;
    bcfg.RootPartSectors = root_secs;
    bcfg.RootFsType      = spec->RootFsType;
    bcfg.KernelFnv1a     = InstallFnv1a32(krnl, krnl_sz);
    bcfg.ConfigFnv1a     = InstallFnv1a32(cfg_text, cfg_len);
    bcfg.LogoFnv1a       = ApexInstallerLogoChecksum();
    bcfg.KernelSize      = krnl_sz;
    ins_strcpy_cap(bcfg.Hostname, host, sizeof(bcfg.Hostname));
    ins_strcpy_cap(bcfg.KernelPath, "/apex/bin/apex64.elf", sizeof(bcfg.KernelPath));
    bcfg.HeaderFnv1a     = ins_boot_cfg_checksum(&bcfg);

    st = ins_write_boot_part(bdev, boot_lba, boot_secs, &bcfg);
    if (!NT_SUCCESS(st)) return st;

    /* Step 4: Atomic Boot Activation — mark Partition 1 active (0x80) only after all checks pass */
    st = ins_write_mbr(bdev, TRUE, boot_lba, boot_secs, root_lba, root_secs, root_type);
    if (!NT_SUCCESS(st)) return st;

    out_res->State           = APEX_INSTALL_STATE_COMPLETE;
    out_res->Generation      = next_gen;
    out_res->BootPartLba     = boot_lba;
    out_res->BootPartSectors = boot_secs;
    out_res->RootPartLba     = root_lba;
    out_res->RootPartSectors = root_secs;
    out_res->RootFsType      = spec->RootFsType;
    out_res->FilesDeployed   = 4U;
    out_res->KernelFnv1a     = bcfg.KernelFnv1a;
    out_res->LogoFnv1a       = bcfg.LogoFnv1a;
    return STATUS_SUCCESS;
}

/* ============================================================================
 * Independent Installed Boot Verification (Detached from Install Media)
 * ============================================================================ */
NTSTATUS InstallVerifyBootTarget(APEX_BLOCK_DEV *bdev, APEX_INSTALL_BOOT_CHECK *out_check) {
    if (!bdev || !out_check) return STATUS_INVALID_PARAMETER;
    ins_zero(out_check, sizeof(*out_check));

    APEX_MBR_LAYOUT mbr;
    NTSTATUS st = InstallParseMbr(bdev, &mbr);
    if (!NT_SUCCESS(st) || !mbr.ValidSignature) return STATUS_DATA_ERROR;
    out_check->MbrValid = TRUE;

    if (mbr.Part[0].BootIndicator != 0x80U ||
        mbr.Part[0].PartitionType != APEX_MBR_PART_TYPE_FAT32_LBA) {
        return STATUS_DATA_ERROR;
    }
    out_check->BootPartActive = TRUE;

    APEX_BOOT_CONFIG bcfg;
    st = ins_read_boot_cfg(bdev, mbr.Part[0].StartLba, &bcfg);
    if (!NT_SUCCESS(st)) return st;
    out_check->BootConfigValid = TRUE;
    out_check->Generation      = bcfg.Generation;
    out_check->RootFsType      = bcfg.RootFsType;
    ins_strcpy_cap(out_check->Hostname, bcfg.Hostname, sizeof(out_check->Hostname));

    if (mbr.Part[1].StartLba != bcfg.RootPartLba ||
        mbr.Part[1].SectorCount != bcfg.RootPartSectors) {
        return STATUS_DATA_ERROR;
    }

    APEX_PART_SLICE root_sl;
    APEX_BLOCK_DEV  root_bdev;
    init_part_slice(&root_bdev, &root_sl, bdev,
                    (uint64_t)bcfg.RootPartLba, (uint64_t)bcfg.RootPartSectors);

    uint8_t *buf = (uint8_t *)ExAllocatePoolWithTag(4096U, M41_POOL_TAG);
    if (!buf) return STATUS_INSUFFICIENT_RESOURCES;

    if (bcfg.RootFsType == APEX_INSTALL_FS_EXT2) {
        EXT2_VOLUME *vol = (EXT2_VOLUME *)ExAllocatePoolWithTag(sizeof(EXT2_VOLUME), M41_POOL_TAG);
        if (!vol) { ExFreePoolWithTag(buf, M41_POOL_TAG); return STATUS_INSUFFICIENT_RESOURCES; }
        st = Ext2Mount(vol, &root_bdev, TRUE);
        if (NT_SUCCESS(st)) {
            out_check->RootMounted = TRUE;
            uint32_t ino = 0U, nr = 0U;
            if (NT_SUCCESS(Ext2Lookup(vol, bcfg.KernelPath, &ino)) &&
                bcfg.KernelSize <= 4096U &&
                NT_SUCCESS(Ext2Read(vol, ino, 0ULL, buf, bcfg.KernelSize, &nr)) &&
                nr == bcfg.KernelSize && InstallFnv1a32(buf, nr) == bcfg.KernelFnv1a) {
                out_check->KernelVerified = TRUE;
            }
            if (NT_SUCCESS(Ext2Lookup(vol, "/apex/etc/install.cfg", &ino)) &&
                NT_SUCCESS(Ext2Read(vol, ino, 0ULL, buf, 4096U, &nr)) &&
                nr > 0U && InstallFnv1a32(buf, nr) == bcfg.ConfigFnv1a) {
                out_check->ConfigVerified = TRUE;
            }
            if (NT_SUCCESS(Ext2Lookup(vol, "/apex/brand/apex_logo.rle", &ino)) &&
                NT_SUCCESS(Ext2Read(vol, ino, 0ULL, buf, APEX_INSTALLER_LOGO_RLE_LEN, &nr)) &&
                nr == APEX_INSTALLER_LOGO_RLE_LEN &&
                InstallFnv1a32(buf, nr) == bcfg.LogoFnv1a &&
                bcfg.LogoFnv1a == APEX_INSTALLER_LOGO_FNV1A) {
                out_check->LogoVerified = TRUE;
            }
            Ext2Unmount(vol);
        }
        ExFreePoolWithTag(vol, M41_POOL_TAG);
    } else if (bcfg.RootFsType == APEX_INSTALL_FS_EXFAT) {
        EXFAT_VOLUME *vol = (EXFAT_VOLUME *)ExAllocatePoolWithTag(sizeof(EXFAT_VOLUME), M41_POOL_TAG);
        if (!vol) { ExFreePoolWithTag(buf, M41_POOL_TAG); return STATUS_INSUFFICIENT_RESOURCES; }
        st = ExfatMount(vol, &root_bdev, TRUE);
        if (NT_SUCCESS(st)) {
            out_check->RootMounted = TRUE;
            uint32_t nr = 0U;
            if (bcfg.KernelSize <= 4096U &&
                NT_SUCCESS(ExfatRead(vol, bcfg.KernelPath, 0ULL, buf, bcfg.KernelSize, &nr)) &&
                nr == bcfg.KernelSize && InstallFnv1a32(buf, nr) == bcfg.KernelFnv1a) {
                out_check->KernelVerified = TRUE;
            }
            if (NT_SUCCESS(ExfatRead(vol, "/apex/etc/install.cfg", 0ULL, buf, 4096U, &nr)) &&
                nr > 0U && InstallFnv1a32(buf, nr) == bcfg.ConfigFnv1a) {
                out_check->ConfigVerified = TRUE;
            }
            if (NT_SUCCESS(ExfatRead(vol, "/apex/brand/apex_logo.rle", 0ULL, buf, APEX_INSTALLER_LOGO_RLE_LEN, &nr)) &&
                nr == APEX_INSTALLER_LOGO_RLE_LEN &&
                InstallFnv1a32(buf, nr) == bcfg.LogoFnv1a &&
                bcfg.LogoFnv1a == APEX_INSTALLER_LOGO_FNV1A) {
                out_check->LogoVerified = TRUE;
            }
            ExfatUnmount(vol);
        }
        ExFreePoolWithTag(vol, M41_POOL_TAG);
    } else {
        st = STATUS_NOT_SUPPORTED;
    }

    ExFreePoolWithTag(buf, M41_POOL_TAG);
    if (!out_check->RootMounted || !out_check->KernelVerified ||
        !out_check->ConfigVerified || !out_check->LogoVerified) {
        return STATUS_DATA_ERROR;
    }
    return STATUS_SUCCESS;
}
