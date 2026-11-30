#include "apex_types.h"
#include "apex_loader.h"
#include "apex_ke.h"

extern uint8_t __kernel_phys_start[];
extern uint8_t __kernel_phys_end[];

#define MAX_BOOT_MEM_DESCRIPTORS 64U

static LOADER_PARAMETER_BLOCK       g_LoaderBlock;
static LOADER_PARAMETER_EXTENSION   g_LoaderExt;
static MEMORY_ALLOCATION_DESCRIPTOR g_MemDescriptors[MAX_BOOT_MEM_DESCRIPTORS];
static ULONG                        g_MemDescriptorCount = 0;

static char g_BootDevice[]  = "multi(0)disk(0)rdisk(0)partition(1)";
static char g_HalDevice[]   = "multi(0)disk(0)rdisk(0)partition(1)";
static char g_LoadOptions[] = "/DEBUG /SERIAL=COM1";

/* =========================================================================
 * Firmware-Agnostic LOADER_PARAMETER_BLOCK Core
 * ========================================================================= */
void BootAddMemoryDescriptor(TYPE_OF_MEMORY type, ULONG base_page, ULONG page_count) {
    if (page_count == 0 || g_MemDescriptorCount >= MAX_BOOT_MEM_DESCRIPTORS) {
        return;
    }
    PMEMORY_ALLOCATION_DESCRIPTOR desc = &g_MemDescriptors[g_MemDescriptorCount++];
    desc->MemoryType = type;
    desc->BasePage   = base_page;
    desc->PageCount  = page_count;
    InsertTailList(&g_LoaderBlock.MemoryDescriptorListHead, &desc->ListEntry);
}

void BootAttachFramebuffer(const APEX_BOOT_FRAMEBUFFER *fb) {
    if (!fb) return;
    g_LoaderExt.Framebuffer = *fb;
}

PLOADER_PARAMETER_BLOCK BootInitLoaderBlockBase(ULONG kernel_stack_top,
                                                APEX_FIRMWARE_TYPE fw_type) {
    g_MemDescriptorCount = 0;

    InitializeListHead(&g_LoaderBlock.LoadOrderListHead);
    InitializeListHead(&g_LoaderBlock.MemoryDescriptorListHead);
    InitializeListHead(&g_LoaderBlock.BootDriverListHead);

    g_LoaderBlock.KernelStack       = kernel_stack_top;
    g_LoaderBlock.ArcBootDeviceName = g_BootDevice;
    g_LoaderBlock.ArcHalDeviceName  = g_HalDevice;
    g_LoaderBlock.LoadOptions       = g_LoadOptions;

    g_LoaderExt.Size                 = sizeof(LOADER_PARAMETER_EXTENSION);
    g_LoaderExt.MajorVersion         = 5;
    g_LoaderExt.MinorVersion         = 0;
    g_LoaderExt.LoaderPagesSpanned   = 0;
    g_LoaderExt.AcpiTable            = NULL;
    g_LoaderExt.FirmwareType         = fw_type;
    g_LoaderExt.Framebuffer.PhysBase = 0;
    g_LoaderExt.Framebuffer.Width    = 0;
    g_LoaderExt.Framebuffer.Height   = 0;
    g_LoaderExt.Framebuffer.Pitch    = 0;
    g_LoaderExt.Framebuffer.Bpp      = 0;
    g_LoaderBlock.Extension          = &g_LoaderExt;

    /* Reserve kernel image physical footprint */
    ULONG kstart_page = ((ULONG)(uintptr_t)__kernel_phys_start) >> PAGE_SHIFT;
    ULONG kend_page   = (((ULONG)(uintptr_t)__kernel_phys_end) + PAGE_SIZE - 1U) >> PAGE_SHIFT;
    BootAddMemoryDescriptor(LoaderSystemCode, kstart_page, kend_page - kstart_page);

    return &g_LoaderBlock;
}

/* =========================================================================
 * Adapter 1: Multiboot v1 Firmware Adapter
 * ========================================================================= */
static TYPE_OF_MEMORY classify_e820_type(uint32_t e820_type) {
    switch (e820_type) {
        case 1:  return LoaderFree;
        case 5:  return LoaderBad;
        case 3:  return LoaderFirmwareTemporary;  /* ACPI reclaimable */
        case 4:  return LoaderFirmwarePermanent;  /* ACPI NVS */
        default: return LoaderSpecialMemory;
    }
}

