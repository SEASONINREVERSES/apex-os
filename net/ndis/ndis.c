#include "apex_types.h"
#include "apex_hal.h"
#include "apex_io.h"
#include "apex_net.h"
#include "apex_eventlog.h"

#define PCI_CONFIG_ADDRESS 0x0CF8U
#define PCI_CONFIG_DATA    0x0CFCU

/* RTL8139 Registers */
#define RTL_REG_TSD0       0x10U
#define RTL_REG_TSAD0      0x20U
#define RTL_REG_RBSTART    0x30U
#define RTL_REG_CMD        0x37U
#define RTL_REG_CAPR       0x38U
#define RTL_REG_IMR        0x3CU
#define RTL_REG_ISR        0x3EU
#define RTL_REG_RCR        0x44U
#define RTL_REG_CONFIG1    0x52U

#define RTL_RX_RING_SIZE   8192U
#define RTL_RX_BUF_TOTAL   (RTL_RX_RING_SIZE + 16U + 1536U)

static NDIS_ADAPTER_INFO g_PrimaryAdapter;
static uint8_t __attribute__((aligned(4096))) g_RtlRxRing[RTL_RX_BUF_TOTAL];
static uint8_t __attribute__((aligned(4096))) g_RtlTxBufs[4][2048];
static ULONG    g_TxDescIdx = 0;
static uint16_t g_RxReadOff = 0;

static inline void outl(uint16_t port, uint32_t val) {
    __asm__ __volatile__ ("outl %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint32_t inl(uint16_t port) {
    uint32_t val;
    __asm__ __volatile__ ("inl %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}
static inline void outw(uint16_t port, uint16_t val) {
    __asm__ __volatile__ ("outw %0, %1" : : "a"(val), "Nd"(port));
}

static uint32_t kernel_bss_to_phys32(const void *ptr) {
#ifdef __x86_64__
    return (uint32_t)((uint64_t)(uintptr_t)ptr - 0xFFFFFFFF80000000ULL);
#else
    return (uint32_t)((uintptr_t)ptr - 0x80000000U);
#endif
}

static uint32_t pci_read32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset) {
    uint32_t addr = 0x80000000U | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) |
                    ((uint32_t)func << 8) | (offset & 0xFCU);
    outl(PCI_CONFIG_ADDRESS, addr);
    return inl(PCI_CONFIG_DATA);
}

static void pci_write32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset, uint32_t val) {
    uint32_t addr = 0x80000000U | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) |
                    ((uint32_t)func << 8) | (offset & 0xFCU);
    outl(PCI_CONFIG_ADDRESS, addr);
    outl(PCI_CONFIG_DATA, val);
}

NTSTATUS NdisInitialize(void) {
    g_PrimaryAdapter.AdapterName     = "RTL8139 (NDIS DMA Miniport)";
    g_PrimaryAdapter.HardwarePresent = FALSE;
    g_PrimaryAdapter.IoBase          = 0;
    g_PrimaryAdapter.IpAddress       = 0x0A00020FU; /* 10.0.2.15 */
    g_PrimaryAdapter.GatewayIp       = 0x0A000202U; /* 10.0.2.2 */
    g_PrimaryAdapter.TxPackets       = 0;
    g_PrimaryAdapter.RxPackets       = 0;
    g_TxDescIdx                      = 0;
    g_RxReadOff                      = 0;

    PDRIVER_OBJECT ndis_drv = IoCreateDriver("ndis.sys");
    if (ndis_drv) {
        PDEVICE_OBJECT dev = NULL;
        IoCreateDevice(ndis_drv, 0, "\\Device\\Ndis", DO_DIRECT_IO, &dev);
    }

    for (uint8_t dev = 0; dev < 32; ++dev) {
        uint32_t id = pci_read32(0, dev, 0, 0x00);
        if (id == 0xFFFFFFFFU) continue;
        if ((id & 0xFFFFU) == 0x10ECU && ((id >> 16) & 0xFFFFU) == 0x8139U) {
            uint32_t cmd = pci_read32(0, dev, 0, 0x04);
            pci_write32(0, dev, 0, 0x04, cmd | 0x05U); /* Bus Master + I/O */

            uint16_t io = (uint16_t)(pci_read32(0, dev, 0, 0x10) & ~0x03U);
            g_PrimaryAdapter.IoBase          = io;
            g_PrimaryAdapter.HardwarePresent = TRUE;

            /* 1. Power on & software reset */
            HalOutByte((uint16_t)(io + RTL_REG_CONFIG1), 0x00);
            HalOutByte((uint16_t)(io + RTL_REG_CMD), 0x10);
            for (ULONG w = 0; w < 100000U; ++w) {
                if ((HalInByte((uint16_t)(io + RTL_REG_CMD)) & 0x10U) == 0) break;
            }

            /* 2. Read hardware MAC address */
            for (uint16_t i = 0; i < 6; ++i) {
                g_PrimaryAdapter.MacAddress[i] = HalInByte((uint16_t)(io + i));
            }

            /* 3. Program 32-bit physical RX ring buffer address */
            outl((uint16_t)(io + RTL_REG_RBSTART), kernel_bss_to_phys32(g_RtlRxRing));
            outw((uint16_t)(io + RTL_REG_IMR), 0x0000U); /* Polling mode */

            /* 4. Configure RCR: RBLEN=00 (8 KiB + 16), WRAP=0 (bit 7 clear so DMA
             *    writes wrap modulo RTL_RX_RING_SIZE to match NdisPollReceiveFrame),
             *    and AB | AM | APM | AAP (0x0F). Bit 7 (0x80) disables mid-packet
             *    wrapping and overflows linearly past offset 8192. */
            outl((uint16_t)(io + RTL_REG_RCR), 0x0000000FU);

            /* 5. Enable RX + TX */
            HalOutByte((uint16_t)(io + RTL_REG_CMD), 0x0C);

            PDRIVER_OBJECT nic_drv = IoCreateDriver("rtl8139.sys");
            if (nic_drv) {
                PDEVICE_OBJECT nic_dev = NULL;
                IoCreateDevice(nic_drv, 0, "\\Device\\NetAdapter0", DO_DIRECT_IO, &nic_dev);
            }
            EventLogWrite(4201U, EventInfo, "rtl8139", "RTL8139 PCI NIC initialized (DMA RX/TX enabled).");
            return STATUS_SUCCESS;
        }
    }

    g_PrimaryAdapter.AdapterName   = "Loopback (Software NDIS)";
    g_PrimaryAdapter.MacAddress[0] = 0x52; g_PrimaryAdapter.MacAddress[1] = 0x54;
    g_PrimaryAdapter.MacAddress[2] = 0x00; g_PrimaryAdapter.MacAddress[3] = 0x12;
    g_PrimaryAdapter.MacAddress[4] = 0x34; g_PrimaryAdapter.MacAddress[5] = 0x56;
    return STATUS_SUCCESS;
}

