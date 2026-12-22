#ifndef APEX_MULTIBOOT2_H
#define APEX_MULTIBOOT2_H

#include "apex_types.h"

#define MULTIBOOT2_HEADER_MAGIC     0xE85250D6U
#define MULTIBOOT2_BOOTLOADER_MAGIC 0x36D76289U

#define MB2_TAG_TYPE_END            0U
#define MB2_TAG_TYPE_CMDLINE        1U
#define MB2_TAG_TYPE_BOOT_LOADER    2U
#define MB2_TAG_TYPE_BASIC_MEMINFO  4U
#define MB2_TAG_TYPE_MMAP           6U
#define MB2_TAG_TYPE_FRAMEBUFFER    8U
#define MB2_TAG_TYPE_EFI64          12U
#define MB2_TAG_TYPE_ACPI_OLD       14U
#define MB2_TAG_TYPE_ACPI_NEW       15U

#define MB2_FB_TYPE_INDEXED         0U
#define MB2_FB_TYPE_RGB             1U
#define MB2_FB_TYPE_EGA_TEXT        2U

typedef struct _APEX_MB2_INFO {
    BOOLEAN  Valid;
    BOOLEAN  HasCmdline;
    BOOLEAN  HasFramebuffer;
    BOOLEAN  HasEfi64;
    BOOLEAN  HasAcpiRsdp;
    uint32_t TotalSize;
    uint32_t TagCount;
    char     Cmdline[256];

    uint64_t FbAddr;
    uint32_t FbPitch;
    uint32_t FbWidth;
    uint32_t FbHeight;
    uint8_t  FbBpp;
    uint8_t  FbType;

    uint64_t Efi64SystemTable;

    uint8_t  AcpiRevision;
    char     AcpiOemId[8];
    uint64_t AcpiRsdtOrXsdtAddr;
} APEX_MB2_INFO, *PAPEX_MB2_INFO;

BOOLEAN Mb2ParseInfo(const void *mbi_va, size_t max_bytes, PAPEX_MB2_INFO out_info);

#endif /* APEX_MULTIBOOT2_H */
