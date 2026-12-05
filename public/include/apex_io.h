#ifndef APEX_IO_H
#define APEX_IO_H

#include "apex_types.h"
#include "apex_ob.h"

/* IRP Major Function Codes (Contract Section 14.1) */
#define IRP_MJ_CREATE                   0x00U
#define IRP_MJ_CLOSE                    0x02U
#define IRP_MJ_READ                     0x03U
#define IRP_MJ_WRITE                    0x04U
#define IRP_MJ_DEVICE_CONTROL           0x0EU
#define IRP_MJ_CLEANUP                  0x12U
#define IRP_MJ_FILE_SYSTEM_CONTROL      0x0DU
#define IRP_MJ_POWER                    0x16U
#define IRP_MJ_PNP                      0x1BU
#define IRP_MJ_MAXIMUM_FUNCTION         0x1BU

/* IRP Minor Function Codes */
#define IRP_MN_MOUNT_VOLUME             0x01U

/* Device Object Buffering Flags (Contract Section 14.3) */
#define DO_BUFFERED_IO                  0x00000004U
#define DO_DIRECT_IO                    0x00000010U
#define DO_DEVICE_INITIALIZING          0x00000080U

/* IO_STACK_LOCATION Control Flags */
#define SL_PENDING_RETURNED             0x01U
#define SL_INVOKE_ON_CANCEL             0x20U
#define SL_INVOKE_ON_SUCCESS            0x40U
#define SL_INVOKE_ON_ERROR              0x80U

/* Special completion return status (Contract Section 14.4) */
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016L)

/* Storage IOCTL codes */
#define IOCTL_DISK_GET_GEOMETRY         0x00070000U

typedef struct _DISK_GEOMETRY {
    ULONG BytesPerSector;
    ULONG TotalSectors;
    ULONG PartitionStartLba;
    ULONG PartitionSectorCount;
    char  Model[41];
} DISK_GEOMETRY, *PDISK_GEOMETRY;

struct _DRIVER_OBJECT;
struct _DEVICE_OBJECT;
struct _FILE_OBJECT;
struct _IRP;
struct _VPB;

typedef struct _IO_STATUS_BLOCK {
    NTSTATUS Status;
    ULONG    Information;
} IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;

/* Memory Descriptor List for Direct I/O (Contract Section 14.3) */
typedef struct _MDL {
    struct _MDL *Next;
    USHORT       Size;
    USHORT       MdlFlags;
    PVOID        StartVa;
    ULONG        ByteOffset;
    ULONG        ByteCount;
    ULONG        PhysAddr;
} MDL, *PMDL;

typedef NTSTATUS (*PDRIVER_DISPATCH)(struct _DEVICE_OBJECT *DeviceObject, struct _IRP *Irp);
typedef NTSTATUS (*PIO_COMPLETION_ROUTINE)(struct _DEVICE_OBJECT *DeviceObject,
                                           struct _IRP *Irp,
                                           PVOID Context);
typedef void (*PDRIVER_UNLOAD)(struct _DRIVER_OBJECT *DriverObject);
typedef NTSTATUS (*PDRIVER_ADD_DEVICE)(struct _DRIVER_OBJECT *DriverObject,
                                       struct _DEVICE_OBJECT *PhysicalDeviceObject);

/* Volume Parameter Block linking storage device to mounted filesystem */
typedef struct _VPB {
    USHORT                 Flags;
    struct _DEVICE_OBJECT *DeviceObject; /* Mounted FS Volume Device */
    struct _DEVICE_OBJECT *RealDevice;   /* Underlying Storage Device */
    char                   VolumeLabel[16];
} VPB, *PVPB;

typedef struct _DRIVER_OBJECT {
    PCSTR              DriverName;
    struct _DEVICE_OBJECT *DeviceObject;
    PDRIVER_UNLOAD     DriverUnload;
    PDRIVER_ADD_DEVICE AddDevice;
    PDRIVER_DISPATCH   MajorFunction[IRP_MJ_MAXIMUM_FUNCTION + 1];
    LIST_ENTRY         DriverListEntry;
} DRIVER_OBJECT, *PDRIVER_OBJECT;

typedef struct _DEVICE_OBJECT {
    PDRIVER_OBJECT         DriverObject;
    struct _DEVICE_OBJECT *NextDevice;
    struct _DEVICE_OBJECT *AttachedDevice;
    PVPB                   Vpb;
    ULONG                  Flags;
    UCHAR                  StackSize;
    PCSTR                  DeviceName;
    PVOID                  DeviceExtension;
    LIST_ENTRY             DeviceListEntry;
} DEVICE_OBJECT, *PDEVICE_OBJECT;

typedef struct _FILE_OBJECT {
    PDEVICE_OBJECT DeviceObject;
    PVPB           Vpb;
    PVOID          FsContext;
    PVOID          FsContext2;
    ULONGLONG      CurrentByteOffset;
    char           FileName[64];
} FILE_OBJECT, *PFILE_OBJECT;

