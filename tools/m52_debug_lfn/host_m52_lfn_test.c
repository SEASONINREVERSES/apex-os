/*
 * Apex OS — Milestone 52 Host Writable VFAT LFN (0x0F) Qualification Test
 *
 * Mounts a real FAT32 disk image (formatted via mkfs.fat -F 32), exercises
 * nested LFN directory creation, long-filename writes, 8.3 alias collision
 * handling (~1/~2/~3), in-place overwrites, LFN directory enumeration,
 * byte-for-byte readback, and clean deletion/rmdir (zero orphaned LFN entries
 * and zero kernel pool leaks). Run `fsck.fat -n` on the image afterward.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apex_io.h"

/* Minimal freestanding host shims for drivers/fs/fat32.c */
static FILE *g_ImgFile = NULL;
static long  g_ImgSize = 0;
static ULONGLONG g_PartOffset = 0ULL;
static DEVICE_OBJECT g_PartDev;
static DRIVER_OBJECT g_FatDrv;
static DEVICE_OBJECT g_FatDev;
static int g_PoolAllocs = 0;

void HalDisplayString(PCSTR s) { (void)s; }
void HalPrintDec(ULONG v) { (void)v; }

PVOID ExAllocatePoolWithTag(SIZE_T NumberOfBytes, ULONG Tag) {
    (void)Tag;
    g_PoolAllocs++;
    return calloc(1, NumberOfBytes ? NumberOfBytes : 1);
}

