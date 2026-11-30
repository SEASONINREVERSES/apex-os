#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdint.h>

static void probe_teb_peb_offsets(void) {
    uint32_t fs_00 = 0, fs_04 = 0, fs_08 = 0, fs_18 = 0;
    uint32_t fs_20 = 0, fs_24 = 0, fs_30 = 0, fs_34 = 0;

    __asm__ __volatile__ (
        "movl %%fs:0x00, %0\n\t"
        "movl %%fs:0x04, %1\n\t"
        "movl %%fs:0x08, %2\n\t"
        "movl %%fs:0x18, %3\n\t"
        "movl %%fs:0x20, %4\n\t"
        "movl %%fs:0x24, %5\n\t"
        "movl %%fs:0x30, %6\n\t"
        "movl %%fs:0x34, %7\n\t"
        : "=r"(fs_00), "=r"(fs_04), "=r"(fs_08), "=r"(fs_18),
          "=r"(fs_20), "=r"(fs_24), "=r"(fs_30), "=r"(fs_34)
    );

    uint8_t *peb = (uint8_t *)(uintptr_t)fs_30;
    uint8_t  being_debugged = peb ? peb[0x02] : 0xFF;
    uint32_t image_base     = peb ? *(uint32_t *)(peb + 0x08) : 0;
    uint32_t ldr_ptr        = peb ? *(uint32_t *)(peb + 0x0C) : 0;
    uint32_t proc_heap      = peb ? *(uint32_t *)(peb + 0x18) : 0;

    printf("  \"teb_peb\": {\n");
    printf("    \"fs_00_exception_list\": \"0x%08X\",\n", fs_00);
    printf("    \"fs_04_stack_base\": \"0x%08X\",\n", fs_04);
    printf("    \"fs_08_stack_limit\": \"0x%08X\",\n", fs_08);
    printf("    \"fs_18_teb_self\": \"0x%08X\",\n", fs_18);
    printf("    \"fs_20_pid_match\": %s,\n", (fs_20 == GetCurrentProcessId()) ? "true" : "false");
    printf("    \"fs_24_tid_match\": %s,\n", (fs_24 == GetCurrentThreadId()) ? "true" : "false");
    printf("    \"fs_30_peb\": \"0x%08X\",\n", fs_30);
    printf("    \"peb_02_being_debugged\": %u,\n", being_debugged);
    printf("    \"peb_08_image_base_match\": %s,\n",
           (image_base == (uint32_t)(uintptr_t)GetModuleHandleA(NULL)) ? "true" : "false");
    printf("    \"peb_0c_ldr_non_null\": %s,\n", (ldr_ptr != 0) ? "true" : "false");
    printf("    \"peb_18_heap_match\": %s\n",
           (proc_heap == (uint32_t)(uintptr_t)GetProcessHeap()) ? "true" : "false");
    printf("  },\n");
}

static void probe_last_error_contract(void) {
    SetLastError(0x1337BEEF);
    HANDLE h1 = CreateMutexA(NULL, FALSE, "Local\\ApexConformanceMutex");
    DWORD err_first = GetLastError();

    SetLastError(0x1337BEEF);
    HANDLE h2 = CreateMutexA(NULL, FALSE, "Local\\ApexConformanceMutex");
    DWORD err_second = GetLastError();

    if (h1) CloseHandle(h1);
    if (h2) CloseHandle(h2);

    printf("  \"last_error_contract\": {\n");
    printf("    \"preserved_on_new_create\": %s,\n", (err_first == 0x1337BEEF) ? "true" : "false");
    printf("    \"already_exists_on_duplicate\": %s\n", (err_second == ERROR_ALREADY_EXISTS) ? "true" : "false");
    printf("  },\n");
}

static void probe_security_dacl_semantics(void) {
    HANDLE hProc = GetCurrentProcess();
    HANDLE hToken = NULL, hImpToken = NULL;
    BOOL null_dacl_granted = FALSE, empty_dacl_granted = FALSE;
    DWORD granted_null = 0, granted_empty = 0;

    if (OpenProcessToken(hProc, TOKEN_DUPLICATE | TOKEN_QUERY, &hToken)) {
        if (DuplicateToken(hToken, SecurityImpersonation, &hImpToken)) {
            SECURITY_DESCRIPTOR sd_null, sd_empty;
            ACL empty_acl;
            GENERIC_MAPPING gm = { FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };
            PRIVILEGE_SET ps;
            DWORD ps_len = sizeof(ps);

            InitializeSecurityDescriptor(&sd_null, SECURITY_DESCRIPTOR_REVISION);
            SetSecurityDescriptorDacl(&sd_null, TRUE, NULL, FALSE);

            InitializeSecurityDescriptor(&sd_empty, SECURITY_DESCRIPTOR_REVISION);
            InitializeAcl(&empty_acl, sizeof(ACL), ACL_REVISION);
            SetSecurityDescriptorDacl(&sd_empty, TRUE, &empty_acl, FALSE);

            AccessCheck(&sd_null, hImpToken, FILE_READ_DATA, &gm, &ps, &ps_len, &granted_null, &null_dacl_granted);
            ps_len = sizeof(ps);
            AccessCheck(&sd_empty, hImpToken, FILE_READ_DATA, &gm, &ps, &ps_len, &granted_empty, &empty_dacl_granted);
            CloseHandle(hImpToken);
        }
        CloseHandle(hToken);
    }

    printf("  \"security_dacl_semantics\": {\n");
    printf("    \"null_dacl_allows_all\": %s,\n", null_dacl_granted ? "true" : "false");
    printf("    \"empty_dacl_denies_all\": %s\n", (!empty_dacl_granted) ? "true" : "false");
    printf("  }\n");
}

int main(void) {
    printf("{\n");
    probe_teb_peb_offsets();
    probe_last_error_contract();
    probe_security_dacl_semantics();
    printf("}\n");
    return 0;
}
