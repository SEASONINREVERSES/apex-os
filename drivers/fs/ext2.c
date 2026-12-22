/* ============================================================================
 * Apex OS Milestone 34 - Writable ext2 Rev 1 Filesystem Driver (> 4 GiB files)
 * Clean-room MIT implementation (reference: Linux ext2 rev 1 & ReactOS ext2).
 * Supports 1K/2K/4K blocks, direct + single/double/triple indirect blocks,
 * sparse holes, 64-bit file sizes (EXT2_FEATURE_RO_COMPAT_LARGE_FILE),
 * directory hierarchy, unlink/rmdir, truncate, and write-fault safety.
 * ============================================================================ */

#include "apex_types.h"
#include "apex_ext2.h"

#ifdef APEX_HOST_BUILD
#include <stddef.h>
#include <string.h>
extern PVOID ExAllocatePoolWithTag(SIZE_T size, ULONG tag);
extern void  ExFreePoolWithTag(PVOID ptr, ULONG tag);
#else
#include "apex_ke.h"
#include "apex_mm.h"
#include "apex_drv.h"
#endif

#define EXT2_POOL_TAG 0x32747845U /* 'Ext2' */

static void ext2_memzero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0; i < n; ++i) p[i] = 0U;
}

static void ext2_memcpy(void *dst, const void *src, SIZE_T n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (SIZE_T i = 0; i < n; ++i) d[i] = s[i];
}

static uint32_t ext2_strlen(const char *s) {
    uint32_t n = 0U;
    if (!s) return 0U;
    while (s[n] != '\0') n++;
    return n;
}

static BOOLEAN ext2_streq_n(const char *a, uint32_t alen, const char *b, uint32_t blen) {
    if (alen != blen) return FALSE;
    for (uint32_t i = 0; i < alen; ++i) {
        if (a[i] != b[i]) return FALSE;
    }
    return TRUE;
}

/* ============================================================================
 * Low-Level Block Device Helpers
 * ============================================================================ */