PNDIS_ADAPTER_INFO NdisGetPrimaryAdapter(void) {
    return &g_PrimaryAdapter;
}

NTSTATUS NdisTransmitRawFrame(const uint8_t *frame, uint16_t length) {
    if (!frame || length == 0 || length > 1518U) return STATUS_INVALID_PARAMETER;
    if (!g_PrimaryAdapter.HardwarePresent) {
        g_PrimaryAdapter.TxPackets++;
        return STATUS_SUCCESS;
    }

    uint16_t send_len = (length < 60U) ? 60U : length;
    uint8_t *tx_buf   = g_RtlTxBufs[g_TxDescIdx];
    for (uint16_t i = 0; i < length; ++i) tx_buf[i] = frame[i];
    for (uint16_t i = length; i < send_len; ++i) tx_buf[i] = 0;

    uint16_t io = g_PrimaryAdapter.IoBase;
    outl((uint16_t)(io + RTL_REG_TSAD0 + g_TxDescIdx * 4U), kernel_bss_to_phys32(tx_buf));
    outl((uint16_t)(io + RTL_REG_TSD0  + g_TxDescIdx * 4U), (uint32_t)send_len);

    g_TxDescIdx = (g_TxDescIdx + 1U) & 3U;
    g_PrimaryAdapter.TxPackets++;
    return STATUS_SUCCESS;
}

uint16_t NdisPollReceiveFrame(uint8_t *out_frame, uint16_t max_len) {
    if (!g_PrimaryAdapter.HardwarePresent || !out_frame || max_len == 0) return 0;
    uint16_t io = g_PrimaryAdapter.IoBase;

    /* Bit 0 of CMD = Buffer Empty (1 = empty, 0 = packet ready) */
    if ((HalInByte((uint16_t)(io + RTL_REG_CMD)) & 0x01U) != 0) {
        return 0;
    }

    uint32_t hdr_off  = (uint32_t)g_RxReadOff % RTL_RX_RING_SIZE;
    uint16_t pkt_len  = (uint16_t)g_RtlRxRing[(hdr_off + 2U) % RTL_RX_RING_SIZE] |
                        ((uint16_t)g_RtlRxRing[(hdr_off + 3U) % RTL_RX_RING_SIZE] << 8);
    uint16_t payload  = (pkt_len >= 4U) ? (uint16_t)(pkt_len - 4U) : 0; /* Strip FCS */
    uint16_t copy_len = (payload < max_len) ? payload : max_len;

    for (uint16_t i = 0; i < copy_len; ++i) {
        out_frame[i] = g_RtlRxRing[(hdr_off + 4U + (uint32_t)i) % RTL_RX_RING_SIZE];
    }

    g_RxReadOff = (uint16_t)(((hdr_off + (uint32_t)pkt_len + 4U + 3U) & ~3U) % RTL_RX_RING_SIZE);
    outw((uint16_t)(io + RTL_REG_CAPR), (uint16_t)(g_RxReadOff - 16U));
    outw((uint16_t)(io + RTL_REG_ISR), 0x0001U);

    g_PrimaryAdapter.RxPackets++;
    return copy_len;
}

NTSTATUS NdisSendPacket(PNDIS_PACKET packet) {
    if (!packet || !packet->Head || packet->TotalLength == 0) return STATUS_INVALID_PARAMETER;
    return NdisTransmitRawFrame((const uint8_t *)packet->Head->VirtualAddress, (uint16_t)packet->Head->Length);
}
