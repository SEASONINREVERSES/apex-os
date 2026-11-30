#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "apex_pe.h"

/* 16-bit end-around-carry PE checksum + file size (Contract Section 20.2) */
ULONG PeComputeChecksum(const uint8_t *image_bytes, SIZE_T length) {
    if (!image_bytes || length < sizeof(IMAGE_DOS_HEADER)) {
        return 0;
    }
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)image_bytes;
    SIZE_T checksum_offset = 0;
    if (dos->e_magic == IMAGE_DOS_SIGNATURE &&
        dos->e_lfanew > 0 &&
        (SIZE_T)dos->e_lfanew + sizeof(IMAGE_NT_HEADERS32) <= length) {
        checksum_offset = (SIZE_T)dos->e_lfanew +
                          offsetof(IMAGE_NT_HEADERS32, OptionalHeader) +
                          offsetof(IMAGE_OPTIONAL_HEADER32, CheckSum);
    }

    uint64_t sum = 0;
    for (SIZE_T i = 0; i + 1 < length; i += 2) {
        if (checksum_offset != 0 && (i == checksum_offset || i == checksum_offset + 2)) {
            continue;
        }
        uint16_t word = (uint16_t)image_bytes[i] | ((uint16_t)image_bytes[i + 1] << 8);
        sum += word;
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    if (length & 1U) {
        sum += image_bytes[length - 1];
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    sum = (sum & 0xFFFFU) + (sum >> 16);
    return (ULONG)sum + (ULONG)length;
}

static void mem_copy(uint8_t *dst, const uint8_t *src, SIZE_T n) {
    for (SIZE_T i = 0; i < n; ++i) dst[i] = src[i];
}

static int str_eq(PCSTR a, PCSTR b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static NTSTATUS apply_base_relocations(ULONG actual_base,
                                       ULONG preferred_base,
                                       const IMAGE_NT_HEADERS32 *nt) {
    int32_t delta = (int32_t)(actual_base - preferred_base);
    if (delta == 0) {
        return STATUS_SUCCESS;
    }

    const IMAGE_DATA_DIRECTORY *reloc_dir =
        &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    if (reloc_dir->VirtualAddress == 0 || reloc_dir->Size == 0) {
        /* Contract Section 20.2: missing .reloc on base collision must fail */
        return STATUS_CONFLICTING_ADDRESSES;
    }

    ULONG offset = 0;
    while (offset + sizeof(IMAGE_BASE_RELOCATION) <= reloc_dir->Size) {
        const IMAGE_BASE_RELOCATION *blk =
            (const IMAGE_BASE_RELOCATION *)(uintptr_t)(actual_base + reloc_dir->VirtualAddress + offset);
        if (blk->SizeOfBlock < sizeof(IMAGE_BASE_RELOCATION)) {
            break;
        }
        ULONG count = (blk->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION)) / sizeof(uint16_t);
        const uint16_t *entries = (const uint16_t *)(blk + 1);

        for (ULONG i = 0; i < count; ++i) {
            uint16_t type = entries[i] >> 12;
            uint16_t off  = entries[i] & 0x0FFFU;
            if (type == IMAGE_REL_BASED_HIGHLOW) {
                uint32_t *patch = (uint32_t *)(uintptr_t)(actual_base + blk->VirtualAddress + off);
                *patch = (uint32_t)((int32_t)(*patch) + delta);
            }
        }
        offset += blk->SizeOfBlock;
    }
    return STATUS_SUCCESS;
}

NTSTATUS PeLoadImage(const uint8_t *raw_pe,
                     SIZE_T raw_size,
                     PLIST_ENTRY vad_head,
                     ULONG preferred_override,
                     BOOLEAN verify_checksum,
                     PPE_LOADED_IMAGE out_info) {
    if (!raw_pe || !vad_head || !out_info || raw_size < sizeof(IMAGE_DOS_HEADER)) {
        return STATUS_INVALID_PARAMETER;
    }

    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)raw_pe;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) {
        return STATUS_INVALID_PARAMETER;
    }

    SIZE_T nt_off = (SIZE_T)dos->e_lfanew;
    if (nt_off + sizeof(IMAGE_NT_HEADERS32) > raw_size) {
        return STATUS_INVALID_PARAMETER;
    }

    const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(raw_pe + nt_off);
    if (nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) {
        return STATUS_INVALID_PARAMETER;
    }

    if (verify_checksum && nt->OptionalHeader.CheckSum != 0) {
        ULONG computed = PeComputeChecksum(raw_pe, raw_size);
        if (computed != nt->OptionalHeader.CheckSum) {
            return STATUS_IMAGE_CHECKSUM_MISMATCH;
        }
    }

    ULONG target_base = (preferred_override != 0) ? preferred_override : nt->OptionalHeader.ImageBase;
    SIZE_T image_size = nt->OptionalHeader.SizeOfImage;

    /* Allocate and commit user virtual address range for the PE image */
    NTSTATUS st = MmAllocateVirtualMemory(vad_head, &target_base, &image_size,
                                          MEM_COMMIT | MEM_RESERVE,
                                          PAGE_EXECUTE_READWRITE);
    if (st == STATUS_CONFLICTING_ADDRESSES && preferred_override == 0) {
        /* Try automatic relocation at a free user VA */
        target_base = 0;
        image_size  = nt->OptionalHeader.SizeOfImage;
        st = MmAllocateVirtualMemory(vad_head, &target_base, &image_size,
                                     MEM_COMMIT | MEM_RESERVE,
                                     PAGE_EXECUTE_READWRITE);
    }
    if (!NT_SUCCESS(st)) {
        return st;
    }

    /* Copy PE headers */
    SIZE_T hdr_bytes = nt->OptionalHeader.SizeOfHeaders;
    if (hdr_bytes > raw_size) hdr_bytes = raw_size;
    mem_copy((uint8_t *)(uintptr_t)target_base, raw_pe, hdr_bytes);

    /* Map each section into VirtualAddress (MmAllocateVirtualMemory already zero-filled .bss) */
    const IMAGE_SECTION_HEADER *sec =
        (const IMAGE_SECTION_HEADER *)(raw_pe + nt_off +
                                       sizeof(uint32_t) +
                                       sizeof(IMAGE_FILE_HEADER) +
                                       nt->FileHeader.SizeOfOptionalHeader);

    for (USHORT i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (sec[i].SizeOfRawData > 0 &&
            sec[i].PointerToRawData + sec[i].SizeOfRawData <= raw_size &&
            sec[i].VirtualAddress + sec[i].SizeOfRawData <= image_size) {
            mem_copy((uint8_t *)(uintptr_t)(target_base + sec[i].VirtualAddress),
                     raw_pe + sec[i].PointerToRawData,
                     sec[i].SizeOfRawData);
        }
    }

    /* Apply base relocations if actual base != preferred ImageBase */
    st = apply_base_relocations(target_base, nt->OptionalHeader.ImageBase, nt);
    if (!NT_SUCCESS(st)) {
        MmFreeVirtualMemory(vad_head, target_base);
        return st;
    }

    out_info->ImageBase     = target_base;
    out_info->PreferredBase = nt->OptionalHeader.ImageBase;
    out_info->EntryPoint    = target_base + nt->OptionalHeader.AddressOfEntryPoint;
    out_info->SizeOfImage   = (ULONG)image_size;
    out_info->Subsystem     = nt->OptionalHeader.Subsystem;
    out_info->SectionCount  = nt->FileHeader.NumberOfSections;
    return STATUS_SUCCESS;
}

