#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "apex_types.h"
#include "apex_mm.h"
#include "apex_pe.h"

/* Minimal mock VMM backed by real mmap/mprotect for exercising base/ntos/mm/pe.c */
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
    (void)vad_head; (void)alloc_type;
    if (!base_address || !region_size || *region_size == 0) return STATUS_INVALID_PARAMETER;
    if (protect == PAGE_EXECUTE_READWRITE) return STATUS_INVALID_PARAMETER;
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

NTSTATUS MmProtectVirtualMemory(PLIST_ENTRY vad_head,
                                ULONG base_address,
                                SIZE_T region_size,
                                ULONG new_protect) {
    (void)vad_head;
    if (region_size == 0 || new_protect == PAGE_EXECUTE_READWRITE) {
        return STATUS_INVALID_PARAMETER;
    }
    int prot = PROT_READ;
    if (new_protect == PAGE_READWRITE || new_protect == PAGE_WRITECOPY) {
        prot = PROT_READ | PROT_WRITE;
    } else if (new_protect == PAGE_EXECUTE_READ || new_protect == PAGE_EXECUTE) {
        prot = PROT_READ | PROT_EXEC;
    } else if (new_protect == PAGE_READONLY) {
        prot = PROT_READ;
    } else if (new_protect == PAGE_NOACCESS) {
        prot = PROT_NONE;
    }
    ULONG start = base_address & ~(PAGE_SIZE - 1U);
    ULONG end   = (base_address + (ULONG)region_size + PAGE_SIZE - 1U) & ~(PAGE_SIZE - 1U);
    if (mprotect((void *)(uintptr_t)start, (size_t)(end - start), prot) != 0) {
        return STATUS_INVALID_PARAMETER;
    }
    return STATUS_SUCCESS;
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

static void child_segv_exit(int sig) {
    (void)sig;
    _exit(42);
}

static int write_faults_with_sigsegv(volatile uint8_t *addr) {
    pid_t pid = fork();
    if (pid < 0) return 0;
    if (pid == 0) {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = child_segv_exit;
        sigaction(SIGSEGV, &sa, NULL);
        *addr = 0x90U;
        _exit(0);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) != pid) return 0;
    return ((WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV) ||
            (WIFEXITED(status) && WEXITSTATUS(status) == 42)) ? 1 : 0;
}

/* Build a valid 0x800-byte raw PE32 image with .text (0x1000), .data (0x2000), and optional .reloc (0x3000) */
static void build_valid_pe32(uint8_t buf[0x800], int with_reloc) {
    memset(buf, 0, 0x800);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)buf;
    dos->e_magic  = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x80;

    IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(buf + 0x80);
    nt->Signature = IMAGE_NT_SIGNATURE;
    nt->FileHeader.Machine              = IMAGE_FILE_MACHINE_I386;
    nt->FileHeader.NumberOfSections     = with_reloc ? 3U : 2U;
    nt->FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER32);
    nt->FileHeader.Characteristics      = 0x0102U;

    nt->OptionalHeader.Magic               = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    nt->OptionalHeader.AddressOfEntryPoint = 0x1000U;
    nt->OptionalHeader.BaseOfCode          = 0x1000U;
    nt->OptionalHeader.ImageBase           = 0x00400000U;
    nt->OptionalHeader.SectionAlignment    = 0x1000U;
    nt->OptionalHeader.FileAlignment       = 0x0200U;
    nt->OptionalHeader.SizeOfImage         = with_reloc ? 0x4000U : 0x3000U;
    nt->OptionalHeader.SizeOfHeaders       = 0x0200U;
    nt->OptionalHeader.Subsystem           = IMAGE_SUBSYSTEM_NATIVE;
    nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;

    if (with_reloc) {
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress = 0x3000U;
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

    memcpy(sec[1].Name, ".data\0\0\0", 8);
    sec[1].VirtualSize      = 0x0200U;
    sec[1].VirtualAddress   = 0x2000U;
    sec[1].SizeOfRawData    = 0x0200U;
    sec[1].PointerToRawData = 0x0400U;
    sec[1].Characteristics  = IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    *(uint32_t *)(buf + 0x410) = 0x00401234U; /* relocatable pointer in .data */

    if (with_reloc) {
        memcpy(sec[2].Name, ".reloc\0\0", 8);
        sec[2].VirtualSize      = 0x0200U;
        sec[2].VirtualAddress   = 0x3000U;
        sec[2].SizeOfRawData    = 0x0200U;
        sec[2].PointerToRawData = 0x0600U;
        sec[2].Characteristics  = IMAGE_SCN_MEM_READ;

        IMAGE_BASE_RELOCATION *blk = (IMAGE_BASE_RELOCATION *)(buf + 0x600);
        blk->VirtualAddress = 0x2000U;
        blk->SizeOfBlock    = 12U;
        *(uint16_t *)(buf + 0x608) = (uint16_t)((IMAGE_REL_BASED_HIGHLOW << 12) | 0x010U);
        *(uint16_t *)(buf + 0x60A) = 0U;
    }

    nt->OptionalHeader.CheckSum = PeComputeChecksum(buf, with_reloc ? 0x800U : 0x600U);
}

