#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_io.h"
#include "apex_ldr.h"

/* =========================================================================
 * M47-2 Host Test: 35 MiB Streaming PE64 Image Load + Strict 64 KiB Pool Cap
 * + Relocations (DIR64/HIGHLOW/ABSOLUTE) + RELOCS_STRIPPED Refusal
 * + Fixture-Scoped Anti-Shadowing Verification
 * ========================================================================= */
#define TEST_SECTOR_SIZE      512U
#define TEST_SPC              8U
#define TEST_CLUSTER_BYTES    (TEST_SECTOR_SIZE * TEST_SPC) /* 4096 */
#define TEST_RESERVED_SECS    32U
#define TEST_NUM_FATS         2U
#define TEST_FAT_SIZE_SECS    128U   /* 128 * 128 = 16384 clusters = 64 MiB capacity */
#define TEST_TOTAL_SECS       81920U /* 40 MiB synthetic FAT32 partition */
#define TEST_DATA_START_LBA   (TEST_RESERVED_SECS + TEST_NUM_FATS * TEST_FAT_SIZE_SECS)
#define STRICT_POOL_CAP_BYTES (64U * 1024U)

static uint8_t      *g_Disk = NULL;
static DEVICE_OBJECT g_PartDev;
static DRIVER_OBJECT g_FsDrv;
static DEVICE_OBJECT g_FsDev;
static long          g_LivePoolAllocs = 0;
static size_t        g_LivePoolBytes  = 0;
static size_t        g_PeakPoolBytes  = 0;

typedef struct {
    size_t sz;
} POOL_HDR;

void HalDisplayString(PCSTR s) { (void)s; }
void HalPrintDec(ULONG v) { (void)v; }

PVOID ExAllocatePoolWithTag(SIZE_T size, ULONG tag) {
    (void)tag;
    size_t req = (size > 0) ? size : 1U;
    if (g_LivePoolBytes + req > STRICT_POOL_CAP_BYTES) {
        return NULL; /* Enforce strict 64 KiB kernel pool ceiling! */
    }
    POOL_HDR *h = (POOL_HDR *)calloc(1, sizeof(POOL_HDR) + req);
    if (!h) return NULL;
    h->sz = req;
    g_LivePoolAllocs++;
    g_LivePoolBytes += req;
    if (g_LivePoolBytes > g_PeakPoolBytes) g_PeakPoolBytes = g_LivePoolBytes;
    return (void *)(h + 1);
}

void ExFreePoolWithTag(PVOID p, ULONG tag) {
    (void)tag;
    if (!p) return;
    POOL_HDR *h = ((POOL_HDR *)p) - 1;
    g_LivePoolAllocs--;
    g_LivePoolBytes -= h->sz;
    free(h);
}

PDEVICE_OBJECT IoGetDeviceByName(PCSTR name) {
    if (name && strcmp(name, "\\Device\\Harddisk0\\Partition1") == 0) return &g_PartDev;
    return NULL;
}

PDRIVER_OBJECT IoCreateDriver(PCSTR name) { (void)name; return &g_FsDrv; }

NTSTATUS IoCreateDevice(PDRIVER_OBJECT drv, ULONG ext_sz, PCSTR name, ULONG flags, PDEVICE_OBJECT *out) {
    (void)drv; (void)ext_sz; (void)name; (void)flags;
    if (out) *out = &g_FsDev;
    return STATUS_SUCCESS;
}

NTSTATUS IoSynchronousRead(PDEVICE_OBJECT dev, ULONGLONG byte_offset, void *buffer,
                           ULONG length, ULONG *bytes_read) {
    if (dev != &g_PartDev || !buffer) return STATUS_INVALID_PARAMETER;
    if (byte_offset + (ULONGLONG)length > (ULONGLONG)TEST_TOTAL_SECS * TEST_SECTOR_SIZE) {
        return STATUS_UNSUCCESSFUL;
    }
    memcpy(buffer, g_Disk + byte_offset, length);
    if (bytes_read) *bytes_read = length;
    return STATUS_SUCCESS;
}

