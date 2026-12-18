/*
 * Apex OS M48 — Thin shlwapi.h include_next wrapper (MIT License)
 * Prevents MinGW-w64 shlwapi.h prototype clashes (signedness / return type
 * differences vs Wine 10.0) so unmodified upstream Wine 10.0
 * dlls/kernelbase/{path.c,string.c} compile cleanly.
 */
#ifndef APEX_WINE_SHLWAPI_WRAPPER_H
#define APEX_WINE_SHLWAPI_WRAPPER_H

#define PathQuoteSpacesA __mingw_PathQuoteSpacesA
#define PathQuoteSpacesW __mingw_PathQuoteSpacesW
#define HashData         __mingw_HashData
#define StrCmpCA         __mingw_StrCmpCA
#define StrCmpCW         __mingw_StrCmpCW
#define StrCmpICA        __mingw_StrCmpICA
#define StrCmpICW        __mingw_StrCmpICW
#define StrCmpNICA       __mingw_StrCmpNICA
#define StrCmpNICW       __mingw_StrCmpNICW
#define StrCmpNCA        __mingw_StrCmpNCA
#define StrCmpNCW        __mingw_StrCmpNCW
#define StrChrNW         __mingw_StrChrNW
#define StrStrNW         __mingw_StrStrNW
#define StrStrNIW        __mingw_StrStrNIW
#define StrToInt64ExA    __mingw_StrToInt64ExA
#define StrToInt64ExW    __mingw_StrToInt64ExW
#define StrToIntExA      __mingw_StrToIntExA
#define StrToIntExW      __mingw_StrToIntExW

#include_next <shlwapi.h>

#undef PathQuoteSpacesA
#undef PathQuoteSpacesW
#undef HashData
#undef StrCmpCA
#undef StrCmpCW
#undef StrCmpICA
#undef StrCmpICW
#undef StrCmpNICA
#undef StrCmpNICW
#undef StrCmpNCA
#undef StrCmpNCW
#undef StrChrNW
#undef StrStrNW
#undef StrStrNIW
#undef StrToInt64ExA
#undef StrToInt64ExW
#undef StrToIntExA
#undef StrToIntExW

#endif /* APEX_WINE_SHLWAPI_WRAPPER_H */
