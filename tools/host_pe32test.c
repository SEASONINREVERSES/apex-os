#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include "apex_types.h"
#include "apex_mm.h"
#include "apex_pe.h"

/* Minimal mock VMM for exercising the ACTUAL base/ntos/mm/pe.c loader on host (32-bit & 64-bit) */
static int      g_force_collision = 0;
static uint32_t g_alloc_calls     = 0;
static uint32_t g_active_allocs   = 0;

typedef struct _MOCK_REGION {
    ULONG  Base;
    SIZE_T Size;
    int    Used;
} MOCK_REGION;

static MOCK_REGION g_regions[16];

NTSTATUS MmAllocateVirtualMemory(PLIST_ENTRY vad_head,
                                 ULONG *base_address,
                                 SIZE_T *region_size,
                                 ULONG alloc_type,
                                 ULONG protect) {
    (void)vad_head; (void)alloc_type; (void)protect;
    if (!base_address || !region_size || *region_size == 0) return STATUS_INVALID_PARAMETER;
    g_alloc_calls++;
    if (g_force_collision && *base_address != 0) {
        return STATUS_CONFLICTING_ADDRESSES;
    }

    SIZE_T sz = (*region_size + PAGE_SIZE - 1U) & ~(SIZE_T)(PAGE_SIZE - 1U);
    void *mem = NULL;
#if UINTPTR_MAX > 0xFFFFFFFFU && defined(MAP_32BIT)
    mem = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
#else
    mem = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
    if (mem == MAP_FAILED) return STATUS_NO_MEMORY;
    memset(mem, 0, sz);
    ULONG base32 = (ULONG)(uintptr_t)mem;
    for (int i = 0; i < 16; ++i) {
        if (!g_regions[i].Used) {
            g_regions[i].Base = base32;
            g_regions[i].Size = sz;
            g_regions[i].Used = 1;
            g_active_allocs++;
            *base_address = base32;
            *region_size  = sz;
            return STATUS_SUCCESS;
        }
    }
    munmap(mem, sz);
    return STATUS_NO_MEMORY;
}

NTSTATUS MmFreeVirtualMemory(PLIST_ENTRY vad_head, ULONG base_address) {
    (void)vad_head;
    for (int i = 0; i < 16; ++i) {
        if (g_regions[i].Used && g_regions[i].Base == base_address) {
            munmap((void *)(uintptr_t)g_regions[i].Base, g_regions[i].Size);
            g_regions[i].Used = 0;
            g_active_allocs--;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_INVALID_PARAMETER;
}

/* Build a valid 0x600-byte raw PE32 image with .text (RVA 0x1000) and .reloc (RVA 0x2000) */
static void build_valid_pe32(uint8_t buf[0x600], int with_reloc) {
    memset(buf, 0, 0x600);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)buf;
    dos->e_magic  = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x80;

    IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(buf + 0x80);
    nt->Signature = IMAGE_NT_SIGNATURE;
    nt->FileHeader.Machine              = IMAGE_FILE_MACHINE_I386;
    nt->FileHeader.NumberOfSections     = with_reloc ? 2U : 1U;
    nt->FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER32);
    nt->FileHeader.Characteristics      = 0x0102U;

    nt->OptionalHeader.Magic               = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    nt->OptionalHeader.AddressOfEntryPoint = 0x1000U;
    nt->OptionalHeader.BaseOfCode          = 0x1000U;
    nt->OptionalHeader.ImageBase           = 0x00400000U;
    nt->OptionalHeader.SectionAlignment    = 0x1000U;
    nt->OptionalHeader.FileAlignment       = 0x0200U;
    nt->OptionalHeader.SizeOfImage         = with_reloc ? 0x3000U : 0x2000U;
    nt->OptionalHeader.SizeOfHeaders       = 0x0200U;
    nt->OptionalHeader.Subsystem           = IMAGE_SUBSYSTEM_NATIVE;
    nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;

    if (with_reloc) {
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress = 0x2000U;
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size           = 12U;
    }

    IMAGE_SECTION_HEADER *sec = (IMAGE_SECTION_HEADER *)(buf + 0x80 + sizeof(IMAGE_NT_HEADERS32));
    memcpy(sec[0].Name, ".text\0\0\0", 8);
    sec[0].VirtualSize      = 0x0200U;
    sec[0].VirtualAddress   = 0x1000U;
    sec[0].SizeOfRawData    = 0x0200U;
    sec[0].PointerToRawData = 0x0200U;
    sec[0].Characteristics  = IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ;

    buf[0x200] = 0xC3U;
    *(uint32_t *)(buf + 0x210) = 0x00401234U;

    if (with_reloc) {
        memcpy(sec[1].Name, ".reloc\0\0", 8);
        sec[1].VirtualSize      = 0x0200U;
        sec[1].VirtualAddress   = 0x2000U;
        sec[1].SizeOfRawData    = 0x0200U;
        sec[1].PointerToRawData = 0x0400U;
        sec[1].Characteristics  = IMAGE_SCN_MEM_READ;

        IMAGE_BASE_RELOCATION *blk = (IMAGE_BASE_RELOCATION *)(buf + 0x400);
        blk->VirtualAddress = 0x1000U;
        blk->SizeOfBlock    = 12U;
        *(uint16_t *)(buf + 0x408) = (uint16_t)((IMAGE_REL_BASED_HIGHLOW << 12) | 0x010U);
        *(uint16_t *)(buf + 0x40A) = 0U;
    }

    nt->OptionalHeader.CheckSum = PeComputeChecksum(buf, with_reloc ? 0x600U : 0x400U);
}

