/*
 * Apex OS Milestone 61: Ring 3 DISKPART.EXE
 * Original MIT C11 Windows/DOS-compatible disk partitioning & formatting utility.
 * Exercises kernel SSDT Table 2 storage syscalls (0x2030..0x2039) through apex_blk.
 *
 * Supported commands (via C:\QUAL\DP.TXT script or default read-only inventory):
 *   LIST DISK
 *   SELECT DISK <n>
 *   DETAIL DISK
 *   LIST PARTITION
 *   LIST VOLUME
 *   CLEAN
 *   CONVERT MBR | CONVERT GPT
 *   CREATE PARTITION PRIMARY [SIZE=<mb>] [TYPE=FAT32|EXT2]
 *   CREATE PARTITION EFI [SIZE=<mb>]
 *   CREATE PARTITION BIOS [SIZE=<mb>]
 *   DELETE PARTITION <n>
 *   ACTIVE
 *   FORMAT FS=FAT32|EXT2 [LABEL=<name>]
 *   RESCAN
 *   HELP
 *   EXIT
 */
#include <stdint.h>
#include <stddef.h>

#define SYSCALL64_BLK_LIST_DISKS   0x2030ULL
#define SYSCALL64_BLK_LIST_PARTS   0x2031ULL
#define SYSCALL64_BLK_LIST_VOLS    0x2032ULL
#define SYSCALL64_BLK_CLEAN        0x2033ULL
#define SYSCALL64_BLK_CONVERT      0x2034ULL
#define SYSCALL64_BLK_CREATE_PART  0x2035ULL
#define SYSCALL64_BLK_DELETE_PART  0x2036ULL
#define SYSCALL64_BLK_SET_ACTIVE   0x2037ULL
#define SYSCALL64_BLK_FORMAT_PART  0x2038ULL
#define SYSCALL64_BLK_RESCAN       0x2039ULL

#define APEX_SCHEME_RAW            0U
#define APEX_SCHEME_MBR            1U
#define APEX_SCHEME_GPT            2U
#define APEX_SCHEME_ISO9660        3U

#define APEX_FS_UNKNOWN            0U
#define APEX_FS_FAT32              1U
#define APEX_FS_EXT2               2U
#define APEX_FS_ISO9660            3U
#define APEX_FS_EFI_SYS            4U
#define APEX_FS_BIOS_BOOT          5U

#define APEX_PART_KIND_FAT32       1U
#define APEX_PART_KIND_EXT2        2U
#define APEX_PART_KIND_ESP         3U
#define APEX_PART_KIND_BIOS_BOOT   4U

#define APEX_BLK_MAX_DISKS         16U
#define APEX_BLK_MAX_VOLS          32U
#define APEX_BLK_MAX_PARTS         16U

typedef struct _APEX_BLK_DISK_INFO {
    uint32_t DiskId;
    uint32_t BusType;
    uint32_t SectorSize;
    uint32_t Scheme;
    uint32_t PartitionCount;
    uint32_t Flags;
    uint64_t SectorCount;
    uint64_t TotalMiB;
    char     Name[16];
    char     Model[40];
} APEX_BLK_DISK_INFO;

typedef struct _APEX_PART_ENTRY_INFO {
    uint32_t DiskId;
    uint32_t PartIndex;
    uint32_t Scheme;
    uint32_t MbrType;
    uint32_t Active;
    uint32_t FsType;
    uint64_t StartLba;
    uint64_t SectorCount;
    uint64_t SizeMiB;
    uint8_t  TypeGuid[16];
    uint8_t  PartGuid[16];
    char     Name[36];
} APEX_PART_ENTRY_INFO;

typedef struct _APEX_VOL_INFO {
    uint32_t VolId;
    uint32_t DiskId;
    uint32_t PartIndex;
    uint32_t DriveLetter;
    uint32_t Scheme;
    uint32_t FsType;
    uint32_t ReadOnly;
    uint32_t Reserved;
    uint64_t StartLba;
    uint64_t SectorCount;
    uint64_t SizeMiB;
    char     Label[32];
} APEX_VOL_INFO;

