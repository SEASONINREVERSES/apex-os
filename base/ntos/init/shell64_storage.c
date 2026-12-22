#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "arch/amd64/apex_arch64.h"
#include "apex_mm.h"
#include "apex_io.h"
#include "apex_ext2.h"
#include "apex_usb.h"
#include "apex_atapi.h"
#include "apex_iso9660.h"
#include "apex_blk.h"
#include "apex_ahci.h"
#include "apex_pcie.h"
#include "apex_nvme.h"
#include "apex_virtio_scsi.h"

/* ============================================================================
 * Apex OS Milestone 61: Modular Serial Shell Storage Commands
 * Extracted from base/ntos/init/main64.c to reduce main64.c complexity while
 * preserving exact M54/M59/M61 serial output parity.
 * ============================================================================ */

static BOOLEAN sh_str_eq(const char *a, const char *b) {
    if (!a || !b) return FALSE;
    while (*a && *b) {
        if (*a != *b) return FALSE;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0') ? TRUE : FALSE;
}

static BOOLEAN sh_starts_with(const char *s, const char *pfx) {
    if (!s || !pfx) return FALSE;
    while (*pfx) {
        if (*s != *pfx) return FALSE;
        s++;
        pfx++;
    }
    return TRUE;
}

static uint32_t sh_parse_u32(const char *s) {
    uint32_t v = 0U;
    if (!s) return 0U;
    while (*s == ' ') s++;
    while (*s >= '0' && *s <= '9') {
        v = v * 10U + (uint32_t)(*s - '0');
        s++;
    }
    return v;
}

BOOLEAN ApexShellHandleStorageCmd(const char *line) {
    if (!line) return FALSE;

    if (sh_str_eq(line, "mcfg-info")) {
        PcieDumpMcfgInfo();
        return TRUE;
    }
    if (sh_str_eq(line, "nvme-info")) {
        NvmeDumpInfo();
        return TRUE;
    }
    if (sh_str_eq(line, "vscsi-info")) {
        VirtioScsiPrintInfo();
        return TRUE;
    }
    if (sh_str_eq(line, "ahci-info")) {
        AhciDumpInfo();
        return TRUE;
    }
    if (sh_str_eq(line, "disk-list")) {
        uint32_t n = ApexBlkGetDiskCount();
        Hal64Puts("[APEX_BLK] disks=");
        Hal64PrintDec(n);
        Hal64Puts("\n");
        for (uint32_t i = 0U; i < n; ++i) {
            APEX_BLK_DISK_INFO di;
            if (!NT_SUCCESS(ApexBlkGetDiskInfo(i, &di))) continue;
            Hal64Puts("[APEX_BLK_DISK] id="); Hal64PrintDec(di.DiskId);
            Hal64Puts(" name="); Hal64Puts(di.Name);
            Hal64Puts(" bus="); Hal64Puts(ApexBlkBusName(di.BusType));
            Hal64Puts(" sec_sz="); Hal64PrintDec(di.SectorSize);
            Hal64Puts(" sectors="); Hal64PrintDec((ULONG)di.SectorCount);
            Hal64Puts(" mib="); Hal64PrintDec((ULONG)di.TotalMiB);
            Hal64Puts(" scheme="); Hal64Puts(ApexPartSchemeName(di.Scheme));
            Hal64Puts(" parts="); Hal64PrintDec(di.PartitionCount);
            Hal64Puts(" ro="); Hal64PrintDec((di.Flags & APEX_BLK_FLAG_READONLY) ? 1U : 0U);
            Hal64Puts("\n");
        }
        return TRUE;
    }

    if (sh_str_eq(line, "part-list") || sh_starts_with(line, "part-list ")) {
        uint32_t did = sh_str_eq(line, "part-list") ? 0U : sh_parse_u32(line + 10);
        APEX_PART_ENTRY_INFO parts[APEX_BLK_MAX_PARTS_PER_DISK];
        uint32_t cnt = 0U, scheme = APEX_SCHEME_RAW;
        NTSTATUS st = ApexPartInspectDisk(did, parts, APEX_BLK_MAX_PARTS_PER_DISK, &cnt, &scheme);
        if (!NT_SUCCESS(st)) {
            Hal64Puts("[APEX_PART] error st="); Hal64PrintHex((uint64_t)(uint32_t)st); Hal64Puts("\n");
            return TRUE;
        }
        Hal64Puts("[APEX_PART] disk="); Hal64PrintDec(did);
        Hal64Puts(" scheme="); Hal64Puts(ApexPartSchemeName(scheme));
        Hal64Puts(" count="); Hal64PrintDec(cnt); Hal64Puts("\n");
        for (uint32_t i = 0U; i < cnt; ++i) {
            Hal64Puts("[APEX_PART_ENTRY] idx="); Hal64PrintDec(parts[i].PartIndex);
            Hal64Puts(" start="); Hal64PrintDec((ULONG)parts[i].StartLba);
            Hal64Puts(" sectors="); Hal64PrintDec((ULONG)parts[i].SectorCount);
            Hal64Puts(" mib="); Hal64PrintDec((ULONG)parts[i].SizeMiB);
            Hal64Puts(" fs="); Hal64Puts(ApexFsTypeName(parts[i].FsType));
            Hal64Puts(" active="); Hal64PrintDec(parts[i].Active);
            Hal64Puts("\n");
        }
        return TRUE;
    }

    if (sh_str_eq(line, "vol-list")) {
        (void)ApexVolRescanAll();
        uint32_t n = ApexVolGetCount();
        Hal64Puts("[APEX_VOL] volumes="); Hal64PrintDec(n); Hal64Puts("\n");
        for (uint32_t i = 0U; i < n; ++i) {
            APEX_VOL_INFO v;
            if (!NT_SUCCESS(ApexVolGetInfo(i, &v))) continue;
            Hal64Puts("[APEX_VOL_ENTRY] id="); Hal64PrintDec(v.VolId);
            Hal64Puts(" letter=");
            if (v.DriveLetter >= 'A' && v.DriveLetter <= 'Z') {
                char lt[3]; lt[0] = (char)v.DriveLetter; lt[1] = ':'; lt[2] = '\0';
                Hal64Puts(lt);
            } else {
                Hal64Puts("-");
            }
            Hal64Puts(" disk="); Hal64PrintDec(v.DiskId);
            Hal64Puts(" part="); Hal64PrintDec(v.PartIndex);
            Hal64Puts(" fs="); Hal64Puts(ApexFsTypeName(v.FsType));
            Hal64Puts(" mib="); Hal64PrintDec((ULONG)v.SizeMiB);
            Hal64Puts(" label="); Hal64Puts(v.Label[0] ? v.Label : "-");
            Hal64Puts("\n");
        }
        return TRUE;
    }

    if (sh_str_eq(line, "usb-info")) {
        const APEX_USB_INFO *uinfo = UsbGetInfo();
        Hal64Puts("[M54_USB] ctrl="); Hal64PrintDec(uinfo->ControllerFound);
        Hal64Puts(" ports="); Hal64PrintDec(uinfo->MaxPorts);
        Hal64Puts(" devs="); Hal64PrintDec(uinfo->DeviceCount);
        Hal64Puts(" kbd="); Hal64PrintDec(uinfo->HidKbdCount);
        Hal64Puts(" mouse="); Hal64PrintDec(uinfo->HidMouseCount);
        Hal64Puts(" msc="); Hal64PrintDec(uinfo->MassStorageCount);
        Hal64Puts("\n");
        for (ULONG d = 0U; d < uinfo->DeviceCount && d < APEX_USB_MAX_DEVICES; ++d) {
            const APEX_USB_DEV_SUMMARY *dv = &uinfo->Devices[d];
            if (!dv->Present) continue;
            Hal64Puts("[M54_USB_DEV] slot="); Hal64PrintDec(dv->SlotId);
            Hal64Puts(" port="); Hal64PrintDec(dv->PortId);
            Hal64Puts(" kind="); Hal64PrintDec((ULONG)dv->Kind);
            Hal64Puts(" blocks="); Hal64PrintDec((ULONG)dv->BlockCount);
            if (dv->VendorStr[0]) {
                Hal64Puts(" vendor="); Hal64Puts(dv->VendorStr);
            }
            Hal64Puts("\n");
        }
        return TRUE;
    }

    if (sh_str_eq(line, "usb-test-fat32")) {
        const APEX_USB_INFO *uinfo = UsbGetInfo();
        BOOLEAN ok = FALSE;
        for (ULONG d = 0U; d < uinfo->MassStorageCount; ++d) {
            APEX_BLOCK_DEV *bdev = UsbMscGetBlockDev(d);
            if (!bdev) continue;
            if (NT_SUCCESS(Fat32MountBlockDev(bdev))) {
                const uint8_t payload[] = "APEX_M54_USB_FAT32_LFN_OK";
                SIZE_T plen = sizeof(payload) - 1U;
                NTSTATUS wst = Fat32WriteWholeFile("\\Apex_USB_LongFile_M54.txt", payload, plen, 2U);
                if (NT_SUCCESS(wst)) {
                    uint8_t *rbuf = NULL;
                    SIZE_T rsz = 0U;
                    if (NT_SUCCESS(Fat32ReadWholeFile("\\Apex_USB_LongFile_M54.txt", &rbuf, &rsz))) {
                        BOOLEAN eq = (rsz == plen);
                        for (SIZE_T i = 0U; eq && i < plen; ++i) {
                            if (rbuf[i] != payload[i]) eq = FALSE;
                        }
                        ExFreePoolWithTag(rbuf, 0x33544146U);
                        if (eq) {
                            ok = TRUE;
                            Hal64Puts("[M54_USB_FAT32] drive="); Hal64PrintDec(d);
                            Hal64Puts(" rw_lfn=PASS\n");
                        }
                    }
                }
                Fat32RestorePrimaryVolume();
                if (ok) break;
            }
        }
        if (!ok) {
            Hal64Puts("[M54_USB_FAT32] rw_lfn=FAIL\n");
        }
        return TRUE;
    }

    if (sh_str_eq(line, "usb-test-ext2")) {
        const APEX_USB_INFO *uinfo = UsbGetInfo();
        BOOLEAN ok = FALSE;
        for (ULONG d = 0U; d < uinfo->MassStorageCount; ++d) {
            APEX_BLOCK_DEV *bdev = UsbMscGetBlockDev(d);
            if (!bdev) continue;
            EXT2_VOLUME vol;
            if (NT_SUCCESS(Ext2Mount(&vol, bdev, FALSE))) {
                const uint8_t payload[] = "APEX_M54_USB_EXT2_RW_OK";
                uint32_t plen = (uint32_t)(sizeof(payload) - 1U);
                uint32_t ino = 0U;
                NTSTATUS cst = Ext2CreateFile(&vol, "/apex_usb_m54.txt", 0644U, &ino);
                if (!NT_SUCCESS(cst)) {
                    cst = Ext2Lookup(&vol, "/apex_usb_m54.txt", &ino);
                }
                if (NT_SUCCESS(cst) && ino != 0U) {
                    uint32_t wr = 0U, rd = 0U;
                    uint8_t rbuf[64];
                    if (NT_SUCCESS(Ext2Write(&vol, ino, 0ULL, payload, plen, &wr)) && wr == plen &&
                        NT_SUCCESS(Ext2Sync(&vol)) &&
                        NT_SUCCESS(Ext2Read(&vol, ino, 0ULL, rbuf, plen, &rd)) && rd == plen) {
                        BOOLEAN eq = TRUE;
                        for (uint32_t i = 0U; i < plen; ++i) {
                            if (rbuf[i] != payload[i]) eq = FALSE;
                        }
                        if (eq) {
                            ok = TRUE;
                            Hal64Puts("[M54_USB_EXT2] drive="); Hal64PrintDec(d);
                            Hal64Puts(" rw=PASS\n");
                        }
                    }
                }
                (void)Ext2Unmount(&vol);
                if (ok) break;
            }
        }
        if (!ok) {
            Hal64Puts("[M54_USB_EXT2] rw=FAIL\n");
        }
        return TRUE;
    }

    if (sh_str_eq(line, "cd-info")) {
        const APEX_ATAPI_INFO *ai = AtapiGetInfo();
        const ISO9660_VOLUME_INFO *vi = Iso9660GetVolumeInfo();
        Hal64Puts("[CDROM] present="); Hal64PrintDec(ai->Present ? 1U : 0U);
        Hal64Puts(" model="); Hal64Puts(ai->Model[0] ? ai->Model : "none");
        Hal64Puts(" iso_mounted="); Hal64PrintDec(vi->Mounted ? 1U : 0U);
        Hal64Puts(" vol="); Hal64Puts(vi->VolumeId[0] ? vi->VolumeId : "none");
        Hal64Puts(" blocks="); Hal64PrintDec(vi->VolumeBlocks);
        Hal64Puts(" blksize="); Hal64PrintDec(vi->LogicalBlockSize);
        Hal64Puts("\n");
        return TRUE;
    }

    if (sh_str_eq(line, "cd-ls") || sh_starts_with(line, "cd-ls ")) {
        const char *cpath = sh_str_eq(line, "cd-ls") ? "\\" : (line + 6);
        FAT32_ENUM_ENTRY *ents = (FAT32_ENUM_ENTRY *)ExAllocatePoolWithTag(
            32U * sizeof(FAT32_ENUM_ENTRY), 0x33544146U);
        if (!ents) {
            Hal64Puts("[CDROM] out of memory\n");
        } else {
            ULONG cnt = 0U;
            NTSTATUS st = Iso9660EnumDirectory(cpath, "*", ents, 32U, &cnt);
            if (!NT_SUCCESS(st)) {
                Hal64Puts("[CDROM] cd-ls failed\n");
            } else {
                Hal64Puts("[CDROM] ls "); Hal64Puts(cpath);
                Hal64Puts(" count="); Hal64PrintDec(cnt); Hal64Puts("\n");
                for (ULONG i = 0U; i < cnt; ++i) {
                    Hal64Puts((ents[i].Attr & 0x10U) ? "  <DIR> " : "  FILE  ");
                    Hal64Puts(ents[i].LongName[0] ? ents[i].LongName : ents[i].Name);
                    Hal64Puts(" ("); Hal64PrintDec(ents[i].FileSize); Hal64Puts("B)\n");
                }
            }
            ExFreePoolWithTag(ents, 0x33544146U);
        }
        return TRUE;
    }

    if (sh_starts_with(line, "cd-cat ")) {
        const char *cpath = line + 7;
        uint8_t *cbuf = NULL;
        SIZE_T csz = 0U;
        NTSTATUS st = Iso9660ReadWholeFile(cpath, &cbuf, &csz);
        if (!NT_SUCCESS(st)) {
            Hal64Puts("[CDROM] cd-cat failed\n");
        } else {
            Hal64Puts("[CDROM] cat "); Hal64Puts(cpath);
            Hal64Puts(" bytes="); Hal64PrintDec((ULONG)csz); Hal64Puts("\n");
            SIZE_T lim = (csz > 512U) ? 512U : csz;
            for (SIZE_T i = 0U; i < lim; ++i) {
                char ch[2]; ch[0] = (char)cbuf[i]; ch[1] = '\0';
                Hal64Puts(ch);
            }
            Hal64Puts("\n");
            ExFreePoolWithTag(cbuf, 0x33544146U);
        }
        return TRUE;
    }

    return FALSE;
}
