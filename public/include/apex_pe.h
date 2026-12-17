#ifndef APEX_PE_H
#define APEX_PE_H

#include "apex_types.h"

#define IMAGE_DOS_SIGNATURE          0x5A4DU     /* "MZ" */
#define IMAGE_NT_SIGNATURE           0x00004550U /* "PE\0\0" */
#define IMAGE_FILE_MACHINE_I386      0x014CU
#define IMAGE_NT_OPTIONAL_HDR32_MAGIC 0x010BU
#define IMAGE_FILE_RELOCS_STRIPPED    0x0001U

#define IMAGE_NUMBEROF_DIRECTORY_ENTRIES 16U
#define IMAGE_DIRECTORY_ENTRY_EXPORT     0U
#define IMAGE_DIRECTORY_ENTRY_IMPORT     1U
#define IMAGE_DIRECTORY_ENTRY_EXCEPTION  3U
#define IMAGE_DIRECTORY_ENTRY_BASERELOC  5U
#define IMAGE_DIRECTORY_ENTRY_TLS        9U

#define IMAGE_SCN_MEM_EXECUTE        0x20000000U
#define IMAGE_SCN_MEM_READ           0x40000000U
#define IMAGE_SCN_MEM_WRITE          0x80000000U

#define IMAGE_REL_BASED_ABSOLUTE     0U
#define IMAGE_REL_BASED_HIGHLOW      3U

#define IMAGE_SUBSYSTEM_NATIVE       1U

typedef struct __attribute__((packed)) _IMAGE_DOS_HEADER {
    uint16_t e_magic;
    uint16_t e_cblp;
    uint16_t e_cp;
    uint16_t e_crlc;
    uint16_t e_cparhdr;
    uint16_t e_minalloc;
    uint16_t e_maxalloc;
    uint16_t e_ss;
    uint16_t e_sp;
    uint16_t e_csum;
    uint16_t e_ip;
    uint16_t e_cs;
    uint16_t e_lfarlc;
    uint16_t e_ovno;
    uint16_t e_res[4];
    uint16_t e_oemid;
    uint16_t e_oeminfo;
    uint16_t e_res2[10];
    int32_t  e_lfanew;
} IMAGE_DOS_HEADER, *PIMAGE_DOS_HEADER;

typedef struct __attribute__((packed)) _IMAGE_FILE_HEADER {
    uint16_t Machine;
    uint16_t NumberOfSections;
    uint32_t TimeDateStamp;
    uint32_t PointerToSymbolTable;
    uint32_t NumberOfSymbols;
    uint16_t SizeOfOptionalHeader;
    uint16_t Characteristics;
} IMAGE_FILE_HEADER, *PIMAGE_FILE_HEADER;

typedef struct __attribute__((packed)) _IMAGE_DATA_DIRECTORY {
    uint32_t VirtualAddress;
    uint32_t Size;
} IMAGE_DATA_DIRECTORY, *PIMAGE_DATA_DIRECTORY;

typedef struct __attribute__((packed)) _IMAGE_OPTIONAL_HEADER32 {
    uint16_t Magic;
    uint8_t  MajorLinkerVersion;
    uint8_t  MinorLinkerVersion;
    uint32_t SizeOfCode;
    uint32_t SizeOfInitializedData;
    uint32_t SizeOfUninitializedData;
    uint32_t AddressOfEntryPoint;
    uint32_t BaseOfCode;
    uint32_t BaseOfData;
    uint32_t ImageBase;
    uint32_t SectionAlignment;
    uint32_t FileAlignment;
    uint16_t MajorOperatingSystemVersion;
    uint16_t MinorOperatingSystemVersion;
    uint16_t MajorImageVersion;
    uint16_t MinorImageVersion;
    uint16_t MajorSubsystemVersion;
    uint16_t MinorSubsystemVersion;
    uint32_t Win32VersionValue;
    uint32_t SizeOfImage;
    uint32_t SizeOfHeaders;
    uint32_t CheckSum;
    uint16_t Subsystem;
    uint16_t DllCharacteristics;
    uint32_t SizeOfStackReserve;
    uint32_t SizeOfStackCommit;
    uint32_t SizeOfHeapReserve;
    uint32_t SizeOfHeapCommit;
    uint32_t LoaderFlags;
    uint32_t NumberOfRvaAndSizes;
    IMAGE_DATA_DIRECTORY DataDirectory[IMAGE_NUMBEROF_DIRECTORY_ENTRIES];
} IMAGE_OPTIONAL_HEADER32, *PIMAGE_OPTIONAL_HEADER32;