PVOID PeGetExportAddress(ULONG image_base, PCSTR export_name) {
    if (image_base == 0 || !export_name) {
        return NULL;
    }
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)(uintptr_t)image_base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return NULL;
    const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(uintptr_t)(image_base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return NULL;

    const IMAGE_DATA_DIRECTORY *exp_dir =
        &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (exp_dir->VirtualAddress == 0 || exp_dir->Size == 0) {
        return NULL;
    }

    const IMAGE_EXPORT_DIRECTORY *exp =
        (const IMAGE_EXPORT_DIRECTORY *)(uintptr_t)(image_base + exp_dir->VirtualAddress);
    const uint32_t *names     = (const uint32_t *)(uintptr_t)(image_base + exp->AddressOfNames);
    const uint16_t *ordinals  = (const uint16_t *)(uintptr_t)(image_base + exp->AddressOfNameOrdinals);
    const uint32_t *functions = (const uint32_t *)(uintptr_t)(image_base + exp->AddressOfFunctions);

    for (uint32_t i = 0; i < exp->NumberOfNames; ++i) {
        PCSTR name = (PCSTR)(uintptr_t)(image_base + names[i]);
        if (str_eq(name, export_name)) {
            uint16_t ord_idx = ordinals[i];
            if (ord_idx < exp->NumberOfFunctions) {
                return (PVOID)(uintptr_t)(image_base + functions[ord_idx]);
            }
        }
    }
    return NULL;
}
