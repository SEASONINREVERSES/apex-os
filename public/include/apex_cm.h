#ifndef APEX_CM_H
#define APEX_CM_H

#include "apex_types.h"

#define CM_HIVE_SIGNATURE   0x48585041U /* "APXH" clean-room binary hive */
#define CM_HIVE_VERSION     1U

#define REG_NONE            0U
#define REG_SZ              1U
#define REG_BINARY          3U
#define REG_DWORD           4U

typedef struct __attribute__((packed)) _CM_HIVE_HEADER {
    uint32_t Signature;
    uint32_t Version;
    uint32_t KeyCount;
    uint32_t ValueCount;
    uint32_t TotalSize;
    uint32_t CheckSum;
} CM_HIVE_HEADER, *PCM_HIVE_HEADER;

typedef struct __attribute__((packed)) _CM_HIVE_KEY_DISK {
    uint32_t NameOffset;
    uint32_t NameLength;
    uint32_t FirstValueIndex;
    uint32_t ValueCount;
} CM_HIVE_KEY_DISK;

typedef struct __attribute__((packed)) _CM_HIVE_VALUE_DISK {
    uint32_t NameOffset;
    uint32_t NameLength;
    uint32_t Type;
    uint32_t DataOffset;
    uint32_t DataLength;
} CM_HIVE_VALUE_DISK;

void     CmInitializeRegistry(void);
NTSTATUS CmLoadHiveFromBuffer(const uint8_t *hive_data, SIZE_T hive_size);
NTSTATUS CmQueryValue(PCSTR key_path,
                      PCSTR value_name,
                      ULONG *out_type,
                      PVOID out_buffer,
                      ULONG *in_out_length);
void     CmDumpRegistry(void);

#endif /* APEX_CM_H */