typedef struct _IO_STACK_LOCATION {
    UCHAR                  MajorFunction;
    UCHAR                  MinorFunction;
    UCHAR                  Flags;
    UCHAR                  Control;
    union {
        struct {
            ULONG     Length;
            ULONGLONG ByteOffset;
        } Read;
        struct {
            ULONG     Length;
            ULONGLONG ByteOffset;
        } Write;
        struct {
            ULONG OutputBufferLength;
            ULONG InputBufferLength;
            ULONG IoControlCode;
        } DeviceIoControl;
    } Parameters;
    PDEVICE_OBJECT         DeviceObject;
    PFILE_OBJECT           FileObject;
    PIO_COMPLETION_ROUTINE CompletionRoutine;
    PVOID                  Context;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

/* I/O Request Packet (Contract Section 14.2) */
typedef struct _IRP {
    PMDL               MdlAddress;
    PVOID              SystemBuffer;
    PVOID              UserBuffer;
    IO_STATUS_BLOCK    IoStatus;
    UCHAR              StackCount;
    UCHAR              CurrentLocation;
    BOOLEAN            PendingReturned;
    BOOLEAN            Cancel;
    PIO_STACK_LOCATION CurrentStackLocation;
    PIO_STACK_LOCATION StackLocations; /* Contiguous array of StackCount entries */
} IRP, *PIRP;

/* I/O Manager Core APIs */
void           IoInitializeManager(void);
PDRIVER_OBJECT IoCreateDriver(PCSTR name);
NTSTATUS       IoCreateDevice(PDRIVER_OBJECT driver,
                              ULONG extension_size,
                              PCSTR device_name,
                              ULONG flags,
                              PDEVICE_OBJECT *out_device);
PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT source_device,
                                           PDEVICE_OBJECT target_device);
PDEVICE_OBJECT IoGetDeviceByName(PCSTR device_name);

PIRP               IoAllocateIrp(UCHAR stack_size);
void               IoFreeIrp(PIRP irp);
PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP irp);
PIO_STACK_LOCATION IoGetNextIrpStackLocation(PIRP irp);
void               IoSetCompletionRoutine(PIRP irp,
                                          PIO_COMPLETION_ROUTINE routine,
                                          PVOID context,
                                          BOOLEAN on_success,
                                          BOOLEAN on_error,
                                          BOOLEAN on_cancel);
void               IoMarkIrpPending(PIRP irp);
NTSTATUS           IoCallDriver(PDEVICE_OBJECT device, PIRP irp);
void               IoCompleteRequest(PIRP irp);

/* Synchronous kernel helper for block/control I/O */
NTSTATUS IoSynchronousRead(PDEVICE_OBJECT device,
                           ULONGLONG byte_offset,
                           PVOID buffer,
                           ULONG length,
                           ULONG *bytes_read);
NTSTATUS IoSynchronousWrite(PDEVICE_OBJECT device,
                            ULONGLONG byte_offset,
                            const void *buffer,
                            ULONG length,
                            ULONG *bytes_written);
NTSTATUS IoSynchronousDeviceControl(PDEVICE_OBJECT device,
                                    ULONG ioctl_code,
                                    PVOID out_buffer,
                                    ULONG out_length);
void     IoDumpDriversAndDevices(void);

/* Phase-3 Drivers */
NTSTATUS AtaDriverEntry(void);
void     AtaDumpDiskInfo(void);

NTSTATUS Fat32DriverEntry(void);
BOOLEAN  Fat32IsMounted(void);
NTSTATUS Fat32ListDirectory(PCSTR path);
NTSTATUS Fat32ReadWholeFile(PCSTR path, uint8_t **out_buffer, SIZE_T *out_size);
NTSTATUS Fat32WriteWholeFile(PCSTR path, const uint8_t *data, SIZE_T size, ULONG disposition);
void     Fat32InjectWriteFailure(ULONG countdown);

/* Milestone 25: Full-volume 8.3 namespace & directory operations */
#define FAT32_MAX_PATH_DEPTH        8U
#define FAT32_MOVE_REPLACE_EXISTING 0x00000001U
#define FAT32_MAX_WRITE_BYTES       (256U * 1024U)
#define FAT32_ATTR_DIRECTORY        0x10U
#define FAT32_ATTR_ARCHIVE          0x20U

typedef struct _FAT32_ENUM_ENTRY {
    char     Name[13];
    uint8_t  Attr;
    uint16_t Reserved;
    uint32_t FileSize;
} FAT32_ENUM_ENTRY;

NTSTATUS Fat32GetAttributes(PCSTR path, ULONG *out_attr, ULONG *out_size);
NTSTATUS Fat32CreateDirectory(PCSTR path);
NTSTATUS Fat32RemoveDirectory(PCSTR path);
NTSTATUS Fat32DeleteFile(PCSTR path);
NTSTATUS Fat32MovePath(PCSTR src_path, PCSTR dst_path, ULONG flags);
NTSTATUS Fat32EnumDirectory(PCSTR dir_path, PCSTR pattern,
                            FAT32_ENUM_ENTRY *out_entries, ULONG max_entries,
                            ULONG *out_count);
BOOLEAN  Fat32IsValid83Segment(PCSTR seg, SIZE_T len);
BOOLEAN  Fat32MatchWildcard(PCSTR pattern, PCSTR name);

#endif /* APEX_IO_H */