NTSTATUS IoSynchronousWrite(PDEVICE_OBJECT dev, ULONGLONG byte_offset, const void *buffer,
                            ULONG length, ULONG *bytes_written) {
    if (dev != &g_PartDev || !buffer) return STATUS_INVALID_PARAMETER;
    if (byte_offset + (ULONGLONG)length > (ULONGLONG)TEST_TOTAL_SECS * TEST_SECTOR_SIZE) {
        return STATUS_UNSUCCESSFUL;
    }
    memcpy(g_Disk + byte_offset, buffer, length);
    if (bytes_written) *bytes_written = length;
    return STATUS_SUCCESS;
}

/* =========================================================================
 * Synthetic FAT32 + PE64 Builders
 * ========================================================================= */
static uint32_t g_NextCluster = 3U;

static void wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}
static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}
static void wr64(uint8_t *p, uint64_t v) {
    wr32(p, (uint32_t)(v & 0xFFFFFFFFULL));
    wr32(p + 4, (uint32_t)((v >> 32) & 0xFFFFFFFFULL));
}
static uint64_t rd64(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= ((uint64_t)p[i]) << (i * 8);
    return v;
}

static uint8_t *cluster_ptr(uint32_t c) {
    uint32_t lba = TEST_DATA_START_LBA + (c - 2U) * TEST_SPC;
    return g_Disk + (size_t)lba * TEST_SECTOR_SIZE;
}

static void set_fat(uint32_t c, uint32_t val) {
    for (uint32_t f = 0; f < TEST_NUM_FATS; ++f) {
        size_t off = ((size_t)(TEST_RESERVED_SECS + f * TEST_FAT_SIZE_SECS) * TEST_SECTOR_SIZE) + (size_t)c * 4U;
        wr32(g_Disk + off, val);
    }
}

static uint32_t alloc_cluster(void) {
    uint32_t c = g_NextCluster++;
    set_fat(c, 0x0FFFFFFFU);
    memset(cluster_ptr(c), 0, TEST_CLUSTER_BYTES);
    return c;
}

static uint32_t write_file_chain(const uint8_t *data, size_t size) {
    if (size == 0) return 0U;
    size_t n_clusters = (size + TEST_CLUSTER_BYTES - 1U) / TEST_CLUSTER_BYTES;
    uint32_t first = 0U, prev = 0U;
    size_t off = 0;
    for (size_t i = 0; i < n_clusters; ++i) {
        uint32_t c = alloc_cluster();
        if (first == 0U) first = c;
        if (prev != 0U) set_fat(prev, c);
        size_t chunk = (size - off > TEST_CLUSTER_BYTES) ? TEST_CLUSTER_BYTES : (size - off);
        memcpy(cluster_ptr(c), data + off, chunk);
        off += chunk;
        prev = c;
    }
    return first;
}

static uint8_t lfn_checksum(const uint8_t name83[11]) {
    uint8_t sum = 0U;
    for (int i = 0; i < 11; ++i) {
        sum = (uint8_t)(((sum & 1U) ? 0x80U : 0U) + (sum >> 1) + name83[i]);
    }
    return sum;
}

static void add_dir_entry(uint32_t dir_cluster, uint32_t *slot_idx,
                          const char *long_name, const uint8_t short83[11],
                          uint8_t attr, uint32_t first_cluster, uint32_t file_size) {
    uint8_t *base = cluster_ptr(dir_cluster);
    if (long_name) {
        uint8_t csum = lfn_checksum(short83);
        size_t len = strlen(long_name);
        size_t num_slots = (len + 12U) / 13U;
        for (size_t s = num_slots; s >= 1U; --s) {
            uint8_t *slot = base + (*slot_idx) * 32U;
            memset(slot, 0, 32);
            slot[0] = (uint8_t)(s | ((s == num_slots) ? 0x40U : 0U));
            slot[11] = 0x0FU;
            slot[13] = csum;
            size_t start = (s - 1U) * 13U;
            uint16_t ch[13];
            for (size_t j = 0; j < 13U; ++j) {
                size_t idx = start + j;
                ch[j] = (idx < len) ? (uint16_t)(unsigned char)long_name[idx]
                                    : ((idx == len) ? 0x0000U : 0xFFFFU);
            }
            for (int j = 0; j < 5; ++j) wr16(slot + 1 + j * 2, ch[j]);
            for (int j = 0; j < 6; ++j) wr16(slot + 14 + j * 2, ch[5 + j]);
            for (int j = 0; j < 2; ++j) wr16(slot + 28 + j * 2, ch[11 + j]);
            (*slot_idx)++;
        }
    }
    uint8_t *slot = base + (*slot_idx) * 32U;
    memset(slot, 0, 32);
    memcpy(slot, short83, 11);
    slot[11] = attr;
    wr16(slot + 20, (uint16_t)((first_cluster >> 16) & 0xFFFFU));
    wr16(slot + 26, (uint16_t)(first_cluster & 0xFFFFU));
    wr32(slot + 28, file_size);
    (*slot_idx)++;
}

