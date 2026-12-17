/*
 * Apex OS M48 — Minimal appmodel.h shim for Wine 10.0 dlls/kernelbase/version.c
 */
#ifndef APEX_WINE_APPMODEL_H
#define APEX_WINE_APPMODEL_H

#include <windows.h>

#ifndef APPMODEL_ERROR_NO_PACKAGE
#define APPMODEL_ERROR_NO_PACKAGE 15700L
#endif

#ifndef PACKAGE_VERSION_DEFINED
#define PACKAGE_VERSION_DEFINED
typedef struct PACKAGE_VERSION {
    union {
        UINT64 Version;
        struct {
            USHORT Revision;
            USHORT Build;
            USHORT Minor;
            USHORT Major;
        } DUMMYSTRUCTNAME;
    } DUMMYUNIONNAME;
} PACKAGE_VERSION;
#endif

#ifndef PACKAGE_ID_DEFINED
#define PACKAGE_ID_DEFINED
typedef struct PACKAGE_ID {
    UINT32 reserved;
    UINT32 processorArchitecture;
    PACKAGE_VERSION version;
    PWSTR name;
    PWSTR publisher;
    PWSTR resourceId;
    PWSTR publisherId;
} PACKAGE_ID;
#endif

#endif /* APEX_WINE_APPMODEL_H */