void BootPopulateFromMultiboot(uint32_t multiboot_magic, uint32_t multiboot_info_phys) {
    if (multiboot_magic == MULTIBOOT_BOOTLOADER_MAGIC && multiboot_info_phys < 0x00400000U) {
        const MULTIBOOT_INFO *mbi =
            (const MULTIBOOT_INFO *)(uintptr_t)(KERNEL_VA_BASE + multiboot_info_phys);

        if ((mbi->Flags & MULTIBOOT_INFO_FLAG_MMAP) && mbi->MmapAddr < 0x00400000U) {
            uint32_t offset = 0;
            while (offset < mbi->MmapLength) {
                const MULTIBOOT_MMAP_ENTRY *entry =
                    (const MULTIBOOT_MMAP_ENTRY *)(uintptr_t)(KERNEL_VA_BASE + mbi->MmapAddr + offset);

                if (entry->BaseAddr < 0x100000000ULL && entry->Length >= PAGE_SIZE) {
                    uint64_t end = entry->BaseAddr + entry->Length;
                    if (end > 0x100000000ULL) {
                        end = 0x100000000ULL;
                    }
                    ULONG base_pfn = (ULONG)((entry->BaseAddr + PAGE_SIZE - 1ULL) >> PAGE_SHIFT);
                    ULONG end_pfn  = (ULONG)(end >> PAGE_SHIFT);
                    if (end_pfn > base_pfn) {
                        BootAddMemoryDescriptor(classify_e820_type(entry->Type),
                                                base_pfn,
                                                end_pfn - base_pfn);
                    }
                }
                offset += entry->Size + sizeof(uint32_t);
            }
        } else if (mbi->Flags & MULTIBOOT_INFO_FLAG_MEM) {
            ULONG upper_pages = (mbi->MemUpper * 1024U) >> PAGE_SHIFT;
            BootAddMemoryDescriptor(LoaderFree, 256U, upper_pages);
        }
    } else {
        /* Safe fallback if booted without a Multiboot memory map (64 MiB default) */
        BootAddMemoryDescriptor(LoaderFree, 256U, (64U * 1024U * 1024U) >> PAGE_SHIFT);
    }
}

/* =========================================================================
 * Adapter 2: UEFI + GOP Handoff Adapter (clean slot for UEFI loader)
 * ========================================================================= */
static TYPE_OF_MEMORY classify_efi_type(uint32_t efi_type) {
    switch (efi_type) {
        case 7U:  return LoaderFree;               /* EfiConventionalMemory */
        case 1U:                                   /* EfiLoaderCode */
        case 2U:  return LoaderLoadedProgram;      /* EfiLoaderData */
        case 3U:                                   /* EfiBootServicesCode */
        case 4U:                                   /* EfiBootServicesData */
        case 9U:  return LoaderFirmwareTemporary;  /* EfiACPIReclaimMemory */
        case 5U:                                   /* EfiRuntimeServicesCode */
        case 6U:                                   /* EfiRuntimeServicesData */
        case 10U: return LoaderFirmwarePermanent;  /* EfiACPIMemoryNVS */
        default:  return LoaderSpecialMemory;
    }
}

void BootPopulateFromUefiGop(const APEX_UEFI_MEM_RANGE *ranges,
                             ULONG range_count,
                             const APEX_BOOT_FRAMEBUFFER *gop_fb,
                             PVOID acpi_rsdp) {
    g_LoaderExt.FirmwareType = ApexFirmwareUefiGop;
    g_LoaderExt.AcpiTable    = acpi_rsdp;
    if (gop_fb) {
        BootAttachFramebuffer(gop_fb);
    }
    if (!ranges) return;
    for (ULONG i = 0; i < range_count; ++i) {
        if (ranges[i].PhysStart < 0x100000000ULL && ranges[i].NumberOfPages > 0) {
            ULONG base_pfn = (ULONG)(ranges[i].PhysStart >> PAGE_SHIFT);
            ULONG pages    = (ULONG)ranges[i].NumberOfPages;
            BootAddMemoryDescriptor(classify_efi_type(ranges[i].EfiType), base_pfn, pages);
        }
    }
}

void BootPrepareLoaderBlock(uint32_t multiboot_magic,
                            uint32_t multiboot_info_phys,
                            uint32_t kernel_stack_top) {
    PLOADER_PARAMETER_BLOCK lpb =
        BootInitLoaderBlockBase(kernel_stack_top, ApexFirmwareMultiboot);
    BootPopulateFromMultiboot(multiboot_magic, multiboot_info_phys);
    KiSystemStartup(lpb);
}