static NTSTATUS bdev_read_bytes(APEX_BLOCK_DEV *bdev, uint64_t byte_off, uint32_t len, void *out) {
    if (!bdev || !bdev->ReadSectors || bdev->SectorSize == 0U) return STATUS_INVALID_PARAMETER;
    uint32_t ss = bdev->SectorSize;
    if ((byte_off % ss) == 0ULL && (len % ss) == 0U) {
        uint64_t lba = byte_off / ss;
        uint32_t cnt = len / ss;
        if (lba + cnt > bdev->SectorCount) return STATUS_INVALID_PARAMETER;
        bdev->ReadOps++;
        return bdev->ReadSectors(bdev, lba, cnt, out);
    }
    uint8_t sec[512];
    if (ss > sizeof(sec)) return STATUS_INVALID_PARAMETER;
    uint8_t *dst = (uint8_t *)out;
    uint32_t done = 0U;
    while (done < len) {
        uint64_t cur = byte_off + done;
        uint64_t lba = cur / ss;
        uint32_t off = (uint32_t)(cur % ss);
        uint32_t chunk = ss - off;
        if (chunk > len - done) chunk = len - done;
        if (lba >= bdev->SectorCount) return STATUS_INVALID_PARAMETER;
        bdev->ReadOps++;
        NTSTATUS st = bdev->ReadSectors(bdev, lba, 1U, sec);
        if (!NT_SUCCESS(st)) return st;
        ext2_memcpy(dst + done, sec + off, chunk);
        done += chunk;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS bdev_write_bytes(APEX_BLOCK_DEV *bdev, uint64_t byte_off, uint32_t len, const void *in) {
    if (!bdev || !bdev->WriteSectors || bdev->SectorSize == 0U) return STATUS_INVALID_PARAMETER;
    if (bdev->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    if (bdev->FaultEnabled) {
        if (bdev->FailAfterWrites == 0U) return STATUS_IO_DEVICE_ERROR;
        bdev->FailAfterWrites--;
    }
    uint32_t ss = bdev->SectorSize;
    if ((byte_off % ss) == 0ULL && (len % ss) == 0U) {
        uint64_t lba = byte_off / ss;
        uint32_t cnt = len / ss;
        if (lba + cnt > bdev->SectorCount) return STATUS_INVALID_PARAMETER;
        bdev->WriteOps++;
        return bdev->WriteSectors(bdev, lba, cnt, in);
    }
    uint8_t sec[512];
    if (ss > sizeof(sec)) return STATUS_INVALID_PARAMETER;
    const uint8_t *src = (const uint8_t *)in;
    uint32_t done = 0U;
    while (done < len) {
        uint64_t cur = byte_off + done;
        uint64_t lba = cur / ss;
        uint32_t off = (uint32_t)(cur % ss);
        uint32_t chunk = ss - off;
        if (chunk > len - done) chunk = len - done;
        if (lba >= bdev->SectorCount) return STATUS_INVALID_PARAMETER;
        if (off != 0U || chunk != ss) {
            bdev->ReadOps++;
            NTSTATUS st = bdev->ReadSectors(bdev, lba, 1U, sec);
            if (!NT_SUCCESS(st)) return st;
        }
        ext2_memcpy(sec + off, src + done, chunk);
        bdev->WriteOps++;
        NTSTATUS st = bdev->WriteSectors(bdev, lba, 1U, sec);
        if (!NT_SUCCESS(st)) return st;
        done += chunk;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS ext2_read_block(EXT2_VOLUME *vol, uint32_t blk, void *buf) {
    if (!vol || !buf || blk >= vol->Super.s_blocks_count) return STATUS_INVALID_PARAMETER;
    return bdev_read_bytes(vol->BlockDev, (uint64_t)blk * (uint64_t)vol->BlockSize, vol->BlockSize, buf);
}

static NTSTATUS ext2_write_block(EXT2_VOLUME *vol, uint32_t blk, const void *buf) {
    if (!vol || !buf || blk >= vol->Super.s_blocks_count) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    return bdev_write_bytes(vol->BlockDev, (uint64_t)blk * (uint64_t)vol->BlockSize, vol->BlockSize, buf);
}

/* ============================================================================
 * Inode I/O Helpers
 * ============================================================================ */
static NTSTATUS ext2_read_inode(EXT2_VOLUME *vol, uint32_t ino, EXT2_INODE *out) {
    if (!vol || !out || ino == 0U || ino > vol->Super.s_inodes_count) return STATUS_INVALID_PARAMETER;
    uint32_t idx = ino - 1U;
    uint32_t grp = idx / vol->Super.s_inodes_per_group;
    uint32_t loc = idx % vol->Super.s_inodes_per_group;
    if (grp >= vol->GroupCount) return STATUS_INVALID_PARAMETER;
    uint64_t table_off = (uint64_t)vol->Groups[grp].bg_inode_table * (uint64_t)vol->BlockSize;
    uint64_t ino_off   = table_off + (uint64_t)loc * (uint64_t)vol->InodeSize;
    return bdev_read_bytes(vol->BlockDev, ino_off, (uint32_t)sizeof(EXT2_INODE), out);
}

static NTSTATUS ext2_write_inode(EXT2_VOLUME *vol, uint32_t ino, const EXT2_INODE *in) {
    if (!vol || !in || ino == 0U || ino > vol->Super.s_inodes_count) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    uint32_t idx = ino - 1U;
    uint32_t grp = idx / vol->Super.s_inodes_per_group;
    uint32_t loc = idx % vol->Super.s_inodes_per_group;
    if (grp >= vol->GroupCount) return STATUS_INVALID_PARAMETER;
    uint64_t table_off = (uint64_t)vol->Groups[grp].bg_inode_table * (uint64_t)vol->BlockSize;
    uint64_t ino_off   = table_off + (uint64_t)loc * (uint64_t)vol->InodeSize;
    return bdev_write_bytes(vol->BlockDev, ino_off, (uint32_t)sizeof(EXT2_INODE), in);
}

static uint64_t ext2_inode_get_size(const EXT2_INODE *in) {
    if ((in->i_mode & EXT2_S_IFMT) == EXT2_S_IFREG) {
        return ((uint64_t)in->i_dir_acl << 32) | (uint64_t)in->i_size;
    }
    return (uint64_t)in->i_size;
}

static void ext2_inode_set_size(EXT2_VOLUME *vol, EXT2_INODE *in, uint64_t sz) {
    in->i_size = (uint32_t)(sz & 0xFFFFFFFFULL);
    if ((in->i_mode & EXT2_S_IFMT) == EXT2_S_IFREG) {
        in->i_dir_acl = (uint32_t)(sz >> 32);
        if (sz >= 0x80000000ULL &&
            (vol->Super.s_feature_ro_compat & EXT2_FEATURE_RO_COMPAT_LARGE_FILE) == 0U) {
            vol->Super.s_feature_ro_compat |= EXT2_FEATURE_RO_COMPAT_LARGE_FILE;
            vol->SuperDirty = TRUE;
        }
    }
}

/* ============================================================================
 * Block & Inode Bitmap Allocators
 * ============================================================================ */
static NTSTATUS ext2_alloc_block(EXT2_VOLUME *vol, uint32_t *out_blk) {
    if (!vol || !out_blk) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    if (vol->Super.s_free_blocks_count == 0U) return STATUS_DISK_FULL;

    uint8_t *bm = (uint8_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
    if (!bm) return STATUS_INSUFFICIENT_RESOURCES;

    for (uint32_t g = 0U; g < vol->GroupCount; ++g) {
        if (vol->Groups[g].bg_free_blocks_count == 0U) continue;
        NTSTATUS st = ext2_read_block(vol, vol->Groups[g].bg_block_bitmap, bm);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(bm, EXT2_POOL_TAG);
            return st;
        }
        uint32_t group_start = vol->Super.s_first_data_block + g * vol->Super.s_blocks_per_group;
        uint32_t limit = vol->Super.s_blocks_per_group;
        if (group_start + limit > vol->Super.s_blocks_count) {
            limit = vol->Super.s_blocks_count - group_start;
        }
        for (uint32_t bit = 0U; bit < limit; ++bit) {
            if ((bm[bit >> 3] & (uint8_t)(1U << (bit & 7U))) == 0U) {
                uint32_t blk = group_start + bit;
                bm[bit >> 3] |= (uint8_t)(1U << (bit & 7U));
                st = ext2_write_block(vol, vol->Groups[g].bg_block_bitmap, bm);
                if (!NT_SUCCESS(st)) {
                    ExFreePoolWithTag(bm, EXT2_POOL_TAG);
                    return st;
                }
                /* Zero-initialize newly allocated block on disk */
                ext2_memzero(bm, vol->BlockSize);
                st = ext2_write_block(vol, blk, bm);
                if (!NT_SUCCESS(st)) {
                    /* Roll back bitmap bit on write failure */
                    if (NT_SUCCESS(ext2_read_block(vol, vol->Groups[g].bg_block_bitmap, bm))) {
                        bm[bit >> 3] &= (uint8_t)~(1U << (bit & 7U));
                        (void)ext2_write_block(vol, vol->Groups[g].bg_block_bitmap, bm);
                    }
                    ExFreePoolWithTag(bm, EXT2_POOL_TAG);
                    return st;
                }
                ExFreePoolWithTag(bm, EXT2_POOL_TAG);
                vol->Groups[g].bg_free_blocks_count--;
                vol->Super.s_free_blocks_count--;
                vol->GroupsDirty = TRUE;
                vol->SuperDirty  = TRUE;
                *out_blk = blk;
                return STATUS_SUCCESS;
            }
        }
    }
    ExFreePoolWithTag(bm, EXT2_POOL_TAG);
    return STATUS_DISK_FULL;
}

static NTSTATUS ext2_free_block(EXT2_VOLUME *vol, uint32_t blk) {
    if (!vol || blk < vol->Super.s_first_data_block || blk >= vol->Super.s_blocks_count) {
        return STATUS_INVALID_PARAMETER;
    }
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    uint32_t rel = blk - vol->Super.s_first_data_block;
    uint32_t g   = rel / vol->Super.s_blocks_per_group;
    uint32_t bit = rel % vol->Super.s_blocks_per_group;
    if (g >= vol->GroupCount) return STATUS_INVALID_PARAMETER;

    uint8_t *bm = (uint8_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
    if (!bm) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = ext2_read_block(vol, vol->Groups[g].bg_block_bitmap, bm);
    if (NT_SUCCESS(st) && (bm[bit >> 3] & (uint8_t)(1U << (bit & 7U))) != 0U) {
        bm[bit >> 3] &= (uint8_t)~(1U << (bit & 7U));
        st = ext2_write_block(vol, vol->Groups[g].bg_block_bitmap, bm);
        if (NT_SUCCESS(st)) {
            vol->Groups[g].bg_free_blocks_count++;
            vol->Super.s_free_blocks_count++;
            vol->GroupsDirty = TRUE;
            vol->SuperDirty  = TRUE;
        }
    }
    ExFreePoolWithTag(bm, EXT2_POOL_TAG);
    return st;
}

static NTSTATUS ext2_alloc_inode(EXT2_VOLUME *vol, BOOLEAN is_dir, uint32_t *out_ino) {
    if (!vol || !out_ino) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    if (vol->Super.s_free_inodes_count == 0U) return STATUS_DISK_FULL;

    uint8_t *bm = (uint8_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
    if (!bm) return STATUS_INSUFFICIENT_RESOURCES;

    uint32_t first_ino = (vol->Super.s_rev_level >= EXT2_DYNAMIC_REV && vol->Super.s_first_ino > 0U)
                       ? vol->Super.s_first_ino : EXT2_GOOD_OLD_FIRST_INO;

    for (uint32_t g = 0U; g < vol->GroupCount; ++g) {
        if (vol->Groups[g].bg_free_inodes_count == 0U) continue;
        NTSTATUS st = ext2_read_block(vol, vol->Groups[g].bg_inode_bitmap, bm);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(bm, EXT2_POOL_TAG);
            return st;
        }
        uint32_t start_bit = (g == 0U && first_ino > 1U) ? (first_ino - 1U) : 0U;
        for (uint32_t bit = start_bit; bit < vol->Super.s_inodes_per_group; ++bit) {
            if ((bm[bit >> 3] & (uint8_t)(1U << (bit & 7U))) == 0U) {
                uint32_t ino = g * vol->Super.s_inodes_per_group + bit + 1U;
                if (ino > vol->Super.s_inodes_count) break;
                bm[bit >> 3] |= (uint8_t)(1U << (bit & 7U));
                st = ext2_write_block(vol, vol->Groups[g].bg_inode_bitmap, bm);
                ExFreePoolWithTag(bm, EXT2_POOL_TAG);
                if (!NT_SUCCESS(st)) return st;
                vol->Groups[g].bg_free_inodes_count--;
                if (is_dir) vol->Groups[g].bg_used_dirs_count++;
                vol->Super.s_free_inodes_count--;
                vol->GroupsDirty = TRUE;
                vol->SuperDirty  = TRUE;
                *out_ino = ino;
                return STATUS_SUCCESS;
            }
        }
    }
    ExFreePoolWithTag(bm, EXT2_POOL_TAG);
    return STATUS_DISK_FULL;
}

static NTSTATUS ext2_free_inode(EXT2_VOLUME *vol, uint32_t ino, BOOLEAN is_dir) {
    if (!vol || ino == 0U || ino > vol->Super.s_inodes_count) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    uint32_t idx = ino - 1U;
    uint32_t g   = idx / vol->Super.s_inodes_per_group;
    uint32_t bit = idx % vol->Super.s_inodes_per_group;
    if (g >= vol->GroupCount) return STATUS_INVALID_PARAMETER;

    uint8_t *bm = (uint8_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
    if (!bm) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = ext2_read_block(vol, vol->Groups[g].bg_inode_bitmap, bm);
    if (NT_SUCCESS(st) && (bm[bit >> 3] & (uint8_t)(1U << (bit & 7U))) != 0U) {
        bm[bit >> 3] &= (uint8_t)~(1U << (bit & 7U));
        st = ext2_write_block(vol, vol->Groups[g].bg_inode_bitmap, bm);
        if (NT_SUCCESS(st)) {
            vol->Groups[g].bg_free_inodes_count++;
            if (is_dir && vol->Groups[g].bg_used_dirs_count > 0U) {
                vol->Groups[g].bg_used_dirs_count--;
            }
            vol->Super.s_free_inodes_count++;
            vol->GroupsDirty = TRUE;
            vol->SuperDirty  = TRUE;
        }
    }
    ExFreePoolWithTag(bm, EXT2_POOL_TAG);
    return st;
}

/* ============================================================================
 * Direct, Single-, Double-, and Triple-Indirect Block Mapping (> 4 GiB!)
 * ============================================================================ */
static NTSTATUS ext2_ind_step(EXT2_VOLUME *vol, EXT2_INODE *in, uint32_t *slot_blk,
                              uint32_t index, BOOLEAN alloc, uint32_t *out_child, BOOLEAN *dirty_ino) {
    uint32_t blk = *slot_blk;
    if (blk == 0U) {
        if (!alloc) {
            *out_child = 0U;
            return STATUS_SUCCESS;
        }
        NTSTATUS st = ext2_alloc_block(vol, &blk);
        if (!NT_SUCCESS(st)) return st;
        *slot_blk = blk;
        in->i_blocks += vol->SectorsPerBlock;
        *dirty_ino = TRUE;
    }
    uint32_t *ptrs = (uint32_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
    if (!ptrs) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = ext2_read_block(vol, blk, ptrs);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(ptrs, EXT2_POOL_TAG);
        return st;
    }
    uint32_t child = ptrs[index];
    if (child == 0U && alloc) {
        st = ext2_alloc_block(vol, &child);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(ptrs, EXT2_POOL_TAG);
            return st;
        }
        ptrs[index] = child;
        st = ext2_write_block(vol, blk, ptrs);
        if (!NT_SUCCESS(st)) {
            (void)ext2_free_block(vol, child);
            ExFreePoolWithTag(ptrs, EXT2_POOL_TAG);
            return st;
        }
        in->i_blocks += vol->SectorsPerBlock;
        *dirty_ino = TRUE;
    }
    ExFreePoolWithTag(ptrs, EXT2_POOL_TAG);
    *out_child = child;
    return STATUS_SUCCESS;
}

static NTSTATUS ext2_map_block(EXT2_VOLUME *vol, EXT2_INODE *in, uint64_t lblock,
                               BOOLEAN alloc, uint32_t *out_pblk, BOOLEAN *dirty_ino) {
    uint64_t p = (uint64_t)vol->PtrsPerBlock;
    uint64_t p2 = p * p;
    uint64_t p3 = p2 * p;

    if (lblock < EXT2_NDIR_BLOCKS) {
        uint32_t b = in->i_block[lblock];
        if (b == 0U && alloc) {
            NTSTATUS st = ext2_alloc_block(vol, &b);
            if (!NT_SUCCESS(st)) return st;
            in->i_block[lblock] = b;
            in->i_blocks += vol->SectorsPerBlock;
            *dirty_ino = TRUE;
        }
        *out_pblk = b;
        return STATUS_SUCCESS;
    }

    uint64_t rem = lblock - EXT2_NDIR_BLOCKS;
    if (rem < p) {
        uint32_t root_b = in->i_block[EXT2_IND_BLOCK];
        NTSTATUS st = ext2_ind_step(vol, in, &root_b, (uint32_t)rem, alloc, out_pblk, dirty_ino);
        in->i_block[EXT2_IND_BLOCK] = root_b;
        return st;
    }

    rem -= p;
    if (rem < p2) {
        uint32_t l1 = (uint32_t)(rem / p);
        uint32_t l2 = (uint32_t)(rem % p);
        uint32_t root_b = in->i_block[EXT2_DIND_BLOCK];
        uint32_t mid = 0U;
        NTSTATUS st = ext2_ind_step(vol, in, &root_b, l1, alloc, &mid, dirty_ino);
        in->i_block[EXT2_DIND_BLOCK] = root_b;
        if (!NT_SUCCESS(st) || mid == 0U) {
            *out_pblk = 0U;
            return st;
        }
        return ext2_ind_step(vol, in, &mid, l2, alloc, out_pblk, dirty_ino);
    }

    rem -= p2;
    if (rem < p3) {
        uint32_t l1 = (uint32_t)(rem / p2);
        uint32_t l2 = (uint32_t)((rem % p2) / p);
        uint32_t l3 = (uint32_t)(rem % p);
        uint32_t root_b = in->i_block[EXT2_TIND_BLOCK];
        uint32_t m1 = 0U, m2 = 0U;
        NTSTATUS st = ext2_ind_step(vol, in, &root_b, l1, alloc, &m1, dirty_ino);
        in->i_block[EXT2_TIND_BLOCK] = root_b;
        if (!NT_SUCCESS(st) || m1 == 0U) {
            *out_pblk = 0U;
            return st;
        }
        st = ext2_ind_step(vol, in, &m1, l2, alloc, &m2, dirty_ino);
        if (!NT_SUCCESS(st) || m2 == 0U) {
            *out_pblk = 0U;
            return st;
        }
        return ext2_ind_step(vol, in, &m2, l3, alloc, out_pblk, dirty_ino);
    }

    return STATUS_INVALID_PARAMETER;
}

static NTSTATUS ext2_free_indirect_tree(EXT2_VOLUME *vol, EXT2_INODE *in, uint32_t blk,
                                        uint32_t level, uint64_t base_lblk, uint64_t keep_blocks,
                                        BOOLEAN *all_empty) {
    if (blk == 0U) {
        *all_empty = TRUE;
        return STATUS_SUCCESS;
    }
    uint64_t p = (uint64_t)vol->PtrsPerBlock;
    uint64_t span = 1ULL;
    for (uint32_t k = 1U; k < level; ++k) span *= p;

    uint32_t *ptrs = (uint32_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
    if (!ptrs) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = ext2_read_block(vol, blk, ptrs);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(ptrs, EXT2_POOL_TAG);
        return st;
    }

    BOOLEAN modified = FALSE;
    BOOLEAN any_left = FALSE;
    for (uint32_t i = 0U; i < vol->PtrsPerBlock; ++i) {
        if (ptrs[i] == 0U) continue;
        uint64_t child_base = base_lblk + (uint64_t)i * span;
        uint64_t child_end  = child_base + span;
        if (child_end <= keep_blocks) {
            any_left = TRUE;
            continue;
        }
        if (level == 1U) {
            st = ext2_free_block(vol, ptrs[i]);
            if (!NT_SUCCESS(st)) {
                ExFreePoolWithTag(ptrs, EXT2_POOL_TAG);
                return st;
            }
            if (in->i_blocks >= vol->SectorsPerBlock) in->i_blocks -= vol->SectorsPerBlock;
            ptrs[i] = 0U;
            modified = TRUE;
        } else {
            BOOLEAN child_empty = FALSE;
            st = ext2_free_indirect_tree(vol, in, ptrs[i], level - 1U, child_base, keep_blocks, &child_empty);
            if (!NT_SUCCESS(st)) {
                ExFreePoolWithTag(ptrs, EXT2_POOL_TAG);
                return st;
            }
            if (child_empty) {
                ptrs[i] = 0U;
                modified = TRUE;
            } else {
                any_left = TRUE;
            }
        }
    }

    if (!any_left) {
        ExFreePoolWithTag(ptrs, EXT2_POOL_TAG);
        st = ext2_free_block(vol, blk);
        if (!NT_SUCCESS(st)) return st;
        if (in->i_blocks >= vol->SectorsPerBlock) in->i_blocks -= vol->SectorsPerBlock;
        *all_empty = TRUE;
        return STATUS_SUCCESS;
    }

    if (modified) {
        st = ext2_write_block(vol, blk, ptrs);
    }
    ExFreePoolWithTag(ptrs, EXT2_POOL_TAG);
    *all_empty = FALSE;
    return st;
}

static NTSTATUS ext2_truncate_blocks(EXT2_VOLUME *vol, EXT2_INODE *in, uint64_t keep_blocks) {
    uint64_t p  = (uint64_t)vol->PtrsPerBlock;
    uint64_t p2 = p * p;

    for (uint32_t i = 0U; i < EXT2_NDIR_BLOCKS; ++i) {
        if ((uint64_t)i >= keep_blocks && in->i_block[i] != 0U) {
            NTSTATUS st = ext2_free_block(vol, in->i_block[i]);
            if (!NT_SUCCESS(st)) return st;
            if (in->i_blocks >= vol->SectorsPerBlock) in->i_blocks -= vol->SectorsPerBlock;
            in->i_block[i] = 0U;
        }
    }

    BOOLEAN empty = FALSE;
    if (in->i_block[EXT2_IND_BLOCK] != 0U) {
        NTSTATUS st = ext2_free_indirect_tree(vol, in, in->i_block[EXT2_IND_BLOCK],
                                              1U, EXT2_NDIR_BLOCKS, keep_blocks, &empty);
        if (!NT_SUCCESS(st)) return st;
        if (empty) in->i_block[EXT2_IND_BLOCK] = 0U;
    }
    if (in->i_block[EXT2_DIND_BLOCK] != 0U) {
        NTSTATUS st = ext2_free_indirect_tree(vol, in, in->i_block[EXT2_DIND_BLOCK],
                                              2U, EXT2_NDIR_BLOCKS + p, keep_blocks, &empty);
        if (!NT_SUCCESS(st)) return st;
        if (empty) in->i_block[EXT2_DIND_BLOCK] = 0U;
    }
    if (in->i_block[EXT2_TIND_BLOCK] != 0U) {
        NTSTATUS st = ext2_free_indirect_tree(vol, in, in->i_block[EXT2_TIND_BLOCK],
                                              3U, EXT2_NDIR_BLOCKS + p + p2, keep_blocks, &empty);
        if (!NT_SUCCESS(st)) return st;
        if (empty) in->i_block[EXT2_TIND_BLOCK] = 0U;
    }
    return STATUS_SUCCESS;
}

/* ============================================================================
 * Directory Manipulation Helpers
 * ============================================================================ */
static uint16_t ext2_dirent_rec_len(uint32_t name_len) {
    uint32_t sz = 8U + name_len;
    return (uint16_t)((sz + 3U) & ~3U);
}

static NTSTATUS ext2_dir_find_in(EXT2_VOLUME *vol, uint32_t dir_ino, const char *name, uint32_t name_len,
                                 uint32_t *out_ino, uint8_t *out_ft) {
    EXT2_INODE dir;
    NTSTATUS st = ext2_read_inode(vol, dir_ino, &dir);
    if (!NT_SUCCESS(st)) return st;
    if ((dir.i_mode & EXT2_S_IFMT) != EXT2_S_IFDIR) return STATUS_NOT_A_DIRECTORY;

    uint64_t dsize = ext2_inode_get_size(&dir);
    uint64_t nblocks = (dsize + vol->BlockSize - 1ULL) / vol->BlockSize;
    uint8_t *buf = (uint8_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
    if (!buf) return STATUS_INSUFFICIENT_RESOURCES;

    for (uint64_t lb = 0ULL; lb < nblocks; ++lb) {
        uint32_t pblk = 0U;
        BOOLEAN dummy = FALSE;
        st = ext2_map_block(vol, &dir, lb, FALSE, &pblk, &dummy);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(buf, EXT2_POOL_TAG);
            return st;
        }
        if (pblk == 0U) continue;
        st = ext2_read_block(vol, pblk, buf);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(buf, EXT2_POOL_TAG);
            return st;
        }
        uint32_t off = 0U;
        while (off + 8U <= vol->BlockSize) {
            const EXT2_DIR_ENTRY_2 *de = (const EXT2_DIR_ENTRY_2 *)(buf + off);
            if (de->rec_len < 8U || off + de->rec_len > vol->BlockSize) break;
            if (de->inode != 0U && ext2_streq_n(de->name, de->name_len, name, name_len)) {
                if (out_ino) *out_ino = de->inode;
                if (out_ft)  *out_ft  = de->file_type;
                ExFreePoolWithTag(buf, EXT2_POOL_TAG);
                return STATUS_SUCCESS;
            }
            off += de->rec_len;
        }
    }
    ExFreePoolWithTag(buf, EXT2_POOL_TAG);
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static NTSTATUS ext2_dir_add_entry(EXT2_VOLUME *vol, uint32_t dir_ino, const char *name, uint32_t name_len,
                                   uint32_t child_ino, uint8_t file_type) {
    if (name_len == 0U || name_len > EXT2_NAME_MAX) return STATUS_INVALID_PARAMETER;
    EXT2_INODE dir;
    NTSTATUS st = ext2_read_inode(vol, dir_ino, &dir);
    if (!NT_SUCCESS(st)) return st;
    if ((dir.i_mode & EXT2_S_IFMT) != EXT2_S_IFDIR) return STATUS_NOT_A_DIRECTORY;

    uint16_t needed = ext2_dirent_rec_len(name_len);
    uint64_t dsize = ext2_inode_get_size(&dir);
    uint64_t nblocks = (dsize + vol->BlockSize - 1ULL) / vol->BlockSize;
    uint8_t *buf = (uint8_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
    if (!buf) return STATUS_INSUFFICIENT_RESOURCES;

    for (uint64_t lb = 0ULL; lb < nblocks; ++lb) {
        uint32_t pblk = 0U;
        BOOLEAN dummy = FALSE;
        st = ext2_map_block(vol, &dir, lb, FALSE, &pblk, &dummy);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(buf, EXT2_POOL_TAG);
            return st;
        }
        if (pblk == 0U) continue;
        st = ext2_read_block(vol, pblk, buf);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(buf, EXT2_POOL_TAG);
            return st;
        }
        uint32_t off = 0U;
        while (off + 8U <= vol->BlockSize) {
            EXT2_DIR_ENTRY_2 *de = (EXT2_DIR_ENTRY_2 *)(buf + off);
            if (de->rec_len < 8U || off + de->rec_len > vol->BlockSize) break;
            if (de->inode == 0U && de->rec_len >= needed) {
                de->inode = child_ino;
                de->name_len = (uint8_t)name_len;
                de->file_type = file_type;
                ext2_memcpy(de->name, name, name_len);
                st = ext2_write_block(vol, pblk, buf);
                ExFreePoolWithTag(buf, EXT2_POOL_TAG);
                return st;
            }
            uint16_t ideal = ext2_dirent_rec_len(de->name_len);
            if (de->inode != 0U && de->rec_len >= ideal + needed) {
                uint16_t rem = (uint16_t)(de->rec_len - ideal);
                de->rec_len = ideal;
                EXT2_DIR_ENTRY_2 *ne = (EXT2_DIR_ENTRY_2 *)(buf + off + ideal);
                ne->inode = child_ino;
                ne->rec_len = rem;
                ne->name_len = (uint8_t)name_len;
                ne->file_type = file_type;
                ext2_memcpy(ne->name, name, name_len);
                st = ext2_write_block(vol, pblk, buf);
                ExFreePoolWithTag(buf, EXT2_POOL_TAG);
                return st;
            }
            off += de->rec_len;
        }
    }

    /* Append a new directory block */
    uint32_t new_pblk = 0U;
    BOOLEAN dirty_ino = FALSE;
    st = ext2_map_block(vol, &dir, nblocks, TRUE, &new_pblk, &dirty_ino);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(buf, EXT2_POOL_TAG);
        return st;
    }
    ext2_memzero(buf, vol->BlockSize);
    EXT2_DIR_ENTRY_2 *ne = (EXT2_DIR_ENTRY_2 *)buf;
    ne->inode = child_ino;
    ne->rec_len = (uint16_t)vol->BlockSize;
    ne->name_len = (uint8_t)name_len;
    ne->file_type = file_type;
    ext2_memcpy(ne->name, name, name_len);
    st = ext2_write_block(vol, new_pblk, buf);
    ExFreePoolWithTag(buf, EXT2_POOL_TAG);
    if (!NT_SUCCESS(st)) return st;

    ext2_inode_set_size(vol, &dir, (nblocks + 1ULL) * (uint64_t)vol->BlockSize);
    return ext2_write_inode(vol, dir_ino, &dir);
}

static NTSTATUS ext2_dir_remove_entry(EXT2_VOLUME *vol, uint32_t dir_ino, const char *name, uint32_t name_len,
                                      uint32_t *out_ino) {
    EXT2_INODE dir;
    NTSTATUS st = ext2_read_inode(vol, dir_ino, &dir);
    if (!NT_SUCCESS(st)) return st;
    if ((dir.i_mode & EXT2_S_IFMT) != EXT2_S_IFDIR) return STATUS_NOT_A_DIRECTORY;

    uint64_t dsize = ext2_inode_get_size(&dir);
    uint64_t nblocks = (dsize + vol->BlockSize - 1ULL) / vol->BlockSize;
    uint8_t *buf = (uint8_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
    if (!buf) return STATUS_INSUFFICIENT_RESOURCES;

    for (uint64_t lb = 0ULL; lb < nblocks; ++lb) {
        uint32_t pblk = 0U;
        BOOLEAN dummy = FALSE;
        st = ext2_map_block(vol, &dir, lb, FALSE, &pblk, &dummy);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(buf, EXT2_POOL_TAG);
            return st;
        }
        if (pblk == 0U) continue;
        st = ext2_read_block(vol, pblk, buf);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(buf, EXT2_POOL_TAG);
            return st;
        }
        uint32_t off = 0U;
        EXT2_DIR_ENTRY_2 *prev = NULL;
        while (off + 8U <= vol->BlockSize) {
            EXT2_DIR_ENTRY_2 *de = (EXT2_DIR_ENTRY_2 *)(buf + off);
            if (de->rec_len < 8U || off + de->rec_len > vol->BlockSize) break;
            if (de->inode != 0U && ext2_streq_n(de->name, de->name_len, name, name_len)) {
                if (out_ino) *out_ino = de->inode;
                if (prev) {
                    prev->rec_len = (uint16_t)(prev->rec_len + de->rec_len);
                } else {
                    de->inode = 0U;
                }
                st = ext2_write_block(vol, pblk, buf);
                ExFreePoolWithTag(buf, EXT2_POOL_TAG);
                return st;
            }
            prev = de;
            off += de->rec_len;
        }
    }
    ExFreePoolWithTag(buf, EXT2_POOL_TAG);
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static NTSTATUS ext2_resolve_parent(EXT2_VOLUME *vol, const char *path,
                                    uint32_t *out_parent_ino, const char **out_leaf, uint32_t *out_leaf_len) {
    if (!vol || !path || path[0] == '\0') return STATUS_INVALID_PARAMETER;
    const char *p = path;
    while (*p == '/' || *p == '\\') p++;
    if (*p == '\0') return STATUS_INVALID_PARAMETER;

    uint32_t cur_ino = EXT2_ROOT_INO;
    while (1) {
        const char *seg = p;
        while (*p != '\0' && *p != '/' && *p != '\\') p++;
        uint32_t seg_len = (uint32_t)(p - seg);
        while (*p == '/' || *p == '\\') p++;
        if (*p == '\0') {
            *out_parent_ino = cur_ino;
            *out_leaf       = seg;
            *out_leaf_len   = seg_len;
            return STATUS_SUCCESS;
        }
        uint32_t next_ino = 0U;
        NTSTATUS st = ext2_dir_find_in(vol, cur_ino, seg, seg_len, &next_ino, NULL);
        if (!NT_SUCCESS(st)) return st;
        cur_ino = next_ino;
    }
}

/* ============================================================================
 * Public API: Format, Mount, Sync, Unmount
 * ============================================================================ */
NTSTATUS Ext2Format(APEX_BLOCK_DEV *bdev, uint32_t block_size, const char *volume_name) {
    if (!bdev || bdev->ReadOnly || bdev->SectorSize != 512U) return STATUS_INVALID_PARAMETER;
    if (block_size != 1024U && block_size != 2048U && block_size != 4096U) return STATUS_INVALID_PARAMETER;

    /* Integer division drops trailing sectors shorter than one full filesystem block;
     * base/setup/install_engine.c aligns MBR Partition 2 SectorCount down to a multiple
     * of 8 sectors (4 KiB) so partition length and s_blocks_count match exactly. */
    uint64_t total_bytes = bdev->SectorCount * (uint64_t)bdev->SectorSize;
    uint64_t total_blocks64 = total_bytes / (uint64_t)block_size;
    if (total_blocks64 < 32ULL || total_blocks64 > 0xFFFFFFFFULL) return STATUS_INVALID_PARAMETER;
    uint32_t total_blocks = (uint32_t)total_blocks64;

    uint32_t first_data_block = (block_size == 1024U) ? 1U : 0U;
    uint32_t blocks_per_group = block_size * 8U;
    uint32_t usable_blocks = total_blocks - first_data_block;
    uint32_t group_count = (usable_blocks + blocks_per_group - 1U) / blocks_per_group;
    if (group_count == 0U || group_count > 16U) return STATUS_INVALID_PARAMETER;

    /* Single-group or multi-group simple layout */
    uint32_t inodes_per_group = 128U;
    uint32_t inode_table_blocks = (inodes_per_group * EXT2_GOOD_OLD_INODE_SIZE + block_size - 1U) / block_size;
    uint32_t gdt_blocks = (group_count * (uint32_t)sizeof(EXT2_GROUP_DESC) + block_size - 1U) / block_size;
    uint32_t sb_block = first_data_block;
    uint32_t gdt_block = sb_block + 1U;

    uint8_t *blk_buf = (uint8_t *)ExAllocatePoolWithTag(block_size, EXT2_POOL_TAG);
    EXT2_GROUP_DESC *gdt = (EXT2_GROUP_DESC *)ExAllocatePoolWithTag(gdt_blocks * block_size, EXT2_POOL_TAG);
    if (!blk_buf || !gdt) {
        if (blk_buf) ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
        if (gdt)     ExFreePoolWithTag(gdt, EXT2_POOL_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    ext2_memzero(gdt, gdt_blocks * block_size);

    /* Zero metadata area for each group and initialize bitmaps */
    uint32_t total_free_blocks = 0U;
    uint32_t total_free_inodes = 0U;
    uint32_t root_dir_blk = 0U;

    for (uint32_t g = 0U; g < group_count; ++g) {
        uint32_t g_start = first_data_block + g * blocks_per_group;
        uint32_t g_len = blocks_per_group;
        if (g_start + g_len > total_blocks) g_len = total_blocks - g_start;

        uint32_t meta_start = g_start + 1U + gdt_blocks;
        uint32_t bbm_blk = meta_start;
        uint32_t ibm_blk = bbm_blk + 1U;
        uint32_t itab_blk = ibm_blk + 1U;
        uint32_t first_free_rel = (itab_blk + inode_table_blocks) - g_start;
        if (g == 0U) {
            root_dir_blk = itab_blk + inode_table_blocks;
            first_free_rel++; /* reserve root_dir_blk */
        }
        if (first_free_rel >= g_len) {
            ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
            ExFreePoolWithTag(gdt, EXT2_POOL_TAG);
            return STATUS_DISK_FULL;
        }

        /* Block bitmap */
        ext2_memzero(blk_buf, block_size);
        for (uint32_t b = 0U; b < first_free_rel; ++b) {
            blk_buf[b >> 3] |= (uint8_t)(1U << (b & 7U));
        }
        for (uint32_t b = g_len; b < blocks_per_group; ++b) {
            blk_buf[b >> 3] |= (uint8_t)(1U << (b & 7U));
        }
        NTSTATUS st = bdev_write_bytes(bdev, (uint64_t)bbm_blk * block_size, block_size, blk_buf);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
            ExFreePoolWithTag(gdt, EXT2_POOL_TAG);
            return st;
        }

        /* Inode bitmap */
        ext2_memzero(blk_buf, block_size);
        uint32_t used_inos = 0U;
        if (g == 0U) {
            /* Mark reserved inodes 1..10 as used */
            for (uint32_t i = 0U; i < EXT2_GOOD_OLD_FIRST_INO - 1U; ++i) {
                blk_buf[i >> 3] |= (uint8_t)(1U << (i & 7U));
            }
            used_inos = EXT2_GOOD_OLD_FIRST_INO - 1U;
        }
        for (uint32_t i = inodes_per_group; i < block_size * 8U; ++i) {
            blk_buf[i >> 3] |= (uint8_t)(1U << (i & 7U));
        }
        st = bdev_write_bytes(bdev, (uint64_t)ibm_blk * block_size, block_size, blk_buf);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
            ExFreePoolWithTag(gdt, EXT2_POOL_TAG);
            return st;
        }

        /* Zero inode table blocks */
        ext2_memzero(blk_buf, block_size);
        for (uint32_t k = 0U; k < inode_table_blocks; ++k) {
            st = bdev_write_bytes(bdev, (uint64_t)(itab_blk + k) * block_size, block_size, blk_buf);
            if (!NT_SUCCESS(st)) {
                ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
                ExFreePoolWithTag(gdt, EXT2_POOL_TAG);
                return st;
            }
        }

        gdt[g].bg_block_bitmap      = bbm_blk;
        gdt[g].bg_inode_bitmap      = ibm_blk;
        gdt[g].bg_inode_table       = itab_blk;
        gdt[g].bg_free_blocks_count = (uint16_t)(g_len - first_free_rel);
        gdt[g].bg_free_inodes_count = (uint16_t)(inodes_per_group - used_inos);
        gdt[g].bg_used_dirs_count   = (g == 0U) ? 1U : 0U;
        total_free_blocks += gdt[g].bg_free_blocks_count;
        total_free_inodes += gdt[g].bg_free_inodes_count;
    }

    /* Write Group Descriptor Table */
    NTSTATUS st = bdev_write_bytes(bdev, (uint64_t)gdt_block * block_size, gdt_blocks * block_size, gdt);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
        ExFreePoolWithTag(gdt, EXT2_POOL_TAG);
        return st;
    }

    /* Initialize root directory block ('.' and '..') */
    ext2_memzero(blk_buf, block_size);
    EXT2_DIR_ENTRY_2 *dot = (EXT2_DIR_ENTRY_2 *)blk_buf;
    dot->inode = EXT2_ROOT_INO;
    dot->rec_len = 12U;
    dot->name_len = 1U;
    dot->file_type = EXT2_FT_DIR;
    dot->name[0] = '.';

    EXT2_DIR_ENTRY_2 *dotdot = (EXT2_DIR_ENTRY_2 *)(blk_buf + 12U);
    dotdot->inode = EXT2_ROOT_INO;
    dotdot->rec_len = (uint16_t)(block_size - 12U);
    dotdot->name_len = 2U;
    dotdot->file_type = EXT2_FT_DIR;
    dotdot->name[0] = '.';
    dotdot->name[1] = '.';

    st = bdev_write_bytes(bdev, (uint64_t)root_dir_blk * block_size, block_size, blk_buf);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
        ExFreePoolWithTag(gdt, EXT2_POOL_TAG);
        return st;
    }

    /* Write root inode (ino 2) */
    EXT2_INODE root_in;
    ext2_memzero(&root_in, sizeof(root_in));
    root_in.i_mode        = EXT2_S_IFDIR | 0755U;
    root_in.i_size        = block_size;
    root_in.i_links_count = 2U;
    root_in.i_blocks      = block_size / 512U;
    root_in.i_block[0]    = root_dir_blk;

    uint64_t root_ino_off = (uint64_t)gdt[0].bg_inode_table * block_size + (uint64_t)EXT2_GOOD_OLD_INODE_SIZE;
    st = bdev_write_bytes(bdev, root_ino_off, (uint32_t)sizeof(EXT2_INODE), &root_in);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
        ExFreePoolWithTag(gdt, EXT2_POOL_TAG);
        return st;
    }

    /* Write Superblock at byte offset 1024 */
    EXT2_SUPER_BLOCK sb;
    ext2_memzero(&sb, sizeof(sb));
    sb.s_inodes_count      = group_count * inodes_per_group;
    sb.s_blocks_count      = total_blocks;
    sb.s_r_blocks_count    = 0U;
    sb.s_free_blocks_count = total_free_blocks;
    sb.s_free_inodes_count = total_free_inodes;
    sb.s_first_data_block  = first_data_block;
    sb.s_log_block_size    = (block_size == 1024U) ? 0U : ((block_size == 2048U) ? 1U : 2U);
    sb.s_log_frag_size     = sb.s_log_block_size;
    sb.s_blocks_per_group  = blocks_per_group;
    sb.s_frags_per_group   = blocks_per_group;
    sb.s_inodes_per_group  = inodes_per_group;
    sb.s_max_mnt_count     = 0xFFFFU;
    sb.s_magic             = EXT2_SUPER_MAGIC;
    sb.s_state             = EXT2_VALID_FS;
    sb.s_errors            = EXT2_ERRORS_CONTINUE;
    sb.s_rev_level         = EXT2_DYNAMIC_REV;
    sb.s_first_ino         = EXT2_GOOD_OLD_FIRST_INO;
    sb.s_inode_size        = EXT2_GOOD_OLD_INODE_SIZE;
    sb.s_feature_incompat  = EXT2_FEATURE_INCOMPAT_FILETYPE;
    sb.s_feature_ro_compat = 0U;
    if (volume_name) {
        uint32_t vn = ext2_strlen(volume_name);
        if (vn > 15U) vn = 15U;
        ext2_memcpy(sb.s_volume_name, volume_name, vn);
    }

    st = bdev_write_bytes(bdev, EXT2_SUPER_OFFSET, (uint32_t)sizeof(EXT2_SUPER_BLOCK), &sb);
    if (NT_SUCCESS(st)) {
        for (uint32_t g = 1U; g < group_count; ++g) {
            uint32_t g_start = first_data_block + g * blocks_per_group;
            EXT2_SUPER_BLOCK bsb = sb;
            bsb.s_block_group_nr = (uint16_t)g;
            st = bdev_write_bytes(bdev, (uint64_t)g_start * block_size, (uint32_t)sizeof(EXT2_SUPER_BLOCK), &bsb);
            if (!NT_SUCCESS(st)) break;
            st = bdev_write_bytes(bdev, (uint64_t)(g_start + 1U) * block_size, gdt_blocks * block_size, gdt);
            if (!NT_SUCCESS(st)) break;
        }
    }
    ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
    ExFreePoolWithTag(gdt, EXT2_POOL_TAG);
    if (!NT_SUCCESS(st)) return st;

    if (bdev->Flush) {
        bdev->FlushOps++;
        return bdev->Flush(bdev);
    }
    return STATUS_SUCCESS;
}

NTSTATUS Ext2Mount(EXT2_VOLUME *vol, APEX_BLOCK_DEV *bdev, BOOLEAN read_only) {
    if (!vol || !bdev || bdev->SectorSize != 512U) return STATUS_INVALID_PARAMETER;
    ext2_memzero(vol, sizeof(*vol));

    NTSTATUS st = bdev_read_bytes(bdev, EXT2_SUPER_OFFSET, (uint32_t)sizeof(EXT2_SUPER_BLOCK), &vol->Super);
    if (!NT_SUCCESS(st)) return st;

    if (vol->Super.s_magic != EXT2_SUPER_MAGIC) return STATUS_UNRECOGNIZED_VOLUME;
    if (vol->Super.s_log_block_size > 2U) return STATUS_UNRECOGNIZED_VOLUME;

    uint32_t bs = 1024U << vol->Super.s_log_block_size;
    if (vol->Super.s_blocks_per_group == 0U || vol->Super.s_inodes_per_group == 0U) {
        return STATUS_UNRECOGNIZED_VOLUME;
    }

    /* Check INCOMPAT feature flags */
    if (vol->Super.s_rev_level >= EXT2_DYNAMIC_REV) {
        if ((vol->Super.s_feature_incompat & ~EXT2_FEATURE_INCOMPAT_SUPPORTED) != 0U) {
            return STATUS_NOT_SUPPORTED;
        }
        if ((vol->Super.s_feature_ro_compat & ~EXT2_FEATURE_RO_COMPAT_SUPPORTED) != 0U) {
            read_only = TRUE;
        }
    }

    uint32_t gcount = (vol->Super.s_blocks_count - vol->Super.s_first_data_block +
                       vol->Super.s_blocks_per_group - 1U) / vol->Super.s_blocks_per_group;
    if (gcount == 0U || gcount > 1024U) return STATUS_UNRECOGNIZED_VOLUME;

    uint32_t gdt_bytes = gcount * (uint32_t)sizeof(EXT2_GROUP_DESC);
    EXT2_GROUP_DESC *gdt = (EXT2_GROUP_DESC *)ExAllocatePoolWithTag(gdt_bytes, EXT2_POOL_TAG);
    if (!gdt) return STATUS_INSUFFICIENT_RESOURCES;

    uint64_t gdt_off = (uint64_t)(vol->Super.s_first_data_block + 1U) * (uint64_t)bs;
    st = bdev_read_bytes(bdev, gdt_off, gdt_bytes, gdt);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(gdt, EXT2_POOL_TAG);
        return st;
    }

    vol->BlockDev        = bdev;
    vol->Groups          = gdt;
    vol->BlockSize       = bs;
    vol->SectorsPerBlock = bs / 512U;
    vol->InodeSize       = (vol->Super.s_rev_level >= EXT2_DYNAMIC_REV && vol->Super.s_inode_size >= 128U)
                         ? vol->Super.s_inode_size : EXT2_GOOD_OLD_INODE_SIZE;
    vol->GroupCount      = gcount;
    vol->PtrsPerBlock    = bs / 4U;
    vol->ReadOnly        = (read_only || bdev->ReadOnly) ? TRUE : FALSE;
    vol->Mounted         = TRUE;

    if (!vol->ReadOnly) {
        vol->Super.s_mnt_count++;
        vol->Super.s_state &= (uint16_t)~EXT2_VALID_FS;
        vol->SuperDirty = TRUE;
    }
    return STATUS_SUCCESS;
}

