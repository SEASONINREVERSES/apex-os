/* ============================================================================
 * Apex OS Milestone 54 — USB xHCI Host Controller, HID, and Mass Storage (BOT)
 * MIT-licensed xHCI 1.1 driver targeting PCI class 0x0C/0x03/0x30 (qemu-xhci),
 * USB HID Boot Keyboard/Mouse, and USB Mass Storage Bulk-Only Transport (SCSI).
 * ============================================================================ */
#ifndef APEX_USB_H
#define APEX_USB_H

#include "apex_types.h"
#include "apex_ext2.h"

#define APEX_USB_MAX_DEVICES    8U
#define APEX_USB_MAX_DRIVES     4U

typedef enum _APEX_USB_DEV_KIND {
    UsbDevUnknown = 0,
    UsbDevHidKeyboard = 1,
    UsbDevHidMouse    = 2,
    UsbDevMassStorage = 3
} APEX_USB_DEV_KIND;

typedef struct _APEX_USB_DEV_SUMMARY {
    BOOLEAN           Present;
    uint8_t           SlotId;
    uint8_t           PortId;
    uint8_t           Speed;
    uint16_t          VendorId;
    uint16_t          ProductId;
    APEX_USB_DEV_KIND Kind;
    uint8_t           EpIn;
    uint8_t           EpOut;
    uint16_t          EpInMps;
    uint16_t          EpOutMps;
    uint64_t          BlockCount;
    uint32_t          BlockSize;
    char              VendorStr[12];
    char              ProductStr[20];
} APEX_USB_DEV_SUMMARY;

typedef struct _APEX_USB_INFO {
    BOOLEAN  ControllerFound;
    uint8_t  PciBus;
    uint8_t  PciDev;
    uint8_t  PciFunc;
    uint16_t HciVersion;
    uint8_t  MaxPorts;
    uint8_t  MaxSlots;
    uint32_t DeviceCount;
    uint32_t HidKbdCount;
    uint32_t HidMouseCount;
    uint32_t MassStorageCount;
    APEX_USB_DEV_SUMMARY Devices[APEX_USB_MAX_DEVICES];
} APEX_USB_INFO;

/* Host-testable protocol helpers (TRB, HID report, BOT CBW/CSW, SCSI CDB) */
void     UsbHidDecodeKbdReport(const uint8_t report[8], uint8_t *out_mods, uint8_t *out_vk, char *out_ascii);
void     UsbHidDecodeMouseReport(const uint8_t report[4], int8_t *out_dx, int8_t *out_dy, uint8_t *out_buttons);
void     UsbBotBuildCbw(uint8_t cbw[31], uint32_t tag, uint32_t xfer_len, BOOLEAN dir_in,
                        const uint8_t *cdb, uint8_t cdb_len);
BOOLEAN  UsbBotValidateCsw(const uint8_t csw[13], uint32_t expected_tag, uint32_t *out_residue);
void     UsbScsiBuildRead10(uint8_t cdb[10], uint32_t lba, uint16_t count);
void     UsbScsiBuildWrite10(uint8_t cdb[10], uint32_t lba, uint16_t count);

#ifndef APEX_HOST_BUILD
NTSTATUS        UsbXhciInitialize(void);
const APEX_USB_INFO *UsbGetInfo(void);
void            UsbPollHid(void);
APEX_BLOCK_DEV *UsbMscGetBlockDev(uint32_t drive_idx);
NTSTATUS        UsbMscReadSectors(uint32_t drive_idx, uint64_t lba, uint32_t count, void *buf);
NTSTATUS        UsbMscWriteSectors(uint32_t drive_idx, uint64_t lba, uint32_t count, const void *buf);
#endif

#endif /* APEX_USB_H */
