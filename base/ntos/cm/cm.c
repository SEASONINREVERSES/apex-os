#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_cm.h"
#include "apex_cmlib.h"

#define CM_POOL_TAG 0x206D4341U /* 'ACm ' */

static uint8_t *g_HiveBuffer = NULL;
static SIZE_T   g_HiveSize   = 0;
static BOOLEAN  g_HiveLoaded = FALSE;

void CmInitializeRegistry(void) {
    g_HiveBuffer = NULL;
    g_HiveSize   = 0;
    g_HiveLoaded = FALSE;
}

NTSTATUS CmLoadHiveFromBuffer(const uint8_t *hive_data, SIZE_T hive_size) {
    NTSTATUS status = CmlibValidateHive(hive_data, hive_size);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    const CM_HIVE_HEADER *hdr = (const CM_HIVE_HEADER *)hive_data;

    if (g_HiveBuffer) {
        ExFreePoolWithTag(g_HiveBuffer, CM_POOL_TAG);
        g_HiveBuffer = NULL;
    }

    g_HiveBuffer = (uint8_t *)ExAllocatePoolWithTag(hdr->TotalSize, CM_POOL_TAG);
    if (!g_HiveBuffer) {
        return STATUS_NO_MEMORY;
    }
    for (SIZE_T i = 0; i < hdr->TotalSize; ++i) {
        g_HiveBuffer[i] = hive_data[i];
    }
    g_HiveSize   = hdr->TotalSize;
    g_HiveLoaded = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS CmQueryValue(PCSTR key_path,
                      PCSTR value_name,
                      ULONG *out_type,
                      PVOID out_buffer,
                      ULONG *in_out_length) {
    if (!g_HiveLoaded) {
        return STATUS_INVALID_PARAMETER;
    }
    return CmlibQueryValue(g_HiveBuffer,
                           g_HiveSize,
                           key_path,
                           value_name,
                           out_type,
                           out_buffer,
                           in_out_length);
}

void CmDumpRegistry(void) {
    if (!g_HiveLoaded) {
        HalDisplayString("  (No Registry Hive mounted)\n");
        return;
    }
    const CM_HIVE_HEADER *hdr = (const CM_HIVE_HEADER *)g_HiveBuffer;
    const CM_HIVE_KEY_DISK *keys =
        (const CM_HIVE_KEY_DISK *)(g_HiveBuffer + sizeof(CM_HIVE_HEADER));
    const CM_HIVE_VALUE_DISK *vals =
        (const CM_HIVE_VALUE_DISK *)(keys + hdr->KeyCount);

    HalDisplayString("Mounted Registry Hive (Keys=");
    HalPrintDec(hdr->KeyCount);
    HalDisplayString(", Values=");
    HalPrintDec(hdr->ValueCount);
    HalDisplayString("):\n");

    for (uint32_t k = 0; k < hdr->KeyCount; ++k) {
        HalDisplayString("  [");
        const char *kname = (const char *)(g_HiveBuffer + keys[k].NameOffset);
        for (uint32_t c = 0; c < keys[k].NameLength; ++c) HalPutChar(kname[c]);
        HalDisplayString("]\n");

        uint32_t start = keys[k].FirstValueIndex;
        uint32_t end   = start + keys[k].ValueCount;
        for (uint32_t v = start; v < end && v < hdr->ValueCount; ++v) {
            HalDisplayString("    ");
            const char *vname = (const char *)(g_HiveBuffer + vals[v].NameOffset);
            for (uint32_t c = 0; c < vals[v].NameLength; ++c) HalPutChar(vname[c]);
            HalDisplayString(" = ");
            if (vals[v].Type == REG_DWORD && vals[v].DataLength == 4U) {
                ULONG dw = *(const uint32_t *)(g_HiveBuffer + vals[v].DataOffset);
                HalPrintHex(dw);
            } else if (vals[v].Type == REG_SZ) {
                HalPutChar('"');
                const char *s = (const char *)(g_HiveBuffer + vals[v].DataOffset);
                for (uint32_t c = 0; c < vals[v].DataLength && s[c] != '\0'; ++c) {
                    HalPutChar(s[c]);
                }
                HalPutChar('"');
            } else {
                HalDisplayString("<REG_BINARY ");
                HalPrintDec(vals[v].DataLength);
                HalDisplayString(" bytes>");
            }
            HalDisplayString("\n");
        }
    }
}
