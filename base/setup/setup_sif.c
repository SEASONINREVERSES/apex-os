#include "apex_types.h"
#include "apex_hal.h"
#include "apex_io.h"
#include "apex_cm.h"
#include "apex_tjf.h"

void SetupRunStage1DryRun(void) {
    HalDisplayString("\n=== Project Monolith: Apex Stage-1 Text-Mode Setup ===\n");
    HalDisplayString("  [1/3] Storage Volume  : ");
    if (Fat32IsMounted()) {
        HalDisplayString("\\Device\\Harddisk0\\Partition1 (FAT32 MOUNTED)\n");
    } else {
        HalDisplayString("No disk attached (RAM mode)\n");
    }

    HalDisplayString("  [2/3] Seed Registry   : ");
    char buf[64];
    ULONG type = 0, len = sizeof(buf) - 1U;
    for (ULONG i = 0; i < sizeof(buf); ++i) buf[i] = 0;
    if (NT_SUCCESS(CmQueryValue("\\Registry\\Machine\\System\\Setup", "OsLoaderPath", &type, buf, &len))) {
        HalDisplayString("SYSTEM.HIV verified (OsLoaderPath=");
        HalDisplayString(buf);
        HalDisplayString(")\n");
    } else {
        HalDisplayString("SYSTEM.HIV not mounted\n");
    }

    HalDisplayString("  [3/3] Target Manifest : \\APEX\\NATIVE.EXE, CMD.EXE, GUIAPP.EXE, SYSTEM.HIV\n");
    HalDisplayString("  Stage-1 Setup Verification Complete.\n");
}
