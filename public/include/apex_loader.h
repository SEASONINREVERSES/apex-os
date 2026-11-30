#ifndef APEX_LOADER_H
#define APEX_LOADER_H

#include "apex_types.h"

/* Multiboot v1 constants */
#define MULTIBOOT_BOOTLOADER_MAGIC 0x2BADB002U
#define MULTIBOOT_INFO_FLAG_MEM    (1U << 0)
#define MULTIBOOT_INFO_FLAG_CMD    (1U << 2)
#define MULTIBOOT_INFO_FLAG_MMAP   (1U << 6)

typedef struct __attribute__((packed)) _MULTIBOOT_MMAP_ENTRY {
    uint32_t Size;
    uint64_t BaseAddr;
    uint64_t Length;
    uint32_t Type;
} MULTIBOOT_MMAP_ENTRY, *PMULTIBOOT_MMAP_ENTRY;

typedef struct __attribute__((packed)) _MULTIBOOT_INFO {
    uint32_t Flags;
    uint32_t MemLower;
    uint32_t MemUpper;
    uint32_t BootDevice;
    uint32_t Cmdline;
    uint32_t ModsCount;
    uint32_t ModsAddr;
    uint32_t Syms[4];
    uint32_t MmapLength;
    uint32_t MmapAddr;
} MULTIBOOT_INFO, *PMULTIBOOT_INFO;

/* Phase 13D: Firmware-agnostic boot handoff types (Multiboot + UEFI/GOP) */
typedef enum _APEX_FIRMWARE_TYPE {
    ApexFirmwareUnknown   = 0,
    ApexFirmwareMultiboot = 1,
    ApexFirmwareUefiGop   = 2
} APEX_FIRMWARE_TYPE;

typedef struct _APEX_BOOT_FRAMEBUFFER {
    uint64_t PhysBase;
    uint32_t Width;
    uint32_t Height;
    uint32_t Pitch;
    uint32_t Bpp;
} APEX_BOOT_FRAMEBUFFER, *PAPEX_BOOT_FRAMEBUFFER;

typedef struct _APEX_UEFI_MEM_RANGE {
    uint64_t PhysStart;
    uint64_t NumberOfPages;
    uint32_t EfiType;
} APEX_UEFI_MEM_RANGE;

/* Firmware Memory Descriptor Categories (Contract Section 12.3) */
typedef enum _TYPE_OF_MEMORY {
    LoaderExceptionBlock = 0,
    LoaderSystemBlock,
    LoaderFree,
    LoaderBad,
    LoaderLoadedProgram,
    LoaderFirmwareTemporary,
    LoaderFirmwarePermanent,
    LoaderOsloaderHeap,
    LoaderOsloaderStack,
    LoaderSystemCode,
    LoaderHalCode,
    LoaderBootDriver,
    LoaderRegistryData,
    LoaderNlsData,
    LoaderSpecialMemory,
    LoaderMaximum
} TYPE_OF_MEMORY;

typedef struct _MEMORY_ALLOCATION_DESCRIPTOR {
    LIST_ENTRY     ListEntry;
    TYPE_OF_MEMORY MemoryType;
    ULONG          BasePage;
    ULONG          PageCount;
} MEMORY_ALLOCATION_DESCRIPTOR, *PMEMORY_ALLOCATION_DESCRIPTOR;

typedef struct _LDR_DATA_TABLE_ENTRY {
    LIST_ENTRY     InLoadOrderLinks;
    LIST_ENTRY     InMemoryOrderLinks;
    LIST_ENTRY     InInitializationOrderLinks;
    PVOID          DllBase;
    PVOID          EntryPoint;
    ULONG          SizeOfImage;
    UNICODE_STRING FullDllName;
    UNICODE_STRING BaseDllName;
    ULONG          Flags;
    USHORT         LoadCount;
    USHORT         TlsIndex;
    ULONG          TimeDateStamp;
} LDR_DATA_TABLE_ENTRY, *PLDR_DATA_TABLE_ENTRY;

typedef struct _LOADER_PARAMETER_EXTENSION {
    ULONG                 Size;
    ULONG                 MajorVersion;
    ULONG                 MinorVersion;
    ULONG                 LoaderPagesSpanned;
    PVOID                 AcpiTable;
    APEX_FIRMWARE_TYPE    FirmwareType;
    APEX_BOOT_FRAMEBUFFER Framebuffer;
} LOADER_PARAMETER_EXTENSION, *PLOADER_PARAMETER_EXTENSION;

/* Stage-2 -> Kernel Handoff Contract (Contract Section 12.2) */
typedef struct _LOADER_PARAMETER_BLOCK {
    LIST_ENTRY                  LoadOrderListHead;
    LIST_ENTRY                  MemoryDescriptorListHead;
    LIST_ENTRY                  BootDriverListHead;
    ULONG                       KernelStack;
    ULONG                       Prcb;
    ULONG                       Process;
    ULONG                       Thread;
    ULONG                       RegistryLength;
    PVOID                       RegistryBase;
    PVOID                       ConfigurationRoot;
    PSTR                        ArcBootDeviceName;
    PSTR                        ArcHalDeviceName;
    PSTR                        LoadOptions;
    PVOID                       NlsData;
    PVOID                       ArcDiskInformation;
    PLOADER_PARAMETER_EXTENSION Extension;
} LOADER_PARAMETER_BLOCK, *PLOADER_PARAMETER_BLOCK;

/* Firmware-agnostic loader block builders */
PLOADER_PARAMETER_BLOCK BootInitLoaderBlockBase(ULONG kernel_stack_top,
                                                APEX_FIRMWARE_TYPE fw_type);
void BootAddMemoryDescriptor(TYPE_OF_MEMORY type, ULONG base_page, ULONG page_count);
void BootAttachFramebuffer(const APEX_BOOT_FRAMEBUFFER *fb);
void BootPopulateFromMultiboot(uint32_t multiboot_magic, uint32_t multiboot_info_phys);
void BootPopulateFromUefiGop(const APEX_UEFI_MEM_RANGE *ranges,
                             ULONG range_count,
                             const APEX_BOOT_FRAMEBUFFER *gop_fb,
                             PVOID acpi_rsdp);

#endif /* APEX_LOADER_H */