void ExFreePoolWithTag(PVOID P, ULONG Tag) {
    (void)Tag;
    if (P) {
        g_PoolAllocs--;
        free(P);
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
    memset(&g_FatDrv, 0, sizeof(g_FatDrv));
    return &g_FatDrv;
}

NTSTATUS IoCreateDevice(PDRIVER_OBJECT drv, ULONG ext, PCSTR name, ULONG flags, PDEVICE_OBJECT *out) {
    (void)drv; (void)ext; (void)name; (void)flags;
    memset(&g_FatDev, 0, sizeof(g_FatDev));
    *out = &g_FatDev;
    return STATUS_SUCCESS;
}

NTSTATUS IoSynchronousRead(PDEVICE_OBJECT dev, ULONGLONG offset, PVOID buf, ULONG len, ULONG *out_read) {
    (void)dev;
    ULONGLONG phys = g_PartOffset + offset;
    if (!g_ImgFile || phys + len > (ULONGLONG)g_ImgSize) return STATUS_INVALID_PARAMETER;
    if (fseek(g_ImgFile, (long)phys, SEEK_SET) != 0) return STATUS_UNSUCCESSFUL;
    size_t got = fread(buf, 1, len, g_ImgFile);
    if (out_read) *out_read = (ULONG)got;
    return (got == len) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

NTSTATUS IoSynchronousWrite(PDEVICE_OBJECT dev, ULONGLONG offset, const void *buf, ULONG len, ULONG *out_written) {
    (void)dev;
    ULONGLONG phys = g_PartOffset + offset;
    if (!g_ImgFile || phys + len > (ULONGLONG)g_ImgSize) return STATUS_INVALID_PARAMETER;
    if (fseek(g_ImgFile, (long)phys, SEEK_SET) != 0) return STATUS_UNSUCCESSFUL;
    size_t put = fwrite(buf, 1, len, g_ImgFile);
    if (out_written) *out_written = (ULONG)put;
    return (put == len) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

static void assert_file_content(PCSTR path, const char *expected) {
    uint8_t *buf = NULL;
    SIZE_T sz = 0;
    NTSTATUS st = Fat32ReadWholeFile(path, &buf, &sz);
    assert(NT_SUCCESS(st));
    assert(sz == strlen(expected));
    assert(memcmp(buf, expected, sz) == 0);
    ExFreePoolWithTag(buf, 0);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <fat32_disk.img>\n", argv[0]);
        return 2;
    }

    g_ImgFile = fopen(argv[1], "r+b");
    assert(g_ImgFile != NULL);
    assert(fseek(g_ImgFile, 0, SEEK_END) == 0);
    g_ImgSize = ftell(g_ImgFile);
    assert(g_ImgSize >= 1024 * 1024);

    /* Detect MBR partition table vs raw FAT32 superfloppy */
    uint8_t sec0[512];
    assert(fseek(g_ImgFile, 0, SEEK_SET) == 0);
    assert(fread(sec0, 1, 512, g_ImgFile) == 512);
    uint16_t bps = (uint16_t)(sec0[11] | ((uint16_t)sec0[12] << 8));
    if (bps != 512U && sec0[510] == 0x55U && sec0[511] == 0xAAU) {
        uint8_t ptype = sec0[446 + 4];
        uint32_t plba = (uint32_t)sec0[446 + 8] | ((uint32_t)sec0[446 + 9] << 8) |
                        ((uint32_t)sec0[446 + 10] << 16) | ((uint32_t)sec0[446 + 11] << 24);
        if ((ptype == 0x0BU || ptype == 0x0CU) && plba > 0U) {
            g_PartOffset = (ULONGLONG)plba * 512ULL;
        }
    }

    memset(&g_PartDev, 0, sizeof(g_PartDev));
    assert(NT_SUCCESS(Fat32DriverEntry()));
    assert(Fat32IsMounted());

    /* 1. Nested LFN directories (browser-profile style hierarchy) */
    assert(NT_SUCCESS(Fat32CreateDirectory("\\Users")));
    assert(NT_SUCCESS(Fat32CreateDirectory("\\Users\\Default")));
    assert(NT_SUCCESS(Fat32CreateDirectory("\\Users\\Default\\AppData")));
    assert(NT_SUCCESS(Fat32CreateDirectory("\\Users\\Default\\AppData\\Local")));
    assert(NT_SUCCESS(Fat32CreateDirectory("\\Users\\Default\\AppData\\Local\\Mozilla Firefox")));
    assert(NT_SUCCESS(Fat32CreateDirectory("\\Users\\Default\\AppData\\Local\\Mozilla Firefox\\Profiles")));
    assert(NT_SUCCESS(Fat32CreateDirectory("\\Users\\Default\\AppData\\Local\\Mozilla Firefox\\Profiles\\default-release")));

    /* Duplicate LFN dir rejected with collision */
    assert(!NT_SUCCESS(Fat32CreateDirectory("\\Users\\Default\\AppData\\Local\\mozilla firefox")));

    /* 2. Write multi-slot LFN files + 8.3 alias collision stress (~1, ~2, ~3) */
    const char *p_dir = "\\Users\\Default\\AppData\\Local\\Mozilla Firefox\\Profiles\\default-release";
    char path_buf[512];

    const char *prefs_v1 = "user_pref(\"browser.startup.homepage\", \"about:blank\");\n";
    const char *prefs_v2 = "user_pref(\"browser.startup.homepage\", \"https://apex-os.local\");\n";
    snprintf(path_buf, sizeof(path_buf), "%s\\prefs.js", p_dir);
    assert(NT_SUCCESS(Fat32WriteWholeFile(path_buf, (const uint8_t *)prefs_v1, strlen(prefs_v1), 1U)));
    assert_file_content(path_buf, prefs_v1);

    /* CREATE_NEW must fail on existing LFN file; CREATE_ALWAYS overwrites in place */
    assert(!NT_SUCCESS(Fat32WriteWholeFile(path_buf, (const uint8_t *)prefs_v2, strlen(prefs_v2), 1U)));
    assert(NT_SUCCESS(Fat32WriteWholeFile(path_buf, (const uint8_t *)prefs_v2, strlen(prefs_v2), 2U)));
    assert_file_content(path_buf, prefs_v2);

    const char *long_cfg = "{\"apex_version\":\"0.5.1\",\"lfn_writable\":true}\n";
    snprintf(path_buf, sizeof(path_buf), "%s\\My Very Long Configuration Document v2.1.json", p_dir);
    assert(NT_SUCCESS(Fat32WriteWholeFile(path_buf, (const uint8_t *)long_cfg, strlen(long_cfg), 2U)));
    assert_file_content(path_buf, long_cfg);

    /* 8.3 collision generation: MyDocument_Version{1,2,3}.txt -> MYDOCU~1/2/3.TXT */
    const char *doc1 = "Document version one payload.";
    const char *doc2 = "Document version two payload.";
    const char *doc3 = "Document version three payload.";
    snprintf(path_buf, sizeof(path_buf), "%s\\MyDocument_Version1.txt", p_dir);
    assert(NT_SUCCESS(Fat32WriteWholeFile(path_buf, (const uint8_t *)doc1, strlen(doc1), 1U)));
    snprintf(path_buf, sizeof(path_buf), "%s\\MyDocument_Version2.txt", p_dir);
    assert(NT_SUCCESS(Fat32WriteWholeFile(path_buf, (const uint8_t *)doc2, strlen(doc2), 1U)));
    snprintf(path_buf, sizeof(path_buf), "%s\\MyDocument_Version3.txt", p_dir);
    assert(NT_SUCCESS(Fat32WriteWholeFile(path_buf, (const uint8_t *)doc3, strlen(doc3), 1U)));

    /* Verify case-insensitive LFN readback + short-alias readback */
    snprintf(path_buf, sizeof(path_buf), "%s\\mydocument_version2.txt", p_dir);
    assert_file_content(path_buf, doc2);
    snprintf(path_buf, sizeof(path_buf), "%s\\MYDOCU~1.TXT", p_dir);
    assert_file_content(path_buf, doc1);
    snprintf(path_buf, sizeof(path_buf), "%s\\MYDOCU~2.TXT", p_dir);
    assert_file_content(path_buf, doc2);
    snprintf(path_buf, sizeof(path_buf), "%s\\MYDOCU~3.TXT", p_dir);
    assert_file_content(path_buf, doc3);

    /* 3. Enumerate LFN directory via Fat32EnumDirectory */
    FAT32_ENUM_ENTRY ents[16];
    ULONG cnt = 0;
    assert(NT_SUCCESS(Fat32EnumDirectory(p_dir, "*.json", ents, 16, &cnt)));
    assert(cnt == 1);
    assert(strcmp(ents[0].LongName, "My Very Long Configuration Document v2.1.json") == 0);

    assert(NT_SUCCESS(Fat32EnumDirectory(p_dir, "MyDocument_*.txt", ents, 16, &cnt)));
    assert(cnt == 3);

    /* 4. Delete LFN file + create/delete temp LFN dir (verify zero orphaned LFN entries for fsck.fat) */
    snprintf(path_buf, sizeof(path_buf), "%s\\MyDocument_Version2.txt", p_dir);
    assert(NT_SUCCESS(Fat32DeleteFile(path_buf)));
    ULONG attr = 0, fsz = 0;
    assert(!NT_SUCCESS(Fat32GetAttributes(path_buf, &attr, &fsz)));

    /* Remaining siblings still intact */
    snprintf(path_buf, sizeof(path_buf), "%s\\MyDocument_Version1.txt", p_dir);
    assert_file_content(path_buf, doc1);
    snprintf(path_buf, sizeof(path_buf), "%s\\MyDocument_Version3.txt", p_dir);
    assert_file_content(path_buf, doc3);

    /* Create and cleanly remove an LFN directory containing an LFN file */
    assert(NT_SUCCESS(Fat32CreateDirectory("\\Temporary LFN Directory To Remove")));
    assert(NT_SUCCESS(Fat32WriteWholeFile("\\Temporary LFN Directory To Remove\\Transient File Name.log",
                                          (const uint8_t *)"bye", 3, 1U)));
    /* Non-empty rmdir must fail */
    assert(!NT_SUCCESS(Fat32RemoveDirectory("\\Temporary LFN Directory To Remove")));
    assert(NT_SUCCESS(Fat32DeleteFile("\\Temporary LFN Directory To Remove\\Transient File Name.log")));
    assert(NT_SUCCESS(Fat32RemoveDirectory("\\Temporary LFN Directory To Remove")));
    assert(!NT_SUCCESS(Fat32GetAttributes("\\Temporary LFN Directory To Remove", &attr, &fsz)));

    fflush(g_ImgFile);
    fclose(g_ImgFile);
    g_ImgFile = NULL;

    assert(g_PoolAllocs == 0);
    printf("[HOST M52 LFN TEST] PASS (nested LFN dirs, multi-slot writes, ~1/~2/~3 collision aliases, in-place overwrite, LFN enum, clean delete/rmdir, 0 pool leaks)\n");
    return 0;
}
