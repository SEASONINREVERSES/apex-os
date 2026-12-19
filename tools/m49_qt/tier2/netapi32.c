/*
 * Apex OS M49 — NETAPI32.DLL (2 Qt 5.15 exports)
 * Honest network-share-unavailable semantics.
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

APEX_DLLEXPORT DWORD APEX_WINAPI NetShareEnum(
    LPWSTR servername, DWORD level, BYTE **bufptr, DWORD prefmaxlen,
    LPDWORD entriesread, LPDWORD totalentries, LPDWORD resume_handle) {
    (void)servername; (void)level; (void)prefmaxlen; (void)resume_handle;
    if (bufptr) *bufptr = NULL;
    if (entriesread) *entriesread = 0;
    if (totalentries) *totalentries = 0;
    return ERROR_NOT_SUPPORTED;
}

APEX_DLLEXPORT DWORD APEX_WINAPI NetApiBufferFree(LPVOID Buffer) {
    if (!Buffer) return ERROR_SUCCESS;
    return ERROR_INVALID_PARAMETER;
}
