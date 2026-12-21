#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "apex_iso9660.h"

#define TEST_SECTORS 32U
static uint8_t g_IsoImg[TEST_SECTORS * ISO9660_SECTOR_SIZE];

static void put_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static uint32_t add_dir_rec(uint8_t *sec, uint32_t off, uint32_t lba, uint32_t size,
                            uint8_t flags, const char *name, uint8_t raw_id_len) {
    uint8_t id_len = raw_id_len ? raw_id_len : (uint8_t)strlen(name);
    uint8_t rec_len = (uint8_t)(33U + id_len + ((id_len % 2U == 0U) ? 1U : 0U));
    memset(sec + off, 0, rec_len);
    sec[off + 0U] = rec_len;
    put_le32(sec + off + 2U, lba);
    put_le32(sec + off + 10U, size);
    sec[off + 25U] = flags;
    sec[off + 32U] = id_len;
    memcpy(sec + off + 33U, name, id_len);
    return off + rec_len;
}

static void build_test_iso(void) {
    memset(g_IsoImg, 0, sizeof(g_IsoImg));

    /* PVD at LBA 16 */
    uint8_t *pvd = g_IsoImg + 16U * ISO9660_SECTOR_SIZE;
    pvd[0] = 1U;
    memcpy(pvd + 1U, "CD001", 5U);
    pvd[6] = 1U;
    memset(pvd + 40U, ' ', 32U);
    memcpy(pvd + 40U, "APEX_M59_CD", 11U);
    put_le32(pvd + 80U, TEST_SECTORS);
    put_le16(pvd + 128U, ISO9660_SECTOR_SIZE);
    /* Root Directory Record at offset 156: LBA 18, 1 sector */
    pvd[156U] = 34U;
    put_le32(pvd + 156U + 2U, 18U);
    put_le32(pvd + 156U + 10U, ISO9660_SECTOR_SIZE);
    pvd[156U + 25U] = 0x02U;
    pvd[156U + 32U] = 1U;
    pvd[156U + 33U] = 0x00U;

    /* Terminator at LBA 17 */
    uint8_t *term = g_IsoImg + 17U * ISO9660_SECTOR_SIZE;
    term[0] = 255U;
    memcpy(term + 1U, "CD001", 5U);
    term[6] = 1U;

    /* File payloads */
    const char *readme = "Apex OS M59 ISO9660 Read-Only CD-ROM Test\n";
    memcpy(g_IsoImg + 20U * ISO9660_SECTOR_SIZE, readme, strlen(readme));

    const char *grubcfg = "menuentry \"Apex OS\" { multiboot /boot/apex_krnl64.elf }\n";
    memcpy(g_IsoImg + 21U * ISO9660_SECTOR_SIZE, grubcfg, strlen(grubcfg));

    /* Multi-sector file (2500 bytes across LBA 22..23) */
    uint8_t *big = g_IsoImg + 22U * ISO9660_SECTOR_SIZE;
    for (uint32_t i = 0; i < 2500U; ++i) big[i] = (uint8_t)((i * 37U + 11U) & 0xFFU);

    /* Root directory at LBA 18 */
    uint8_t *root = g_IsoImg + 18U * ISO9660_SECTOR_SIZE;
    uint32_t off = 0U;
    const char dot[1] = { 0x00 };
    const char dotdot[1] = { 0x01 };
    off = add_dir_rec(root, off, 18U, ISO9660_SECTOR_SIZE, 0x02U, dot, 1U);
    off = add_dir_rec(root, off, 18U, ISO9660_SECTOR_SIZE, 0x02U, dotdot, 1U);
    off = add_dir_rec(root, off, 20U, (uint32_t)strlen(readme), 0x00U, "README.TXT;1", 0U);
    off = add_dir_rec(root, off, 19U, ISO9660_SECTOR_SIZE, 0x02U, "BOOT", 0U);
    off = add_dir_rec(root, off, 22U, 2500U, 0x00U, "BIG.BIN;1", 0U);

    /* BOOT directory at LBA 19 */
    uint8_t *boot = g_IsoImg + 19U * ISO9660_SECTOR_SIZE;
    off = 0U;
    off = add_dir_rec(boot, off, 19U, ISO9660_SECTOR_SIZE, 0x02U, dot, 1U);
    off = add_dir_rec(boot, off, 18U, ISO9660_SECTOR_SIZE, 0x02U, dotdot, 1U);
    off = add_dir_rec(boot, off, 21U, (uint32_t)strlen(grubcfg), 0x00U, "GRUB.CFG;1", 0U);
}