NTSTATUS Ext2Sync(EXT2_VOLUME *vol) {
    if (!vol || !vol->Mounted) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_SUCCESS;

    if (vol->GroupsDirty) {
        uint64_t gdt_off = (uint64_t)(vol->Super.s_first_data_block + 1U) * (uint64_t)vol->BlockSize;
        uint32_t gdt_bytes = vol->GroupCount * (uint32_t)sizeof(EXT2_GROUP_DESC);
        NTSTATUS st = bdev_write_bytes(vol->BlockDev, gdt_off, gdt_bytes, vol->Groups);
        if (!NT_SUCCESS(st)) return st;
        vol->GroupsDirty = FALSE;
    }
    if (vol->SuperDirty) {
        NTSTATUS st = bdev_write_bytes(vol->BlockDev, EXT2_SUPER_OFFSET,
                                       (uint32_t)sizeof(EXT2_SUPER_BLOCK), &vol->Super);
        if (!NT_SUCCESS(st)) return st;
        vol->SuperDirty = FALSE;
    }
    if (vol->BlockDev->Flush) {
        vol->BlockDev->FlushOps++;
        return vol->BlockDev->Flush(vol->BlockDev);
    }
    return STATUS_SUCCESS;
}

NTSTATUS Ext2Unmount(EXT2_VOLUME *vol) {
    if (!vol || !vol->Mounted) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = STATUS_SUCCESS;
    if (!vol->ReadOnly) {
        vol->Super.s_state |= EXT2_VALID_FS;
        vol->SuperDirty = TRUE;
        st = Ext2Sync(vol);
    }
    if (vol->Groups) {
        ExFreePoolWithTag(vol->Groups, EXT2_POOL_TAG);
        vol->Groups = NULL;
    }
    vol->Mounted = FALSE;
    return st;
}