int main(void) {
    LIST_ENTRY dummy_vad = { &dummy_vad, &dummy_vad };
    static uint8_t pe[0x800];
    PE_LOADED_IMAGE info;
    NTSTATUS st;

    /* 1. Valid PE32 loads, relocates, and enforces effective RO/RW section permissions */
    build_valid_pe32(pe, 1);
    g_force_collision = 1;
    st = PeLoadImage(pe, sizeof(pe), &dummy_vad, 0, TRUE, &info);
    if (!NT_SUCCESS(st) || info.SectionCount != 3U || info.EntryPoint != info.ImageBase + 0x1000U) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: valid PE32 load/relocate failed (st=0x%08X)\n", (unsigned)st);
        return 1;
    }
    uint32_t patched = *(uint32_t *)(uintptr_t)(info.ImageBase + 0x2010U);
    if (patched != info.ImageBase + 0x1234U) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: HIGHLOW relocation mismatch (got 0x%08X)\n", (unsigned)patched);
        return 1;
    }
    /* Effective permission checks: .data is writable, headers & .text fault with SIGSEGV on write */
    volatile uint32_t *data_ptr = (volatile uint32_t *)(uintptr_t)(info.ImageBase + 0x2000U);
    *data_ptr = 0x12345678U;
    if (*data_ptr != 0x12345678U) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: .data write failed\n");
        return 1;
    }
    if (!write_faults_with_sigsegv((volatile uint8_t *)(uintptr_t)(info.ImageBase + 0x1000U)) ||
        !write_faults_with_sigsegv((volatile uint8_t *)(uintptr_t)(info.ImageBase + 0x0000U))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: headers or .text was writable after load\n");
        return 1;
    }
    MmFreeVirtualMemory(&dummy_vad, info.ImageBase);
    g_force_collision = 0;

    /* 2. Policy: reject RWX section & overlapping page-rounded sections */
    build_valid_pe32(pe, 0);
    IMAGE_SECTION_HEADER *sec = (IMAGE_SECTION_HEADER *)(pe + 0x80 + sizeof(IMAGE_NT_HEADERS32));
    sec[0].Characteristics = IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    if (NT_SUCCESS(PeLoadImage(pe, 0x600U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: RWX section was not rejected\n");
        return 1;
    }

    build_valid_pe32(pe, 0);
    sec = (IMAGE_SECTION_HEADER *)(pe + 0x80 + sizeof(IMAGE_NT_HEADERS32));
    sec[1].VirtualAddress = 0x1400U; /* Overlaps .text's 4 KiB page [0x1000, 0x2000) */
    if (NT_SUCCESS(PeLoadImage(pe, 0x600U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: page-overlapping sections were not rejected\n");
        return 1;
    }

    /* 3. Truncated headers & section table must fail before allocation */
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

    /* 4. Overflowing ranges & invalid entry point */
    build_valid_pe32(pe, 0);
    sec = (IMAGE_SECTION_HEADER *)(pe + 0x80 + sizeof(IMAGE_NT_HEADERS32));
    sec[0].PointerToRawData = 0xFFFFFF00U;
    sec[0].SizeOfRawData    = 0x0200U;
    if (NT_SUCCESS(PeLoadImage(pe, 0x600U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: overflowing PointerToRawData+SizeOfRawData accepted\n");
        return 1;
    }
    build_valid_pe32(pe, 0);
    sec = (IMAGE_SECTION_HEADER *)(pe + 0x80 + sizeof(IMAGE_NT_HEADERS32));
    sec[0].VirtualAddress = 0xFFFFF000U;
    sec[0].SizeOfRawData  = 0x2000U;
    if (NT_SUCCESS(PeLoadImage(pe, 0x600U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: overflowing VirtualAddress+SizeOfRawData accepted\n");
        return 1;
    }
    build_valid_pe32(pe, 0);
    ((IMAGE_NT_HEADERS32 *)(pe + 0x80))->OptionalHeader.DataDirectory[0].VirtualAddress = 0xFFFFF000U;
    ((IMAGE_NT_HEADERS32 *)(pe + 0x80))->OptionalHeader.DataDirectory[0].Size           = 0x2000U;
    if (NT_SUCCESS(PeLoadImage(pe, 0x600U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: overflowing DataDirectory accepted\n");
        return 1;
    }
    build_valid_pe32(pe, 0);
    ((IMAGE_NT_HEADERS32 *)(pe + 0x80))->OptionalHeader.AddressOfEntryPoint = 0x5000U;
    if (NT_SUCCESS(PeLoadImage(pe, 0x600U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: OOB AddressOfEntryPoint accepted\n");
        return 1;
    }
    build_valid_pe32(pe, 0);
    sec = (IMAGE_SECTION_HEADER *)(pe + 0x80 + sizeof(IMAGE_NT_HEADERS32));
    sec[0].Characteristics = IMAGE_SCN_MEM_READ;
    if (NT_SUCCESS(PeLoadImage(pe, 0x600U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: non-executable entry point accepted\n");
        return 1;
    }

    /* 5. Malformed relocation blocks & OOB patch targets */
    build_valid_pe32(pe, 1);
    ((IMAGE_BASE_RELOCATION *)(pe + 0x600))->SizeOfBlock = 0U;
    if (NT_SUCCESS(PeLoadImage(pe, sizeof(pe), &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: zero SizeOfBlock reloc accepted\n");
        return 1;
    }
    build_valid_pe32(pe, 1);
    ((IMAGE_BASE_RELOCATION *)(pe + 0x600))->SizeOfBlock = 64U;
    if (NT_SUCCESS(PeLoadImage(pe, sizeof(pe), &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: oversized reloc SizeOfBlock accepted\n");
        return 1;
    }
    build_valid_pe32(pe, 1);
    ((IMAGE_BASE_RELOCATION *)(pe + 0x600))->VirtualAddress = 0x3000U;
    *(uint16_t *)(pe + 0x608) = (uint16_t)((IMAGE_REL_BASED_HIGHLOW << 12) | 0xFFEU);
    if (NT_SUCCESS(PeLoadImage(pe, sizeof(pe), &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: OOB relocation patch target accepted\n");
        return 1;
    }
    build_valid_pe32(pe, 1);
    *(uint16_t *)(pe + 0x608) = (uint16_t)((7U << 12) | 0x010U);
    if (NT_SUCCESS(PeLoadImage(pe, sizeof(pe), &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: unsupported relocation type accepted\n");
        return 1;
    }
    build_valid_pe32(pe, 0);
    g_force_collision = 1;
    st = PeLoadImage(pe, 0x600U, &dummy_vad, 0, FALSE, &info);
    g_force_collision = 0;
    if (st != STATUS_CONFLICTING_ADDRESSES) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: missing .reloc on collision returned 0x%08X\n", (unsigned)st);
        return 1;
    }

    /* 6. Logical image boundaries against raw PeLoadImage */
    /* 6a: Section VirtualAddress overlaps page-rounded SizeOfHeaders */
    build_valid_pe32(pe, 0);
    sec = (IMAGE_SECTION_HEADER *)(pe + 0x80 + sizeof(IMAGE_NT_HEADERS32));
    sec[0].VirtualAddress = 0x0400U; /* < hdr_end_aligned (0x1000) */
    if (NT_SUCCESS(PeLoadImage(pe, 0x600U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: section overlapping headers was accepted\n");
        return 1;
    }
    /* 6b: VirtualSize extends past SizeOfImage */
    build_valid_pe32(pe, 0);
    sec = (IMAGE_SECTION_HEADER *)(pe + 0x80 + sizeof(IMAGE_NT_HEADERS32));
    sec[1].VirtualSize = 0x1001U; /* 0x2000 + 0x1001 > SizeOfImage (0x3000) */
    if (NT_SUCCESS(PeLoadImage(pe, 0x600U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: VirtualSize past SizeOfImage was accepted\n");
        return 1;
    }
    /* 6c: Unaligned ImageBase rejected */
    build_valid_pe32(pe, 0);
    ((IMAGE_NT_HEADERS32 *)(pe + 0x80))->OptionalHeader.ImageBase = 0x00400100U;
    if (NT_SUCCESS(PeLoadImage(pe, 0x600U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: unaligned ImageBase was accepted\n");
        return 1;
    }
    /* 6d: SizeOfHeaders > SizeOfImage rejected */
    build_valid_pe32(pe, 0);
    ((IMAGE_NT_HEADERS32 *)(pe + 0x80))->OptionalHeader.SizeOfHeaders = 0x4000U;
    if (NT_SUCCESS(PeLoadImage(pe, 0x600U, &dummy_vad, 0, FALSE, &info))) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: SizeOfHeaders > SizeOfImage was accepted\n");
        return 1;
    }

    if (g_active_allocs != 0U) {
        fprintf(stderr, "[HOST_PE32TEST] FAIL: leaked %u mock allocations\n", (unsigned)g_active_allocs);
        return 1;
    }

    printf("[HOST_PE32TEST] PASS (%u-bit, raw i386 PeLoadImage policy/mprotect SIGSEGV + bounds/reloc verified)\n",
           (unsigned)(sizeof(uintptr_t) * 8U));
    return 0;
}
