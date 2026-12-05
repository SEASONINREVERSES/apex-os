/*
 * Apex OS Milestone 25 — CRT-Linked Filesystem & CWD Child Utility (EXTM25C.EXE)
 *
 * Built with standard x86_64-w64-mingw32-gcc default CRT startup (no -nostdlib),
 * dynamically importing MSVCRT.DLL and KERNEL32.DLL.
 *
 * Expected to be spawned with lpCurrentDirectory = "C:\\WORK\\SUB2".
 * Verifies inherited _getcwd, buffered writable stdio (fopen w+/a, fprintf,
 * fwrite, fputs, fputc, fflush, fseek incl. negative SEEK_END, ftell, rewind,
 * fread, fclose), POSIX fd I/O (_open/_write/_lseek/_read/_close), and CRT
 * namespace helpers (rename, remove, _mkdir, _rmdir, _chdir, _getcwd(NULL,0)).
 * Leaves deterministic 34-byte C:\WORK\SUB2\CRT.TXT for Boot 1, Boot 2, and
 * host mcopy oracle verification.
 */
#define __USE_MINGW_ANSI_STDIO 0
#include <direct.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char g_expected_crt[] = "APEX-M25-CRT:SEEK=OK,APP=OK,FD=OK\n";

int main(void) {
    char cwd[128];
    if (!_getcwd(cwd, (int)sizeof(cwd))) {
        fprintf(stderr, "[EXTM25C] FAIL _getcwd errno=%d\n", errno);
        return 1;
    }
    if (strcmp(cwd, "C:\\WORK\\SUB2") != 0) {
        fprintf(stderr, "[EXTM25C] FAIL cwd=%s\n", cwd);
        return 2;
    }

    char *dyn_cwd = _getcwd(NULL, 0);
    if (!dyn_cwd || strcmp(dyn_cwd, "C:\\WORK\\SUB2") != 0) {
        fprintf(stderr, "[EXTM25C] FAIL dyn _getcwd\n");
        free(dyn_cwd);
        return 3;
    }
    free(dyn_cwd);

    /* Buffered w+b stream: fprintf, fflush, SEEK_SET overwrite, negative SEEK_END, rewind, fread */
    FILE *fp = fopen("CRT.TMP", "w+b");
    if (!fp) {
        fprintf(stderr, "[EXTM25C] FAIL fopen w+b errno=%d\n", errno);
        return 4;
    }
    if (fprintf(fp, "APEX-M25-CRT:XXXX=NO,") != 21) {
        fclose(fp);
        return 5;
    }
    if (fflush(fp) != 0) {
        fclose(fp);
        return 6;
    }
    if (fseek(fp, 13L, SEEK_SET) != 0 || ftell(fp) != 13L) {
        fclose(fp);
        return 7;
    }
    if (fwrite("SEEK=OK", 1U, 7U, fp) != 7U) {
        fclose(fp);
        return 8;
    }
    if (fseek(fp, -1L, SEEK_END) != 0 || ftell(fp) != 20L) {
        fclose(fp);
        return 9;
    }
    if (fgetc(fp) != ',') {
        fclose(fp);
        return 10;
    }
    rewind(fp);
    if (ftell(fp) != 0L) {
        fclose(fp);
        return 11;
    }
    char buf[64];
    memset(buf, 0, sizeof(buf));
    if (fread(buf, 1U, 21U, fp) != 21U || memcmp(buf, "APEX-M25-CRT:SEEK=OK,", 21U) != 0) {
        fclose(fp);
        return 12;
    }
    if (fclose(fp) != 0) {
        return 13;
    }

    /* Buffered append mode */
    fp = fopen("CRT.TMP", "ab");
    if (!fp) {
        return 14;
    }
    if (ftell(fp) != 21L) {
        fclose(fp);
        return 15;
    }
    if (fputs("APP=OK,", fp) < 0) {
        fclose(fp);
        return 16;
    }
    if (fclose(fp) != 0) {
        return 17;
    }

    /* POSIX low-level fd table (fd 3..18) */
    int fd = _open("CRT.TMP", _O_RDWR | _O_APPEND | _O_BINARY, 0644);
    if (fd < 3) {
        return 18;
    }
    if (_write(fd, "FD=OK\n", 6U) != 6) {
        _close(fd);
        return 19;
    }
    if (_lseek(fd, 0L, SEEK_SET) != 0L) {
        _close(fd);
        return 20;
    }
    memset(buf, 0, sizeof(buf));
    if (_read(fd, buf, 34U) != 34 || memcmp(buf, g_expected_crt, 34U) != 0) {
        _close(fd);
        return 21;
    }
    if (_close(fd) != 0) {
        return 22;
    }
    if (_close(fd) != -1 || errno != EBADF) {
        return 23;
    }

    /* rename / remove */
    if (rename("CRT.TMP", "CRT.TXT") != 0) {
        return 24;
    }
    errno = 0;
    if (remove("CRT.TMP") != -1 || errno != ENOENT) {
        return 25;
    }
    errno = 0;
    if (rename("CRT.TXT", "MV1.TXT") != -1 || errno != EEXIST) {
        return 26;
    }

    /* fputc + remove */
    fp = fopen("DROP.TXT", "wb");
    if (!fp) return 27;
    if (fputc('X', fp) != 'X') { fclose(fp); return 28; }
    if (fclose(fp) != 0) return 29;
    if (remove("DROP.TXT") != 0) return 30;

    /* _mkdir / _chdir / _rmdir and ENOTEMPTY */
    if (_mkdir("CTMP") != 0) return 31;
    if (_chdir("CTMP") != 0) return 32;
    if (!_getcwd(cwd, (int)sizeof(cwd)) || strcmp(cwd, "C:\\WORK\\SUB2\\CTMP") != 0) return 33;
    if (_chdir("..") != 0) return 34;
    if (_rmdir("CTMP") != 0) return 35;

    errno = 0;
    if (_rmdir("MOVEDIR") != -1 || errno != 41 /* ENOTEMPTY */) {
        return 36;
    }

    /* 64-bit seek/tell roundtrip */
    fp = fopen("CRT.TXT", "rb");
    if (!fp) return 37;
    if (_fseeki64(fp, 0LL, SEEK_END) != 0 || _ftelli64(fp) != 34LL) {
        fclose(fp);
        return 38;
    }
    fclose(fp);
    return 0;
}