/* ============================================================================
 * Public API: Lookup, Stat, Create, Mkdir, Unlink, Rmdir, ReadDir
 * ============================================================================ */
NTSTATUS Ext2Lookup(EXT2_VOLUME *vol, const char *path, uint32_t *out_ino) {
    if (!vol || !vol->Mounted || !path || !out_ino) return STATUS_INVALID_PARAMETER;
    const char *p = path;
    while (*p == '/' || *p == '\\') p++;
    if (*p == '\0') {
        *out_ino = EXT2_ROOT_INO;
        return STATUS_SUCCESS;
    }
    uint32_t parent_ino = 0U;
    const char *leaf = NULL;
    uint32_t leaf_len = 0U;
    NTSTATUS st = ext2_resolve_parent(vol, path, &parent_ino, &leaf, &leaf_len);
    if (!NT_SUCCESS(st)) return st;
    return ext2_dir_find_in(vol, parent_ino, leaf, leaf_len, out_ino, NULL);
}

NTSTATUS Ext2Stat(EXT2_VOLUME *vol, uint32_t ino, EXT2_STAT *out_stat) {
    if (!vol || !vol->Mounted || !out_stat) return STATUS_INVALID_PARAMETER;
    EXT2_INODE in;
    NTSTATUS st = ext2_read_inode(vol, ino, &in);
    if (!NT_SUCCESS(st)) return st;
    out_stat->InodeNum   = ino;
    out_stat->Mode       = in.i_mode;
    out_stat->LinksCount = in.i_links_count;
    out_stat->Size       = ext2_inode_get_size(&in);
    out_stat->Blocks512  = in.i_blocks;
    return STATUS_SUCCESS;
}

