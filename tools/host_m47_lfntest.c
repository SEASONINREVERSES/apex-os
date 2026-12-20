#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_io.h"

/* =========================================================================
 * Host Stubs for drivers/fs/fat32.c (In-Memory FAT32 Partition + Leak Audit)
 * ========================================================================= */
#define TEST_SECTOR_SIZE      512U
#define TEST_SPC              8U
#define TEST_CLUSTER_BYTES    (TEST_SECTOR_SIZE * TEST_SPC) /* 4096 */
#define TEST_RESERVED_SECS    32U
#define TEST_NUM_FATS         2U
#define TEST_FAT_SIZE_SECS    32U
#define TEST_TOTAL_SECS       4096U /* 2 MiB in-memory FAT32 partition */
#define TEST_DATA_START_LBA   (TEST_RESERVED_SECS + TEST_NUM_FATS * TEST_FAT_SIZE_SECS)

static uint8_t  g_Disk[TEST_TOTAL_SECS * TEST_SECTOR_SIZE];
static DEVICE_OBJECT g_PartDev;
static DRIVER_OBJECT g_FsDrv;
static DEVICE_OBJECT g_FsDev;
static long     g_LivePoolAllocs = 0;

void HalDisplayString(PCSTR s) { (void)s; }
void HalPrintDec(ULONG v) { (void)v; }

PVOID ExAllocatePoolWithTag(SIZE_T size, ULONG tag) {
    (void)tag;
    void *p = calloc(1, size > 0 ? size : 1);
    if (p) g_LivePoolAllocs++;
    return p;
}

void ExFreePoolWithTag(PVOID p, ULONG tag) {
    (void)tag;
    if (p) {
        g_LivePoolAllocs--;
        free(p);
    }
}

PDEVICE_OBJECT IoGetDeviceByName(PCSTR name) {
    if (name && strcmp(name, "\\Device\\Harddisk0\\Partition1") == 0) {
        return &g_PartDev;
    }
    return NULL;
}

PDRIVER_OBJECT IoCreateDriver(PCSTR name) {
    (void)name;
    return &g_FsDrv;
}

NTSTATUS IoCreateDevice(PDRIVER_OBJECT drv, ULONG ext_sz, PCSTR name, ULONG flags, PDEVICE_OBJECT *out) {
    (void)drv; (void)ext_sz; (void)name; (void)flags;
    if (out) *out = &g_FsDev;
    return STATUS_SUCCESS;
}

NTSTATUS IoSynchronousRead(PDEVICE_OBJECT dev, ULONGLONG byte_offset, void *buffer,
                           ULONG length, ULONG *bytes_read) {
    if (dev != &g_PartDev || !buffer) return STATUS_INVALID_PARAMETER;
    if (byte_offset + (ULONGLONG)length > sizeof(g_Disk)) return STATUS_UNSUCCESSFUL;
    memcpy(buffer, g_Disk + byte_offset, length);
    if (bytes_read) *bytes_read = length;
    return STATUS_SUCCESS;
}

NTSTATUS IoSynchronousWrite(PDEVICE_OBJECT dev, ULONGLONG byte_offset, const void *buffer,
                            ULONG length, ULONG *bytes_written) {
    if (dev != &g_PartDev || !buffer) return STATUS_INVALID_PARAMETER;
    if (byte_offset + (ULONGLONG)length > sizeof(g_Disk)) return STATUS_UNSUCCESSFUL;
    memcpy(g_Disk + byte_offset, buffer, length);
    if (bytes_written) *bytes_written = length;
    return STATUS_SUCCESS;
}

/* =========================================================================
 * Synthetic FAT32 + VFAT LFN Image Builder Helpers
 * ========================================================================= */
static uint32_t g_NextCluster = 3U; /* 2 = root */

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

static uint8_t compute_lfn_checksum(const uint8_t name83[11]) {
    uint8_t sum = 0U;
    for (int i = 0; i < 11; ++i) {
        sum = (uint8_t)(((sum & 1U) ? 0x80U : 0U) + (sum >> 1) + name83[i]);
    }
    return sum;
}

static void emit_83_slot(uint8_t *slot, const uint8_t name83[11], uint8_t attr,
                         uint32_t first_cluster, uint32_t file_size) {
    memset(slot, 0, 32);
    memcpy(slot, name83, 11);
    slot[11] = attr;
    wr16(slot + 20, (uint16_t)((first_cluster >> 16) & 0xFFFFU));
    wr16(slot + 26, (uint16_t)(first_cluster & 0xFFFFU));
    wr32(slot + 28, file_size);
}

