#define APEX_HOST_BUILD 1
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "public/include/apex_multiboot2.h"
#include "public/include/apex_gop_fb.h"

static int g_Pass = 0;
static int g_Fail = 0;

static void check(int cond, const char *name) {
    if (cond) {
        g_Pass++;
    } else {
        g_Fail++;
        fprintf(stderr, "[M60_HOST_FAIL] %s\n", name);
    }
}

static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static void wr64(uint8_t *p, uint64_t v) {
    wr32(p, (uint32_t)(v & 0xFFFFFFFFULL));
    wr32(p + 4, (uint32_t)(v >> 32));
}

int main(void) {
    uint8_t buf[512];
    memset(buf, 0, sizeof(buf));
    size_t off = 8;

    /* Tag 1: CMDLINE */
    const char *cmd = "apex_mode=diag apex_res=1024x768";
    size_t clen = strlen(cmd) + 1;
    uint32_t t1_sz = (uint32_t)(8 + clen);
    wr32(buf + off, MB2_TAG_TYPE_CMDLINE);
    wr32(buf + off + 4, t1_sz);
    memcpy(buf + off + 8, cmd, clen);
    off += (t1_sz + 7U) & ~7U;

    /* Tag 8: FRAMEBUFFER (1024x768x32 RGB at 0xFC000000) */
    wr32(buf + off, MB2_TAG_TYPE_FRAMEBUFFER);
    wr32(buf + off + 4, 32U);
    wr64(buf + off + 8, 0x00000000FC000000ULL);
    wr32(buf + off + 16, 4096U);
    wr32(buf + off + 20, 1024U);
    wr32(buf + off + 24, 768U);
    buf[off + 28] = 32U;
    buf[off + 29] = MB2_FB_TYPE_RGB;
    off += 32U;

    /* Tag 12: EFI64 */
    wr32(buf + off, MB2_TAG_TYPE_EFI64);
    wr32(buf + off + 4, 16U);
    wr64(buf + off + 8, 0x000000007F123450ULL);
    off += 16U;

    /* Tag 15: ACPI_NEW (RSDP v2) */
    wr32(buf + off, MB2_TAG_TYPE_ACPI_NEW);
    wr32(buf + off + 4, 44U);
    memcpy(buf + off + 8, "RSD PTR ", 8);
    memcpy(buf + off + 8 + 9, "BOCHS ", 6);
    buf[off + 8 + 15] = 2U;
    wr64(buf + off + 8 + 24, 0x000000007F800000ULL);
    off += (44U + 7U) & ~7U;

    /* Tag 0: END */
    wr32(buf + off, MB2_TAG_TYPE_END);
    wr32(buf + off + 4, 8U);
    off += 8U;

    wr32(buf, (uint32_t)off);

    APEX_MB2_INFO info;
    BOOLEAN ok = Mb2ParseInfo(buf, sizeof(buf), &info);
    check(ok == TRUE && info.Valid == TRUE, "mb2 parse valid");
    check(info.TagCount == 5U, "mb2 tag count == 5");
    check(info.HasCmdline && strcmp(info.Cmdline, cmd) == 0, "mb2 cmdline parsed");
    check(info.HasFramebuffer && info.FbAddr == 0xFC000000ULL, "mb2 fb addr");
    check(info.FbWidth == 1024U && info.FbHeight == 768U && info.FbBpp == 32U && info.FbType == MB2_FB_TYPE_RGB, "mb2 fb geometry");
    check(info.HasEfi64 && info.Efi64SystemTable == 0x7F123450ULL, "mb2 efi64");
    check(info.HasAcpiRsdp && info.AcpiRevision == 2U && info.AcpiRsdtOrXsdtAddr == 0x7F800000ULL, "mb2 acpi v2");
    check(strncmp(info.AcpiOemId, "BOCHS", 5) == 0, "mb2 acpi oem");

    /* Register GOP FB and verify */
    GopFbRegisterBootFramebuffer(info.FbAddr, info.FbWidth, info.FbHeight, info.FbPitch, info.FbBpp);
    check(GopFbIsAvailable() == TRUE, "gop fb registered");
    VIDEO_MODE_INFO vm;
    memset(&vm, 0, sizeof(vm));
    check(NT_SUCCESS(GopFbInitialize(&vm)), "gop fb init");
    check(vm.Backend == VideoBackendUefiGop && vm.Width == 1024U && vm.Height == 768U && vm.PhysBase == 0xFC000000ULL, "gop vm fields");

    /* Negative tests: truncated / missing end tag / invalid GOP */
    check(Mb2ParseInfo(buf, 8, &info) == FALSE, "mb2 reject tiny buffer");
    wr32(buf, 9999U);
    check(Mb2ParseInfo(buf, sizeof(buf), &info) == FALSE, "mb2 reject oversize total_size");
    GopFbRegisterBootFramebuffer(0ULL, 800U, 600U, 3200U, 32U);
    check(GopFbIsAvailable() == FALSE, "gop reject null phys");

    printf("[M60_HOST_TEST] pass=%d fail=%d\n", g_Pass, g_Fail);
    return (g_Fail == 0) ? 0 : 1;
}