NTSTATUS Ext2CreateFile(EXT2_VOLUME *vol, const char *path, uint16_t perms, uint32_t *out_ino) {
    if (!vol || !vol->Mounted || !path) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;

    uint32_t parent_ino = 0U;
    const char *leaf = NULL;
    uint32_t leaf_len = 0U;
    NTSTATUS st = ext2_resolve_parent(vol, path, &parent_ino, &leaf, &leaf_len);
    if (!NT_SUCCESS(st)) return st;

    uint32_t existing = 0U;
    if (NT_SUCCESS(ext2_dir_find_in(vol, parent_ino, leaf, leaf_len, &existing, NULL))) {
        return STATUS_OBJECT_NAME_COLLISION;
    }

    uint32_t new_ino = 0U;
    st = ext2_alloc_inode(vol, FALSE, &new_ino);
    if (!NT_SUCCESS(st)) return st;

    EXT2_INODE in;
    ext2_memzero(&in, sizeof(in));
    in.i_mode        = EXT2_S_IFREG | (perms & 0777U);
    in.i_links_count = 1U;
    st = ext2_write_inode(vol, new_ino, &in);
    if (!NT_SUCCESS(st)) {
        (void)ext2_free_inode(vol, new_ino, FALSE);
        return st;
    }

    st = ext2_dir_add_entry(vol, parent_ino, leaf, leaf_len, new_ino, EXT2_FT_REG_FILE);
    if (!NT_SUCCESS(st)) {
        (void)ext2_free_inode(vol, new_ino, FALSE);
        return st;
    }
    if (out_ino) *out_ino = new_ino;
    return STATUS_SUCCESS;
}