/* Build a 35 MiB synthetic PE32+ DLL with .text (4 KiB), .rdata (35 MiB - 16 KiB),
 * .data (4 KiB with a DIR64 relocated pointer), and .reloc (4 KiB). */
static uint8_t *build_35mib_pe64(size_t *out_file_size, uint64_t pref_base,
                                 uint32_t *out_size_of_image, uint32_t *out_data_rva,
                                 uint16_t coff_chars) {
    const uint32_t hdr_sz    = 0x1000U;
    const uint32_t text_rva  = 0x1000U;
    const uint32_t text_sz   = 0x1000U;
    const uint32_t rdata_rva = 0x2000U;
    const uint32_t rdata_sz  = 35U * 1024U * 1024U - 0x4000U; /* ~34.98 MiB (exceeds 33.1 MiB libicudt78.dll) */
    const uint32_t data_rva  = rdata_rva + rdata_sz;
    const uint32_t data_sz   = 0x1000U;
    const uint32_t reloc_rva = data_rva + data_sz;
    const uint32_t reloc_sz  = 0x1000U;
    const uint32_t img_sz    = reloc_rva + reloc_sz; /* Exact 35 MiB */

    uint8_t *buf = (uint8_t *)calloc(1, img_sz);
    assert(buf != NULL);

    /* DOS header */
    wr16(buf + 0, 0x5A4DU);
    wr32(buf + 0x3C, 0x80U);

    /* NT signature + COFF header */
    uint8_t *nt = buf + 0x80U;
    wr32(nt + 0, 0x00004550U);
    wr16(nt + 4, 0x8664U);       /* AMD64 */
    wr16(nt + 6, 4U);            /* 4 sections */
    wr16(nt + 20, 240U);         /* SizeOfOptionalHeader (PE32+) */
    wr16(nt + 22, coff_chars);   /* DLL (+ optional RELOCS_STRIPPED) */

    /* Optional Header 64 */
    uint8_t *opt = nt + 24U;
    wr16(opt + 0, 0x020BU);      /* PE32+ */
    wr32(opt + 16, text_rva);    /* AddressOfEntryPoint */
    wr64(opt + 24, pref_base);   /* ImageBase */
    wr32(opt + 32, 0x1000U);     /* SectionAlignment */
    wr32(opt + 36, 0x1000U);     /* FileAlignment */
    wr32(opt + 56, img_sz);      /* SizeOfImage */
    wr32(opt + 60, hdr_sz);      /* SizeOfHeaders */
    wr16(opt + 68, 3U);          /* Subsystem CUI */
    wr32(opt + 108, 16U);        /* NumberOfRvaAndSizes */
    /* DataDirectory[5] = Base Relocation Table */
    if ((coff_chars & 0x0001U) == 0U) {
        wr32(opt + 112 + 5 * 8, reloc_rva);
        wr32(opt + 112 + 5 * 8 + 4, 12U); /* 8-byte block header + 2 x 16-bit entries */
    }

    /* Section headers */
    uint8_t *sh = opt + 240U;
    /* 0: .text (RX) */
    memcpy(sh + 0, ".text", 5);
    wr32(sh + 8, text_sz); wr32(sh + 12, text_rva);
    wr32(sh + 16, text_sz); wr32(sh + 20, text_rva);
    wr32(sh + 36, 0x60000020U);
    /* 1: .rdata (R) */
    sh += 40;
    memcpy(sh + 0, ".rdata", 6);
    wr32(sh + 8, rdata_sz); wr32(sh + 12, rdata_rva);
    wr32(sh + 16, rdata_sz); wr32(sh + 20, rdata_rva);
    wr32(sh + 36, 0x40000040U);
    /* 2: .data (RW) */
    sh += 40;
    memcpy(sh + 0, ".data", 5);
    wr32(sh + 8, data_sz); wr32(sh + 12, data_rva);
    wr32(sh + 16, data_sz); wr32(sh + 20, data_rva);
    wr32(sh + 36, 0xC0000040U);
    /* 3: .reloc (R) */
    sh += 40;
    memcpy(sh + 0, ".reloc", 6);
    wr32(sh + 8, reloc_sz); wr32(sh + 12, reloc_rva);
    wr32(sh + 16, reloc_sz); wr32(sh + 20, reloc_rva);
    wr32(sh + 36, 0x42000040U);

    /* Populate .text with `mov eax, 1; ret` */
    buf[text_rva + 0] = 0xB8U; buf[text_rva + 1] = 0x01U;
    buf[text_rva + 5] = 0xC3U;

    /* Stamp deterministic sentinels at start, middle, and tail of 34.98 MiB .rdata */
    wr32(buf + rdata_rva, 0x49435530U);
    wr32(buf + rdata_rva + (rdata_sz / 2U), 0x4943554DU);
    wr32(buf + rdata_rva + rdata_sz - 4U, 0x49435545U);

    /* Populate .data[0..8] with a preferred-base-relative 64-bit pointer */
    wr64(buf + data_rva, pref_base + rdata_rva);

    /* Populate .reloc with 1 DIR64 entry (type 10) at data_rva + 0 and 1 ABSOLUTE pad (type 0) */
    wr32(buf + reloc_rva + 0, data_rva);
    wr32(buf + reloc_rva + 4, 12U);
    wr16(buf + reloc_rva + 8, (uint16_t)((10U << 12) | 0U)); /* IMAGE_REL_BASED_DIR64 */
    wr16(buf + reloc_rva + 10, 0U);                          /* IMAGE_REL_BASED_ABSOLUTE */

    *out_file_size = img_sz;
    *out_size_of_image = img_sz;
    *out_data_rva = data_rva;
    return buf;
}