static void emit_lfn_entry_utf16(uint8_t *slot, uint8_t ord_byte, uint8_t checksum,
                                 const uint16_t chars[13]) {
    memset(slot, 0, 32);
    slot[0]  = ord_byte;
    slot[11] = 0x0FU; /* FAT_ATTR_LFN */
    slot[12] = 0x00U;
    slot[13] = checksum;
    wr16(slot + 26, 0x0000U);
    for (int i = 0; i < 5; ++i) wr16(slot + 1 + i * 2, chars[i]);
    for (int i = 0; i < 6; ++i) wr16(slot + 14 + i * 2, chars[5 + i]);
    for (int i = 0; i < 2; ++i) wr16(slot + 28 + i * 2, chars[11 + i]);
}

/* Appends LFN slots + 8.3 entry into a directory cluster at *slot_idx */
static void add_lfn_dir_entry(uint32_t dir_cluster, uint32_t *slot_idx,
                              const char *long_name, const uint8_t short83[11],
                              uint8_t attr, uint32_t first_cluster, uint32_t file_size,
                              uint8_t checksum_xor, int insert_e5_gap, uint16_t force_non_ascii_at) {
    uint8_t *base = cluster_ptr(dir_cluster);
    uint8_t csum = (uint8_t)(compute_lfn_checksum(short83) ^ checksum_xor);

    if (long_name) {
        size_t len = strlen(long_name);
        size_t num_slots = (len + 12U) / 13U;
        for (size_t s = num_slots; s >= 1U; --s) {
            uint16_t chars[13];
            size_t start = (s - 1U) * 13U;
            for (size_t j = 0; j < 13U; ++j) {
                size_t idx = start + j;
                if (idx < len) {
                    chars[j] = (force_non_ascii_at != 0 && idx == (size_t)(force_non_ascii_at - 1U))
                               ? 0x00E9U /* U+00E9 'é' */
                               : (uint16_t)(unsigned char)long_name[idx];
                } else if (idx == len) {
                    chars[j] = 0x0000U;
                } else {
                    chars[j] = 0xFFFFU;
                }
            }
            uint8_t ord = (uint8_t)s;
            if (s == num_slots) ord |= 0x40U;
            emit_lfn_entry_utf16(base + (*slot_idx) * 32U, ord, csum, chars);
            (*slot_idx)++;
        }
        if (insert_e5_gap) {
            memset(base + (*slot_idx) * 32U, 0, 32);
            base[(*slot_idx) * 32U] = 0xE5U;
            (*slot_idx)++;
        }
    }
    emit_83_slot(base + (*slot_idx) * 32U, short83, attr, first_cluster, file_size);
    (*slot_idx)++;
}

static void init_synthetic_fat32(void) {
    memset(g_Disk, 0, sizeof(g_Disk));
    g_NextCluster = 3U;

    /* BPB */
    g_Disk[0] = 0xEBU; g_Disk[1] = 0x58U; g_Disk[2] = 0x90U;
    memcpy(g_Disk + 3, "APEXOS  ", 8);
    wr16(g_Disk + 11, TEST_SECTOR_SIZE);
    g_Disk[13] = TEST_SPC;
    wr16(g_Disk + 14, TEST_RESERVED_SECS);
    g_Disk[16] = TEST_NUM_FATS;
    g_Disk[21] = 0xF8U;
    wr32(g_Disk + 32, TEST_TOTAL_SECS);
    wr32(g_Disk + 36, TEST_FAT_SIZE_SECS);
    wr32(g_Disk + 44, 2U); /* RootCluster */
    wr16(g_Disk + 48, 1U); /* FSInfo */
    wr16(g_Disk + 50, 6U); /* BackupBoot */
    g_Disk[510] = 0x55U; g_Disk[511] = 0xAAU;
    memcpy(g_Disk + 6U * TEST_SECTOR_SIZE, g_Disk, 512U);

    set_fat(0, 0x0FFFFFF8U);
    set_fat(1, 0x0FFFFFFFU);
    set_fat(2, 0x0FFFFFFFU); /* root */
}