NTSTATUS Ext2Mkdir(EXT2_VOLUME *vol, const char *path, uint16_t perms, uint32_t *out_ino) {
    if (!vol || !vol->Mounted || !path) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;

    uint32_t parent_ino = 0U;
    const char *leaf = NULL;
    uint32_t leaf_len = 0U;
    NTSTATUS st = ext2_resolve_parent(vol, path, &parent_ino, &leaf, &leaf_len);
    if (!NT_SUCCESS(st)) return st;

    uint32_t existing = 0U;
    if (NT_SUCCESS(ext2_dir_find_in(vol, parent_ino, leaf, leaf_len, &existing, NULL))) {
        return STATUS_OBJECT_NAME_COLLISION;
    }

    uint32_t new_ino = 0U;
    st = ext2_alloc_inode(vol, TRUE, &new_ino);
    if (!NT_SUCCESS(st)) return st;

    uint32_t dir_blk = 0U;
    st = ext2_alloc_block(vol, &dir_blk);
    if (!NT_SUCCESS(st)) {
        (void)ext2_free_inode(vol, new_ino, TRUE);
        return st;
    }

    uint8_t *buf = (uint8_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
    if (!buf) {
        (void)ext2_free_block(vol, dir_blk);
        (void)ext2_free_inode(vol, new_ino, TRUE);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    ext2_memzero(buf, vol->BlockSize);
    EXT2_DIR_ENTRY_2 *dot = (EXT2_DIR_ENTRY_2 *)buf;
    dot->inode = new_ino;
    dot->rec_len = 12U;
    dot->name_len = 1U;
    dot->file_type = EXT2_FT_DIR;
    dot->name[0] = '.';

    EXT2_DIR_ENTRY_2 *dotdot = (EXT2_DIR_ENTRY_2 *)(buf + 12U);
    dotdot->inode = parent_ino;
    dotdot->rec_len = (uint16_t)(vol->BlockSize - 12U);
    dotdot->name_len = 2U;
    dotdot->file_type = EXT2_FT_DIR;
    dotdot->name[0] = '.';
    dotdot->name[1] = '.';

    st = ext2_write_block(vol, dir_blk, buf);
    ExFreePoolWithTag(buf, EXT2_POOL_TAG);
    if (!NT_SUCCESS(st)) {
        (void)ext2_free_block(vol, dir_blk);
        (void)ext2_free_inode(vol, new_ino, TRUE);
        return st;
    }

    EXT2_INODE in;
    ext2_memzero(&in, sizeof(in));
    in.i_mode        = EXT2_S_IFDIR | (perms & 0777U);
    in.i_size        = vol->BlockSize;
    in.i_links_count = 2U;
    in.i_blocks      = vol->SectorsPerBlock;
    in.i_block[0]    = dir_blk;
    st = ext2_write_inode(vol, new_ino, &in);
    if (!NT_SUCCESS(st)) {
        (void)ext2_free_block(vol, dir_blk);
        (void)ext2_free_inode(vol, new_ino, TRUE);
        return st;
    }

    st = ext2_dir_add_entry(vol, parent_ino, leaf, leaf_len, new_ino, EXT2_FT_DIR);
    if (!NT_SUCCESS(st)) {
        (void)ext2_free_block(vol, dir_blk);
        (void)ext2_free_inode(vol, new_ino, TRUE);
        return st;
    }

    EXT2_INODE parent;
    if (NT_SUCCESS(ext2_read_inode(vol, parent_ino, &parent))) {
        parent.i_links_count++;
        (void)ext2_write_inode(vol, parent_ino, &parent);
    }
    if (out_ino) *out_ino = new_ino;
    return STATUS_SUCCESS;
}

NTSTATUS Ext2Unlink(EXT2_VOLUME *vol, const char *path) {
    if (!vol || !vol->Mounted || !path) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;

    uint32_t parent_ino = 0U;
    const char *leaf = NULL;
    uint32_t leaf_len = 0U;
    NTSTATUS st = ext2_resolve_parent(vol, path, &parent_ino, &leaf, &leaf_len);
    if (!NT_SUCCESS(st)) return st;

    uint32_t target_ino = 0U;
    st = ext2_dir_find_in(vol, parent_ino, leaf, leaf_len, &target_ino, NULL);
    if (!NT_SUCCESS(st)) return st;

    EXT2_INODE in;
    st = ext2_read_inode(vol, target_ino, &in);
    if (!NT_SUCCESS(st)) return st;
    if ((in.i_mode & EXT2_S_IFMT) == EXT2_S_IFDIR) return STATUS_FILE_IS_A_DIRECTORY;

    st = ext2_dir_remove_entry(vol, parent_ino, leaf, leaf_len, NULL);
    if (!NT_SUCCESS(st)) return st;

    if (in.i_links_count > 1U) {
        in.i_links_count--;
        return ext2_write_inode(vol, target_ino, &in);
    }

    st = ext2_truncate_blocks(vol, &in, 0ULL);
    if (!NT_SUCCESS(st)) return st;
    ext2_memzero(&in, sizeof(in));
    (void)ext2_write_inode(vol, target_ino, &in);
    return ext2_free_inode(vol, target_ino, FALSE);
}

NTSTATUS Ext2Rmdir(EXT2_VOLUME *vol, const char *path) {
    if (!vol || !vol->Mounted || !path) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;

    uint32_t parent_ino = 0U;
    const char *leaf = NULL;
    uint32_t leaf_len = 0U;
    NTSTATUS st = ext2_resolve_parent(vol, path, &parent_ino, &leaf, &leaf_len);
    if (!NT_SUCCESS(st)) return st;

    uint32_t target_ino = 0U;
    st = ext2_dir_find_in(vol, parent_ino, leaf, leaf_len, &target_ino, NULL);
    if (!NT_SUCCESS(st)) return st;
    if (target_ino == EXT2_ROOT_INO) return STATUS_INVALID_PARAMETER;

    EXT2_INODE in;
    st = ext2_read_inode(vol, target_ino, &in);
    if (!NT_SUCCESS(st)) return st;
    if ((in.i_mode & EXT2_S_IFMT) != EXT2_S_IFDIR) return STATUS_NOT_A_DIRECTORY;

    /* Verify directory contains only '.' and '..' */
    EXT2_DIRENT ents[4];
    uint32_t cnt = 0U;
    st = Ext2ReadDir(vol, target_ino, ents, 4U, &cnt);
    if (!NT_SUCCESS(st)) return st;
    for (uint32_t i = 0U; i < cnt; ++i) {
        BOOLEAN is_dot    = (ents[i].Name[0] == '.' && ents[i].Name[1] == '\0');
        BOOLEAN is_dotdot = (ents[i].Name[0] == '.' && ents[i].Name[1] == '.' && ents[i].Name[2] == '\0');
        if (!is_dot && !is_dotdot) return STATUS_DIRECTORY_NOT_EMPTY;
    }

    st = ext2_dir_remove_entry(vol, parent_ino, leaf, leaf_len, NULL);
    if (!NT_SUCCESS(st)) return st;

    st = ext2_truncate_blocks(vol, &in, 0ULL);
    if (!NT_SUCCESS(st)) return st;
    ext2_memzero(&in, sizeof(in));
    (void)ext2_write_inode(vol, target_ino, &in);
    st = ext2_free_inode(vol, target_ino, TRUE);
    if (!NT_SUCCESS(st)) return st;

    EXT2_INODE parent;
    if (NT_SUCCESS(ext2_read_inode(vol, parent_ino, &parent)) && parent.i_links_count > 2U) {
        parent.i_links_count--;
        (void)ext2_write_inode(vol, parent_ino, &parent);
    }
    return STATUS_SUCCESS;
}

NTSTATUS Ext2ReadDir(EXT2_VOLUME *vol, uint32_t dir_ino, EXT2_DIRENT *out_entries,
                     uint32_t max_entries, uint32_t *out_count) {
    if (!vol || !vol->Mounted || !out_entries || !out_count) return STATUS_INVALID_PARAMETER;
    EXT2_INODE dir;
    NTSTATUS st = ext2_read_inode(vol, dir_ino, &dir);
    if (!NT_SUCCESS(st)) return st;
    if ((dir.i_mode & EXT2_S_IFMT) != EXT2_S_IFDIR) return STATUS_NOT_A_DIRECTORY;

    uint64_t dsize = ext2_inode_get_size(&dir);
    uint64_t nblocks = (dsize + vol->BlockSize - 1ULL) / vol->BlockSize;
    uint8_t *buf = (uint8_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
    if (!buf) return STATUS_INSUFFICIENT_RESOURCES;

    uint32_t count = 0U;
    for (uint64_t lb = 0ULL; lb < nblocks && count < max_entries; ++lb) {
        uint32_t pblk = 0U;
        BOOLEAN dummy = FALSE;
        st = ext2_map_block(vol, &dir, lb, FALSE, &pblk, &dummy);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(buf, EXT2_POOL_TAG);
            return st;
        }
        if (pblk == 0U) continue;
        st = ext2_read_block(vol, pblk, buf);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(buf, EXT2_POOL_TAG);
            return st;
        }
        uint32_t off = 0U;
        while (off + 8U <= vol->BlockSize && count < max_entries) {
            const EXT2_DIR_ENTRY_2 *de = (const EXT2_DIR_ENTRY_2 *)(buf + off);
            if (de->rec_len < 8U || off + de->rec_len > vol->BlockSize) break;
            if (de->inode != 0U) {
                out_entries[count].InodeNum = de->inode;
                out_entries[count].FileType = de->file_type;
                uint32_t nl = de->name_len;
                ext2_memcpy(out_entries[count].Name, de->name, nl);
                out_entries[count].Name[nl] = '\0';
                count++;
            }
            off += de->rec_len;
        }
    }
    ExFreePoolWithTag(buf, EXT2_POOL_TAG);
    *out_count = count;
    return STATUS_SUCCESS;
}

/* ============================================================================
 * Public API: 64-Bit Read, Write, Truncate
 * ============================================================================ */
NTSTATUS Ext2Read(EXT2_VOLUME *vol, uint32_t ino, uint64_t offset, void *buf,
                  uint32_t len, uint32_t *out_read) {
    if (!vol || !vol->Mounted || (!buf && len > 0U)) return STATUS_INVALID_PARAMETER;
    if (out_read) *out_read = 0U;
    if (len == 0U) return STATUS_SUCCESS;

    EXT2_INODE in;
    NTSTATUS st = ext2_read_inode(vol, ino, &in);
    if (!NT_SUCCESS(st)) return st;
    if ((in.i_mode & EXT2_S_IFMT) == EXT2_S_IFDIR) return STATUS_FILE_IS_A_DIRECTORY;

    uint64_t fsize = ext2_inode_get_size(&in);
    if (offset >= fsize) return STATUS_SUCCESS;
    uint32_t to_read = len;
    if ((uint64_t)to_read > fsize - offset) to_read = (uint32_t)(fsize - offset);

    uint8_t *blk_buf = (uint8_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
    if (!blk_buf) return STATUS_INSUFFICIENT_RESOURCES;

    uint8_t *dst = (uint8_t *)buf;
    uint32_t done = 0U;
    while (done < to_read) {
        uint64_t cur = offset + done;
        uint64_t lblk = cur / vol->BlockSize;
        uint32_t boff = (uint32_t)(cur % vol->BlockSize);
        uint32_t chunk = vol->BlockSize - boff;
        if (chunk > to_read - done) chunk = to_read - done;

        uint32_t pblk = 0U;
        BOOLEAN dummy = FALSE;
        st = ext2_map_block(vol, &in, lblk, FALSE, &pblk, &dummy);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
            return st;
        }
        if (pblk == 0U) {
            /* Sparse hole reads back as zeros */
            ext2_memzero(dst + done, chunk);
        } else {
            st = ext2_read_block(vol, pblk, blk_buf);
            if (!NT_SUCCESS(st)) {
                ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
                return st;
            }
            ext2_memcpy(dst + done, blk_buf + boff, chunk);
        }
        done += chunk;
    }

    ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
    if (out_read) *out_read = done;
    return STATUS_SUCCESS;
}

NTSTATUS Ext2Write(EXT2_VOLUME *vol, uint32_t ino, uint64_t offset, const void *buf,
                   uint32_t len, uint32_t *out_written) {
    if (!vol || !vol->Mounted || (!buf && len > 0U)) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;
    if (out_written) *out_written = 0U;
    if (len == 0U) return STATUS_SUCCESS;

    EXT2_INODE in;
    NTSTATUS st = ext2_read_inode(vol, ino, &in);
    if (!NT_SUCCESS(st)) return st;
    if ((in.i_mode & EXT2_S_IFMT) == EXT2_S_IFDIR) return STATUS_FILE_IS_A_DIRECTORY;

    uint8_t *blk_buf = (uint8_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
    if (!blk_buf) return STATUS_INSUFFICIENT_RESOURCES;

    const uint8_t *src = (const uint8_t *)buf;
    uint32_t done = 0U;
    BOOLEAN dirty_ino = FALSE;

    while (done < len) {
        uint64_t cur = offset + done;
        uint64_t lblk = cur / vol->BlockSize;
        uint32_t boff = (uint32_t)(cur % vol->BlockSize);
        uint32_t chunk = vol->BlockSize - boff;
        if (chunk > len - done) chunk = len - done;

        uint32_t pblk = 0U;
        st = ext2_map_block(vol, &in, lblk, TRUE, &pblk, &dirty_ino);
        if (!NT_SUCCESS(st)) {
            if (dirty_ino) (void)ext2_write_inode(vol, ino, &in);
            ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
            return st;
        }
        if (boff != 0U || chunk != vol->BlockSize) {
            st = ext2_read_block(vol, pblk, blk_buf);
            if (!NT_SUCCESS(st)) {
                if (dirty_ino) (void)ext2_write_inode(vol, ino, &in);
                ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
                return st;
            }
        }
        ext2_memcpy(blk_buf + boff, src + done, chunk);
        st = ext2_write_block(vol, pblk, blk_buf);
        if (!NT_SUCCESS(st)) {
            if (dirty_ino) (void)ext2_write_inode(vol, ino, &in);
            ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);
            return st;
        }
        done += chunk;
    }

    ExFreePoolWithTag(blk_buf, EXT2_POOL_TAG);

    uint64_t end_off = offset + (uint64_t)done;
    if (end_off > ext2_inode_get_size(&in)) {
        ext2_inode_set_size(vol, &in, end_off);
        dirty_ino = TRUE;
    }
    if (dirty_ino) {
        st = ext2_write_inode(vol, ino, &in);
        if (!NT_SUCCESS(st)) return st;
    }
    if (out_written) *out_written = done;
    return STATUS_SUCCESS;
}

NTSTATUS Ext2Truncate(EXT2_VOLUME *vol, uint32_t ino, uint64_t new_size) {
    if (!vol || !vol->Mounted) return STATUS_INVALID_PARAMETER;
    if (vol->ReadOnly) return STATUS_MEDIA_WRITE_PROTECTED;

    EXT2_INODE in;
    NTSTATUS st = ext2_read_inode(vol, ino, &in);
    if (!NT_SUCCESS(st)) return st;
    if ((in.i_mode & EXT2_S_IFMT) == EXT2_S_IFDIR) return STATUS_FILE_IS_A_DIRECTORY;

    uint64_t old_size = ext2_inode_get_size(&in);
    if (new_size < old_size) {
        uint64_t keep_blocks = (new_size + vol->BlockSize - 1ULL) / vol->BlockSize;
        st = ext2_truncate_blocks(vol, &in, keep_blocks);
        if (!NT_SUCCESS(st)) return st;
        /* Zero trailing bytes in the last retained partial block */
        uint32_t tail = (uint32_t)(new_size % vol->BlockSize);
        if (tail != 0U) {
            uint32_t pblk = 0U;
            BOOLEAN dummy = FALSE;
            st = ext2_map_block(vol, &in, new_size / vol->BlockSize, FALSE, &pblk, &dummy);
            if (NT_SUCCESS(st) && pblk != 0U) {
                uint8_t *buf = (uint8_t *)ExAllocatePoolWithTag(vol->BlockSize, EXT2_POOL_TAG);
                if (!buf) return STATUS_INSUFFICIENT_RESOURCES;
                if (NT_SUCCESS(ext2_read_block(vol, pblk, buf))) {
                    ext2_memzero(buf + tail, vol->BlockSize - tail);
                    (void)ext2_write_block(vol, pblk, buf);
                }
                ExFreePoolWithTag(buf, EXT2_POOL_TAG);
            }
        }
    }
    ext2_inode_set_size(vol, &in, new_size);
    return ext2_write_inode(vol, ino, &in);
}
