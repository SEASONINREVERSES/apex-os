#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "apex_types.h"
#include "apex_drv.h"
#include "apex_win32k.h"

/* Host test for M46 virtio-gpu 2D PCI capability parser & mode state */
extern BOOLEAN VirtioGpuParseCapsForTest(const PCI_DEVICE_INFO *dev,
                                         uint8_t *out_common_bar, uint32_t *out_common_off,
                                         uint8_t *out_notify_bar, uint32_t *out_notify_off,
                                         uint32_t *out_notify_mult);


/* Host stubs required by drivers/bus/pci_bus.c */
void HalDisplayString(PCSTR s) { (void)s; }
void HalPrintDec(ULONG v)      { (void)v; }
void HalPrintHex(ULONG v)      { (void)v; }
void HalPutChar(char c)        { (void)c; }

static uint8_t g_MockPciCfg[256];
static int g_TestsRun = 0;
static int g_TestsPassed = 0;

static uint32_t mock_pci_read32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off) {
    if (bus != 0 || dev != 2 || func != 0) return 0xFFFFFFFFU;
    uint32_t v = 0;
    memcpy(&v, &g_MockPciCfg[off & 0xFCU], 4);
    return v;
}

static void mock_pci_write32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off, uint32_t val) {
    if (bus != 0 || dev != 2 || func != 0) return;
    memcpy(&g_MockPciCfg[off & 0xFCU], &val, 4);
}

static void write_u16(uint8_t off, uint16_t v) { memcpy(&g_MockPciCfg[off], &v, 2); }
static void write_u32(uint8_t off, uint32_t v) { memcpy(&g_MockPciCfg[off], &v, 4); }

static void setup_valid_virtio_gpu_pci(PCI_DEVICE_INFO *dev) {
    memset(g_MockPciCfg, 0, sizeof(g_MockPciCfg));
    memset(dev, 0, sizeof(*dev));
    dev->Bus = 0; dev->Device = 2; dev->Function = 0;
    dev->VendorId = 0x1AF4U;
    dev->DeviceId = 0x1050U;
    dev->Bars[4].Present     = TRUE;
    dev->Bars[4].IsIo        = FALSE;
    dev->Bars[4].Is64Bit     = TRUE;
    dev->Bars[4].BaseAddress = 0xFE000000ULL;
    dev->Bars[4].Size        = 0x00004000ULL;

    write_u16(0x00, 0x1AF4U);
    write_u16(0x02, 0x1050U);
    write_u16(0x06, 0x0010U); /* Capabilities List bit */
    g_MockPciCfg[0x34] = 0x40U;

    /* Cap 1 @ 0x40: COMMON_CFG on BAR4 offset 0x0000 len 0x1000 */
    g_MockPciCfg[0x40] = 0x09U; /* PCI_CAP_ID_VNDR */
    g_MockPciCfg[0x41] = 0x50U; /* next */
    g_MockPciCfg[0x42] = 16U;
    g_MockPciCfg[0x43] = 1U;    /* COMMON_CFG */
    g_MockPciCfg[0x44] = 4U;    /* BAR 4 */
    write_u32(0x48, 0x0000U);
    write_u32(0x4C, 0x1000U);

    /* Cap 2 @ 0x50: NOTIFY_CFG on BAR4 offset 0x3000 len 0x1000 mult=4 */
    g_MockPciCfg[0x50] = 0x09U;
    g_MockPciCfg[0x51] = 0x00U;
    g_MockPciCfg[0x52] = 20U;
    g_MockPciCfg[0x53] = 2U;    /* NOTIFY_CFG */
    g_MockPciCfg[0x54] = 4U;    /* BAR 4 */
    write_u32(0x58, 0x3000U);
    write_u32(0x5C, 0x1000U);
    write_u32(0x60, 4U);        /* notify_off_multiplier */
}

#define CHECK(cond, msg) do { \
    g_TestsRun++; \
    if (!(cond)) { fprintf(stderr, "[FAIL] %s\n", msg); exit(1); } \
    g_TestsPassed++; \
} while (0)

int main(void) {
    PciSetConfigOps(mock_pci_read32, mock_pci_write32);

    /* Test 1: Valid virtio-gpu-pci capabilities */
    PCI_DEVICE_INFO dev;
    setup_valid_virtio_gpu_pci(&dev);
    uint8_t cbar = 0, nbar = 0;
    uint32_t coff = 0, noff = 0, nmult = 0;
    BOOLEAN ok = VirtioGpuParseCapsForTest(&dev, &cbar, &coff, &nbar, &noff, &nmult);
    CHECK(ok == TRUE, "Valid virtio-gpu PCI caps parsed");
    CHECK(cbar == 4 && coff == 0x0000U, "COMMON_CFG BAR4 offset 0x0000");
    CHECK(nbar == 4 && noff == 0x3000U && nmult == 4U, "NOTIFY_CFG BAR4 offset 0x3000 mult 4");

    /* Test 2: Missing Capabilities List status bit rejected */
    setup_valid_virtio_gpu_pci(&dev);
    write_u16(0x06, 0x0000U);
    CHECK(VirtioGpuParseCapsForTest(&dev, NULL, NULL, NULL, NULL, NULL) == FALSE,
          "Rejects device without PCI Capabilities List bit");

    /* Test 3: Out-of-bounds BAR length rejected */
    setup_valid_virtio_gpu_pci(&dev);
    write_u32(0x5C, 0x2000U); /* 0x3000 + 0x2000 > BAR4 size 0x4000 */
    CHECK(VirtioGpuParseCapsForTest(&dev, NULL, NULL, NULL, NULL, NULL) == FALSE,
          "Rejects capability exceeding BAR bounds");

    /* Test 4: Self-looping capability pointer terminates safely */
    setup_valid_virtio_gpu_pci(&dev);
    g_MockPciCfg[0x41] = 0x40U; /* self loop before NOTIFY_CFG */
    CHECK(VirtioGpuParseCapsForTest(&dev, NULL, NULL, NULL, NULL, NULL) == FALSE,
          "Terminates safely on self-looping capability list");

    /* Test 5: Mode switch (AUTO / FAIL / OFF) */
    VideoSetVirtioGpuMode(VIDEO_VIRTIO_FAIL);
    CHECK(VideoGetVirtioGpuMode() == VIDEO_VIRTIO_FAIL, "VIDEO_VIRTIO_FAIL mode stored");
    VideoSetVirtioGpuMode(VIDEO_VIRTIO_OFF);
    CHECK(VideoGetVirtioGpuMode() == VIDEO_VIRTIO_OFF, "VIDEO_VIRTIO_OFF mode stored");
    VideoSetVirtioGpuMode(VIDEO_VIRTIO_AUTO);
    CHECK(VideoGetVirtioGpuMode() == VIDEO_VIRTIO_AUTO, "VIDEO_VIRTIO_AUTO mode restored");

    printf("[HOST_M46TEST PASS] %d/%d assertions passed\n", g_TestsPassed, g_TestsRun);
    return 0;
}
