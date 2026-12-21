#ifndef APEX_ISO9660_H
#define APEX_ISO9660_H

#include "apex_types.h"
#include "apex_io.h"

#define ISO9660_SECTOR_SIZE 2048U

typedef NTSTATUS (*ISO9660_READ_BLOCK_FN)(void *ctx, uint32_t lba, void *buf2048);

typedef struct _ISO9660_VOLUME_INFO {
    BOOLEAN  Mounted;
    uint32_t VolumeBlocks;
    uint32_t LogicalBlockSize;
    uint32_t RootExtentLba;
    uint32_t RootDataLen;
    char     VolumeId[33];
} ISO9660_VOLUME_INFO;

NTSTATUS Iso9660Mount(ISO9660_READ_BLOCK_FN read_fn, void *ctx);
NTSTATUS Iso9660MountAtapi(void);
void     Iso9660Unmount(void);
BOOLEAN  Iso9660IsMounted(void);
const ISO9660_VOLUME_INFO *Iso9660GetVolumeInfo(void);

NTSTATUS Iso9660GetAttributes(PCSTR path, ULONG *out_attr, ULONG *out_size);
NTSTATUS Iso9660EnumDirectory(PCSTR dir_path, PCSTR pattern,
                              FAT32_ENUM_ENTRY *out_entries, ULONG max_entries,
                              ULONG *out_count);
NTSTATUS Iso9660ReadWholeFile(PCSTR path, uint8_t **out_buf, SIZE_T *out_size);

#endif /* APEX_ISO9660_H */
