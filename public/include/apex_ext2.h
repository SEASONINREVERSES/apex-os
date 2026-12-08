#ifndef APEX_EXT2_H
#define APEX_EXT2_H

#include "apex_types.h"

/* ============================================================================
 * Apex OS Milestone 34 - 64-Bit Block Device & Writable ext2 Rev 1 Interface
 * Clean-room MIT implementation (reference: Linux ext2 rev 1 + ReactOS ext2)
 * ============================================================================ */

#define EXT2_SUPER_MAGIC               0xEF53U
#define EXT2_SUPER_OFFSET              1024U
#define EXT2_ROOT_INO                  2U
#define EXT2_GOOD_OLD_FIRST_INO        11U
#define EXT2_GOOD_OLD_INODE_SIZE       128U
#define EXT2_DYNAMIC_REV               1U

#define EXT2_VALID_FS                  0x0001U
#define EXT2_ERROR_FS                  0x0002U
#define EXT2_ERRORS_CONTINUE           1U

/* Feature flags */
#define EXT2_FEATURE_RO_COMPAT_SPARSE_SUPER  0x0001U
#define EXT2_FEATURE_RO_COMPAT_LARGE_FILE    0x0002U
#define EXT2_FEATURE_RO_COMPAT_SUPPORTED     (EXT2_FEATURE_RO_COMPAT_SPARSE_SUPER | EXT2_FEATURE_RO_COMPAT_LARGE_FILE)

#define EXT2_FEATURE_INCOMPAT_FILETYPE       0x0002U
#define EXT2_FEATURE_INCOMPAT_SUPPORTED      (EXT2_FEATURE_INCOMPAT_FILETYPE)

/* Inode modes */
#define EXT2_S_IFMT                    0xF000U
#define EXT2_S_IFREG                   0x8000U
#define EXT2_S_IFDIR                   0x4000U

/* Directory entry file types */
#define EXT2_FT_UNKNOWN                0U
#define EXT2_FT_REG_FILE               1U
#define EXT2_FT_DIR                    2U

/* Block pointers in inode */
#define EXT2_NDIR_BLOCKS               12U
#define EXT2_IND_BLOCK                 12U
#define EXT2_DIND_BLOCK                13U
#define EXT2_TIND_BLOCK                14U
#define EXT2_N_BLOCKS                  15U

#define EXT2_NAME_MAX                  255U
#define EXT2_MAX_BLOCK_SIZE            4096U

#ifndef STATUS_INSUFFICIENT_RESOURCES
#define STATUS_INSUFFICIENT_RESOURCES  ((NTSTATUS)0xC000009AU)
#endif
#ifndef STATUS_NOT_SUPPORTED
#define STATUS_NOT_SUPPORTED           ((NTSTATUS)0xC00000BBU)
#endif
#ifndef STATUS_UNRECOGNIZED_VOLUME
#define STATUS_UNRECOGNIZED_VOLUME     ((NTSTATUS)0xC000014FU)
#endif
#ifndef STATUS_IO_DEVICE_ERROR
#define STATUS_IO_DEVICE_ERROR         ((NTSTATUS)0xC0000185U)
#endif
#ifndef STATUS_MEDIA_WRITE_PROTECTED
#define STATUS_MEDIA_WRITE_PROTECTED   ((NTSTATUS)0xC00000A2U)
#endif
#ifndef STATUS_DIRECTORY_NOT_EMPTY
#define STATUS_DIRECTORY_NOT_EMPTY     ((NTSTATUS)0xC0000101L)
#endif
#ifndef STATUS_OBJECT_NAME_COLLISION
#define STATUS_OBJECT_NAME_COLLISION   ((NTSTATUS)0xC0000035U)
#endif
#ifndef STATUS_DISK_FULL
#define STATUS_DISK_FULL               ((NTSTATUS)0xC000007FU)
#endif
#ifndef STATUS_NOT_A_DIRECTORY
#define STATUS_NOT_A_DIRECTORY         ((NTSTATUS)0xC0000103L)
#endif
#ifndef STATUS_FILE_IS_A_DIRECTORY
#define STATUS_FILE_IS_A_DIRECTORY     ((NTSTATUS)0xC00000BAL)
#endif

