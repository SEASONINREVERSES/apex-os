#ifndef APEX_IO_H
#define APEX_IO_H

#include "apex_types.h"
#include "apex_ob.h"

/* IRP Major Function Codes (Contract Section 14.1 + M32 WDM extensions) */
#define IRP_MJ_CREATE                   0x00U
#define IRP_MJ_CLOSE                    0x02U
#define IRP_MJ_READ                     0x03U
#define IRP_MJ_WRITE                    0x04U
#define IRP_MJ_QUERY_INFORMATION        0x05U
#define IRP_MJ_SET_INFORMATION          0x06U
#define IRP_MJ_FILE_SYSTEM_CONTROL      0x0DU
#define IRP_MJ_DEVICE_CONTROL           0x0EU
#define IRP_MJ_SHUTDOWN                 0x10U
#define IRP_MJ_LOCK_CONTROL             0x11U
#define IRP_MJ_CLEANUP                  0x12U
#define IRP_MJ_POWER                    0x16U
#define IRP_MJ_PNP                      0x1BU
#define IRP_MJ_MAXIMUM_FUNCTION         0x1BU

/* IRP Minor Function Codes */
#define IRP_MN_MOUNT_VOLUME             0x01U

/* Device Object Buffering Flags (Contract Section 14.3) */
#define DO_BUFFERED_IO                  0x00000004U
#define DO_DIRECT_IO                    0x00000010U
#define DO_DEVICE_INITIALIZING          0x00000080U

/* File Object Flags */
#define FO_SYNCHRONOUS_IO               0x00000002U

/* IO_STACK_LOCATION Control Flags */
#define SL_PENDING_RETURNED             0x01U
#define SL_INVOKE_ON_CANCEL             0x20U
#define SL_INVOKE_ON_SUCCESS            0x40U
#define SL_INVOKE_ON_ERROR              0x80U

/* IRP Lifecycle State Tags (M32 double-completion & ownership guard) */
#define IRP_STATE_ALLOCATED             0x01U
#define IRP_STATE_IN_FLIGHT             0x02U
#define IRP_STATE_COMPLETED             0x03U
#define IRP_STATE_FREED                 0x04U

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
struct _FAST_IO_DISPATCH;

typedef struct _IO_STATUS_BLOCK {
    NTSTATUS  Status;
    ULONG_PTR Information;
} IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;

/* 64-bit Memory Descriptor List for Direct I/O (M32 upgraded PFN array) */
typedef struct _MDL {
    struct _MDL *Next;
    USHORT       Size;
    USHORT       MdlFlags;
    PVOID        StartVa;
    PVOID        MappedSystemVa;
    ULONG        ByteOffset;
    ULONG        ByteCount;
    ULONG        PfnCount;
    uint64_t     PhysAddr; /* First page physical address (compat + quick check) */
    uint64_t     PfnArray[1]; /* Flexible PFN array (PfnCount entries) */
} MDL, *PMDL;

typedef NTSTATUS (*PDRIVER_DISPATCH)(struct _DEVICE_OBJECT *DeviceObject, struct _IRP *Irp);
typedef NTSTATUS (*PIO_COMPLETION_ROUTINE)(struct _DEVICE_OBJECT *DeviceObject,
                                           struct _IRP *Irp,
                                           PVOID Context);
typedef void (*PDRIVER_CANCEL)(struct _DEVICE_OBJECT *DeviceObject, struct _IRP *Irp);
typedef void (*PDRIVER_UNLOAD)(struct _DRIVER_OBJECT *DriverObject);
typedef NTSTATUS (*PDRIVER_ADD_DEVICE)(struct _DRIVER_OBJECT *DriverObject,
                                       struct _DEVICE_OBJECT *PhysicalDeviceObject);
typedef NTSTATUS (*PDRIVER_INITIALIZE)(struct _DRIVER_OBJECT *DriverObject,
                                       PUNICODE_STRING RegistryPath);

/* Volume Parameter Block linking storage device to mounted filesystem */
typedef struct _VPB {
    USHORT                 Flags;
    struct _DEVICE_OBJECT *DeviceObject; /* Mounted FS Volume Device */
    struct _DEVICE_OBJECT *RealDevice;   /* Underlying Storage Device */
    char                   VolumeLabel[16];
} VPB, *PVPB;

typedef struct _DRIVER_OBJECT {
    PCSTR                     DriverName;
    struct _DEVICE_OBJECT    *DeviceObject;
    PDRIVER_UNLOAD            DriverUnload;
    PDRIVER_ADD_DEVICE        AddDevice;
    struct _FAST_IO_DISPATCH *FastIoDispatch;
    PDRIVER_DISPATCH          MajorFunction[IRP_MJ_MAXIMUM_FUNCTION + 1];
    LIST_ENTRY                DriverListEntry;
    BOOLEAN                   Loaded;
    BOOLEAN                   Unloading;
} DRIVER_OBJECT, *PDRIVER_OBJECT;

