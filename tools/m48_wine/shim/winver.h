/*
 * Apex OS M48 — Thin winver.h Wrapper Shim (MIT License)
 * Bridges MinGW-w64 winver.h differences with unmodified Wine 10.0 version.c
 * (integer VS_FILE_INFO = 16 and const-qualified VerFindFileA/W parameters).
 */
#ifndef APEX_WINE_WINVER_WRAPPER_H
#define APEX_WINE_WINVER_WRAPPER_H

#define VerFindFileA __mingw_VerFindFileA
#define VerFindFileW __mingw_VerFindFileW
#include_next <winver.h>
#undef VerFindFileA
#undef VerFindFileW

#undef VS_FILE_INFO
#define VS_FILE_INFO 16

DWORD WINAPI VerFindFileA(DWORD flags, LPCSTR filename, LPCSTR win_dir, LPCSTR app_dir,
                          LPSTR cur_dir, PUINT curdir_len, LPSTR dest, PUINT dest_len);
DWORD WINAPI VerFindFileW(DWORD flags, LPCWSTR filename, LPCWSTR win_dir, LPCWSTR app_dir,
                          LPWSTR cur_dir, PUINT curdir_len, LPWSTR dest, PUINT dest_len);

#endif /* APEX_WINE_WINVER_WRAPPER_H */
