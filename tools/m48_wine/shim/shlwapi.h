/*
 * Apex OS M48 — Thin shlwapi.h include_next wrapper (MIT License)
 * Prevents MinGW-w64 shlwapi.h prototype clashes (PathQuoteSpacesA/W return
 * WINBOOL vs Wine void; HashData takes LPBYTE vs Wine const unsigned char *)
 * so unmodified upstream Wine 10.0 dlls/kernelbase/path.c compiles cleanly.
 */
#ifndef APEX_WINE_SHLWAPI_WRAPPER_H
#define APEX_WINE_SHLWAPI_WRAPPER_H

#define PathQuoteSpacesA __mingw_PathQuoteSpacesA
#define PathQuoteSpacesW __mingw_PathQuoteSpacesW
#define HashData         __mingw_HashData
#include_next <shlwapi.h>
#undef PathQuoteSpacesA
#undef PathQuoteSpacesW
#undef HashData

#endif /* APEX_WINE_SHLWAPI_WRAPPER_H */