typedef struct _DEVICE_OBJECT {
    PDRIVER_OBJECT         DriverObject;
    struct _DEVICE_OBJECT *NextDevice;
    struct _DEVICE_OBJECT *AttachedDevice;
    PVPB                   Vpb;
    ULONG                  Flags;
    ULONG                  DeviceType;
    ULONG                  Characteristics;
    UCHAR                  StackSize;
    PCSTR                  DeviceName;
    char                   DeviceNameBuf[64];
    PVOID                  DeviceExtension;
    volatile LONG          ReferenceCount;
    LIST_ENTRY             DeviceListEntry;
} DEVICE_OBJECT, *PDEVICE_OBJECT;

typedef struct _FILE_OBJECT {
    PDEVICE_OBJECT DeviceObject;
    PVPB           Vpb;
    PVOID          FsContext;
    PVOID          FsContext2;
    PVOID          PrivateCacheMap;
    ULONG          Flags;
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
            ULONG Length;
            ULONG FileInformationClass;
        } QueryFile;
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

/* I/O Request Packet (Contract Section 14.2 + M32 cancel & ownership) */
typedef struct _IRP {
    PMDL               MdlAddress;
    union {
        PVOID          SystemBuffer;
        struct {
            PVOID      SystemBuffer;
        } AssociatedIrp;
    };
    PVOID              UserBuffer;
    IO_STATUS_BLOCK    IoStatus;
    UCHAR              StackCount;
    UCHAR              CurrentLocation;
    UCHAR              State;
    BOOLEAN            PendingReturned;
    BOOLEAN            Cancel;
    KIRQL              CancelIrql;
    PDRIVER_CANCEL     CancelRoutine;
    PKEVENT            UserEvent;
    PIO_STACK_LOCATION CurrentStackLocation;
    PIO_STACK_LOCATION StackLocations; /* Contiguous array of StackCount entries */
} IRP, *PIRP;

/* I/O Manager Core APIs */
void           IoInitializeManager(void);
PDRIVER_OBJECT IoCreateDriver(PCSTR name);
NTSTATUS       IoLoadDriver(PCSTR name, PDRIVER_INITIALIZE entry_fn, PDRIVER_OBJECT *out_driver);
NTSTATUS       IoUnloadDriver(PDRIVER_OBJECT driver);
NTSTATUS       IoCreateDevice(PDRIVER_OBJECT driver,
                              ULONG extension_size,
                              PCSTR device_name,
                              ULONG flags,
                              PDEVICE_OBJECT *out_device);
NTSTATUS       IoCreateDeviceWdm(PDRIVER_OBJECT driver,
                                 ULONG extension_size,
                                 PUNICODE_STRING device_name,
                                 ULONG device_type,
                                 ULONG device_characteristics,
                                 BOOLEAN exclusive,
                                 PDEVICE_OBJECT *out_device);
PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT source_device,
                                           PDEVICE_OBJECT target_device);
void           IoDetachDevice(PDEVICE_OBJECT target_device);
void           IoDeleteDevice(PDEVICE_OBJECT device_object);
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
void               IoCompleteRequestEx(PIRP irp, UCHAR priority_boost);
void               IoCompleteRequest(PIRP irp);
ULONG              IoGetDoubleCompleteRejectCount(void);
void               IoResetDoubleCompleteRejectCount(void);

/* M32 IRP Cancellation */
void           IoAcquireCancelSpinLock(KIRQL *out_irql);
void           IoReleaseCancelSpinLock(KIRQL old_irql);
PDRIVER_CANCEL IoSetCancelRoutine(PIRP irp, PDRIVER_CANCEL cancel_routine);
BOOLEAN        IoCancelIrp(PIRP irp);

/* Synchronous kernel helper for block/control I/O (M32 STATUS_PENDING safe) */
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
BOOLEAN  AtaSlaveProbe(PDISK_GEOMETRY out_geom);
NTSTATUS AtaSlaveReadSectors(ULONG lba, ULONG count, void *buf);
NTSTATUS AtaSlaveWriteSectors(ULONG lba, ULONG count, const void *buf);
NTSTATUS AtaMasterFlush(void);
NTSTATUS AtaSlaveFlush(void);

NTSTATUS Fat32DriverEntry(void);
struct _APEX_BLOCK_DEV;
NTSTATUS Fat32MountBlockDev(struct _APEX_BLOCK_DEV *bdev);
void     Fat32RestorePrimaryVolume(void);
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
    char     LongName[256];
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

/* Milestone 47: Read-only VFAT LFN lookup & streaming range reads */
#define FAT32_MAX_LFN_SEGMENT       255U
#define FAT32_MAX_LFN_DEPTH         16U

typedef struct _FAT32_READ_HANDLE {
    ULONG FirstCluster;
    ULONG FileSize;
    ULONG CurCluster;
    ULONG CurClusterIndex;
    ULONG ClusterBytes;
} FAT32_READ_HANDLE;

BOOLEAN  Fat32IsValidLfnSegment(PCSTR seg, SIZE_T len);
NTSTATUS Fat32OpenReadFile(PCSTR path, FAT32_READ_HANDLE *out_handle);
NTSTATUS Fat32ReadFileRange(FAT32_READ_HANDLE *handle, ULONG offset,
                            void *dst, ULONG length, ULONG *out_read);

#endif /* APEX_IO_H */