int main(void) {
    init_synthetic_fat32();

    uint32_t root_slot = 0U;

    /* 1. \APEX directory with 8.3 NATIVE.EXE */
    uint32_t apex_dir = alloc_cluster();
    uint32_t apex_slot = 0U;
    const uint8_t native_data[] = "MZ_NATIVE_83";
    uint32_t native_c = write_file_chain(native_data, sizeof(native_data) - 1U);
    add_lfn_dir_entry(apex_dir, &apex_slot, NULL, (const uint8_t *)"NATIVE  EXE", 0x20U,
                      native_c, (uint32_t)(sizeof(native_data) - 1U), 0U, 0, 0U);
    add_lfn_dir_entry(2U, &root_slot, NULL, (const uint8_t *)"APEX       ", 0x10U,
                      apex_dir, 0U, 0U, 0, 0U);

    /* 2. \M47FIX directory with multi-slot LFN DLLs, nested LFN subdir, and corruption cases */
    uint32_t m47_dir = alloc_cluster();
    uint32_t m47_slot = 0U;
    add_lfn_dir_entry(2U, &root_slot, NULL, (const uint8_t *)"M47FIX     ", 0x10U,
                      m47_dir, 0U, 0U, 0, 0U);

    const uint8_t libstd_data[] = "PE64_LIBSTDCXX_PAYLOAD";
    uint32_t libstd_c = write_file_chain(libstd_data, sizeof(libstd_data) - 1U);
    add_lfn_dir_entry(m47_dir, &m47_slot, "libstdc++-6.dll", (const uint8_t *)"LIBSTD~1DLL", 0x20U,
                      libstd_c, (uint32_t)(sizeof(libstd_data) - 1U), 0U, 0, 0U);

    const uint8_t qt5w_data[] = "PE64_QT5WIDGETS_PAYLOAD";
    uint32_t qt5w_c = write_file_chain(qt5w_data, sizeof(qt5w_data) - 1U);
    add_lfn_dir_entry(m47_dir, &m47_slot, "Qt5Widgets.dll", (const uint8_t *)"QT5WID~1DLL", 0x20U,
                      qt5w_c, (uint32_t)(sizeof(qt5w_data) - 1U), 0U, 0, 0U);

    /* 57-char (5 LFN slots) long filename */
    const char *long57 = "a_very_long_filename_spanning_three_lfn_slots_test_01.dll";
    const uint8_t long57_data[] = "LONG57_OK";
    uint32_t long57_c = write_file_chain(long57_data, sizeof(long57_data) - 1U);
    add_lfn_dir_entry(m47_dir, &m47_slot, long57, (const uint8_t *)"A_VERY~1DLL", 0x20U,
                      long57_c, (uint32_t)(sizeof(long57_data) - 1U), 0U, 0, 0U);

    /* Nested LFN subdirectory: \M47FIX\SubDir.LongName\Nested_Module-1.2.3.dll */
    uint32_t sub_dir = alloc_cluster();
    uint32_t sub_slot = 0U;
    const uint8_t nested_data[] = "NESTED_LFN_DLL_OK";
    uint32_t nested_c = write_file_chain(nested_data, sizeof(nested_data) - 1U);
    add_lfn_dir_entry(sub_dir, &sub_slot, "Nested_Module-1.2.3.dll", (const uint8_t *)"NESTED~1DLL", 0x20U,
                      nested_c, (uint32_t)(sizeof(nested_data) - 1U), 0U, 0, 0U);
    add_lfn_dir_entry(m47_dir, &m47_slot, "SubDir.LongName", (const uint8_t *)"SUBDIR~1LON", 0x10U,
                      sub_dir, 0U, 0U, 0, 0U);

    /* Bad checksum LFN entry -> LFN must be rejected, 8.3 still resolvable */
    const uint8_t badcs_data[] = "BADCS_83_ONLY";
    uint32_t badcs_c = write_file_chain(badcs_data, sizeof(badcs_data) - 1U);
    add_lfn_dir_entry(m47_dir, &m47_slot, "bad_checksum_file.dll", (const uint8_t *)"BADCS_~1DLL", 0x20U,
                      badcs_c, (uint32_t)(sizeof(badcs_data) - 1U), 0x5AU, 0, 0U);

    /* Orphaned LFN (0xE5 deleted slot separating LFN from 8.3) -> LFN must be rejected */
    const uint8_t orph_data[] = "ORPHAN_83_ONLY";
    uint32_t orph_c = write_file_chain(orph_data, sizeof(orph_data) - 1U);
    add_lfn_dir_entry(m47_dir, &m47_slot, "orphaned_lfn_file.dll", (const uint8_t *)"ORPHAN~1DLL", 0x20U,
                      orph_c, (uint32_t)(sizeof(orph_data) - 1U), 0U, 1, 0U);

    /* Non-ASCII UTF-16LE LFN -> must not match ASCII '?' query */
    const uint8_t nonasc_data[] = "NONASCII";
    uint32_t nonasc_c = write_file_chain(nonasc_data, sizeof(nonasc_data) - 1U);
    add_lfn_dir_entry(m47_dir, &m47_slot, "cafe_module.dll", (const uint8_t *)"CAFE_M~1DLL", 0x20U,
                      nonasc_c, (uint32_t)(sizeof(nonasc_data) - 1U), 0U, 0, 4U);

    /* Multi-cluster streaming file (20,500 bytes = 6 clusters) */
    const uint32_t stream_len = 20500U;
    uint8_t *stream_src = (uint8_t *)malloc(stream_len);
    assert(stream_src != NULL);
    for (uint32_t i = 0; i < stream_len; ++i) {
        stream_src[i] = (uint8_t)((i * 37U + (i >> 8) * 13U) & 0xFFU);
    }
    uint32_t stream_c = write_file_chain(stream_src, stream_len);
    add_lfn_dir_entry(m47_dir, &m47_slot, "libicudt78_stream_test.dll", (const uint8_t *)"LIBICU~1DLL", 0x20U,
                      stream_c, stream_len, 0U, 0, 0U);

    /* Mount FAT32 driver */
    assert(NT_SUCCESS(Fat32DriverEntry()));
    assert(Fat32IsMounted());

    /* Test 1: 8.3 existing lookup */
    uint8_t *buf = NULL;
    SIZE_T sz = 0;
    assert(NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\NATIVE.EXE", &buf, &sz)));
    assert(sz == sizeof(native_data) - 1U && memcmp(buf, native_data, sz) == 0);
    ExFreePoolWithTag(buf, 0);

    /* Test 2: LFN lookup + case-insensitivity + 8.3 short-name fallback */
    assert(NT_SUCCESS(Fat32ReadWholeFile("\\M47FIX\\libstdc++-6.dll", &buf, &sz)));
    assert(sz == sizeof(libstd_data) - 1U && memcmp(buf, libstd_data, sz) == 0);
    ExFreePoolWithTag(buf, 0);

    assert(NT_SUCCESS(Fat32ReadWholeFile("\\m47fix\\LIBSTDC++-6.DLL", &buf, &sz)));
    assert(sz == sizeof(libstd_data) - 1U && memcmp(buf, libstd_data, sz) == 0);
    ExFreePoolWithTag(buf, 0);

    assert(NT_SUCCESS(Fat32ReadWholeFile("\\M47FIX\\LIBSTD~1.DLL", &buf, &sz)));
    assert(sz == sizeof(libstd_data) - 1U && memcmp(buf, libstd_data, sz) == 0);
    ExFreePoolWithTag(buf, 0);

    /* Test 3: Qt5Widgets.dll + 57-char 5-slot LFN + nested LFN subdir */
    ULONG attr = 0, fsz = 0;
    assert(NT_SUCCESS(Fat32GetAttributes("\\M47FIX\\qt5widgets.dll", &attr, &fsz)));
    assert(fsz == sizeof(qt5w_data) - 1U);

    assert(NT_SUCCESS(Fat32ReadWholeFile("\\M47FIX\\a_very_long_filename_spanning_three_lfn_slots_test_01.dll", &buf, &sz)));
    assert(sz == sizeof(long57_data) - 1U && memcmp(buf, long57_data, sz) == 0);
    ExFreePoolWithTag(buf, 0);

    assert(NT_SUCCESS(Fat32ReadWholeFile("\\M47FIX\\SubDir.LongName\\Nested_Module-1.2.3.dll", &buf, &sz)));
    assert(sz == sizeof(nested_data) - 1U && memcmp(buf, nested_data, sz) == 0);
    ExFreePoolWithTag(buf, 0);

    /* Test 4: Negative / corruption cases */
    assert(!NT_SUCCESS(Fat32GetAttributes("\\M47FIX\\bad_checksum_file.dll", &attr, &fsz)));
    assert(NT_SUCCESS(Fat32GetAttributes("\\M47FIX\\BADCS_~1.DLL", &attr, &fsz)));
    assert(fsz == sizeof(badcs_data) - 1U);

    assert(!NT_SUCCESS(Fat32GetAttributes("\\M47FIX\\orphaned_lfn_file.dll", &attr, &fsz)));
    assert(NT_SUCCESS(Fat32GetAttributes("\\M47FIX\\ORPHAN~1.DLL", &attr, &fsz)));

    assert(!NT_SUCCESS(Fat32GetAttributes("\\M47FIX\\caf?_module.dll", &attr, &fsz)));
    assert(!NT_SUCCESS(Fat32GetAttributes("\\M47FIX\\cafe_module.dll", &attr, &fsz)));

    /* Test 5: Writable VFAT LFN (M52) succeeds; illegal LFN chars still rejected */
    const uint8_t wdata[] = "WRITE_TEST";
    assert(!NT_SUCCESS(Fat32WriteWholeFile("\\APEX\\bad:name.txt", wdata, sizeof(wdata) - 1U, 2U)));
    assert(NT_SUCCESS(Fat32WriteWholeFile("\\APEX\\libstdc++-6.dll", wdata, sizeof(wdata) - 1U, 2U)));
    assert(NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\libstdc++-6.dll", &buf, &sz)));
    assert(sz == sizeof(wdata) - 1U && memcmp(buf, wdata, sz) == 0);
    ExFreePoolWithTag(buf, 0);
    assert(NT_SUCCESS(Fat32CreateDirectory("\\M47FIX\\LongDirName")));
    assert(NT_SUCCESS(Fat32WriteWholeFile("\\APEX\\M47OK.TXT", wdata, sizeof(wdata) - 1U, 2U)));
    assert(NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\M47OK.TXT", &buf, &sz)));
    assert(sz == sizeof(wdata) - 1U && memcmp(buf, wdata, sz) == 0);
    ExFreePoolWithTag(buf, 0);

    /* Test 6: Streaming range reader (Fat32OpenReadFile + Fat32ReadFileRange) */
    FAT32_READ_HANDLE rh;
    assert(!NT_SUCCESS(Fat32OpenReadFile("\\M47FIX", &rh))); /* directory rejected */
    assert(NT_SUCCESS(Fat32OpenReadFile("\\M47FIX\\libicudt78_stream_test.dll", &rh)));
    assert(rh.FileSize == stream_len);

    uint8_t *stream_got = (uint8_t *)malloc(stream_len);
    assert(stream_got != NULL);
    /* Sequential unaligned chunks (1337 bytes each) across all 6 clusters */
    uint32_t pos = 0U;
    while (pos < stream_len) {
        ULONG got = 0U;
        assert(NT_SUCCESS(Fat32ReadFileRange(&rh, pos, stream_got + pos, 1337U, &got)));
        assert(got > 0U);
        pos += got;
    }
    assert(pos == stream_len);
    assert(memcmp(stream_got, stream_src, stream_len) == 0);

    /* Backward seek + cross-cluster slice + EOF clamp */
    uint8_t slice[5000];
    ULONG got = 0U;
    assert(NT_SUCCESS(Fat32ReadFileRange(&rh, 3000U, slice, 5000U, &got)));
    assert(got == 5000U && memcmp(slice, stream_src + 3000U, 5000U) == 0);

    assert(NT_SUCCESS(Fat32ReadFileRange(&rh, stream_len - 100U, slice, 500U, &got)));
    assert(got == 100U && memcmp(slice, stream_src + stream_len - 100U, 100U) == 0);

    assert(NT_SUCCESS(Fat32ReadFileRange(&rh, stream_len + 10U, slice, 100U, &got)));
    assert(got == 0U);

    /* Test 7: Fat32ListDirectory on LFN directory does not leak */
    assert(NT_SUCCESS(Fat32ListDirectory("\\M47FIX")));

    free(stream_got);
    free(stream_src);

    /* Verify zero kernel pool leaks */
    assert(g_LivePoolAllocs == 0);

    printf("[HOST M47 LFN TEST] PASS (LFN multi-slot, nested, checksum/orphan reject, 8.3 write invariant, streaming range read, 0 pool leaks)\n");
    return 0;
}
