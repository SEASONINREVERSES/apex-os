/*
 * Apex OS M48 — Thin Apex-Wine kernelbase.h Shim (MIT License)
 * Provides internal declarations expected by unmodified Wine 10.0
 * dlls/kernelbase/{path.c,string.c,version.c}.
 */
#ifndef APEX_WINE_KERNELBASE_H
#define APEX_WINE_KERNELBASE_H

#include <windows.h>
#include <winternl.h>
#include <stdint.h>

/* Wine URL flags used by dlls/kernelbase/path.c */
#ifndef WINE_URL_BASH_AS_SLASH
#define WINE_URL_BASH_AS_SLASH     0x01
#define WINE_URL_COLLAPSE_SLASHES  0x02
#define WINE_URL_ESCAPE_SLASH      0x04
#define WINE_URL_ESCAPE_HASH       0x08
#define WINE_URL_ESCAPE_QUESTION   0x10
#define WINE_URL_STOP_ON_HASH      0x20
#define WINE_URL_STOP_ON_QUESTION  0x40
#endif

#ifndef URL_ESCAPE_AS_UTF8
#define URL_ESCAPE_AS_UTF8         0x00040000
#endif
#ifndef URL_ESCAPE_ASCII_URI_COMPONENT
#define URL_ESCAPE_ASCII_URI_COMPONENT 0x00080000
#endif

#ifndef FILE_VER_GET_LOCALISED
#define FILE_VER_GET_LOCALISED     0x01
#define FILE_VER_GET_NEUTRAL       0x02
#define FILE_VER_GET_PREFETCHED    0x04
#endif

#ifndef VFF_CURNEDEST
#define VFF_CURNEDEST              0x0001
#define VFF_FILEINUSE              0x0002
#define VFF_BUFFTOOSMALL           0x0004
#endif

#ifndef VFFF_ISSHAREDFILE
#define VFFF_ISSHAREDFILE          0x0001
#endif

#ifndef STATUS_SXS_KEY_NOT_FOUND
#define STATUS_SXS_KEY_NOT_FOUND   ((NTSTATUS)0xC0150008L)
#endif

#ifndef STATUS_RESOURCE_DATA_NOT_FOUND
#define STATUS_RESOURCE_DATA_NOT_FOUND ((NTSTATUS)0xC0000089L)
#endif

#ifndef STATUS_SUCCESS
#define STATUS_SUCCESS             ((NTSTATUS)0x00000000L)
#endif

#ifndef STATUS_INVALID_PARAMETER
#define STATUS_INVALID_PARAMETER   ((NTSTATUS)0xC000000DL)
#endif

#ifndef STATUS_BUFFER_TOO_SMALL
#define STATUS_BUFFER_TOO_SMALL    ((NTSTATUS)0xC0000023L)
#endif

#ifndef STATUS_NOT_IMPLEMENTED
#define STATUS_NOT_IMPLEMENTED     ((NTSTATUS)0xC0000002L)
#endif

#ifndef LINGUISTIC_IGNORECASE
#define LINGUISTIC_IGNORECASE      0x00000010
#endif

#ifndef PATHCCH_NONE
#define PATHCCH_NONE                                0x00000000
#define PATHCCH_ALLOW_LONG_PATHS                    0x00000001
#define PATHCCH_FORCE_ENABLE_LONG_NAME_PROCESS      0x00000002
#define PATHCCH_FORCE_DISABLE_LONG_NAME_PROCESS     0x00000004
#define PATHCCH_DO_NOT_NORMALIZE_SEGMENTS           0x00000008
#define PATHCCH_ENSURE_IS_EXTENDED_LENGTH_PATH      0x00000010
#define PATHCCH_ENSURE_TRAILING_SLASH               0x00000020
#define PATHCCH_MAX_CCH                             0x8000
#endif

#ifndef LDR_RESOURCE_INFO_DEFINED
#define LDR_RESOURCE_INFO_DEFINED
typedef struct _APEX_LDR_RESOURCE_INFO {
    ULONG_PTR Type;
    ULONG_PTR Name;
    ULONG_PTR Language;
} APEX_LDR_RESOURCE_INFO;
#define LDR_RESOURCE_INFO APEX_LDR_RESOURCE_INFO
#endif

/* Set Win32 last error from NTSTATUS (returns FALSE if status != 0) */
BOOL apex_wine_set_ntstatus(NTSTATUS status);
#define set_ntstatus(st) apex_wine_set_ntstatus(st)

/* NT/RTL shims implemented in apex_wine_shim.c */
BOOLEAN WINAPI RtlCreateUnicodeStringFromAsciiz(PUNICODE_STRING dst, LPCSTR src);
VOID    WINAPI RtlFreeUnicodeString(PUNICODE_STRING str);
WCHAR   WINAPI RtlDowncaseUnicodeChar(WCHAR ch);
NTSTATUS WINAPI RtlUnicodeToMultiByteN(CHAR *dst, DWORD dstlen, DWORD *reslen,
                                       const WCHAR *src, DWORD srclen);
/* RtlUnicodeToMultiByteSize declared in winternl.h */
PIMAGE_NT_HEADERS WINAPI RtlImageNtHeader(HMODULE mod);
NTSTATUS WINAPI LdrFindResource_U(HMODULE mod, const LDR_RESOURCE_INFO *info,
                                  ULONG level, const IMAGE_RESOURCE_DATA_ENTRY **entry);
NTSTATUS WINAPI RtlGetVersion(RTL_OSVERSIONINFOEXW *info);
/* RtlGetProductInfo declared in winnt.h */
NTSTATUS WINAPI RtlQueryInformationActivationContext(ULONG flags, HANDLE handle,
                                                     PVOID subinst, ULONG infoclass,
                                                     PVOID buf, SIZE_T buflen, SIZE_T *written);


/* Minimal PEB/TEB projection for unmodified Wine 10.0 version.c */
typedef struct _APEX_WINE_PEB {
    void *ActivationContextData;
    void *ImageBaseAddress;
} APEX_WINE_PEB;

typedef struct _APEX_WINE_TEB {
    APEX_WINE_PEB *Peb;
    LCID CurrentLocale;
} APEX_WINE_TEB;

APEX_WINE_TEB * WINAPI apex_wine_current_teb(void);
#undef NtCurrentTeb
#define NtCurrentTeb() apex_wine_current_teb()

extern const WCHAR system_dir[];
extern const WCHAR windows_dir[];

#endif /* APEX_WINE_KERNELBASE_H */
