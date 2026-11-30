#include "apex_cmlib.h"

static SIZE_T cmlib_strlen(PCSTR s) {
    SIZE_T n = 0;
    while (s && s[n] != '\0') n++;
    return n;
}

static void cmlib_memcpy(void *dst, const void *src, SIZE_T len) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (SIZE_T i = 0; i < len; ++i) d[i] = s[i];
}

static void cmlib_memset(void *dst, uint8_t val, SIZE_T len) {
    uint8_t *d = (uint8_t *)dst;
    for (SIZE_T i = 0; i < len; ++i) d[i] = val;
}

static int cmlib_str_eq_len(PCSTR a, const char *b, uint32_t b_len) {
    for (uint32_t i = 0; i < b_len; ++i) {
        if (a[i] == '\0' || a[i] != b[i]) return 0;
    }
    return a[b_len] == '\0';
}

static int cmlib_is_space(char c) {
    return (c == ' ' || c == '\t' || c == '\r' || c == '\n');
}

static int cmlib_starts_with(const char *s, SIZE_T len, const char *prefix) {
    SIZE_T i = 0;
    while (prefix[i] != '\0') {
        if (i >= len || s[i] != prefix[i]) return 0;
        i++;
    }
    return 1;
}

static int cmlib_hex_digit(char c) {
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    return -1;
}

static BOOLEAN cmlib_parse_u32(const char *s, SIZE_T len, uint32_t *out_val) {
    SIZE_T i = 0;
    while (i < len && cmlib_is_space(s[i])) i++;
    if (i >= len) return FALSE;

    uint32_t base = 10U;
    if (i + 1U < len && s[i] == '0' && (s[i + 1U] == 'x' || s[i + 1U] == 'X')) {
        base = 16U;
        i += 2U;
    }
    if (i >= len) return FALSE;

    uint32_t val = 0;
    BOOLEAN any = FALSE;
    while (i < len) {
        if (cmlib_is_space(s[i])) break;
        int d = cmlib_hex_digit(s[i]);
        if (d < 0 || (uint32_t)d >= base) return FALSE;
        val = val * base + (uint32_t)d;
        any = TRUE;
        i++;
    }
    if (!any) return FALSE;
    *out_val = val;
    return TRUE;
}

uint32_t CmlibComputeChecksum(const uint8_t *hive_data, SIZE_T total_size) {
    uint32_t sum = 0;
    if (!hive_data || total_size < sizeof(CM_HIVE_HEADER)) return 0;
    for (SIZE_T i = sizeof(CM_HIVE_HEADER); i < total_size; ++i) {
        sum = (sum * 33U) ^ (uint32_t)hive_data[i];
    }
    return sum;
}