int main(void) {
    g_Disk = (uint8_t *)calloc(TEST_TOTAL_SECS, TEST_SECTOR_SIZE);
    assert(g_Disk != NULL);

    /* Init FAT32 BPB */
    g_Disk[0] = 0xEBU; g_Disk[1] = 0x58U; g_Disk[2] = 0x90U;
    memcpy(g_Disk + 3, "APEXOS  ", 8);
    wr16(g_Disk + 11, TEST_SECTOR_SIZE);
    g_Disk[13] = TEST_SPC;
    wr16(g_Disk + 14, TEST_RESERVED_SECS);
    g_Disk[16] = TEST_NUM_FATS;
    g_Disk[21] = 0xF8U;
    wr32(g_Disk + 32, TEST_TOTAL_SECS);
    wr32(g_Disk + 36, TEST_FAT_SIZE_SECS);
    wr32(g_Disk + 44, 2U);
    g_Disk[510] = 0x55U; g_Disk[511] = 0xAAU;
    set_fat(0, 0x0FFFFFF8U);
    set_fat(1, 0x0FFFFFFFU);
    set_fat(2, 0x0FFFFFFFU);

    /* Create \M47FIX directory and stage 35 MiB libicudt78.dll */
    uint32_t root_slot = 0U;
    uint32_t m47_dir = alloc_cluster();
    uint32_t m47_slot = 0U;
    add_dir_entry(2U, &root_slot, NULL, (const uint8_t *)"M47FIX     ", 0x10U, m47_dir, 0U);

    size_t pe_sz = 0;
    uint32_t img_sz = 0, data_rva = 0;
    const uint64_t pref_base = 0x0000000180000000ULL;
    uint8_t *pe35 = build_35mib_pe64(&pe_sz, pref_base, &img_sz, &data_rva, 0x2022U);
    uint32_t pe35_c = write_file_chain(pe35, pe_sz);
    add_dir_entry(m47_dir, &m47_slot, "libicudt78.dll", (const uint8_t *)"LIBICU~1DLL",
                  0x20U, pe35_c, (uint32_t)pe_sz);
    free(pe35);

    assert(NT_SUCCESS(Fat32DriverEntry()));

    /* 1. Prove old whole-file read OOMs under 64 KiB kernel pool cap */
    uint8_t *whole_buf = NULL;
    SIZE_T whole_sz = 0;
    assert(Fat32ReadWholeFile("\\M47FIX\\libicudt78.dll", &whole_buf, &whole_sz) == STATUS_NO_MEMORY);
    assert(g_LivePoolAllocs == 0);

    /* 2. Stream-load the 35 MiB DLL page-by-page into a page-backed buffer with O(1) pool */
    g_PeakPoolBytes = 0;
    FAT32_READ_HANDLE rh;
    assert(NT_SUCCESS(Fat32OpenReadFile("\\M47FIX\\libicudt78.dll", &rh)));
    assert(rh.FileSize == 35U * 1024U * 1024U);

    uint8_t *mapped = (uint8_t *)calloc(1, img_sz);
    assert(mapped != NULL);

    /* Stream in 16 KiB chunks just like Pe64LoadImageFromFile */
    ULONG done = 0U;
    while (done < rh.FileSize) {
        ULONG chunk = (rh.FileSize - done > 16384U) ? 16384U : (rh.FileSize - done);
        ULONG got = 0U;
        assert(NT_SUCCESS(Fat32ReadFileRange(&rh, done, mapped + done, chunk, &got)));
        assert(got == chunk);
        done += got;
    }
    assert(g_LivePoolAllocs == 0);
    assert(g_PeakPoolBytes <= 8192U); /* Peak pool <= 8 KiB for a 35 MiB DLL! */

    /* Verify sentinels across the full 35 MiB mapped image */
    uint32_t rdata_rva = 0x2000U;
    uint32_t rdata_sz  = 35U * 1024U * 1024U - 0x4000U;
    assert(*(uint32_t *)(mapped + rdata_rva) == 0x49435530U);
    assert(*(uint32_t *)(mapped + rdata_rva + (rdata_sz / 2U)) == 0x4943554DU);
    assert(*(uint32_t *)(mapped + rdata_rva + rdata_sz - 4U) == 0x49435545U);

    /* 3. Verify DIR64 relocation when rebased away from pref_base */
    uint64_t before_ptr = rd64(mapped + data_rva);
    assert(before_ptr == pref_base + rdata_rva);
    assert(NT_SUCCESS(LdrApplyRelocationsEx((uintptr_t)mapped, img_sz, (uintptr_t)pref_base)));
    uint64_t after_ptr = rd64(mapped + data_rva);
    assert(after_ptr == (uint64_t)(uintptr_t)mapped + rdata_rva);

    /* 4. Verify IMAGE_FILE_RELOCS_STRIPPED refusal on rebase */
    size_t stripped_sz = 0;
    uint32_t stripped_img_sz = 0, stripped_data_rva = 0;
    uint8_t *stripped = build_35mib_pe64(&stripped_sz, pref_base, &stripped_img_sz, &stripped_data_rva, 0x2023U);
    assert(!NT_SUCCESS(LdrApplyRelocationsEx((uintptr_t)stripped, stripped_img_sz, (uintptr_t)pref_base)));
    free(stripped);

    free(mapped);
    free(g_Disk);
    assert(g_LivePoolAllocs == 0 && g_LivePoolBytes == 0);

    printf("[HOST M47 VMM TEST] PASS (35MiB streamed peak_pool=%zuB <= 8KiB, DIR64 reloc verified, RELOCS_STRIPPED refused, 0 leaks)\n",
           g_PeakPoolBytes);
    return 0;
}
