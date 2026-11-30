#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "apex_k32.h"

static BOOLEAN legacy_vxd_probe_stub(ULONG ioctl_code,
                                     const void *in_buf,
                                     ULONG in_len,
                                     void *out_buf,
                                     ULONG out_len,
                                     ULONG *bytes_returned) {
    (void)in_buf;
    (void)in_len;
    if (ioctl_code == 0x00220004U && out_buf && out_len >= 4U) {
        *(uint32_t *)out_buf = 0x00000040U;
        if (bytes_returned) *bytes_returned = 4U;
        return TRUE;
    }
    return FALSE;
}

int main(void) {
    K32Initialize();

    /* 1. UTF-8 -> UTF-16LE (1-byte ASCII, 2-byte 'é', 3-byte '€', 4-byte U+1F600 '😀') */
    const char utf8_sample[] = "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";
    int32_t needed = K32MultiByteToWideChar(APEX_CP_UTF8, APEX_MB_ERR_INVALID_CHARS,
                                            utf8_sample, -1, NULL, 0);
    if (needed != 6) { /* 'A', U+00E9, U+20AC, 0xD83D, 0xDE00, NUL */
        fprintf(stderr, "[HOST_K32TEST] FAIL: expected 6 UTF-16 units, got %d\n", needed);
        return 1;
    }

    uint16_t wbuf[8];
    memset(wbuf, 0, sizeof(wbuf));
    int32_t written = K32MultiByteToWideChar(APEX_CP_UTF8, APEX_MB_ERR_INVALID_CHARS,
                                             utf8_sample, -1, wbuf, 8);
    if (written != 6 ||
        wbuf[0] != 0x0041U ||
        wbuf[1] != 0x00E9U ||
        wbuf[2] != 0x20ACU ||
        wbuf[3] != 0xD83DU ||
        wbuf[4] != 0xDE00U ||
        wbuf[5] != 0x0000U) {
        fprintf(stderr, "[HOST_K32TEST] FAIL: UTF-8 -> UTF-16LE mismatch\n");
        return 1;
    }

    /* 2. UTF-16LE -> UTF-8 exact roundtrip */
    char rt_buf[32];
    memset(rt_buf, 0, sizeof(rt_buf));
    int32_t rt_len = K32WideCharToMultiByte(APEX_CP_UTF8, APEX_WC_ERR_INVALID_CHARS,
                                            wbuf, -1, rt_buf, (int32_t)sizeof(rt_buf), NULL, NULL);
    if (rt_len != (int32_t)sizeof(utf8_sample) || memcmp(rt_buf, utf8_sample, sizeof(utf8_sample)) != 0) {
        fprintf(stderr, "[HOST_K32TEST] FAIL: UTF-16LE -> UTF-8 roundtrip mismatch (len=%d)\n", rt_len);
        return 1;
    }

    /* 3. Insufficient buffer + GetLastError() check */
    uint16_t tiny[2];
    if (K32MultiByteToWideChar(APEX_CP_UTF8, 0, utf8_sample, -1, tiny, 2) != 0 ||
        K32GetLastError() != APEX_ERROR_INSUFFICIENT_BUFFER) {
        fprintf(stderr, "[HOST_K32TEST] FAIL: expected ERROR_INSUFFICIENT_BUFFER, got %u\n",
                (unsigned)K32GetLastError());
        return 1;
    }

    /* 4. Invalid UTF-8 rejected under MB_ERR_INVALID_CHARS */
    const char bad_utf8[] = "\xC0\xAF"; /* Overlong '/' */
    if (K32MultiByteToWideChar(APEX_CP_UTF8, APEX_MB_ERR_INVALID_CHARS, bad_utf8, 2, wbuf, 8) != 0 ||
        K32GetLastError() != APEX_ERROR_NO_UNICODE_TRANSLATION) {
        fprintf(stderr, "[HOST_K32TEST] FAIL: overlong UTF-8 not rejected\n");
        return 1;
    }

    /* 5. CP_ACP fallback with used_default_char */
    char acp_buf[16];
    BOOLEAN used_def = FALSE;
    int32_t acp_len = K32WideCharToMultiByte(APEX_CP_ACP, 0, wbuf, -1, acp_buf, 16, "?", &used_def);
    if (acp_len != 6 || !used_def || acp_buf[0] != 'A' || acp_buf[2] != '?') {
        fprintf(stderr, "[HOST_K32TEST] FAIL: CP_ACP default char handling failed\n");
        return 1;
    }

    /* 6. Compat DeviceIoControl stub + noisy unexpected IOCTL alert */
    if (!NT_SUCCESS(K32RegisterCompatIoctl("\\Device\\LegacyProbe", 0x00220004U, legacy_vxd_probe_stub))) {
        fprintf(stderr, "[HOST_K32TEST] FAIL: K32RegisterCompatIoctl failed\n");
        return 1;
    }
    uint32_t reply = 0;
    ULONG ret_bytes = 0;
    if (!K32DeviceIoControl("\\Device\\LegacyProbe", 0x00220004U, NULL, 0, &reply, 4U, &ret_bytes) ||
        reply != 0x40U || ret_bytes != 4U) {
        fprintf(stderr, "[HOST_K32TEST] FAIL: compat IOCTL stub did not return 0x40\n");
        return 1;
    }
    if (K32DeviceIoControl("\\Device\\LegacyProbe", 0xDEAD0001U, NULL, 0, &reply, 4U, &ret_bytes) != FALSE ||
        K32GetLastError() != APEX_ERROR_INVALID_FUNCTION ||
        K32GetUnexpectedIoctlCount() != 1U) {
        fprintf(stderr, "[HOST_K32TEST] FAIL: unexpected IOCTL did not alert/fail cleanly\n");
        return 1;
    }

    printf("[HOST_K32TEST] PASS: CP_UTF8 (1/2/3/4B + surrogates), CP_ACP fallback, LastError, Compat+Noisy IOCTL\n");
    return 0;
}
