#include <stdint.h>

typedef void *HANDLE;
typedef uint32_t DWORD;
typedef int BOOL;

#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFU
#define STD_OUTPUT_HANDLE 0xFFFFFFF5U
#define GENERIC_READ  0x80000000U
#define GENERIC_WRITE 0x40000000U
#define FILE_SHARE_READ 1U
#define OPEN_EXISTING 3U
#define CREATE_ALWAYS 2U
#define FILE_ATTRIBUTE_NORMAL 0x80U

typedef struct _WIN32_FIND_DATAA {
    DWORD dwFileAttributes;
    DWORD ftCreationTime[2];
    DWORD ftLastAccessTime[2];
    DWORD ftLastWriteTime[2];
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
    DWORD dwReserved0;
    DWORD dwReserved1;
    char  cFileName[260];
    char  cAlternateFileName[14];
} WIN32_FIND_DATAA;

__declspec(dllimport) HANDLE __stdcall GetStdHandle(DWORD nStdHandle);
__declspec(dllimport) BOOL   __stdcall WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *written, void *ov);
__declspec(dllimport) BOOL   __stdcall ReadFile(HANDLE h, void *buf, DWORD len, DWORD *read, void *ov);
__declspec(dllimport) HANDLE __stdcall CreateFileA(const char *path, DWORD access, DWORD share, void *sa, DWORD disp, DWORD flags, HANDLE tmpl);
__declspec(dllimport) BOOL   __stdcall CloseHandle(HANDLE h);
__declspec(dllimport) DWORD  __stdcall GetFileAttributesA(const char *path);
__declspec(dllimport) HANDLE __stdcall FindFirstFileA(const char *pattern, WIN32_FIND_DATAA *fd);
__declspec(dllimport) BOOL   __stdcall FindNextFileA(HANDLE h, WIN32_FIND_DATAA *fd);
__declspec(dllimport) BOOL   __stdcall FindClose(HANDLE h);
__declspec(dllimport) BOOL   __stdcall CreateDirectoryA(const char *path, void *sa);
__declspec(dllimport) void   __stdcall ExitProcess(DWORD code);

static void out_str(const char *s) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD n = 0U, w = 0U;
    while (s[n]) n++;
    WriteFile(h, s, n, &w, (void *)0);
}

static int contains_sub(const char *hay, DWORD hlen, const char *needle) {
    DWORD nlen = 0U;
    while (needle[nlen]) nlen++;
    if (nlen == 0U || hlen < nlen) return 0;
    for (DWORD i = 0U; i + nlen <= hlen; ++i) {
        DWORD j = 0U;
        while (j < nlen && hay[i + j] == needle[j]) j++;
        if (j == nlen) return 1;
    }
    return 0;
}

static char g_ReadBuf[2048];
static WIN32_FIND_DATAA g_Fd;

void mainCRTStartup(void) {
    out_str("[M59_CDROM_R3] Starting Ring 3 D:\\ ISO9660 qualification...\r\n");

    /* 1. Stat D:\BOOT */
    DWORD attr = GetFileAttributesA("D:\\BOOT");
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & 0x11U) != 0x11U) {
        out_str("[M59_CDROM_R3] FAIL: GetFileAttributesA(D:\\BOOT)\r\n");
        ExitProcess(1U);
    }
    out_str("[M59_CDROM_R3] STAT D:\\BOOT OK (RO+DIR)\r\n");

    /* 2. Enumerate D:\* */
    HANDLE hf = FindFirstFileA("D:\\*", &g_Fd);
    if (hf == INVALID_HANDLE_VALUE) {
        out_str("[M59_CDROM_R3] FAIL: FindFirstFileA(D:\\*)\r\n");
        ExitProcess(2U);
    }
    int found_boot = 0;
    int count = 0;
    do {
        count++;
        if (g_Fd.cFileName[0] == 'B' && g_Fd.cFileName[1] == 'O' &&
            g_Fd.cFileName[2] == 'O' && g_Fd.cFileName[3] == 'T' && g_Fd.cFileName[4] == '\0') {
            found_boot = 1;
        }
    } while (FindNextFileA(hf, &g_Fd));
    FindClose(hf);
    if (!found_boot || count < 1) {
        out_str("[M59_CDROM_R3] FAIL: D:\\* missing BOOT\r\n");
        ExitProcess(3U);
    }
    out_str("[M59_CDROM_R3] ENUM D:\\* OK\r\n");

    /* 3. Read D:\BOOT\GRUB\GRUB.CFG */
    HANDLE h = CreateFileA("D:\\BOOT\\GRUB\\GRUB.CFG", GENERIC_READ, FILE_SHARE_READ,
                           (void *)0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, (HANDLE)0);
    if (h == INVALID_HANDLE_VALUE) {
        out_str("[M59_CDROM_R3] FAIL: CreateFileA(D:\\BOOT\\GRUB\\GRUB.CFG)\r\n");
        ExitProcess(4U);
    }
    DWORD got = 0U;
    BOOL rok = ReadFile(h, g_ReadBuf, sizeof(g_ReadBuf) - 1U, &got, (void *)0);
    CloseHandle(h);
    if (!rok || got == 0U || !contains_sub(g_ReadBuf, got, "multiboot")) {
        out_str("[M59_CDROM_R3] FAIL: ReadFile(GRUB.CFG) content mismatch\r\n");
        ExitProcess(5U);
    }
    out_str("[M59_CDROM_R3] READ D:\\BOOT\\GRUB\\GRUB.CFG OK\r\n");

    /* 4. Verify read-only write & mkdir denial on D:\ */
    HANDLE hw = CreateFileA("D:\\WRITE.TXT", GENERIC_WRITE, 0U,
                            (void *)0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, (HANDLE)0);
    if (hw != INVALID_HANDLE_VALUE) {
        CloseHandle(hw);
        out_str("[M59_CDROM_R3] FAIL: write to D:\\ was not denied\r\n");
        ExitProcess(6U);
    }
    if (CreateDirectoryA("D:\\NEWDIR", (void *)0)) {
        out_str("[M59_CDROM_R3] FAIL: mkdir on D:\\ was not denied\r\n");
        ExitProcess(7U);
    }
    out_str("[M59_CDROM_R3] RO_DENY D:\\ OK\r\n");

    out_str("[M59_CDROM_R3] PASS\r\n");
    ExitProcess(0U);
}
