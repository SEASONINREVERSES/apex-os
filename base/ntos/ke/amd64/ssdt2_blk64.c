#include "apex_types.h"
#include "apex_mm.h"
#include "apex_blk.h"
#include "arch/amd64/apex_arch64.h"

/* ============================================================================
 * Apex OS Milestone 61: SSDT Table 2 Storage & Partition Syscalls (0x2030..0x2039)
 * Extracted out of arch64.c to keep the kernel syscall dispatch modular.
 * ============================================================================ */

NTSTATUS ApexDispatchBlkSyscall64(uint64_t ordinal,
                                  uint64_t a0,
                                  uint64_t a1,
                                  uint64_t a2,
                                  uint64_t a3) {
    switch (ordinal) {
        case SYSCALL64_BLK_LIST_DISKS: {
            uint32_t max_e = (uint32_t)a1;
            if (max_e > APEX_BLK_MAX_DISKS) max_e = APEX_BLK_MAX_DISKS;
            uint32_t total = ApexBlkGetDiskCount();
            uint32_t out_cnt = (total < max_e) ? total : max_e;
            if (a0 != 0ULL && out_cnt > 0U) {
                APEX_BLK_DISK_INFO arr[APEX_BLK_MAX_DISKS];
                for (uint32_t i = 0U; i < out_cnt; ++i) {
                    NTSTATUS st = ApexBlkGetDiskInfo(i, &arr[i]);
                    if (!NT_SUCCESS(st)) return st;
                }
                if (!ApexCopyToUser64(a0, arr, (size_t)out_cnt * sizeof(APEX_BLK_DISK_INFO))) {
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            if (a2 != 0ULL) {
                if (!ApexCopyToUser64(a2, &total, sizeof(total))) {
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            return STATUS_SUCCESS;
        }

        case SYSCALL64_BLK_LIST_PARTS: {
            uint32_t disk_id = (uint32_t)a0;
            uint32_t max_e   = (uint32_t)a2;
            if (max_e > APEX_BLK_MAX_PARTS_PER_DISK) max_e = APEX_BLK_MAX_PARTS_PER_DISK;
            APEX_PART_ENTRY_INFO arr[APEX_BLK_MAX_PARTS_PER_DISK];
            uint32_t cnt = 0U, scheme = APEX_SCHEME_RAW;
            NTSTATUS st = ApexPartInspectDisk(disk_id, arr, max_e, &cnt, &scheme);
            if (!NT_SUCCESS(st)) return st;
            uint32_t copy_cnt = (cnt < max_e) ? cnt : max_e;
            if (a1 != 0ULL && copy_cnt > 0U) {
                if (!ApexCopyToUser64(a1, arr, (size_t)copy_cnt * sizeof(APEX_PART_ENTRY_INFO))) {
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            if (a3 != 0ULL) {
                uint32_t meta[2];
                meta[0] = cnt;
                meta[1] = scheme;
                if (!ApexCopyToUser64(a3, meta, sizeof(meta))) {
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            return STATUS_SUCCESS;
        }

        case SYSCALL64_BLK_LIST_VOLS: {
            uint32_t max_e = (uint32_t)a1;
            if (max_e > APEX_BLK_MAX_VOLS) max_e = APEX_BLK_MAX_VOLS;
            uint32_t total = ApexVolGetCount();
            uint32_t out_cnt = (total < max_e) ? total : max_e;
            if (a0 != 0ULL && out_cnt > 0U) {
                APEX_VOL_INFO arr[APEX_BLK_MAX_VOLS];
                for (uint32_t i = 0U; i < out_cnt; ++i) {
                    NTSTATUS st = ApexVolGetInfo(i, &arr[i]);
                    if (!NT_SUCCESS(st)) return st;
                }
                if (!ApexCopyToUser64(a0, arr, (size_t)out_cnt * sizeof(APEX_VOL_INFO))) {
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            if (a2 != 0ULL) {
                if (!ApexCopyToUser64(a2, &total, sizeof(total))) {
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            return STATUS_SUCCESS;
        }

        case SYSCALL64_BLK_CLEAN: {
            return ApexPartClean((uint32_t)a0);
        }

        case SYSCALL64_BLK_CONVERT: {
            uint32_t disk_id = (uint32_t)a0;
            uint32_t scheme  = (uint32_t)a1;
            if (scheme == APEX_SCHEME_MBR) return ApexPartConvertMbr(disk_id);
            if (scheme == APEX_SCHEME_GPT) return ApexPartConvertGpt(disk_id);
            return STATUS_INVALID_PARAMETER;
        }

        case SYSCALL64_BLK_CREATE_PART: {
            uint32_t part_idx = 0U;
            NTSTATUS st = ApexPartCreate((uint32_t)a0, (uint32_t)a1, a2, &part_idx);
            if (!NT_SUCCESS(st)) return st;
            if (a3 != 0ULL) {
                if (!ApexCopyToUser64(a3, &part_idx, sizeof(part_idx))) {
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            return STATUS_SUCCESS;
        }

        case SYSCALL64_BLK_DELETE_PART: {
            return ApexPartDelete((uint32_t)a0, (uint32_t)a1);
        }

        case SYSCALL64_BLK_SET_ACTIVE: {
            return ApexPartSetActive((uint32_t)a0, (uint32_t)a1);
        }

        case SYSCALL64_BLK_FORMAT_PART: {
            char klabel[32];
            klabel[0] = '\0';
            if (a3 != 0ULL) {
                if (!ApexCopyUserCStr64(a3, klabel, sizeof(klabel))) {
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            return ApexPartFormat((uint32_t)a0, (uint32_t)a1, (uint32_t)a2, klabel);
        }

        case SYSCALL64_BLK_RESCAN: {
            return ApexVolRescanAll();
        }

        default:
            return STATUS_INVALID_SYSTEM_SERVICE;
    }
}