/* Minimal KERNEL32 imports */
typedef void *HANDLE;
typedef uint32_t DWORD;
typedef int BOOL;

#define STD_OUTPUT_HANDLE       ((DWORD)-11)
#define INVALID_HANDLE_VALUE    ((HANDLE)(intptr_t)-1)
#define GENERIC_READ            0x80000000U
#define FILE_SHARE_READ         0x00000001U
#define OPEN_EXISTING           3U
#define FILE_ATTRIBUTE_NORMAL   0x00000080U

__declspec(dllimport) HANDLE __stdcall GetStdHandle(DWORD nStdHandle);
__declspec(dllimport) BOOL   __stdcall WriteFile(HANDLE hFile, const void *lpBuffer, DWORD nBytes, DWORD *lpWritten, void *lpOverlapped);
__declspec(dllimport) HANDLE __stdcall CreateFileA(const char *lpFileName, DWORD dwAccess, DWORD dwShare, void *lpSec, DWORD dwDisp, DWORD dwFlags, HANDLE hTmpl);
__declspec(dllimport) BOOL   __stdcall ReadFile(HANDLE hFile, void *lpBuffer, DWORD nBytes, DWORD *lpRead, void *lpOverlapped);
__declspec(dllimport) BOOL   __stdcall CloseHandle(HANDLE hObject);
__declspec(dllimport) void   __stdcall ExitProcess(uint32_t uExitCode);

static inline uint64_t apex_syscall4(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    uint64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    register uint64_t r9  __asm__("r9")  = a3;
    __asm__ __volatile__(
        "syscall"
        : "=a"(ret)
        : "a"(num), "r"(r10), "r"(rdx), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory"
    );
    return ret;
}

static HANDLE g_Out = NULL;

static size_t dp_strlen(const char *s) {
    size_t n = 0U;
    while (s && s[n] != '\0') n++;
    return n;
}

static void dp_puts(const char *s) {
    if (!g_Out || !s) return;
    DWORD wr = 0U;
    WriteFile(g_Out, s, (DWORD)dp_strlen(s), &wr, NULL);
}

static void dp_put_u64(uint64_t v) {
    char buf[32];
    int i = 0;
    if (v == 0ULL) {
        dp_puts("0");
        return;
    }
    while (v > 0ULL && i < 31) {
        buf[i++] = (char)('0' + (v % 10ULL));
        v /= 10ULL;
    }
    char rev[32];
    for (int j = 0; j < i; ++j) rev[j] = buf[i - 1 - j];
    rev[i] = '\0';
    dp_puts(rev);
}

static void dp_put_hex32(uint32_t v) {
    static const char hx[] = "0123456789ABCDEF";
    char buf[11];
    buf[0] = '0'; buf[1] = 'x';
    for (int i = 0; i < 8; ++i) {
        buf[2 + i] = hx[(v >> (28 - i * 4)) & 0xFU];
    }
    buf[10] = '\0';
    dp_puts(buf);
}

static char dp_upper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