typedef struct __attribute__((packed)) _IMAGE_NT_HEADERS32 {
    uint32_t                Signature;
    IMAGE_FILE_HEADER       FileHeader;
    IMAGE_OPTIONAL_HEADER32 OptionalHeader;
} IMAGE_NT_HEADERS32, *PIMAGE_NT_HEADERS32;

typedef struct __attribute__((packed)) _IMAGE_SECTION_HEADER {
    uint8_t  Name[8];
    uint32_t VirtualSize;
    uint32_t VirtualAddress;
    uint32_t SizeOfRawData;
    uint32_t PointerToRawData;
    uint32_t PointerToRelocations;
    uint32_t PointerToLinenumbers;
    uint16_t NumberOfRelocations;
    uint16_t NumberOfLinenumbers;
    uint32_t Characteristics;
} IMAGE_SECTION_HEADER, *PIMAGE_SECTION_HEADER;

typedef struct __attribute__((packed)) _IMAGE_BASE_RELOCATION {
    uint32_t VirtualAddress;
    uint32_t SizeOfBlock;
} IMAGE_BASE_RELOCATION, *PIMAGE_BASE_RELOCATION;

typedef struct __attribute__((packed)) _IMAGE_TLS_DIRECTORY64 {
    uint64_t StartAddressOfRawData;
    uint64_t EndAddressOfRawData;
    uint64_t AddressOfIndex;
    uint64_t AddressOfCallBacks;
    uint32_t SizeOfZeroFill;
    uint32_t Characteristics;
} IMAGE_TLS_DIRECTORY64, *PIMAGE_TLS_DIRECTORY64;

typedef struct __attribute__((packed)) _IMAGE_RUNTIME_FUNCTION_ENTRY {
    uint32_t BeginAddress;
    uint32_t EndAddress;
    uint32_t UnwindData;
} IMAGE_RUNTIME_FUNCTION_ENTRY, *PIMAGE_RUNTIME_FUNCTION_ENTRY;

typedef struct __attribute__((packed)) _IMAGE_EXPORT_DIRECTORY {
    uint32_t Characteristics;
    uint32_t TimeDateStamp;
    uint16_t MajorVersion;
    uint16_t MinorVersion;
    uint32_t Name;
    uint32_t Base;
    uint32_t NumberOfFunctions;
    uint32_t NumberOfNames;
    uint32_t AddressOfFunctions;
    uint32_t AddressOfNames;
    uint32_t AddressOfNameOrdinals;
} IMAGE_EXPORT_DIRECTORY, *PIMAGE_EXPORT_DIRECTORY;

typedef struct _PE_LOADED_IMAGE {
    ULONG  ImageBase;
    ULONG  PreferredBase;
    ULONG  EntryPoint;
    ULONG  SizeOfImage;
    USHORT Subsystem;
    USHORT SectionCount;
} PE_LOADED_IMAGE, *PPE_LOADED_IMAGE;

ULONG    PeComputeChecksum(const uint8_t *image_bytes, SIZE_T length);
NTSTATUS PeLoadImage(const uint8_t *raw_pe,
                     SIZE_T raw_size,
                     PLIST_ENTRY vad_head,
                     ULONG preferred_override,
                     BOOLEAN verify_checksum,
                     PPE_LOADED_IMAGE out_info);
PVOID    PeGetExportAddress(ULONG image_base, PCSTR export_name);

#endif /* APEX_PE_H */