NTSTATUS CmlibValidateHive(const uint8_t *hive_data, SIZE_T hive_size) {
    if (!hive_data || hive_size < sizeof(CM_HIVE_HEADER)) {
        return STATUS_INVALID_PARAMETER;
    }
    const CM_HIVE_HEADER *hdr = (const CM_HIVE_HEADER *)hive_data;
    if (hdr->Signature != CM_HIVE_SIGNATURE ||
        hdr->Version != CM_HIVE_VERSION ||
        hdr->TotalSize < sizeof(CM_HIVE_HEADER) ||
        hdr->TotalSize > hive_size) {
        return STATUS_INVALID_PARAMETER;
    }

    SIZE_T min_tables = sizeof(CM_HIVE_HEADER) +
                        (SIZE_T)hdr->KeyCount * sizeof(CM_HIVE_KEY_DISK) +
                        (SIZE_T)hdr->ValueCount * sizeof(CM_HIVE_VALUE_DISK);
    if (min_tables > hdr->TotalSize) {
        return STATUS_INVALID_PARAMETER;
    }

    if (CmlibComputeChecksum(hive_data, hdr->TotalSize) != hdr->CheckSum) {
        return STATUS_IMAGE_CHECKSUM_MISMATCH;
    }

    const CM_HIVE_KEY_DISK *keys =
        (const CM_HIVE_KEY_DISK *)(hive_data + sizeof(CM_HIVE_HEADER));
    const CM_HIVE_VALUE_DISK *vals =
        (const CM_HIVE_VALUE_DISK *)(keys + hdr->KeyCount);

    for (uint32_t k = 0; k < hdr->KeyCount; ++k) {
        if ((SIZE_T)keys[k].NameOffset + keys[k].NameLength > hdr->TotalSize) {
            return STATUS_INVALID_PARAMETER;
        }
        if (keys[k].FirstValueIndex + keys[k].ValueCount > hdr->ValueCount) {
            return STATUS_INVALID_PARAMETER;
        }
    }
    for (uint32_t v = 0; v < hdr->ValueCount; ++v) {
        if ((SIZE_T)vals[v].NameOffset + vals[v].NameLength > hdr->TotalSize) {
            return STATUS_INVALID_PARAMETER;
        }
        if ((SIZE_T)vals[v].DataOffset + vals[v].DataLength > hdr->TotalSize) {
            return STATUS_INVALID_PARAMETER;
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS CmlibQueryValue(const uint8_t *hive_data,
                         SIZE_T hive_size,
                         PCSTR key_path,
                         PCSTR value_name,
                         ULONG *out_type,
                         PVOID out_buffer,
                         ULONG *in_out_length) {
    if (!hive_data || !key_path || !value_name || !in_out_length) {
        return STATUS_INVALID_PARAMETER;
    }
    if (hive_size < sizeof(CM_HIVE_HEADER)) {
        return STATUS_INVALID_PARAMETER;
    }
    const CM_HIVE_HEADER *hdr = (const CM_HIVE_HEADER *)hive_data;
    const CM_HIVE_KEY_DISK *keys =
        (const CM_HIVE_KEY_DISK *)(hive_data + sizeof(CM_HIVE_HEADER));
    const CM_HIVE_VALUE_DISK *vals =
        (const CM_HIVE_VALUE_DISK *)(keys + hdr->KeyCount);

    for (uint32_t k = 0; k < hdr->KeyCount; ++k) {
        const char *kname = (const char *)(hive_data + keys[k].NameOffset);
        if (cmlib_str_eq_len(key_path, kname, keys[k].NameLength)) {
            uint32_t start = keys[k].FirstValueIndex;
            uint32_t end   = start + keys[k].ValueCount;
            for (uint32_t v = start; v < end && v < hdr->ValueCount; ++v) {
                const char *vname = (const char *)(hive_data + vals[v].NameOffset);
                if (cmlib_str_eq_len(value_name, vname, vals[v].NameLength)) {
                    if (out_type) *out_type = vals[v].Type;
                    ULONG copy_len = vals[v].DataLength;
                    if (out_buffer && *in_out_length >= copy_len) {
                        cmlib_memcpy(out_buffer, hive_data + vals[v].DataOffset, copy_len);
                    }
                    *in_out_length = copy_len;
                    return STATUS_SUCCESS;
                }
            }
        }
    }
    return STATUS_UNSUCCESSFUL;
}

void CmlibBuilderInit(CMLIB_BUILDER *builder) {
    if (!builder) return;
    cmlib_memset(builder, 0, sizeof(CMLIB_BUILDER));
}

NTSTATUS CmlibBuilderAddKey(CMLIB_BUILDER *builder, PCSTR key_name, uint32_t *out_key_idx) {
    if (!builder || !key_name) return STATUS_INVALID_PARAMETER;
    if (builder->KeyCount >= CMLIB_MAX_KEYS) return STATUS_NO_MEMORY;

    SIZE_T len = cmlib_strlen(key_name);
    if (len == 0 || len >= CMLIB_MAX_NAME_LEN) return STATUS_INVALID_PARAMETER;

    uint32_t idx = builder->KeyCount++;
    CMLIB_KEY_ENTRY *k = &builder->Keys[idx];
    cmlib_memcpy(k->Name, key_name, len);
    k->Name[len]       = '\0';
    k->NameLength      = (uint32_t)len;
    k->FirstValueIndex = builder->ValueCount;
    k->ValueCount      = 0;

    if (out_key_idx) *out_key_idx = idx;
    return STATUS_SUCCESS;
}

NTSTATUS CmlibBuilderAddValue(CMLIB_BUILDER *builder,
                              uint32_t key_idx,
                              PCSTR value_name,
                              uint32_t type,
                              const uint8_t *data,
                              uint32_t data_len) {
    if (!builder || !value_name || key_idx >= builder->KeyCount) {
        return STATUS_INVALID_PARAMETER;
    }
    /* Builder appends values sequentially to the most recently added key */
    if (key_idx + 1U != builder->KeyCount) {
        return STATUS_INVALID_PARAMETER;
    }
    if (builder->ValueCount >= CMLIB_MAX_VALUES || data_len > CMLIB_MAX_DATA_LEN) {
        return STATUS_NO_MEMORY;
    }

    SIZE_T nlen = cmlib_strlen(value_name);
    if (nlen == 0 || nlen >= CMLIB_MAX_NAME_LEN) return STATUS_INVALID_PARAMETER;

    CMLIB_VALUE_ENTRY *v = &builder->Values[builder->ValueCount++];
    cmlib_memcpy(v->Name, value_name, nlen);
    v->Name[nlen] = '\0';
    v->NameLength = (uint32_t)nlen;
    v->Type       = type;
    v->DataLength = data_len;
    if (data && data_len > 0) {
        cmlib_memcpy(v->Data, data, data_len);
    }

    builder->Keys[key_idx].ValueCount++;
    return STATUS_SUCCESS;
}

NTSTATUS CmlibParseInfManifest(CMLIB_BUILDER *builder, const char *inf_text, SIZE_T inf_len) {
    if (!builder || !inf_text) return STATUS_INVALID_PARAMETER;

    CmlibBuilderInit(builder);
    BOOLEAN has_key = FALSE;
    uint32_t cur_key = 0;

    SIZE_T pos = 0;
    while (pos < inf_len) {
        SIZE_T line_start = pos;
        while (pos < inf_len && inf_text[pos] != '\n') pos++;
        SIZE_T line_end = pos;
        if (pos < inf_len && inf_text[pos] == '\n') pos++;

        while (line_start < line_end && cmlib_is_space(inf_text[line_start])) line_start++;
        while (line_end > line_start && cmlib_is_space(inf_text[line_end - 1U])) line_end--;

        SIZE_T len = line_end - line_start;
        if (len == 0) continue;
        const char *line = inf_text + line_start;
        if (line[0] == ';' || line[0] == '#') continue;

        if (line[0] == '[' && line[len - 1U] == ']') {
            if (len < 3U || len - 2U >= CMLIB_MAX_NAME_LEN) return STATUS_INVALID_PARAMETER;
            char key_buf[CMLIB_MAX_NAME_LEN];
            cmlib_memcpy(key_buf, line + 1U, len - 2U);
            key_buf[len - 2U] = '\0';
            NTSTATUS st = CmlibBuilderAddKey(builder, key_buf, &cur_key);
            if (!NT_SUCCESS(st)) return st;
            has_key = TRUE;
            continue;
        }

        if (!has_key) continue;

        SIZE_T eq = 0;
        while (eq < len && line[eq] != '=') eq++;
        if (eq >= len) continue;

        SIZE_T vn_end = eq;
        while (vn_end > 0 && cmlib_is_space(line[vn_end - 1U])) vn_end--;
        if (vn_end == 0 || vn_end >= CMLIB_MAX_NAME_LEN) return STATUS_INVALID_PARAMETER;

        char vname[CMLIB_MAX_NAME_LEN];
        cmlib_memcpy(vname, line, vn_end);
        vname[vn_end] = '\0';

        SIZE_T vs_start = eq + 1U;
        while (vs_start < len && cmlib_is_space(line[vs_start])) vs_start++;
        const char *vspec = line + vs_start;
        SIZE_T vspec_len = len - vs_start;

        if (cmlib_starts_with(vspec, vspec_len, "DWORD:")) {
            uint32_t dw = 0;
            if (!cmlib_parse_u32(vspec + 6U, vspec_len - 6U, &dw)) {
                return STATUS_INVALID_PARAMETER;
            }
            uint8_t le[4];
            le[0] = (uint8_t)(dw & 0xFFU);
            le[1] = (uint8_t)((dw >> 8) & 0xFFU);
            le[2] = (uint8_t)((dw >> 16) & 0xFFU);
            le[3] = (uint8_t)((dw >> 24) & 0xFFU);
            NTSTATUS st = CmlibBuilderAddValue(builder, cur_key, vname, REG_DWORD, le, 4U);
            if (!NT_SUCCESS(st)) return st;
        } else if (cmlib_starts_with(vspec, vspec_len, "SZ:")) {
            const char *s = vspec + 3U;
            SIZE_T slen = vspec_len - 3U;
            while (slen > 0 && cmlib_is_space(*s)) { s++; slen--; }
            while (slen > 0 && cmlib_is_space(s[slen - 1U])) slen--;
            if (slen >= 2U && s[0] == '"' && s[slen - 1U] == '"') {
                s++;
                slen -= 2U;
            }
            if (slen + 1U > CMLIB_MAX_DATA_LEN) return STATUS_NO_MEMORY;
            uint8_t zbuf[CMLIB_MAX_DATA_LEN];
            cmlib_memcpy(zbuf, s, slen);
            zbuf[slen] = 0;
            NTSTATUS st = CmlibBuilderAddValue(builder, cur_key, vname, REG_SZ, zbuf, (uint32_t)(slen + 1U));
            if (!NT_SUCCESS(st)) return st;
        } else if (cmlib_starts_with(vspec, vspec_len, "BIN:")) {
            const char *h = vspec + 4U;
            SIZE_T hlen = vspec_len - 4U;
            while (hlen > 0 && cmlib_is_space(*h)) { h++; hlen--; }
            while (hlen > 0 && cmlib_is_space(h[hlen - 1U])) hlen--;
            if ((hlen & 1U) != 0 || (hlen / 2U) > CMLIB_MAX_DATA_LEN) {
                return STATUS_INVALID_PARAMETER;
            }
            uint8_t bbuf[CMLIB_MAX_DATA_LEN];
            for (SIZE_T i = 0; i < hlen; i += 2U) {
                int hi = cmlib_hex_digit(h[i]);
                int lo = cmlib_hex_digit(h[i + 1U]);
                if (hi < 0 || lo < 0) return STATUS_INVALID_PARAMETER;
                bbuf[i / 2U] = (uint8_t)((hi << 4) | lo);
            }
            NTSTATUS st = CmlibBuilderAddValue(builder, cur_key, vname, REG_BINARY, bbuf, (uint32_t)(hlen / 2U));
            if (!NT_SUCCESS(st)) return st;
        }
    }

    return STATUS_SUCCESS;
}

static SIZE_T cmlib_align4(SIZE_T v) {
    return (v + 3U) & ~(SIZE_T)3U;
}

NTSTATUS CmlibBuilderFinalize(const CMLIB_BUILDER *builder,
                              uint8_t *out_buf,
                              SIZE_T out_capacity,
                              SIZE_T *out_size) {
    if (!builder || !out_buf || !out_size) return STATUS_INVALID_PARAMETER;

    SIZE_T header_size    = sizeof(CM_HIVE_HEADER);
    SIZE_T key_table_size = (SIZE_T)builder->KeyCount * sizeof(CM_HIVE_KEY_DISK);
    SIZE_T val_table_size = (SIZE_T)builder->ValueCount * sizeof(CM_HIVE_VALUE_DISK);
    SIZE_T pool_base      = header_size + key_table_size + val_table_size;

    SIZE_T pool_used = 0;
    for (uint32_t k = 0; k < builder->KeyCount; ++k) {
        pool_used += cmlib_align4(builder->Keys[k].NameLength);
        uint32_t start = builder->Keys[k].FirstValueIndex;
        uint32_t end   = start + builder->Keys[k].ValueCount;
        for (uint32_t v = start; v < end; ++v) {
            pool_used += cmlib_align4(builder->Values[v].NameLength);
            pool_used += cmlib_align4(builder->Values[v].DataLength);
        }
    }

    SIZE_T total_size = pool_base + pool_used;
    if (total_size > out_capacity) return STATUS_NO_MEMORY;

    cmlib_memset(out_buf, 0, total_size);

    CM_HIVE_HEADER *hdr = (CM_HIVE_HEADER *)out_buf;
    CM_HIVE_KEY_DISK *keys = (CM_HIVE_KEY_DISK *)(out_buf + header_size);
    CM_HIVE_VALUE_DISK *vals = (CM_HIVE_VALUE_DISK *)(out_buf + header_size + key_table_size);

    SIZE_T pool_cursor = pool_base;
    uint32_t cur_val_idx = 0;

    for (uint32_t k = 0; k < builder->KeyCount; ++k) {
        const CMLIB_KEY_ENTRY *src_k = &builder->Keys[k];
        uint32_t k_off = (uint32_t)pool_cursor;
        cmlib_memcpy(out_buf + pool_cursor, src_k->Name, src_k->NameLength);
        pool_cursor += cmlib_align4(src_k->NameLength);

        keys[k].NameOffset      = k_off;
        keys[k].NameLength      = src_k->NameLength;
        keys[k].FirstValueIndex = cur_val_idx;
        keys[k].ValueCount      = src_k->ValueCount;

        uint32_t start = src_k->FirstValueIndex;
        uint32_t end   = start + src_k->ValueCount;
        for (uint32_t v = start; v < end; ++v) {
            const CMLIB_VALUE_ENTRY *src_v = &builder->Values[v];
            uint32_t vn_off = (uint32_t)pool_cursor;
            cmlib_memcpy(out_buf + pool_cursor, src_v->Name, src_v->NameLength);
            pool_cursor += cmlib_align4(src_v->NameLength);

            uint32_t vd_off = (uint32_t)pool_cursor;
            cmlib_memcpy(out_buf + pool_cursor, src_v->Data, src_v->DataLength);
            pool_cursor += cmlib_align4(src_v->DataLength);

            vals[cur_val_idx].NameOffset = vn_off;
            vals[cur_val_idx].NameLength = src_v->NameLength;
            vals[cur_val_idx].Type       = src_v->Type;
            vals[cur_val_idx].DataOffset = vd_off;
            vals[cur_val_idx].DataLength = src_v->DataLength;
            cur_val_idx++;
        }
    }

    hdr->Signature  = CM_HIVE_SIGNATURE;
    hdr->Version    = CM_HIVE_VERSION;
    hdr->KeyCount   = builder->KeyCount;
    hdr->ValueCount = builder->ValueCount;
    hdr->TotalSize  = (uint32_t)total_size;
    hdr->CheckSum   = CmlibComputeChecksum(out_buf, total_size);

    *out_size = total_size;
    return STATUS_SUCCESS;
}

#if defined(__STDC_HOSTED__) && (__STDC_HOSTED__ == 0) && !defined(APEX_FREESTANDING_MEMOPS)
#define APEX_FREESTANDING_MEMOPS 1
void *memcpy(void *dst, const void *src, SIZE_T n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (SIZE_T i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}
void *memmove(void *dst, const void *src, SIZE_T n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (d < s) {
        for (SIZE_T i = 0; i < n; ++i) d[i] = s[i];
    } else if (d > s) {
        for (SIZE_T i = n; i > 0; --i) d[i - 1] = s[i - 1];
    }
    return dst;
}
void *memset(void *dst, int c, SIZE_T n) {
    uint8_t *d = (uint8_t *)dst;
    for (SIZE_T i = 0; i < n; ++i) d[i] = (uint8_t)c;
    return dst;
}
int memcmp(const void *a, const void *b, SIZE_T n) {
    const uint8_t *p1 = (const uint8_t *)a;
    const uint8_t *p2 = (const uint8_t *)b;
    for (SIZE_T i = 0; i < n; ++i) {
        if (p1[i] != p2[i]) return (int)p1[i] - (int)p2[i];
    }
    return 0;
}
#endif
