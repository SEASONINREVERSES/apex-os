/*
 * Auberon-OS Milestone 13 — Normally CRT-Linked External Console Target (EXTCKSUM.EXE)
 * Built with standard x86_64-w64-mingw32-gcc default CRT startup (no -nostdlib).
 * Reads \APEX\M13FIX.TXT in 19-byte chunks to verify short-read and EOF handling,
 * checks missing-file error reporting, and prints deterministic IEEE CRC32.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static uint32_t crc32_update(uint32_t crc, const uint8_t *buf, size_t len) {
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint32_t)buf[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1U));
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

int main(int argc, char **argv) {
    const char *path = (argc >= 2 && argv[1] && argv[1][0]) ? argv[1] : "\\APEX\\M13FIX.TXT";
    const char *cmdline = GetCommandLineA();
    if (!cmdline || cmdline[0] == '\0') {
        puts("[EXTCKSUM] FAIL: GetCommandLineA returned empty");
        return 1;
    }

    /* 1. Verify missing-file error handling */
    HANDLE h_missing = CreateFileA("\\APEX\\MISSING.TXT", GENERIC_READ, FILE_SHARE_READ,
                                   NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD missing_err = GetLastError();
    if (h_missing != INVALID_HANDLE_VALUE || missing_err != ERROR_FILE_NOT_FOUND) {
        printf("[EXTCKSUM] FAIL: missing file check failed (err=%lu)\n", (unsigned long)missing_err);
        return 2;
    }

    /* 2. Open fixture and read in 19-byte chunks to exercise short-read + EOF */
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        printf("[EXTCKSUM] FAIL: CreateFileA(%s) failed (err=%lu)\n", path, (unsigned long)GetLastError());
        return 3;
    }

    const DWORD chunk_sz = 19U;
    uint8_t *buf = (uint8_t *)malloc(chunk_sz);
    if (!buf) {
        CloseHandle(h);
        puts("[EXTCKSUM] FAIL: malloc failed");
        return 4;
    }

    uint32_t crc = 0U;
    uint32_t total = 0U;
    int short_read_seen = 0;
    int eof_seen = 0;

    for (;;) {
        DWORD got = 0U;
        if (!ReadFile(h, buf, chunk_sz, &got, NULL)) {
            printf("[EXTCKSUM] FAIL: ReadFile failed (err=%lu)\n", (unsigned long)GetLastError());
            free(buf);
            CloseHandle(h);
            return 5;
        }
        if (got == 0U) {
            eof_seen = 1;
            break;
        }
        if (got < chunk_sz) {
            short_read_seen = 1;
        }
        crc = crc32_update(crc, buf, (size_t)got);
        total += got;
    }

    free(buf);
    if (!CloseHandle(h)) {
        puts("[EXTCKSUM] FAIL: CloseHandle failed");
        return 6;
    }
    if (CloseHandle(h) != 0) {
        puts("[EXTCKSUM] FAIL: double CloseHandle succeeded");
        return 7;
    }

    if (total != 64U || crc != 0x6F794936U || !short_read_seen || !eof_seen) {
        printf("[EXTCKSUM] FAIL: bytes=%u crc32=0x%08X short_read=%d eof=%d\n",
               (unsigned)total, (unsigned)crc, short_read_seen, eof_seen);
        return 8;
    }

    printf("[EXTCKSUM] file=%s bytes=%u crc32=0x%08X short_read=%d eof=%d missing_err=%lu PASS\n",
           path, (unsigned)total, (unsigned)crc, short_read_seen, eof_seen, (unsigned long)missing_err);
    return 0;
}