/* ============================================================================
 * 64-Bit Block Device Abstraction (shared by storage drivers & filesystems)
 * ============================================================================ */
typedef struct _APEX_BLOCK_DEV APEX_BLOCK_DEV;

typedef NTSTATUS (*APEX_BDEV_READ_FN)(
    APEX_BLOCK_DEV *dev,
    uint64_t lba,
    uint32_t sector_count,
    void *buffer
);

typedef NTSTATUS (*APEX_BDEV_WRITE_FN)(
    APEX_BLOCK_DEV *dev,
    uint64_t lba,
    uint32_t sector_count,
    const void *buffer
);

typedef NTSTATUS (*APEX_BDEV_FLUSH_FN)(APEX_BLOCK_DEV *dev);

struct _APEX_BLOCK_DEV {
    uint64_t           SectorCount;
    uint32_t           SectorSize;
    BOOLEAN            ReadOnly;
    void              *Context;
    APEX_BDEV_READ_FN  ReadSectors;
    APEX_BDEV_WRITE_FN WriteSectors;
    APEX_BDEV_FLUSH_FN Flush;
    /* Instrumentation & fault-injection counters */
    uint64_t           ReadOps;
    uint64_t           WriteOps;
    uint64_t           FlushOps;
    BOOLEAN            FaultEnabled;
    uint32_t           FailAfterWrites;
};

/* ============================================================================
 * On-Disk ext2 Rev 1 Structures (strict little-endian packed layouts)
 * ============================================================================ */
typedef struct __attribute__((packed)) _EXT2_SUPER_BLOCK {
    uint32_t s_inodes_count;
    uint32_t s_blocks_count;
    uint32_t s_r_blocks_count;
    uint32_t s_free_blocks_count;
    uint32_t s_free_inodes_count;
    uint32_t s_first_data_block;
    uint32_t s_log_block_size;
    uint32_t s_log_frag_size;
    uint32_t s_blocks_per_group;
    uint32_t s_frags_per_group;
    uint32_t s_inodes_per_group;
    uint32_t s_mtime;
    uint32_t s_wtime;
    uint16_t s_mnt_count;
    uint16_t s_max_mnt_count;
    uint16_t s_magic;
    uint16_t s_state;
    uint16_t s_errors;
    uint16_t s_minor_rev_level;
    uint32_t s_lastcheck;
    uint32_t s_checkinterval;
    uint32_t s_creator_os;
    uint32_t s_rev_level;
    uint16_t s_def_resuid;
    uint16_t s_def_resgid;
    /* EXT2_DYNAMIC_REV fields */
    uint32_t s_first_ino;
    uint16_t s_inode_size;
    uint16_t s_block_group_nr;
    uint32_t s_feature_compat;
    uint32_t s_feature_incompat;
    uint32_t s_feature_ro_compat;
    uint8_t  s_uuid[16];
    char     s_volume_name[16];
    char     s_last_mounted[64];
    uint32_t s_algo_bitmap;
    uint8_t  s_prealloc_blocks;
    uint8_t  s_prealloc_dir_blocks;
    uint16_t s_padding1;
    uint8_t  s_reserved[816];
} EXT2_SUPER_BLOCK;

typedef struct __attribute__((packed)) _EXT2_GROUP_DESC {
    uint32_t bg_block_bitmap;
    uint32_t bg_inode_bitmap;
    uint32_t bg_inode_table;
    uint16_t bg_free_blocks_count;
    uint16_t bg_free_inodes_count;
    uint16_t bg_used_dirs_count;
    uint16_t bg_pad;
    uint32_t bg_reserved[3];
} EXT2_GROUP_DESC;

