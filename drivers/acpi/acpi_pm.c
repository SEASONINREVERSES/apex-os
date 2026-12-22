#include "apex_types.h"
#include "apex_hal.h"
#include "apex_tjf.h"

static inline void outw(uint16_t port, uint16_t val) {
    __asm__ __volatile__ ("outw %0, %1" : : "a"(val), "Nd"(port));
}

void __attribute__((noreturn)) AcpiShutdownSystem(void) {
    HalDisplayString("\n[ACPI] Initiating clean ACPI S5 power-off...\n");
    __asm__ __volatile__ ("cli");
    /* QEMU PIIX4 / Bochs ACPI PM1a_CNT S5 shutdown ports */
    outw(0x0604U, 0x2000U);
    outw(0xB004U, 0x2000U);
    outw(0x4004U, 0x3400U); /* VirtualBox fallback */
    for (;;) {
        __asm__ __volatile__ ("hlt");
    }
}

void __attribute__((noreturn)) AcpiRebootSystem(void) {
    HalDisplayString("\n[ACPI] Initiating clean system reboot...\n");
    __asm__ __volatile__ ("cli");
    /* Pulse 8042 keyboard controller reset line */
    for (ULONG i = 0; i < 100000U; ++i) {
        if ((HalInByte(0x64U) & 0x02U) == 0) break;
    }
    HalOutByte(0x64U, 0xFEU);
    /* Fallback: PCI reset register 0xCF9 */
    HalOutByte(0x0CF9U, 0x06U);
    for (;;) {
        __asm__ __volatile__ ("hlt");
    }
}

static uint64_t g_AcpiRsdpAddr = 0ULL;
static uint8_t  g_AcpiRsdpRev  = 0U;
static char     g_AcpiOemId[8] = "NONE";

void AcpiRegisterRsdp(uint64_t rsdp_addr, uint8_t revision, PCSTR oem_id) {
    g_AcpiRsdpAddr = rsdp_addr;
    g_AcpiRsdpRev  = revision;
    if (oem_id && oem_id[0]) {
        size_t i = 0;
        while (i < 6U && oem_id[i]) { g_AcpiOemId[i] = oem_id[i]; i++; }
        g_AcpiOemId[i] = '\0';
    }
}

uint8_t AcpiGetRsdpRevision(void) { return g_AcpiRsdpRev; }
uint64_t AcpiGetRsdpAddr(void)    { return g_AcpiRsdpAddr; }
PCSTR AcpiGetRsdpOemId(void)      { return g_AcpiOemId; }