int main(void) {
    LIST_ENTRY dummy_vad = { &dummy_vad, &dummy_vad };
    static uint8_t pe[0x600];
    PE_LOADED_IMAGE info;
    NTSTATUS st;

    /* 1. Valid PE32 loads & relocates cleanly when base collides */
    build_valid_pe32(pe, 1);
    g_force_collision = 1;
    st = PeLoadImage(pe, sizeof(pe), &dummy_vad, 0, TRUE, &info);
    if (!NT_SUCCESS(st) || info.SectionCount != 2U || info.EntryPoint != info.ImageBase + 0x1000U) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: valid PE32 load/relocate failed (st=0x%08X)\n", (unsigned)st);
        return 1;
    }
    uint32_t patched = *(uint32_t *)(uintptr_t)(info.ImageBase + 0x1010U);
    if (patched != info.ImageBase + 0x1234U) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: HIGHLOW relocation value mismatch (got 0x%08X)\n", (unsigned)patched);
        return 1;
    }
    MmFreeVirtualMemory(&dummy_vad, info.ImageBase);
    g_force_collision = 0;

    /* 2. Truncated headers & section table must fail before allocation */
    g_alloc_calls = 0;
    if (NT_SUCCESS(PeLoadImage(pe, 32U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: truncated DOS header accepted\n");
        return 1;
    }
    build_valid_pe32(pe, 1);
    ((IMAGE_NT_HEADERS32 *)(pe + 0x80))->FileHeader.NumberOfSections = 4U;
    if (NT_SUCCESS(PeLoadImage(pe, 400U, &dummy_vad, 0, FALSE, &info)) || g_alloc_calls != 0U) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: truncated section table accepted or allocated\n");
        return 1;
    }

    /* 3. Overflowing section PointerToRawData/VirtualAddress & DataDirectory ranges */
    build_valid_pe32(pe, 0);
    IMAGE_SECTION_HEADER *sec = (IMAGE_SECTION_HEADER *)(pe + 0x80 + sizeof(IMAGE_NT_HEADERS32));
    sec[0].PointerToRawData = 0xFFFFFF00U;
    sec[0].SizeOfRawData    = 0x0200U;
    if (NT_SUCCESS(PeLoadImage(pe, 0x400U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: overflowing PointerToRawData+SizeOfRawData accepted\n");
        return 1;
    }

    build_valid_pe32(pe, 0);
    sec = (IMAGE_SECTION_HEADER *)(pe + 0x80 + sizeof(IMAGE_NT_HEADERS32));
    sec[0].VirtualAddress = 0xFFFFF000U;
    sec[0].SizeOfRawData  = 0x2000U;
    if (NT_SUCCESS(PeLoadImage(pe, 0x400U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: overflowing VirtualAddress+SizeOfRawData accepted\n");
        return 1;
    }

    build_valid_pe32(pe, 0);
    ((IMAGE_NT_HEADERS32 *)(pe + 0x80))->OptionalHeader.DataDirectory[0].VirtualAddress = 0xFFFFF000U;
    ((IMAGE_NT_HEADERS32 *)(pe + 0x80))->OptionalHeader.DataDirectory[0].Size           = 0x2000U;
    if (NT_SUCCESS(PeLoadImage(pe, 0x400U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: overflowing DataDirectory accepted\n");
        return 1;
    }

    /* 4. Entry point outside image or in non-executable section */
    build_valid_pe32(pe, 0);
    ((IMAGE_NT_HEADERS32 *)(pe + 0x80))->OptionalHeader.AddressOfEntryPoint = 0x5000U;
    if (NT_SUCCESS(PeLoadImage(pe, 0x400U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: OOB AddressOfEntryPoint accepted\n");
        return 1;
    }

    build_valid_pe32(pe, 0);
    sec = (IMAGE_SECTION_HEADER *)(pe + 0x80 + sizeof(IMAGE_NT_HEADERS32));
    sec[0].Characteristics = IMAGE_SCN_MEM_READ;
    if (NT_SUCCESS(PeLoadImage(pe, 0x400U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: non-executable entry point accepted\n");
        return 1;
    }

    /* 5. Malformed relocation blocks (must fail, NOT silently break!) */
    build_valid_pe32(pe, 1);
    ((IMAGE_BASE_RELOCATION *)(pe + 0x400))->SizeOfBlock = 0U;
    if (NT_SUCCESS(PeLoadImage(pe, sizeof(pe), &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: zero SizeOfBlock reloc accepted\n");
        return 1;
    }
    build_valid_pe32(pe, 1);
    ((IMAGE_BASE_RELOCATION *)(pe + 0x400))->SizeOfBlock = 64U;
    if (NT_SUCCESS(PeLoadImage(pe, sizeof(pe), &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: oversized reloc SizeOfBlock accepted\n");
        return 1;
    }
    build_valid_pe32(pe, 1);
    ((IMAGE_BASE_RELOCATION *)(pe + 0x400))->VirtualAddress = 0x2000U;
    *(uint16_t *)(pe + 0x408) = (uint16_t)((IMAGE_REL_BASED_HIGHLOW << 12) | 0xFFEU);
    if (NT_SUCCESS(PeLoadImage(pe, sizeof(pe), &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: OOB relocation patch target accepted\n");
        return 1;
    }
    build_valid_pe32(pe, 1);
    *(uint16_t *)(pe + 0x408) = (uint16_t)((7U << 12) | 0x010U);
    if (NT_SUCCESS(PeLoadImage(pe, sizeof(pe), &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: unsupported relocation type accepted\n");
        return 1;
    }
    build_valid_pe32(pe, 0);
    g_force_collision = 1;
    st = PeLoadImage(pe, 0x400U, &dummy_vad, 0, FALSE, &info);
    g_force_collision = 0;
    if (st != STATUS_CONFLICTING_ADDRESSES) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: missing .reloc on collision returned 0x%08X\n", (unsigned)st);
        return 1;
    }

    if (g_active_allocs != 0U) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: leaked %u mock allocations\n", (unsigned)g_active_allocs);
        return 1;
    }

    printf("[HOST_PE32TEST] PASS (%u-bit, raw i386 PeLoadImage valid/reloc + truncated/overflow/bad-reloc/OOB rejected)\n",
           (unsigned)(sizeof(uintptr_t) * 8U));
    return 0;
}
