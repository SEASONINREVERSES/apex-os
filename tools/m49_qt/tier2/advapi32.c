/*
 * Apex OS M49 — ADVAPI32.DLL (25 Qt 5.15 exports)
 * Real PRNG (SystemFunction036) & SID helpers; honest failure codes for
 * unavailable registry hives and NT security descriptors.
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

static uint64_t g_advapi_prng_state = 0;

/* RtlGenRandom / SystemFunction036 */
APEX_DLLEXPORT BYTE APEX_WINAPI SystemFunction036(LPVOID RandomBuffer, ULONG RandomBufferLength) {
    if (!RandomBuffer && RandomBufferLength > 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    BYTE *p = (BYTE *)RandomBuffer;
    ULONG i = 0;
    while (i < RandomBufferLength) {
        uint64_t r = apex_t2_prng_next(&g_advapi_prng_state);
        for (int b = 0; b < 8 && i < RandomBufferLength; ++b, ++i) {
            p[i] = (BYTE)((r >> (b * 8)) & 0xFFU);
        }
    }
    return TRUE;
}

/* Registry APIs — honest ERROR_FILE_NOT_FOUND / ERROR_ACCESS_DENIED / ERROR_NO_MORE_ITEMS */
APEX_DLLEXPORT LONG APEX_WINAPI RegOpenKeyExW(
    HKEY hKey, LPCWSTR lpSubKey, DWORD ulOptions, DWORD samDesired, HKEY *phkResult) {
    (void)hKey; (void)lpSubKey; (void)ulOptions; (void)samDesired;
    if (phkResult) *phkResult = NULL;
    return (LONG)ERROR_FILE_NOT_FOUND;
}

APEX_DLLEXPORT LONG APEX_WINAPI RegCreateKeyExW(
    HKEY hKey, LPCWSTR lpSubKey, DWORD Reserved, LPWSTR lpClass, DWORD dwOptions,
    DWORD samDesired, LPVOID lpSecurityAttributes, HKEY *phkResult, LPDWORD lpdwDisposition) {
    (void)hKey; (void)lpSubKey; (void)Reserved; (void)lpClass; (void)dwOptions;
    (void)samDesired; (void)lpSecurityAttributes;
    if (phkResult) *phkResult = NULL;
    if (lpdwDisposition) *lpdwDisposition = 0;
    return (LONG)ERROR_ACCESS_DENIED;
}

APEX_DLLEXPORT LONG APEX_WINAPI RegCloseKey(HKEY hKey) {
    if (!hKey) return (LONG)ERROR_INVALID_HANDLE;
    return (LONG)ERROR_SUCCESS;
}

APEX_DLLEXPORT LONG APEX_WINAPI RegQueryValueExW(
    HKEY hKey, LPCWSTR lpValueName, LPDWORD lpReserved, LPDWORD lpType,
    BYTE *lpData, LPDWORD lpcbData) {
    (void)hKey; (void)lpValueName; (void)lpReserved;
    if (lpType) *lpType = 0;
    if (lpcbData) *lpcbData = 0;
    (void)lpData;
    return (LONG)ERROR_FILE_NOT_FOUND;
}

APEX_DLLEXPORT LONG APEX_WINAPI RegSetValueExW(
    HKEY hKey, LPCWSTR lpValueName, DWORD Reserved, DWORD dwType,
    const BYTE *lpData, DWORD cbData) {
    (void)hKey; (void)lpValueName; (void)Reserved; (void)dwType; (void)lpData; (void)cbData;
    return (LONG)ERROR_ACCESS_DENIED;
}

APEX_DLLEXPORT LONG APEX_WINAPI RegDeleteKeyW(HKEY hKey, LPCWSTR lpSubKey) {
    (void)hKey; (void)lpSubKey;
    return (LONG)ERROR_FILE_NOT_FOUND;
}

APEX_DLLEXPORT LONG APEX_WINAPI RegDeleteValueW(HKEY hKey, LPCWSTR lpValueName) {
    (void)hKey; (void)lpValueName;
    return (LONG)ERROR_FILE_NOT_FOUND;
}

APEX_DLLEXPORT LONG APEX_WINAPI RegEnumKeyExW(
    HKEY hKey, DWORD dwIndex, LPWSTR lpName, LPDWORD lpcchName, LPDWORD lpReserved,
    LPWSTR lpClass, LPDWORD lpcchClass, LPVOID lpftLastWriteTime) {
    (void)hKey; (void)dwIndex; (void)lpName; (void)lpcchName; (void)lpReserved;
    (void)lpClass; (void)lpcchClass; (void)lpftLastWriteTime;
    return (LONG)ERROR_NO_MORE_ITEMS;
}

APEX_DLLEXPORT LONG APEX_WINAPI RegEnumValueW(
    HKEY hKey, DWORD dwIndex, LPWSTR lpValueName, LPDWORD lpcchValueName,
    LPDWORD lpReserved, LPDWORD lpType, BYTE *lpData, LPDWORD lpcbData) {
    (void)hKey; (void)dwIndex; (void)lpValueName; (void)lpcchValueName;
    (void)lpReserved; (void)lpType; (void)lpData; (void)lpcbData;
    return (LONG)ERROR_NO_MORE_ITEMS;
}

APEX_DLLEXPORT LONG APEX_WINAPI RegQueryInfoKeyW(
    HKEY hKey, LPWSTR lpClass, LPDWORD lpcchClass, LPDWORD lpReserved,
    LPDWORD lpcSubKeys, LPDWORD lpcbMaxSubKeyLen, LPDWORD lpcbMaxClassLen,
    LPDWORD lpcValues, LPDWORD lpcbMaxValueNameLen, LPDWORD lpcbMaxValueLen,
    LPDWORD lpcbSecurityDescriptor, LPVOID lpftLastWriteTime) {
    (void)hKey; (void)lpClass; (void)lpcchClass; (void)lpReserved;
    (void)lpcSubKeys; (void)lpcbMaxSubKeyLen; (void)lpcbMaxClassLen;
    (void)lpcValues; (void)lpcbMaxValueNameLen; (void)lpcbMaxValueLen;
    (void)lpcbSecurityDescriptor; (void)lpftLastWriteTime;
    return (LONG)ERROR_INVALID_HANDLE;
}

APEX_DLLEXPORT LONG APEX_WINAPI RegFlushKey(HKEY hKey) {
    if (!hKey) return (LONG)ERROR_INVALID_HANDLE;
    return (LONG)ERROR_SUCCESS;
}

/* SID structures & helpers (real binary-compatible layout) */
typedef struct {
    BYTE Value[6];
} APEX_SID_IDENTIFIER_AUTHORITY;

typedef struct {
    BYTE Revision;
    BYTE SubAuthorityCount;
    APEX_SID_IDENTIFIER_AUTHORITY IdentifierAuthority;
    DWORD SubAuthority[1];
} APEX_SID;

APEX_DLLEXPORT DWORD APEX_WINAPI GetLengthSid(LPVOID pSid) {
    if (!pSid) return 0;
    const APEX_SID *s = (const APEX_SID *)pSid;
    return 8U + (DWORD)s->SubAuthorityCount * 4U;
}

APEX_DLLEXPORT BOOL APEX_WINAPI AllocateAndInitializeSid(
    APEX_SID_IDENTIFIER_AUTHORITY *pIdentifierAuthority,
    BYTE nSubAuthorityCount,
    DWORD nSubAuthority0, DWORD nSubAuthority1, DWORD nSubAuthority2, DWORD nSubAuthority3,
    DWORD nSubAuthority4, DWORD nSubAuthority5, DWORD nSubAuthority6, DWORD nSubAuthority7,
    LPVOID *pSid) {
    if (!pIdentifierAuthority || !pSid || nSubAuthorityCount > 8) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    size_t sz = 8U + (size_t)nSubAuthorityCount * 4U;
    APEX_SID *s = (APEX_SID *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sz);
    if (!s) {
        *pSid = NULL;
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    s->Revision = 1;
    s->SubAuthorityCount = nSubAuthorityCount;
    for (int i = 0; i < 6; ++i) s->IdentifierAuthority.Value[i] = pIdentifierAuthority->Value[i];
    DWORD subs[8] = {
        nSubAuthority0, nSubAuthority1, nSubAuthority2, nSubAuthority3,
        nSubAuthority4, nSubAuthority5, nSubAuthority6, nSubAuthority7
    };
    for (BYTE i = 0; i < nSubAuthorityCount; ++i) s->SubAuthority[i] = subs[i];
    *pSid = s;
    return TRUE;
}

APEX_DLLEXPORT LPVOID APEX_WINAPI FreeSid(LPVOID pSid) {
    if (pSid) HeapFree(GetProcessHeap(), 0, pSid);
    return NULL;
}

APEX_DLLEXPORT BOOL APEX_WINAPI CopySid(DWORD nDestinationSidLength, LPVOID pDestinationSid, LPVOID pSourceSid) {
    if (!pDestinationSid || !pSourceSid) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    DWORD len = GetLengthSid(pSourceSid);
    if (nDestinationSidLength < len) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    BYTE *dst = (BYTE *)pDestinationSid;
    const BYTE *src = (const BYTE *)pSourceSid;
    for (DWORD i = 0; i < len; ++i) dst[i] = src[i];
    return TRUE;
}

typedef struct {
    DWORD GenericRead;
    DWORD GenericWrite;
    DWORD GenericExecute;
    DWORD GenericAll;
} APEX_GENERIC_MAPPING;

APEX_DLLEXPORT void APEX_WINAPI MapGenericMask(LPDWORD AccessMask, const APEX_GENERIC_MAPPING *GenericMapping) {
    if (!AccessMask || !GenericMapping) return;
    DWORD m = *AccessMask;
    if (m & 0x80000000UL) m |= GenericMapping->GenericRead;
    if (m & 0x40000000UL) m |= GenericMapping->GenericWrite;
    if (m & 0x20000000UL) m |= GenericMapping->GenericExecute;
    if (m & 0x10000000UL) m |= GenericMapping->GenericAll;
    *AccessMask = m & ~0xF0000000UL;
}

typedef struct {
    LPVOID pMultipleTrustee;
    DWORD  MultipleTrusteeOperation;
    DWORD  TrusteeForm;
    DWORD  TrusteeType;
    LPWSTR ptstrName;
} APEX_TRUSTEE_W;

APEX_DLLEXPORT void APEX_WINAPI BuildTrusteeWithSidW(APEX_TRUSTEE_W *pTrustee, LPVOID pSid) {
    if (!pTrustee) return;
    pTrustee->pMultipleTrustee = NULL;
    pTrustee->MultipleTrusteeOperation = 0;
    pTrustee->TrusteeForm = 0; /* TRUSTEE_IS_SID */
    pTrustee->TrusteeType = 0; /* TRUSTEE_IS_UNKNOWN */
    pTrustee->ptstrName = (LPWSTR)pSid;
}

/* Security / Token / ACL checks — honest failure codes */
APEX_DLLEXPORT BOOL APEX_WINAPI OpenProcessToken(HANDLE ProcessHandle, DWORD DesiredAccess, HANDLE *TokenHandle) {
    (void)ProcessHandle; (void)DesiredAccess;
    if (TokenHandle) *TokenHandle = NULL;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

APEX_DLLEXPORT BOOL APEX_WINAPI GetTokenInformation(
    HANDLE TokenHandle, DWORD TokenInformationClass, LPVOID TokenInformation,
    DWORD TokenInformationLength, LPDWORD ReturnLength) {
    (void)TokenHandle; (void)TokenInformationClass; (void)TokenInformation; (void)TokenInformationLength;
    if (ReturnLength) *ReturnLength = 0;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

APEX_DLLEXPORT BOOL APEX_WINAPI DuplicateToken(
    HANDLE ExistingTokenHandle, DWORD ImpersonationLevel, HANDLE *DuplicateTokenHandle) {
    (void)ExistingTokenHandle; (void)ImpersonationLevel;
    if (DuplicateTokenHandle) *DuplicateTokenHandle = NULL;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

APEX_DLLEXPORT BOOL APEX_WINAPI LookupAccountSidW(
    LPCWSTR lpSystemName, LPVOID Sid, LPWSTR Name, LPDWORD cchName,
    LPWSTR ReferencedDomainName, LPDWORD cchReferencedDomainName, LPDWORD peUse) {
    (void)lpSystemName; (void)Sid; (void)Name; (void)cchName;
    (void)ReferencedDomainName; (void)cchReferencedDomainName; (void)peUse;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

APEX_DLLEXPORT DWORD APEX_WINAPI GetNamedSecurityInfoW(
    LPCWSTR pObjectName, DWORD ObjectType, DWORD SecurityInfo,
    LPVOID *ppsidOwner, LPVOID *ppsidGroup, LPVOID *ppDacl, LPVOID *ppSacl, LPVOID *ppSecurityDescriptor) {
    (void)pObjectName; (void)ObjectType; (void)SecurityInfo;
    if (ppsidOwner) *ppsidOwner = NULL;
    if (ppsidGroup) *ppsidGroup = NULL;
    if (ppDacl) *ppDacl = NULL;
    if (ppSacl) *ppSacl = NULL;
    if (ppSecurityDescriptor) *ppSecurityDescriptor = NULL;
    return ERROR_NOT_SUPPORTED;
}

APEX_DLLEXPORT DWORD APEX_WINAPI GetEffectiveRightsFromAclW(
    LPVOID pacl, APEX_TRUSTEE_W *pTrustee, LPDWORD pAccessRights) {
    (void)pacl; (void)pTrustee;
    if (pAccessRights) *pAccessRights = 0;
    return ERROR_NOT_SUPPORTED;
}

APEX_DLLEXPORT BOOL APEX_WINAPI AccessCheck(
    LPVOID pSecurityDescriptor, HANDLE ClientToken, DWORD DesiredAccess,
    APEX_GENERIC_MAPPING *GenericMapping, LPVOID PrivilegeSet, LPDWORD PrivilegeSetLength,
    LPDWORD GrantedAccess, LPBOOL AccessStatus) {
    (void)pSecurityDescriptor; (void)ClientToken; (void)DesiredAccess;
    (void)GenericMapping; (void)PrivilegeSet; (void)PrivilegeSetLength;
    if (GrantedAccess) *GrantedAccess = 0;
    if (AccessStatus) *AccessStatus = FALSE;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}
