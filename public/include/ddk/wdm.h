#ifndef APEX_DDK_WDM_H
#define APEX_DDK_WDM_H

/*
 * Minimal NT WDM compatibility shim for compiling unmodified ReactOS drivers
 * (e.g., third_party/imported/ros-null-drv/null.c) against Apex OS M32's
 * shared NT-oriented driver foundation.
 */

#include "apex_types.h"
#include "apex_ob.h"
#include "apex_io.h"
#include "apex_drv.h"

#define IN
#define OUT
#define OPTIONAL
#define VOID void
#define NTAPI
#define UNREFERENCED_PARAMETER(p) ((void)(p))

typedef ULONG *PULONG;

typedef union _LARGE_INTEGER {
    struct {
        ULONG LowPart;
        LONG  HighPart;
    };
    LONGLONG QuadPart;
} LARGE_INTEGER, *PLARGE_INTEGER;

/* Device types & characteristics */
#define FILE_DEVICE_NULL        0x00000015U
#define FILE_DEVICE_SECURE_OPEN 0x00000100U
#define IO_NO_INCREMENT         ((UCHAR)0)

/* File information classes */
typedef enum _FILE_INFORMATION_CLASS {
    FileDirectoryInformation = 1,
    FileBasicInformation     = 4,
    FileStandardInformation  = 5
} FILE_INFORMATION_CLASS;

typedef struct _FILE_STANDARD_INFORMATION {
    LARGE_INTEGER AllocationSize;
    LARGE_INTEGER EndOfFile;
    ULONG         NumberOfLinks;
    BOOLEAN       DeletePending;
    BOOLEAN       Directory;
} FILE_STANDARD_INFORMATION, *PFILE_STANDARD_INFORMATION;

/* Fast I/O dispatch table */
typedef BOOLEAN (*PFAST_IO_READ)(
    PFILE_OBJECT FileObject,
    PLARGE_INTEGER FileOffset,
    ULONG Length,
    BOOLEAN Wait,
    ULONG LockKey,
    PVOID Buffer,
    PIO_STATUS_BLOCK IoStatus,
    PDEVICE_OBJECT DeviceObject);

typedef BOOLEAN (*PFAST_IO_WRITE)(
    PFILE_OBJECT FileObject,
    PLARGE_INTEGER FileOffset,
    ULONG Length,
    BOOLEAN Wait,
    ULONG LockKey,
    PVOID Buffer,
    PIO_STATUS_BLOCK IoStatus,
    PDEVICE_OBJECT DeviceObject);

typedef struct _FAST_IO_DISPATCH {
    ULONG          SizeOfFastIoDispatch;
    PFAST_IO_READ  FastIoRead;
    PFAST_IO_WRITE FastIoWrite;
} FAST_IO_DISPATCH, *PFAST_IO_DISPATCH;

static inline void RtlZeroMemory(PVOID dst, SIZE_T len) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0; i < len; ++i) p[i] = 0;
}

static inline PVOID MmPageEntireDriver(PVOID addr) {
    return addr;
}

/* UTF-16LE constant UNICODE_STRING helper (works with -fshort-wchar or 16-bit WCHAR) */
#define RTL_CONSTANT_STRING(s) \
    { (USHORT)(sizeof(s) - sizeof((s)[0])), (USHORT)sizeof(s), (PWSTR)(s) }

/* Bridge WDM 7-arg IoCreateDevice & 2-arg IoCompleteRequest to Apex M32 I/O Manager */
#define IoCreateDevice(drv, ext_sz, dev_name, dev_type, dev_chars, excl, out_dev) \
    IoCreateDeviceWdm((drv), (ext_sz), (dev_name), (dev_type), (dev_chars), (excl), (out_dev))

#define IoCompleteRequest(irp, boost) \
    IoCompleteRequestEx((irp), (boost))

#endif /* APEX_DDK_WDM_H */