typedef struct __attribute__((packed)) _EXT2_INODE {
    uint16_t i_mode;
    uint16_t i_uid;
    uint32_t i_size;
    uint32_t i_atime;
    uint32_t i_ctime;
    uint32_t i_mtime;
    uint32_t i_dtime;
    uint16_t i_gid;
    uint16_t i_links_count;
    uint32_t i_blocks;
    uint32_t i_flags;
    uint32_t i_osd1;
    uint32_t i_block[EXT2_N_BLOCKS];
    uint32_t i_generation;
    uint32_t i_file_acl;
    uint32_t i_dir_acl; /* i_size_high for regular files in rev 1 */
    uint32_t i_faddr;
    uint8_t  i_osd2[12];
} EXT2_INODE;

typedef struct __attribute__((packed)) _EXT2_DIR_ENTRY_2 {
    uint32_t inode;
    uint16_t rec_len;
    uint8_t  name_len;
    uint8_t  file_type;
    char     name[];
} EXT2_DIR_ENTRY_2;

/* ============================================================================
 * Mounted Volume, Stat & Directory Enumeration Types
 * ============================================================================ */
typedef struct _EXT2_VOLUME {
    APEX_BLOCK_DEV  *BlockDev;
    EXT2_SUPER_BLOCK Super;
    EXT2_GROUP_DESC *Groups;
    uint32_t         BlockSize;
    uint32_t         SectorsPerBlock;
    uint32_t         InodeSize;
    uint32_t         GroupCount;
    uint32_t         PtrsPerBlock;
    BOOLEAN          Mounted;
    BOOLEAN          ReadOnly;
    BOOLEAN          SuperDirty;
    BOOLEAN          GroupsDirty;
} EXT2_VOLUME;

typedef struct _EXT2_STAT {
    uint32_t InodeNum;
    uint16_t Mode;
    uint16_t LinksCount;
    uint64_t Size;
    uint32_t Blocks512;
} EXT2_STAT;

typedef struct _EXT2_DIRENT {
    uint32_t InodeNum;
    uint8_t  FileType;
    char     Name[EXT2_NAME_MAX + 1U];
} EXT2_DIRENT;

/* ============================================================================
 * Public API
 * ============================================================================ */
NTSTATUS Ext2Format(APEX_BLOCK_DEV *bdev, uint32_t block_size, const char *volume_name);
NTSTATUS Ext2Mount(EXT2_VOLUME *vol, APEX_BLOCK_DEV *bdev, BOOLEAN read_only);
NTSTATUS Ext2Sync(EXT2_VOLUME *vol);
NTSTATUS Ext2Unmount(EXT2_VOLUME *vol);

NTSTATUS Ext2Lookup(EXT2_VOLUME *vol, const char *path, uint32_t *out_ino);
NTSTATUS Ext2Stat(EXT2_VOLUME *vol, uint32_t ino, EXT2_STAT *out_stat);
NTSTATUS Ext2CreateFile(EXT2_VOLUME *vol, const char *path, uint16_t perms, uint32_t *out_ino);
NTSTATUS Ext2Mkdir(EXT2_VOLUME *vol, const char *path, uint16_t perms, uint32_t *out_ino);
NTSTATUS Ext2Unlink(EXT2_VOLUME *vol, const char *path);
NTSTATUS Ext2Rmdir(EXT2_VOLUME *vol, const char *path);

NTSTATUS Ext2Read(EXT2_VOLUME *vol, uint32_t ino, uint64_t offset, void *buf, uint32_t len, uint32_t *out_read);
NTSTATUS Ext2Write(EXT2_VOLUME *vol, uint32_t ino, uint64_t offset, const void *buf, uint32_t len, uint32_t *out_written);
NTSTATUS Ext2Truncate(EXT2_VOLUME *vol, uint32_t ino, uint64_t new_size);
NTSTATUS Ext2ReadDir(EXT2_VOLUME *vol, uint32_t dir_ino, EXT2_DIRENT *out_entries, uint32_t max_entries, uint32_t *out_count);

/* Kernel M34 self-test entrypoint */
BOOLEAN M34RunKernelSelfTest(void);

#endif /* APEX_EXT2_H */
