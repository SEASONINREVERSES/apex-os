/* ============================================================================
 * Paragon OS Milestone 66 — Structured Subsystem & WDM Bus Init Registry
 * Extracted from base/ntos/init/main64.c so Executive subsystems and storage /
 * USB / network drivers initialize via a clean declarative registry and WDM
 * Bus PDO -> FDO StartDevice lifecycle without bloating main64.c.
 * ============================================================================ */
#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ob.h"
#include "apex_ldr.h"
#include "apex_k32.h"
#include "apex_io.h"
#include "apex_drv.h"
#include "apex_cm.h"
#include "apex_lpc.h"
#include "apex_se.h"
#include "apex_eventlog.h"
#include "apex_termsrv.h"
#include "apex_net.h"
#include "apex_blk.h"
#include "apex_usb.h"
#include "apex_pcie.h"
#include "apex_ahci.h"
#include "apex_nvme.h"
#include "apex_virtio_scsi.h"
#include "apex_multiboot2.h"
#include "apex_m66.h"
#include "apex_m67.h"
#include "apex_m68.h"
#include "arch/amd64/apex_arch64.h"

extern void Ke64YieldToNextThread(void);
static void init64_ndis_wrap(void)  { (void)NdisInitialize(); }
static void init64_tcpip_wrap(void) { (void)TcpIpInitialize(); }
static void init64_m67_wrap(void)   { M67Initialize(1024, 768); }

typedef void (*INIT64_VOID_FN)(void);

typedef struct _INIT64_SUBSYS_DESC {
    const char    *Name;
    INIT64_VOID_FN InitFn;
    BOOLEAN        NonBlocking;
} INIT64_SUBSYS_DESC;

static const INIT64_SUBSYS_DESC g_ExecSubsysRegistry[] = {
    { "ObManager",      ObInitializeObjectManager,            FALSE },
    { "PeLoader",       LdrInitialize,                        FALSE },
    { "K32Subsys",      K32Initialize,                        FALSE },
    { "IoManager",      IoInitializeManager,                  FALSE },
    { "IrqDpcSubsys",   KiInitializeInterruptAndDpcSubsystem, FALSE },
    { "M66ExecSync",    M66Initialize,                        FALSE },
    { "M67Win32k",      init64_m67_wrap,                      FALSE },
    { "M68Winlogon",    M68Initialize,                        FALSE },
    { "CmRegistry",     CmInitializeRegistry,                 FALSE },
    { "LpcSubsys",      LpcInitialize,                        FALSE },
    { "EventLog",       EventLogInitialize,                   FALSE },
    { "SeMonitor",      SeInitializeSecurityMonitor,          FALSE },
    { "TermSrv",        TermsrvInitialize,                    FALSE },
    { "NdisMiniport",   init64_ndis_wrap,                       TRUE  },
    { "TcpIpStack",     init64_tcpip_wrap,                      TRUE  },
    { "BlkCore",        ApexBlkInitialize,                    FALSE },
};

static NTSTATUS init64_wdm_noop(M66_WDM_DEVICE *dev) {
    (void)dev;
    return STATUS_SUCCESS;
}

static void init64_register_wdm_bus_node(uint32_t bus_type, uint32_t vid, uint32_t pid,
                                         const char *name, BOOLEAN removable) {
    M66_WDM_DEVICE *pdo = Wdm66EnumeratePdo(bus_type, vid, pid, name);
    if (!pdo) return;
    if (NT_SUCCESS(Wdm66AttachFdo(pdo, init64_wdm_noop))) {
        (void)Wdm66StartDevice(pdo, init64_wdm_noop);
        if (removable) Io66ConfigureRemovable(pdo, TRUE);
    }
}

void Init64RunBootSubsystems(const APEX_MB2_INFO *mb2, BOOLEAN *out_disk_ok) {
    for (SIZE_T i = 0U; i < sizeof(g_ExecSubsysRegistry) / sizeof(g_ExecSubsysRegistry[0]); ++i) {
        if (g_ExecSubsysRegistry[i].InitFn) {
            g_ExecSubsysRegistry[i].InitFn();
        }
    }

    /* Bus Enumeration (PDO) -> Driver Attachment (FDO) -> StartDevice */
    if (NT_SUCCESS(UsbXhciInitialize())) {
        init64_register_wdm_bus_node(2U, 0x1B36U, 0x000DU, "usb-xhci-fdo", TRUE);
    }

    Ke64YieldToNextThread();

    BOOLEAN ata_ok = NT_SUCCESS(AtaDriverEntry());
    if (ata_ok) {
        init64_register_wdm_bus_node(1U, 0x8086U, 0x7010U, "ata-ide-fdo", FALSE);
    }
    if (mb2 && mb2->HasAcpiRsdp) {
        PcieEcamSetAcpiRoot(mb2->AcpiRsdtOrXsdtAddr, mb2->AcpiRevision);
    }
    (void)PcieEcamInitialize();

    BOOLEAN ahci_ok = NT_SUCCESS(AhciDriverEntry());
    if (ahci_ok) {
        init64_register_wdm_bus_node(1U, 0x8086U, 0x2922U, "sata-ahci-fdo", FALSE);
    }
    if (NT_SUCCESS(NvmeDriverEntry())) {
        init64_register_wdm_bus_node(1U, 0x1B36U, 0x0010U, "nvme-pcie-fdo", FALSE);
    }
    if (NT_SUCCESS(VirtioScsiDriverEntry())) {
        init64_register_wdm_bus_node(1U, 0x1AF4U, 0x1004U, "virtio-scsi-fdo", FALSE);
    }

    BOOLEAN disk_ok = ((ata_ok || ahci_ok) && NT_SUCCESS(Fat32DriverEntry()));
    if (out_disk_ok) *out_disk_ok = disk_ok;
}
