#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "apex_pe.h"

#define PE32_MAX_IMAGE_SIZE (64U * 1024U * 1024U)
#define PE32_MAX_SECTIONS   96U

static inline BOOLEAN pe32_range_ok(uint64_t total, uint64_t off, uint64_t len) {
    return (off <= total && len <= total - off) ? TRUE : FALSE;
}

static inline BOOLEAN pe32_table_ok(SIZE_T total, SIZE_T off, uint32_t count, SIZE_T elem_sz) {
    return (elem_sz > 0U && off <= total && (SIZE_T)count <= (total - off) / elem_sz) ? TRUE : FALSE;
}

/* 16-bit end-around-carry PE checksum + file size (Contract Section 20.2) */
ULONG PeComputeChecksum(const uint8_t *image_bytes, SIZE_T length) {
    if (!image_bytes || length < sizeof(IMAGE_DOS_HEADER)) {
        return 0;
    }
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)image_bytes;
    SIZE_T checksum_offset = 0;
    if (dos->e_magic == IMAGE_DOS_SIGNATURE &&
        dos->e_lfanew >= (int32_t)sizeof(IMAGE_DOS_HEADER) &&
        pe32_range_ok((uint64_t)length, (uint64_t)(uint32_t)dos->e_lfanew, sizeof(IMAGE_NT_HEADERS32))) {
        checksum_offset = (SIZE_T)(uint32_t)dos->e_lfanew +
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
                                       SIZE_T image_size,
                                       ULONG preferred_base,
                                       uint32_t reloc_rva,
                                       uint32_t reloc_size) {
    int32_t delta = (int32_t)(actual_base - preferred_base);
    if (reloc_rva == 0 && reloc_size == 0) {
        if (delta != 0) {
            /* Contract Section 20.2: missing .reloc on base collision must fail */
            return STATUS_CONFLICTING_ADDRESSES;
        }
        return STATUS_SUCCESS;
    }
    if (reloc_rva == 0 || reloc_size == 0 ||
        !pe32_range_ok((uint64_t)image_size, (uint64_t)reloc_rva, (uint64_t)reloc_size)) {
        return STATUS_INVALID_PARAMETER;
    }

    uint32_t offset = 0;
    while (offset < reloc_size) {
        if (reloc_size - offset < (uint32_t)sizeof(IMAGE_BASE_RELOCATION)) {
            return STATUS_INVALID_PARAMETER;
        }
        const IMAGE_BASE_RELOCATION *blk =
            (const IMAGE_BASE_RELOCATION *)(uintptr_t)(actual_base + reloc_rva + offset);
        if (blk->SizeOfBlock < (uint32_t)sizeof(IMAGE_BASE_RELOCATION) ||
            (blk->SizeOfBlock & 1U) != 0 ||
            blk->SizeOfBlock > reloc_size - offset) {
            return STATUS_INVALID_PARAMETER;
        }

        uint32_t count = (blk->SizeOfBlock - (uint32_t)sizeof(IMAGE_BASE_RELOCATION)) / (uint32_t)sizeof(uint16_t);
        const uint16_t *entries = (const uint16_t *)(blk + 1);

        for (uint32_t i = 0; i < count; ++i) {
            uint16_t type = (uint16_t)(entries[i] >> 12);
            uint16_t off  = (uint16_t)(entries[i] & 0x0FFFU);
            if (type == IMAGE_REL_BASED_ABSOLUTE) {
                continue;
            } else if (type == IMAGE_REL_BASED_HIGHLOW) {
                uint64_t target_rva = (uint64_t)blk->VirtualAddress + (uint64_t)off;
                if (!pe32_range_ok((uint64_t)image_size, target_rva, sizeof(uint32_t))) {
                    return STATUS_INVALID_PARAMETER;
                }
                if (delta != 0) {
                    uint32_t *patch = (uint32_t *)(uintptr_t)(actual_base + (ULONG)target_rva);
                    *patch = (uint32_t)((int32_t)(*patch) + delta);
                }
            } else {
                return STATUS_INVALID_PARAMETER;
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
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < (int32_t)sizeof(IMAGE_DOS_HEADER)) {
        return STATUS_INVALID_PARAMETER;
    }

    uint64_t nt_off = (uint64_t)(uint32_t)dos->e_lfanew;
    if (!pe32_range_ok((uint64_t)raw_size, nt_off, sizeof(uint32_t) + sizeof(IMAGE_FILE_HEADER))) {
        return STATUS_INVALID_PARAMETER;
    }

    const uint8_t *nt_ptr = raw_pe + (SIZE_T)nt_off;
    uint32_t sig = *(const uint32_t *)nt_ptr;
    const IMAGE_FILE_HEADER *fh = (const IMAGE_FILE_HEADER *)(nt_ptr + sizeof(uint32_t));
    if (sig != IMAGE_NT_SIGNATURE || fh->Machine != IMAGE_FILE_MACHINE_I386) {
        return STATUS_INVALID_PARAMETER;
    }

    uint64_t opt_off  = nt_off + sizeof(uint32_t) + sizeof(IMAGE_FILE_HEADER);
    uint64_t opt_size = fh->SizeOfOptionalHeader;
    uint64_t min_opt  = offsetof(IMAGE_OPTIONAL_HEADER32, DataDirectory);
    if (opt_size < min_opt || !pe32_range_ok((uint64_t)raw_size, opt_off, opt_size)) {
        return STATUS_INVALID_PARAMETER;
    }

    const IMAGE_OPTIONAL_HEADER32 *opt = (const IMAGE_OPTIONAL_HEADER32 *)(raw_pe + (SIZE_T)opt_off);
    if (opt->Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) {
        return STATUS_INVALID_PARAMETER;
    }

    if (opt->SizeOfImage < PAGE_SIZE || opt->SizeOfImage > PE32_MAX_IMAGE_SIZE) {
        return STATUS_INVALID_PARAMETER;
    }
    if (opt->SizeOfHeaders == 0 ||
        opt->SizeOfHeaders > opt->SizeOfImage ||
        (uint64_t)opt->SizeOfHeaders > (uint64_t)raw_size) {
        return STATUS_INVALID_PARAMETER;
    }
    if (fh->NumberOfSections > PE32_MAX_SECTIONS) {
        return STATUS_INVALID_PARAMETER;
    }

    /* Validate NumberOfRvaAndSizes and all present DataDirectory ranges against SizeOfImage */
    uint32_t num_dirs = opt->NumberOfRvaAndSizes;
    if (num_dirs > IMAGE_NUMBEROF_DIRECTORY_ENTRIES) {
        num_dirs = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    }
    if (!pe32_table_ok((SIZE_T)opt_size, (SIZE_T)min_opt, num_dirs, sizeof(IMAGE_DATA_DIRECTORY))) {
        return STATUS_INVALID_PARAMETER;
    }
    uint32_t reloc_rva = 0, reloc_size = 0;
    for (uint32_t d = 0; d < num_dirs; ++d) {
        uint32_t drva = opt->DataDirectory[d].VirtualAddress;
        uint32_t dsz  = opt->DataDirectory[d].Size;
        if (drva != 0 || dsz != 0) {
            if (drva == 0 || !pe32_range_ok((uint64_t)opt->SizeOfImage, (uint64_t)drva, (uint64_t)dsz)) {
                return STATUS_INVALID_PARAMETER;
            }
        }
        if (d == IMAGE_DIRECTORY_ENTRY_BASERELOC) {
            reloc_rva  = drva;
            reloc_size = dsz;
        }
    }

    /* Validate the complete section-header table against raw_size before traversing */
    uint64_t sec_off = opt_off + opt_size;
    if (!pe32_table_ok(raw_size, (SIZE_T)sec_off, fh->NumberOfSections, sizeof(IMAGE_SECTION_HEADER))) {
        return STATUS_INVALID_PARAMETER;
    }
    const IMAGE_SECTION_HEADER *sec = (const IMAGE_SECTION_HEADER *)(raw_pe + (SIZE_T)sec_off);

    BOOLEAN is_dll = ((fh->Characteristics & 0x2000U) != 0) ? TRUE : FALSE;
    if ((!is_dll || opt->AddressOfEntryPoint != 0) && opt->AddressOfEntryPoint >= opt->SizeOfImage) {
        return STATUS_INVALID_PARAMETER;
    }

    uint64_t hdr_end_aligned = ((uint64_t)opt->SizeOfHeaders + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    BOOLEAN entry_in_exec = FALSE;
    for (USHORT i = 0; i < fh->NumberOfSections; ++i) {
        uint64_t va   = sec[i].VirtualAddress;
        uint64_t vsz  = sec[i].VirtualSize;
        uint64_t rsz  = sec[i].SizeOfRawData;
        uint64_t rptr = sec[i].PointerToRawData;
        uint64_t span = (vsz > rsz) ? vsz : rsz;

        if ((sec[i].Characteristics & (IMAGE_SCN_MEM_WRITE | IMAGE_SCN_MEM_EXECUTE)) ==
            (IMAGE_SCN_MEM_WRITE | IMAGE_SCN_MEM_EXECUTE)) {
            return STATUS_INVALID_PARAMETER;
        }
        if (va < hdr_end_aligned || !pe32_range_ok((uint64_t)opt->SizeOfImage, va, span)) {
            return STATUS_INVALID_PARAMETER;
        }
        if (rsz > 0 && !pe32_range_ok((uint64_t)raw_size, rptr, rsz)) {
            return STATUS_INVALID_PARAMETER;
        }
        if (span > 0) {
            uint64_t s_pg_start = va & ~(PAGE_SIZE - 1ULL);
            uint64_t s_pg_end   = (va + span + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
            for (USHORT prev = 0; prev < i; ++prev) {
                uint64_t p_span = (sec[prev].VirtualSize > sec[prev].SizeOfRawData)
                                ? sec[prev].VirtualSize : sec[prev].SizeOfRawData;
                if (p_span == 0) continue;
                uint64_t p_pg_start = (uint64_t)sec[prev].VirtualAddress & ~(PAGE_SIZE - 1ULL);
                uint64_t p_pg_end   = ((uint64_t)sec[prev].VirtualAddress + p_span + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
                if (s_pg_start < p_pg_end && p_pg_start < s_pg_end) {
                    return STATUS_INVALID_PARAMETER;
                }
            }
        }
        if (opt->AddressOfEntryPoint >= va && opt->AddressOfEntryPoint < va + span &&
            (sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0) {
            entry_in_exec = TRUE;
        }
    }
    if ((!is_dll || opt->AddressOfEntryPoint != 0) && !entry_in_exec) {
        return STATUS_INVALID_PARAMETER;
    }

    if (verify_checksum && opt->CheckSum != 0) {
        ULONG computed = PeComputeChecksum(raw_pe, raw_size);
        if (computed != opt->CheckSum) {
            return STATUS_IMAGE_CHECKSUM_MISMATCH;
        }
    }

    ULONG target_base = (preferred_override != 0) ? preferred_override : opt->ImageBase;
    SIZE_T image_size = opt->SizeOfImage;

    /* Allocate and commit user virtual address range for the PE image */
    NTSTATUS st = MmAllocateVirtualMemory(vad_head, &target_base, &image_size,
                                          MEM_COMMIT | MEM_RESERVE,
                                          PAGE_READWRITE);
    if (st == STATUS_CONFLICTING_ADDRESSES && preferred_override == 0) {
        /* Try automatic relocation at a free user VA */
        target_base = 0;
        image_size  = opt->SizeOfImage;
        st = MmAllocateVirtualMemory(vad_head, &target_base, &image_size,
                                     MEM_COMMIT | MEM_RESERVE,
                                     PAGE_READWRITE);
    }
    if (!NT_SUCCESS(st)) {
        return st;
    }
    if (image_size < opt->SizeOfImage) {
        MmFreeVirtualMemory(vad_head, target_base);
        return STATUS_NO_MEMORY;
    }

    /* Copy validated PE headers */
    mem_copy((uint8_t *)(uintptr_t)target_base, raw_pe, opt->SizeOfHeaders);

    /* Copy validated sections (MmAllocateVirtualMemory already zero-filled .bss) */
    for (USHORT i = 0; i < fh->NumberOfSections; ++i) {
        if (sec[i].SizeOfRawData > 0) {
            mem_copy((uint8_t *)(uintptr_t)(target_base + sec[i].VirtualAddress),
                     raw_pe + sec[i].PointerToRawData,
                     sec[i].SizeOfRawData);
        }
    }

    /* Validate and apply base relocations */
    st = apply_base_relocations(target_base, opt->SizeOfImage, opt->ImageBase, reloc_rva, reloc_size);
    if (!NT_SUCCESS(st)) {
        MmFreeVirtualMemory(vad_head, target_base);
        return st;
    }

    /* Apply final per-section protections: headers RO, exec RX (RO PTE on non-PAE), write RW, else RO */
    st = MmProtectVirtualMemory(vad_head, target_base, opt->SizeOfHeaders, PAGE_READONLY);
    if (!NT_SUCCESS(st)) {
        MmFreeVirtualMemory(vad_head, target_base);
        return st;
    }
    for (USHORT i = 0; i < fh->NumberOfSections; ++i) {
        uint64_t span = (sec[i].VirtualSize > sec[i].SizeOfRawData)
                      ? sec[i].VirtualSize : sec[i].SizeOfRawData;
        if (span == 0) continue;
        ULONG prot = PAGE_READONLY;
        if ((sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0) {
            prot = PAGE_EXECUTE_READ;
        } else if ((sec[i].Characteristics & IMAGE_SCN_MEM_WRITE) != 0) {
            prot = PAGE_READWRITE;
        }
        st = MmProtectVirtualMemory(vad_head, target_base + sec[i].VirtualAddress, (SIZE_T)span, prot);
        if (!NT_SUCCESS(st)) {
            MmFreeVirtualMemory(vad_head, target_base);
            return st;
        }
    }

    out_info->ImageBase     = target_base;
    out_info->PreferredBase = opt->ImageBase;
    out_info->EntryPoint    = target_base + opt->AddressOfEntryPoint;
    out_info->SizeOfImage   = (ULONG)image_size;
    out_info->Subsystem     = opt->Subsystem;
    out_info->SectionCount  = fh->NumberOfSections;
    return STATUS_SUCCESS;
}

PVOID PeGetExportAddress(ULONG image_base, PCSTR export_name) {
    if (image_base == 0 || !export_name) {
        return NULL;
    }
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)(uintptr_t)image_base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE ||
        dos->e_lfanew < (int32_t)sizeof(IMAGE_DOS_HEADER) ||
        dos->e_lfanew > 0x10000) {
        return NULL;
    }
    const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(uintptr_t)(image_base + (ULONG)dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) {
        return NULL;
    }
    uint64_t img_sz = nt->OptionalHeader.SizeOfImage;
    if (img_sz < PAGE_SIZE || img_sz > PE32_MAX_IMAGE_SIZE) {
        return NULL;
    }

    const IMAGE_DATA_DIRECTORY *exp_dir =
        &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (exp_dir->VirtualAddress == 0 || exp_dir->Size < sizeof(IMAGE_EXPORT_DIRECTORY) ||
        !pe32_range_ok(img_sz, exp_dir->VirtualAddress, exp_dir->Size)) {
        return NULL;
    }

    const IMAGE_EXPORT_DIRECTORY *exp =
        (const IMAGE_EXPORT_DIRECTORY *)(uintptr_t)(image_base + exp_dir->VirtualAddress);
    if (!pe32_table_ok((SIZE_T)img_sz, (SIZE_T)exp->AddressOfFunctions, exp->NumberOfFunctions, sizeof(uint32_t)) ||
        !pe32_table_ok((SIZE_T)img_sz, (SIZE_T)exp->AddressOfNames, exp->NumberOfNames, sizeof(uint32_t)) ||
        !pe32_table_ok((SIZE_T)img_sz, (SIZE_T)exp->AddressOfNameOrdinals, exp->NumberOfNames, sizeof(uint16_t))) {
        return NULL;
    }

    const uint32_t *names     = (const uint32_t *)(uintptr_t)(image_base + exp->AddressOfNames);
    const uint16_t *ordinals  = (const uint16_t *)(uintptr_t)(image_base + exp->AddressOfNameOrdinals);
    const uint32_t *functions = (const uint32_t *)(uintptr_t)(image_base + exp->AddressOfFunctions);

    for (uint32_t i = 0; i < exp->NumberOfNames; ++i) {
        if (names[i] >= img_sz) return NULL;
        PCSTR name = (PCSTR)(uintptr_t)(image_base + names[i]);
        if (str_eq(name, export_name)) {
            uint16_t ord_idx = ordinals[i];
            if (ord_idx < exp->NumberOfFunctions &&
                functions[ord_idx] != 0 &&
                functions[ord_idx] < img_sz) {
                return (PVOID)(uintptr_t)(image_base + functions[ord_idx]);
            }
        }
    }
    return NULL;
}