static int dp_istreq(const char *a, const char *b) {
    while (*a && *b) {
        if (dp_upper(*a) != dp_upper(*b)) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

static int dp_istarts(const char *s, const char *pfx) {
    while (*pfx) {
        if (dp_upper(*s) != dp_upper(*pfx)) return 0;
        s++; pfx++;
    }
    return 1;
}

static uint64_t dp_parse_u64(const char *s) {
    uint64_t v = 0ULL;
    while (*s == ' ') s++;
    while (*s >= '0' && *s <= '9') {
        v = v * 10ULL + (uint64_t)(*s - '0');
        s++;
    }
    return v;
}

static const char *dp_scheme_str(uint32_t s) {
    switch (s) {
        case APEX_SCHEME_MBR:     return "MBR";
        case APEX_SCHEME_GPT:     return "GPT";
        case APEX_SCHEME_ISO9660: return "ISO9660";
        default:                  return "RAW";
    }
}

static const char *dp_fs_str(uint32_t fs) {
    switch (fs) {
        case APEX_FS_FAT32:     return "FAT32";
        case APEX_FS_EXT2:      return "EXT2";
        case APEX_FS_ISO9660:   return "ISO9660";
        case APEX_FS_EFI_SYS:   return "FAT32-ESP";
        case APEX_FS_BIOS_BOOT: return "BIOS-BOOT";
        default:                return "RAW";
    }
}

static int g_SelectedDisk = -1;
static int g_SelectedPart = -1;

static int dp_exec_line(const char *raw_line) {
    char line[160];
    size_t len = 0U;
    while (*raw_line == ' ' || *raw_line == '\t') raw_line++;
    while (raw_line[len] != '\0' && raw_line[len] != '\r' && raw_line[len] != '\n' && len + 1U < sizeof(line)) {
        line[len] = raw_line[len];
        len++;
    }
    while (len > 0U && (line[len - 1U] == ' ' || line[len - 1U] == '\t')) len--;
    line[len] = '\0';

    if (len == 0U || line[0] == '#' || dp_istarts(line, "REM ")) return 0;

    if (dp_istreq(line, "EXIT") || dp_istreq(line, "QUIT")) {
        dp_puts("[M61_DISKPART] EXIT\n");
        return 2;
    }

    if (dp_istreq(line, "HELP")) {
        dp_puts("DISKPART commands: LIST DISK, SELECT DISK <n>, DETAIL DISK, LIST PARTITION, LIST VOLUME,\n");
        dp_puts("  CLEAN, CONVERT MBR|GPT, CREATE PARTITION PRIMARY|EFI|BIOS [SIZE=<mb>] [TYPE=FAT32|EXT2],\n");
        dp_puts("  DELETE PARTITION <n>, ACTIVE, FORMAT FS=FAT32|EXT2 [LABEL=<name>], RESCAN, EXIT\n");
        return 0;
    }

    if (dp_istreq(line, "LIST DISK")) {
        APEX_BLK_DISK_INFO disks[APEX_BLK_MAX_DISKS];
        uint32_t cnt = 0U;
        uint64_t st = apex_syscall4(SYSCALL64_BLK_LIST_DISKS, (uint64_t)(uintptr_t)disks, APEX_BLK_MAX_DISKS, (uint64_t)(uintptr_t)&cnt, 0ULL);
        if (st != 0ULL) {
            dp_puts("[M61_DISKPART] LIST DISK FAIL st="); dp_put_hex32((uint32_t)st); dp_puts("\n");
            return 1;
        }
        dp_puts("[M61_DISKPART] LIST DISK count="); dp_put_u64(cnt); dp_puts("\n");
        for (uint32_t i = 0U; i < cnt && i < APEX_BLK_MAX_DISKS; ++i) {
            dp_puts("  Disk "); dp_put_u64(disks[i].DiskId);
            dp_puts(" ("); dp_puts(disks[i].Name); dp_puts(") ");
            dp_put_u64(disks[i].TotalMiB); dp_puts(" MiB scheme=");
            dp_puts(dp_scheme_str(disks[i].Scheme));
            dp_puts(" parts="); dp_put_u64(disks[i].PartitionCount);
            dp_puts("\n");
        }
        return 0;
    }

    if (dp_istarts(line, "SELECT DISK ")) {
        uint64_t did = dp_parse_u64(line + 12);
        g_SelectedDisk = (int)did;
        g_SelectedPart = -1;
        dp_puts("[M61_DISKPART] SELECT DISK "); dp_put_u64(did); dp_puts(" OK\n");
        return 0;
    }

    if (dp_istarts(line, "SELECT PARTITION ")) {
        uint64_t pid = dp_parse_u64(line + 17);
        g_SelectedPart = (int)pid;
        dp_puts("[M61_DISKPART] SELECT PARTITION "); dp_put_u64(pid); dp_puts(" OK\n");
        return 0;
    }

    if (dp_istreq(line, "LIST PARTITION")) {
        if (g_SelectedDisk < 0) {
            dp_puts("[M61_DISKPART] No disk selected\n");
            return 1;
        }
        APEX_PART_ENTRY_INFO parts[APEX_BLK_MAX_PARTS];
        uint32_t meta[2] = {0U, 0U};
        uint64_t st = apex_syscall4(SYSCALL64_BLK_LIST_PARTS, (uint64_t)(uint32_t)g_SelectedDisk,
                                    (uint64_t)(uintptr_t)parts, APEX_BLK_MAX_PARTS, (uint64_t)(uintptr_t)meta);
        if (st != 0ULL) {
            dp_puts("[M61_DISKPART] LIST PARTITION FAIL st="); dp_put_hex32((uint32_t)st); dp_puts("\n");
            return 1;
        }
        dp_puts("[M61_DISKPART] LIST PARTITION disk="); dp_put_u64((uint64_t)g_SelectedDisk);
        dp_puts(" scheme="); dp_puts(dp_scheme_str(meta[1]));
        dp_puts(" count="); dp_put_u64(meta[0]); dp_puts("\n");
        for (uint32_t i = 0U; i < meta[0] && i < APEX_BLK_MAX_PARTS; ++i) {
            dp_puts("  Partition "); dp_put_u64(parts[i].PartIndex);
            dp_puts(" start="); dp_put_u64(parts[i].StartLba);
            dp_puts(" sectors="); dp_put_u64(parts[i].SectorCount);
            dp_puts(" size="); dp_put_u64(parts[i].SizeMiB); dp_puts(" MiB fs=");
            dp_puts(dp_fs_str(parts[i].FsType));
            dp_puts(" active="); dp_put_u64(parts[i].Active);
            dp_puts("\n");
        }
        return 0;
    }

    if (dp_istreq(line, "LIST VOLUME")) {
        APEX_VOL_INFO vols[APEX_BLK_MAX_VOLS];
        uint32_t cnt = 0U;
        uint64_t st = apex_syscall4(SYSCALL64_BLK_LIST_VOLS, (uint64_t)(uintptr_t)vols, APEX_BLK_MAX_VOLS, (uint64_t)(uintptr_t)&cnt, 0ULL);
        if (st != 0ULL) {
            dp_puts("[M61_DISKPART] LIST VOLUME FAIL st="); dp_put_hex32((uint32_t)st); dp_puts("\n");
            return 1;
        }
        dp_puts("[M61_DISKPART] LIST VOLUME count="); dp_put_u64(cnt); dp_puts("\n");
        for (uint32_t i = 0U; i < cnt && i < APEX_BLK_MAX_VOLS; ++i) {
            dp_puts("  Volume "); dp_put_u64(vols[i].VolId);
            dp_puts(" ltr=");
            if (vols[i].DriveLetter >= 'A' && vols[i].DriveLetter <= 'Z') {
                char lt[3] = { (char)vols[i].DriveLetter, ':', '\0' };
                dp_puts(lt);
            } else {
                dp_puts("-");
            }
            dp_puts(" disk="); dp_put_u64(vols[i].DiskId);
            dp_puts(" part="); dp_put_u64(vols[i].PartIndex);
            dp_puts(" fs="); dp_puts(dp_fs_str(vols[i].FsType));
            dp_puts(" size="); dp_put_u64(vols[i].SizeMiB); dp_puts(" MiB\n");
        }
        return 0;
    }

    if (dp_istreq(line, "RESCAN")) {
        uint64_t st = apex_syscall4(SYSCALL64_BLK_RESCAN, 0ULL, 0ULL, 0ULL, 0ULL);
        dp_puts("[M61_DISKPART] RESCAN "); dp_puts(st == 0ULL ? "OK\n" : "FAIL\n");
        return (st == 0ULL) ? 0 : 1;
    }

    if (dp_istreq(line, "CLEAN")) {
        if (g_SelectedDisk < 0) return 1;
        uint64_t st = apex_syscall4(SYSCALL64_BLK_CLEAN, (uint64_t)(uint32_t)g_SelectedDisk, 0ULL, 0ULL, 0ULL);
        g_SelectedPart = -1;
        dp_puts("[M61_DISKPART] CLEAN disk="); dp_put_u64((uint64_t)g_SelectedDisk);
        dp_puts(st == 0ULL ? " OK\n" : " FAIL\n");
        return (st == 0ULL) ? 0 : 1;
    }

    if (dp_istreq(line, "CONVERT MBR") || dp_istreq(line, "CONVERT GPT")) {
        if (g_SelectedDisk < 0) return 1;
        uint32_t sch = dp_istreq(line, "CONVERT GPT") ? APEX_SCHEME_GPT : APEX_SCHEME_MBR;
        uint64_t st = apex_syscall4(SYSCALL64_BLK_CONVERT, (uint64_t)(uint32_t)g_SelectedDisk, (uint64_t)sch, 0ULL, 0ULL);
        g_SelectedPart = -1;
        dp_puts("[M61_DISKPART] CONVERT "); dp_puts(dp_scheme_str(sch));
        dp_puts(st == 0ULL ? " OK\n" : " FAIL\n");
        return (st == 0ULL) ? 0 : 1;
    }

    if (dp_istarts(line, "CREATE PARTITION ")) {
        if (g_SelectedDisk < 0) return 1;
        const char *args = line + 17;
        uint32_t kind = APEX_PART_KIND_FAT32;
        if (dp_istarts(args, "EFI")) kind = APEX_PART_KIND_ESP;
        else if (dp_istarts(args, "BIOS")) kind = APEX_PART_KIND_BIOS_BOOT;

        uint64_t size_mib = 0ULL;
        for (const char *p = args; *p; ++p) {
            if (dp_istarts(p, "SIZE=")) {
                size_mib = dp_parse_u64(p + 5);
            } else if (dp_istarts(p, "TYPE=EXT2")) {
                kind = APEX_PART_KIND_EXT2;
            } else if (dp_istarts(p, "TYPE=FAT32")) {
                kind = APEX_PART_KIND_FAT32;
            } else if (dp_istarts(p, "TYPE=ESP")) {
                kind = APEX_PART_KIND_ESP;
            } else if (dp_istarts(p, "TYPE=BIOS")) {
                kind = APEX_PART_KIND_BIOS_BOOT;
            }
        }
        uint32_t pidx = 0U;
        uint64_t st = apex_syscall4(SYSCALL64_BLK_CREATE_PART, (uint64_t)(uint32_t)g_SelectedDisk,
                                    (uint64_t)kind, size_mib, (uint64_t)(uintptr_t)&pidx);
        if (st == 0ULL) g_SelectedPart = (int)pidx;
        dp_puts("[M61_DISKPART] CREATE PARTITION idx="); dp_put_u64(pidx);
        dp_puts(" kind="); dp_put_u64(kind);
        dp_puts(" size_mib="); dp_put_u64(size_mib);
        dp_puts(st == 0ULL ? " OK\n" : " FAIL\n");
        return (st == 0ULL) ? 0 : 1;
    }

    if (dp_istarts(line, "DELETE PARTITION ")) {
        if (g_SelectedDisk < 0) return 1;
        uint64_t pidx = dp_parse_u64(line + 17);
        uint64_t st = apex_syscall4(SYSCALL64_BLK_DELETE_PART, (uint64_t)(uint32_t)g_SelectedDisk, pidx, 0ULL, 0ULL);
        dp_puts("[M61_DISKPART] DELETE PARTITION idx="); dp_put_u64(pidx);
        dp_puts(st == 0ULL ? " OK\n" : " FAIL\n");
        return (st == 0ULL) ? 0 : 1;
    }

    if (dp_istreq(line, "ACTIVE")) {
        if (g_SelectedDisk < 0 || g_SelectedPart <= 0) return 1;
        uint64_t st = apex_syscall4(SYSCALL64_BLK_SET_ACTIVE, (uint64_t)(uint32_t)g_SelectedDisk, (uint64_t)(uint32_t)g_SelectedPart, 0ULL, 0ULL);
        dp_puts("[M61_DISKPART] ACTIVE part="); dp_put_u64((uint64_t)g_SelectedPart);
        dp_puts(st == 0ULL ? " OK\n" : " FAIL\n");
        return (st == 0ULL) ? 0 : 1;
    }

    if (dp_istarts(line, "FORMAT ")) {
        if (g_SelectedDisk < 0 || g_SelectedPart <= 0) return 1;
        uint32_t fs_type = APEX_FS_FAT32;
        char label[24];
        label[0] = '\0';
        for (const char *p = line + 7; *p; ++p) {
            if (dp_istarts(p, "FS=EXT2")) fs_type = APEX_FS_EXT2;
            else if (dp_istarts(p, "FS=FAT32")) fs_type = APEX_FS_FAT32;
            else if (dp_istarts(p, "LABEL=")) {
                const char *q = p + 6;
                size_t k = 0U;
                while (q[k] != '\0' && q[k] != ' ' && k + 1U < sizeof(label)) {
                    label[k] = q[k];
                    k++;
                }
                label[k] = '\0';
            }
        }
        uint64_t st = apex_syscall4(SYSCALL64_BLK_FORMAT_PART,
                                    (uint64_t)(uint32_t)g_SelectedDisk,
                                    (uint64_t)(uint32_t)g_SelectedPart,
                                    (uint64_t)fs_type,
                                    (uint64_t)(uintptr_t)label);
        dp_puts("[M61_DISKPART] FORMAT part="); dp_put_u64((uint64_t)g_SelectedPart);
        dp_puts(" fs="); dp_puts(dp_fs_str(fs_type));
        dp_puts(st == 0ULL ? " OK\n" : " FAIL\n");
        return (st == 0ULL) ? 0 : 1;
    }

    dp_puts("[M61_DISKPART] Unknown command: "); dp_puts(line); dp_puts("\n");
    return 1;
}

void mainCRTStartup(void) {
    g_Out = GetStdHandle(STD_OUTPUT_HANDLE);
    dp_puts("[M61_DISKPART] Apex OS DiskPart v0.5.2-dev\n");

    int failures = 0;
    HANDLE hf = CreateFileA("\\QUAL\\DP.TXT", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf != INVALID_HANDLE_VALUE && hf != NULL) {
        static char script_buf[4096];
        DWORD nread = 0U;
        if (ReadFile(hf, script_buf, sizeof(script_buf) - 1U, &nread, NULL)) {
            script_buf[nread] = '\0';
            char *p = script_buf;
            while (*p) {
                char *nl = p;
                while (*nl && *nl != '\n') nl++;
                char saved = *nl;
                *nl = '\0';
                int rc = dp_exec_line(p);
                if (rc == 1) failures++;
                if (rc == 2) break;
                if (saved == '\0') break;
                p = nl + 1;
            }
        }
        CloseHandle(hf);
    } else {
        /* Default safe read-only inventory */
        if (dp_exec_line("LIST DISK") != 0) failures++;
        if (dp_exec_line("LIST VOLUME") != 0) failures++;
    }

    dp_puts("[M61_DISKPART] DONE failures=");
    dp_put_u64((uint64_t)failures);
    dp_puts("\n");
    ExitProcess(failures == 0 ? 0U : 1U);
}
