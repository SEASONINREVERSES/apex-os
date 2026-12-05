/*
 * Apex OS Milestone 24 — CRT-Linked Stdin/Stdout/Stderr Child Utility (EXTM24C.EXE)
 *
 * Built with standard x86_64-w64-mingw32-gcc default CRT startup (no -nostdlib),
 * dynamically importing MSVCRT.DLL and KERNEL32.DLL.
 *
 * Modes:
 *   (default)      Verifies stdin/stdout/stderr are FILE_TYPE_PIPE (3), mixes
 *                  fgetc/ungetc/fread and raw _read(0, ...) to verify buffered
 *                  MSVCRT stdin + clean EOF (feof!=0, ferror==0), streams every
 *                  input byte XOR 0x5A strictly to stdout, and emits distinct
 *                  diagnostic lines (fprintf(stderr), perror, _write(2)) strictly
 *                  to stderr while streaming.
 *   --flood        Writes 512-byte blocks to stdout via WriteFile until
 *                  ERROR_BROKEN_PIPE (109), exiting with code 13 to verify early
 *                  reader close never hangs the child.
 *   --early-exit   Reads 16 bytes from stdin via ReadFile and exits immediately
 *                  with code 7 to verify early child exit breaks parent stdin pipe.
 */
#define __USE_MINGW_ANSI_STDIO 0
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static uint8_t g_io_buf[512];

static int mode_flood(void) {
    HANDLE hout = GetStdHandle(STD_OUTPUT_HANDLE);
    for (uint32_t i = 0U; i < sizeof(g_io_buf); ++i) {
        g_io_buf[i] = (uint8_t)('F' + (i & 7U));
    }
    for (uint32_t round = 0U; round < 64U; ++round) {
        DWORD wrote = 0U;
        if (!WriteFile(hout, g_io_buf, (DWORD)sizeof(g_io_buf), &wrote, NULL)) {
            if (GetLastError() == ERROR_BROKEN_PIPE) {
                return 13;
            }
            return 14;
        }
    }
    return 15;
}

static int mode_early_exit(void) {
    HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
    DWORD total = 0U;
    while (total < 16U) {
        DWORD got = 0U;
        if (!ReadFile(hin, g_io_buf + total, 16U - total, &got, NULL)) {
            return 16;
        }
        if (got == 0U) {
            break;
        }
        total += got;
    }
    return (total == 16U) ? 7 : 17;
}

int main(int argc, char **argv) {
    if (argc >= 2 && argv[1]) {
        if (strcmp(argv[1], "--flood") == 0) {
            return mode_flood();
        }
        if (strcmp(argv[1], "--early-exit") == 0) {
            return mode_early_exit();
        }
    }

    DWORD tin  = GetFileType(GetStdHandle(STD_INPUT_HANDLE));
    DWORD tout = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE));
    DWORD terr = GetFileType(GetStdHandle(STD_ERROR_HANDLE));
    if (tin != FILE_TYPE_PIPE || tout != FILE_TYPE_PIPE || terr != FILE_TYPE_PIPE) {
        fprintf(stderr, "[M24C_BADTYPE] %lu/%lu/%lu\n",
                (unsigned long)tin, (unsigned long)tout, (unsigned long)terr);
        return 2;
    }

    (void)_setmode(_fileno(stdin), _O_BINARY);
    (void)_setmode(_fileno(stdout), _O_BINARY);

    /* Emit opening diagnostic strictly to stderr before draining stdin */
    fprintf(stderr, "[M24C_ERR_START] types=%lu/%lu/%lu\n",
            (unsigned long)tin, (unsigned long)tout, (unsigned long)terr);
    fflush(stderr);

    /* Exercise fgetc + ungetc on redirected stdin */
    int first = fgetc(stdin);
    if (first < 0) {
        fprintf(stderr, "[M24C_EMPTY] eof=%d err=%d\n", feof(stdin) ? 1 : 0, ferror(stdin) ? 1 : 0);
        return 3;
    }
    if (ungetc(first, stdin) != first) {
        return 4;
    }

    uint32_t total = 0U;
    uint32_t iter  = 0U;
    for (;;) {
        size_t got = 0U;
        if ((iter & 1U) == 0U) {
            got = fread(g_io_buf, 1U, 192U, stdin);
        } else {
            int n = _read(0, g_io_buf, 256U);
            if (n < 0) {
                return 5;
            }
            got = (size_t)n;
        }
        if (got == 0U) {
            break;
        }
        for (size_t i = 0U; i < got; ++i) {
            g_io_buf[i] ^= 0x5AU;
        }
        if (fwrite(g_io_buf, 1U, got, stdout) != got) {
            return 6;
        }
        fflush(stdout);
        total += (uint32_t)got;
        iter++;
    }

    /* Confirm clean EOF without sticky stream error */
    int tail = fgetc(stdin);
    int is_eof = feof(stdin) ? 1 : 0;
    int is_err = ferror(stdin) ? 1 : 0;
    if (tail != -1 || !is_eof || is_err) {
        fprintf(stderr, "[M24C_BADEOF] tail=%d eof=%d err=%d\n", tail, is_eof, is_err);
        return 8;
    }

    errno = 2;
    fprintf(stderr, "[M24C_ERR_END] bytes=%u eof=%d err=%d\n",
            (unsigned)total, is_eof, is_err);
    perror("m24c");
    (void)_write(2, "[M24C_FD2] isolated\n", 20U);
    fflush(stdout);
    fflush(stderr);
    return 0;
}