static NTSTATUS mem_read_block(void *ctx, uint32_t lba, void *buf2048) {
    (void)ctx;
    if (lba >= TEST_SECTORS) return STATUS_INVALID_PARAMETER;
    memcpy(buf2048, g_IsoImg + (size_t)lba * ISO9660_SECTOR_SIZE, ISO9660_SECTOR_SIZE);
    return STATUS_SUCCESS;
}

static int g_Pass = 0, g_Fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { g_Pass++; } \
    else { fprintf(stderr, "[FAIL] %s\n", msg); g_Fail++; } \
} while (0)

int main(void) {
    build_test_iso();

    CHECK(NT_SUCCESS(Iso9660Mount(mem_read_block, NULL)), "mount PVD");
    CHECK(Iso9660IsMounted(), "is mounted");
    const ISO9660_VOLUME_INFO *vi = Iso9660GetVolumeInfo();
    CHECK(strcmp(vi->VolumeId, "APEX_M59_CD") == 0, "volume id");
    CHECK(vi->VolumeBlocks == TEST_SECTORS, "volume blocks");
    CHECK(vi->LogicalBlockSize == 2048U, "logical block size");

    ULONG attr = 0U, sz = 0U;
    CHECK(NT_SUCCESS(Iso9660GetAttributes("\\", &attr, NULL)) && (attr & 0x11U) == 0x11U, "root attr");
    CHECK(NT_SUCCESS(Iso9660GetAttributes("\\boot", &attr, NULL)) && (attr & 0x11U) == 0x11U, "boot dir attr CI");
    CHECK(NT_SUCCESS(Iso9660GetAttributes("\\README.TXT", &attr, &sz)) && (attr & 0x10U) == 0U && sz == 42U, "readme attr+size");
    CHECK(!NT_SUCCESS(Iso9660GetAttributes("\\MISSING.TXT", &attr, NULL)), "missing file fails");

    FAT32_ENUM_ENTRY ents[16];
    ULONG cnt = 0U;
    CHECK(NT_SUCCESS(Iso9660EnumDirectory("\\", "*", ents, 16U, &cnt)) && cnt == 3U, "root enum count");
    CHECK(NT_SUCCESS(Iso9660EnumDirectory("\\", "*.TXT", ents, 16U, &cnt)) && cnt == 1U &&
          strcmp(ents[0].LongName, "README.TXT") == 0, "wildcard *.TXT");
    CHECK(NT_SUCCESS(Iso9660EnumDirectory("\\BOOT", "*.CFG", ents, 16U, &cnt)) && cnt == 1U &&
          strcmp(ents[0].LongName, "GRUB.CFG") == 0, "subdir enum *.CFG");

    uint8_t *buf = NULL;
    SIZE_T rsz = 0U;
    CHECK(NT_SUCCESS(Iso9660ReadWholeFile("\\boot\\grub.cfg", &buf, &rsz)) &&
          rsz > 20U && strstr((char *)buf, "multiboot") != NULL, "read nested file CI");
    free(buf); buf = NULL;

    CHECK(NT_SUCCESS(Iso9660ReadWholeFile("\\BIG.BIN", &buf, &rsz)) && rsz == 2500U, "read multi-sector file");
    int match = (buf != NULL && rsz == 2500U);
    for (uint32_t i = 0; match && i < 2500U; ++i) {
        if (buf[i] != (uint8_t)((i * 37U + 11U) & 0xFFU)) match = 0;
    }
    CHECK(match, "multi-sector payload byte-exact");
    free(buf); buf = NULL;

    CHECK(!NT_SUCCESS(Iso9660ReadWholeFile("\\BOOT", &buf, &rsz)), "cannot read dir as file");

    Iso9660Unmount();
    CHECK(!Iso9660IsMounted(), "unmount clears state");

    printf("[HOST M59 ISO9660] passed=%d failed=%d\n", g_Pass, g_Fail);
    return (g_Fail == 0) ? 0 : 1;
}
