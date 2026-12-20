/* ============================================================================
 * Apex OS Milestone 54 — Host Unit Tests for Clipboard, USB HID, BOT, & SCSI
 * Build:
 *   gcc -O2 -Wall -Wextra -Werror -Ipublic/include -DAPEX_HOST_BUILD \
 *       tools/m54_usb/host_m54_test.c windows/core/clipboard.c drivers/usb/xhci.c \
 *       -o build/host/host_m54_test
 * ============================================================================ */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>

#include "apex_types.h"
#include "apex_clipboard.h"
#include "apex_usb.h"

/* Minimal kernel pool stubs for windows/core/clipboard.c */
static long g_LiveAllocs = 0;

PVOID ExAllocatePoolWithTag(SIZE_T size, ULONG tag) {
    (void)tag;
    void *p = calloc(1, size > 0 ? size : 1);
    if (p) g_LiveAllocs++;
    return p;
}

void ExFreePoolWithTag(PVOID p, ULONG tag) {
    (void)tag;
    if (p) {
        g_LiveAllocs--;
        free(p);
    }
}

static void test_clipboard(void) {
    ClipInit();

    /* Open / lock enforcement */
    assert(ClipOpen(100ULL, 1U) == STATUS_SUCCESS);
    assert(ClipOpen(200ULL, 2U) != STATUS_SUCCESS);
    assert(ClipEmpty(2U) != STATUS_SUCCESS);
    assert(ClipEmpty(1U) == STATUS_SUCCESS);

    /* APEX_CF_TEXT -> auto APEX_CF_UNICODETEXT synthesis */
    const char *msg = "Apex M54 Clip!";
    assert(ClipSetData(1U, APEX_CF_TEXT, msg, (ULONG)(strlen(msg) + 1U)) == STATUS_SUCCESS);
    assert(ClipIsFormatAvailable(APEX_CF_TEXT) == TRUE);
    assert(ClipIsFormatAvailable(APEX_CF_UNICODETEXT) == TRUE);
    assert(ClipCountFormats() == 2U);

    uint16_t wbuf[64];
    ULONG wlen = sizeof(wbuf);
    assert(ClipGetData(APEX_CF_UNICODETEXT, wbuf, sizeof(wbuf), &wlen) == STATUS_SUCCESS);
    assert(wlen == (ULONG)((strlen(msg) + 1U) * 2U));
    for (size_t i = 0; i <= strlen(msg); ++i) {
        assert(wbuf[i] == (uint16_t)(uint8_t)msg[i]);
    }

    /* Enumerate formats */
    ULONG f1 = ClipEnumFormats(0U);
    assert(f1 == APEX_CF_TEXT || f1 == APEX_CF_UNICODETEXT);
    ULONG f2 = ClipEnumFormats(f1);
    assert((f2 == APEX_CF_TEXT || f2 == APEX_CF_UNICODETEXT) && f2 != f1);
    assert(ClipEnumFormats(f2) == 0U);

    /* APEX_CF_UNICODETEXT -> auto APEX_CF_TEXT synthesis */
    assert(ClipEmpty(1U) == STATUS_SUCCESS);
    assert(ClipCountFormats() == 0U);
    uint16_t u16[] = { 'H', 'i', ' ', 'U', 'S', 'B', 0 };
    assert(ClipSetData(1U, APEX_CF_UNICODETEXT, u16, sizeof(u16)) == STATUS_SUCCESS);
    char abuf[32];
    ULONG alen = sizeof(abuf);
    assert(ClipGetData(APEX_CF_TEXT, abuf, sizeof(abuf), &alen) == STATUS_SUCCESS);
    assert(strcmp(abuf, "Hi USB") == 0);

    assert(ClipClose(1U) == STATUS_SUCCESS);
    /* Another owner can open now */
    assert(ClipOpen(200ULL, 2U) == STATUS_SUCCESS);
    assert(ClipEmpty(2U) == STATUS_SUCCESS);
    assert(ClipClose(2U) == STATUS_SUCCESS);
    assert(g_LiveAllocs == 0);
}

static void test_usb_hid(void) {
    uint8_t kbd[8] = { 0, 0, 0x04, 0, 0, 0, 0, 0 }; /* 'a' */
    uint8_t mods = 0, vk = 0;
    char ch = 0;
    UsbHidDecodeKbdReport(kbd, &mods, &vk, &ch);
    assert(mods == 0 && ch == 'a');

    kbd[0] = 0x02; /* Left Shift */
    UsbHidDecodeKbdReport(kbd, &mods, &vk, &ch);
    assert(mods == 0x01 && ch == 'A');

    kbd[0] = 0x00;
    kbd[2] = 0x28; /* Enter */
    UsbHidDecodeKbdReport(kbd, &mods, &vk, &ch);
    assert(ch == '\r' || ch == '\n');

    uint8_t mouse[4] = { 0x05, (uint8_t)(int8_t)-12, 7, 0 };
    int8_t dx = 0, dy = 0;
    uint8_t btns = 0;
    UsbHidDecodeMouseReport(mouse, &dx, &dy, &btns);
    assert(dx == -12 && dy == 7 && btns == 0x05);
}

static void test_usb_bot_scsi(void) {
    uint8_t cdb[10];
    UsbScsiBuildRead10(cdb, 0x00010203U, 0x0008U);
    assert(cdb[0] == 0x28U);
    assert(cdb[2] == 0x00U && cdb[3] == 0x01U && cdb[4] == 0x02U && cdb[5] == 0x03U);
    assert(cdb[7] == 0x00U && cdb[8] == 0x08U);

    uint8_t wcdb[10];
    UsbScsiBuildWrite10(wcdb, 0x00000040U, 0x0002U);
    assert(wcdb[0] == 0x2AU);
    assert(wcdb[5] == 0x40U && wcdb[8] == 0x02U);

    uint8_t cbw[31];
    UsbBotBuildCbw(cbw, 0x11223344U, 4096U, TRUE, cdb, 10U);
    assert(cbw[0] == 0x55U && cbw[1] == 0x53U && cbw[2] == 0x42U && cbw[3] == 0x43U);
    assert(cbw[12] == 0x80U); /* Data-In */
    assert(cbw[14] == 10U);
    assert(memcmp(&cbw[15], cdb, 10U) == 0);

    uint8_t csw[13] = {
        0x55, 0x53, 0x42, 0x53, /* USBS */
        0x44, 0x33, 0x22, 0x11, /* tag 0x11223344 */
        0x00, 0x00, 0x00, 0x00, /* residue 0 */
        0x00                    /* status PASS */
    };
    uint32_t residue = 99U;
    assert(UsbBotValidateCsw(csw, 0x11223344U, &residue) == TRUE);
    assert(residue == 0U);
    /* Wrong tag must fail */
    assert(UsbBotValidateCsw(csw, 0xDEADBEEFU, &residue) == FALSE);
    /* Non-zero status must fail */
    csw[12] = 0x01;
    assert(UsbBotValidateCsw(csw, 0x11223344U, &residue) == FALSE);
}

int main(void) {
    test_clipboard();
    test_usb_hid();
    test_usb_bot_scsi();
    printf("[HOST M54 TEST] PASS (Clipboard APEX_CF_TEXT<->APEX_CF_UNICODETEXT, HID kbd/mouse, BOT CBW/CSW, SCSI READ10/WRITE10, 0 leaks)\n");
    return 0;
}
