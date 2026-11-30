#ifndef APEX_CMLIB_H
#define APEX_CMLIB_H

#include "apex_types.h"
#include "apex_cm.h"

#define CMLIB_MAX_KEYS      64U
#define CMLIB_MAX_VALUES    256U
#define CMLIB_MAX_NAME_LEN  128U
#define CMLIB_MAX_DATA_LEN  256U

typedef struct _CMLIB_VALUE_ENTRY {
    char     Name[CMLIB_MAX_NAME_LEN];
    uint32_t NameLength;
    uint32_t Type;
    uint8_t  Data[CMLIB_MAX_DATA_LEN];
    uint32_t DataLength;
} CMLIB_VALUE_ENTRY;

typedef struct _CMLIB_KEY_ENTRY {
    char     Name[CMLIB_MAX_NAME_LEN];
    uint32_t NameLength;
    uint32_t FirstValueIndex;
    uint32_t ValueCount;
} CMLIB_KEY_ENTRY;

typedef struct _CMLIB_BUILDER {
    CMLIB_KEY_ENTRY   Keys[CMLIB_MAX_KEYS];
    uint32_t          KeyCount;
    CMLIB_VALUE_ENTRY Values[CMLIB_MAX_VALUES];
    uint32_t          ValueCount;
} CMLIB_BUILDER;

/* Shared validation and query routines (Host + Kernel) */
uint32_t CmlibComputeChecksum(const uint8_t *hive_data, SIZE_T total_size);
NTSTATUS CmlibValidateHive(const uint8_t *hive_data, SIZE_T hive_size);
NTSTATUS CmlibQueryValue(const uint8_t *hive_data,
                         SIZE_T hive_size,
                         PCSTR key_path,
                         PCSTR value_name,
                         ULONG *out_type,
                         PVOID out_buffer,
                         ULONG *in_out_length);

/* Shared builder & INF manifest compiler (Host + Kernel) */
void     CmlibBuilderInit(CMLIB_BUILDER *builder);
NTSTATUS CmlibBuilderAddKey(CMLIB_BUILDER *builder, PCSTR key_name, uint32_t *out_key_idx);
NTSTATUS CmlibBuilderAddValue(CMLIB_BUILDER *builder,
                              uint32_t key_idx,
                              PCSTR value_name,
                              uint32_t type,
                              const uint8_t *data,
                              uint32_t data_len);
NTSTATUS CmlibParseInfManifest(CMLIB_BUILDER *builder, const char *inf_text, SIZE_T inf_len);
NTSTATUS CmlibBuilderFinalize(const CMLIB_BUILDER *builder,
                              uint8_t *out_buf,
                              SIZE_T out_capacity,
                              SIZE_T *out_size);

#endif /* APEX_CMLIB_H */
