#include <windows.h>
#include <stdint.h>

static void write_str(HANDLE h, const char *s) {
    DWORD len = 0;
    while (s[len]) len++;
    DWORD wr = 0;
    WriteFile(h, s, len, &wr, NULL);
}

int main(void) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);

    /* Allocate user memory, a mutex, and a file handle that MUST be reaped on fault */
    void *buf = VirtualAlloc(NULL, 65536, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (buf) {
        ((volatile unsigned char *)buf)[0] = 0x5A;
        ((volatile unsigned char *)buf)[65535] = 0xA5;
    }
    HANDLE mtx = CreateMutexA(NULL, TRUE, NULL);
    (void)mtx;
    HANDLE hf = CreateFileA("C:\\QUAL\\W6FLT.TMP", GENERIC_WRITE, 0, NULL,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf != INVALID_HANDLE_VALUE) {
        DWORD wr = 0;
        WriteFile(hf, "FLT\n", 4, &wr, NULL);
    }

    write_str(out, "[WO6_FLT] TRIGGER_AV\n");

    /* Deliberate unmapped user-mode dereference -> Ring 3 #PF (Vector 0x0E, CR2=0x1000, 0xC0000005) */
    volatile uint32_t *bad = (volatile uint32_t *)(uintptr_t)0x1000ULL;
    uint32_t val = *bad;
    (void)val;

    write_str(out, "[WO6_FLT] UNEXPECTED_SURVIVAL\n");
    ExitProcess(99);
    return 99;
}
