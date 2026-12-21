#include "apex_types.h"
#include "apex_iso9660.h"

#ifndef STATUS_NO_SUCH_DEVICE
#define STATUS_NO_SUCH_DEVICE        ((NTSTATUS)0xC000000EL)
#endif
#ifndef STATUS_OBJECT_PATH_NOT_FOUND
#define STATUS_OBJECT_PATH_NOT_FOUND ((NTSTATUS)0xC000003AL)
#endif
#ifndef STATUS_NOT_SUPPORTED
#define STATUS_NOT_SUPPORTED         ((NTSTATUS)0xC00000BBL)
#endif
#ifndef STATUS_FILE_IS_A_DIRECTORY
#define STATUS_FILE_IS_A_DIRECTORY   ((NTSTATUS)0xC00000BAL)
#endif
#ifndef STATUS_NOT_A_DIRECTORY
#define STATUS_NOT_A_DIRECTORY       ((NTSTATUS)0xC0000103L)
#endif
#ifndef STATUS_UNRECOGNIZED_VOLUME
#define STATUS_UNRECOGNIZED_VOLUME   ((NTSTATUS)0xC000014FL)
#endif
#ifndef APEX_HOST_BUILD
#include "apex_atapi.h"
#include "apex_ke.h"
#include "apex_hal.h"
#else
#include <stdlib.h>
#endif

#define ISO_FAT_POOL_TAG 0x33544146U /* 'FAT3' — matches arch64.c FileHandles free tag */
#define ISO_MAX_FILE_BYTES (4U * 1024U * 1024U)
#define ISO_ATTR_READ_ONLY 0x01U
#define ISO_ATTR_DIRECTORY 0x10U

static ISO9660_READ_BLOCK_FN g_IsoReadFn = NULL;
static void                 *g_IsoCtx    = NULL;
static ISO9660_VOLUME_INFO   g_IsoVol;

static void *iso_alloc(SIZE_T sz) {
#ifdef APEX_HOST_BUILD
    return malloc(sz);
#else
    return ExAllocatePoolWithTag(sz, ISO_FAT_POOL_TAG);
#endif
}

static void iso_free(void *ptr) {
    if (!ptr) return;
#ifdef APEX_HOST_BUILD
    free(ptr);
#else
    ExFreePoolWithTag(ptr, ISO_FAT_POOL_TAG);
#endif
}

static uint32_t iso_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t iso_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static char iso_upper(char c) {
    if (c >= 'a' && c <= 'z') return (char)(c - ('a' - 'A'));
    return c;
}

static BOOLEAN iso_streq_ci(PCSTR a, PCSTR b) {
    while (*a && *b) {
        if (iso_upper(*a) != iso_upper(*b)) return FALSE;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0') ? TRUE : FALSE;
}

static BOOLEAN iso_wildcard_match(PCSTR pat, PCSTR name) {
    if (!pat || pat[0] == '\0') return TRUE;
    if (pat[0] == '*' && pat[1] == '\0') return TRUE;
    if (pat[0] == '*' && pat[1] == '.' && pat[2] == '*' && pat[3] == '\0') return TRUE;

    PCSTR p = pat;
    PCSTR s = name;
    PCSTR star_p = NULL;
    PCSTR star_s = NULL;
    while (*s) {
        if (*p == '*') {
            star_p = p++;
            star_s = s;
        } else if (*p == '?' || iso_upper(*p) == iso_upper(*s)) {
            p++; s++;
        } else if (star_p) {
            p = star_p + 1;
            s = ++star_s;
        } else {
            return FALSE;
        }
    }
    while (*p == '*') p++;
    return (*p == '\0') ? TRUE : FALSE;
}

static void iso_clean_name(const uint8_t *raw, uint8_t raw_len, char *out, SIZE_T cap) {
    SIZE_T n = 0U;
    for (uint8_t i = 0; i < raw_len && n + 1U < cap; ++i) {
        char c = (char)raw[i];
        if (c == ';') break; /* Strip ISO9660 ';1' version suffix */
        out[n++] = c;
    }
    /* Strip trailing dot if no extension (e.g., "README.;1" -> "README") */
    if (n > 0U && out[n - 1U] == '.') n--;
    out[n] = '\0';
}

#ifndef APEX_HOST_BUILD
static NTSTATUS iso_atapi_read_cb(void *ctx, uint32_t lba, void *buf2048) {
    (void)ctx;
    return AtapiReadSector2048(lba, buf2048);
}
#endif

NTSTATUS Iso9660Mount(ISO9660_READ_BLOCK_FN read_fn, void *ctx) {
    if (!read_fn) return STATUS_INVALID_PARAMETER;
    g_IsoVol.Mounted = FALSE;
    g_IsoReadFn = read_fn;
    g_IsoCtx = ctx;

    uint8_t sec[ISO9660_SECTOR_SIZE];
    for (uint32_t lba = 16U; lba < 32U; ++lba) {
        NTSTATUS st = read_fn(ctx, lba, sec);
        if (!NT_SUCCESS(st)) return st;

        if (sec[1] != 'C' || sec[2] != 'D' || sec[3] != '0' || sec[4] != '0' || sec[5] != '1') {
            return STATUS_UNRECOGNIZED_VOLUME;
        }
        uint8_t vtype = sec[0];
        if (vtype == 255U) break; /* Volume Descriptor Set Terminator */
        if (vtype == 1U) {
            /* Primary Volume Descriptor */
            g_IsoVol.VolumeBlocks     = iso_le32(&sec[80]);
            g_IsoVol.LogicalBlockSize = iso_le16(&sec[128]);
            if (g_IsoVol.LogicalBlockSize == 0U) g_IsoVol.LogicalBlockSize = ISO9660_SECTOR_SIZE;
            /* Root Directory Record begins at offset 156 */
            g_IsoVol.RootExtentLba    = iso_le32(&sec[156 + 2]);
            g_IsoVol.RootDataLen      = iso_le32(&sec[156 + 10]);

            for (ULONG i = 0; i < 32U; ++i) {
                g_IsoVol.VolumeId[i] = (char)sec[40U + i];
            }
            g_IsoVol.VolumeId[32] = '\0';
            int end = 31;
            while (end >= 0 && (g_IsoVol.VolumeId[end] == ' ' || g_IsoVol.VolumeId[end] == '\0')) {
                g_IsoVol.VolumeId[end] = '\0';
                end--;
            }
            g_IsoVol.Mounted = TRUE;
#ifndef APEX_HOST_BUILD
            HalDisplayString("[ISO9660] Mounted D:\\ vol=");
            HalDisplayString(g_IsoVol.VolumeId[0] ? g_IsoVol.VolumeId : "ISO9660");
            HalDisplayString("\n");
#endif
            return STATUS_SUCCESS;
        }
    }
    return STATUS_UNRECOGNIZED_VOLUME;
}

NTSTATUS Iso9660MountAtapi(void) {
#ifdef APEX_HOST_BUILD
    return STATUS_NOT_SUPPORTED;
#else
    if (!AtapiIsPresent()) return STATUS_NO_SUCH_DEVICE;
    return Iso9660Mount(iso_atapi_read_cb, NULL);
#endif
}

void Iso9660Unmount(void) {
    g_IsoVol.Mounted = FALSE;
    g_IsoReadFn = NULL;
    g_IsoCtx = NULL;
}

BOOLEAN Iso9660IsMounted(void) {
    return g_IsoVol.Mounted;
}

const ISO9660_VOLUME_INFO *Iso9660GetVolumeInfo(void) {
    return &g_IsoVol;
}

typedef struct _ISO_NODE {
    uint32_t ExtentLba;
    uint32_t DataLen;
    uint8_t  Flags;
} ISO_NODE;

static NTSTATUS iso_find_in_dir(uint32_t dir_lba, uint32_t dir_len, PCSTR target, ISO_NODE *out) {
    uint8_t sec[ISO9660_SECTOR_SIZE];
    uint32_t remaining = dir_len;
    uint32_t cur_lba = dir_lba;

    while (remaining > 0U) {
        NTSTATUS st = g_IsoReadFn(g_IsoCtx, cur_lba, sec);
        if (!NT_SUCCESS(st)) return st;

        uint32_t limit = (remaining < ISO9660_SECTOR_SIZE) ? remaining : ISO9660_SECTOR_SIZE;
        uint32_t off = 0U;
        while (off < limit) {
            uint8_t rec_len = sec[off];
            if (rec_len == 0U) break; /* Pad to next sector boundary */
            if (off + rec_len > ISO9660_SECTOR_SIZE) break;

            uint8_t id_len = sec[off + 32U];
            const uint8_t *id_ptr = &sec[off + 33U];
            /* Skip '.' (0x00) and '..' (0x01) */
            if (!(id_len == 1U && (id_ptr[0] == 0x00U || id_ptr[0] == 0x01U))) {
                char cname[128];
                iso_clean_name(id_ptr, id_len, cname, sizeof(cname));
                if (iso_streq_ci(cname, target)) {
                    out->ExtentLba = iso_le32(&sec[off + 2U]);
                    out->DataLen   = iso_le32(&sec[off + 10U]);
                    out->Flags     = sec[off + 25U];
                    return STATUS_SUCCESS;
                }
            }
            off += rec_len;
        }
        if (remaining <= ISO9660_SECTOR_SIZE) break;
        remaining -= ISO9660_SECTOR_SIZE;
        cur_lba++;
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static NTSTATUS iso_resolve_path(PCSTR path, ISO_NODE *out) {
    if (!g_IsoVol.Mounted || !g_IsoReadFn) return STATUS_NO_SUCH_DEVICE;
    ISO_NODE cur;
    cur.ExtentLba = g_IsoVol.RootExtentLba;
    cur.DataLen   = g_IsoVol.RootDataLen;
    cur.Flags     = 0x02U; /* Directory */

    if (!path || path[0] == '\0' || (path[0] == '\\' && path[1] == '\0') ||
        (path[0] == '/' && path[1] == '\0')) {
        *out = cur;
        return STATUS_SUCCESS;
    }

    PCSTR p = path;
    while (*p) {
        while (*p == '\\' || *p == '/') p++;
        if (*p == '\0') break;
        if ((cur.Flags & 0x02U) == 0U) return STATUS_OBJECT_PATH_NOT_FOUND;

        char seg[128];
        SIZE_T n = 0U;
        while (*p && *p != '\\' && *p != '/') {
            if (n + 1U < sizeof(seg)) seg[n++] = *p;
            p++;
        }
        seg[n] = '\0';
        if (seg[0] == '.' && seg[1] == '\0') continue;

        ISO_NODE next;
        NTSTATUS st = iso_find_in_dir(cur.ExtentLba, cur.DataLen, seg, &next);
        if (!NT_SUCCESS(st)) return st;
        cur = next;
    }

    *out = cur;
    return STATUS_SUCCESS;
}

NTSTATUS Iso9660GetAttributes(PCSTR path, ULONG *out_attr, ULONG *out_size) {
    ISO_NODE node;
    NTSTATUS st = iso_resolve_path(path, &node);
    if (!NT_SUCCESS(st)) return st;
    if (out_attr) {
        ULONG a = ISO_ATTR_READ_ONLY;
        if (node.Flags & 0x02U) a |= ISO_ATTR_DIRECTORY;
        *out_attr = a;
    }
    if (out_size) *out_size = (ULONG)node.DataLen;
    return STATUS_SUCCESS;
}

NTSTATUS Iso9660EnumDirectory(PCSTR dir_path, PCSTR pattern,
                              FAT32_ENUM_ENTRY *out_entries, ULONG max_entries,
                              ULONG *out_count) {
    if (!out_entries || !out_count) return STATUS_INVALID_PARAMETER;
    *out_count = 0U;

    ISO_NODE dir;
    NTSTATUS st = iso_resolve_path(dir_path, &dir);
    if (!NT_SUCCESS(st)) return st;
    if ((dir.Flags & 0x02U) == 0U) return STATUS_NOT_A_DIRECTORY;

    uint8_t sec[ISO9660_SECTOR_SIZE];
    uint32_t remaining = dir.DataLen;
    uint32_t cur_lba = dir.ExtentLba;
    ULONG count = 0U;

    while (remaining > 0U && count < max_entries) {
        st = g_IsoReadFn(g_IsoCtx, cur_lba, sec);
        if (!NT_SUCCESS(st)) return st;

        uint32_t limit = (remaining < ISO9660_SECTOR_SIZE) ? remaining : ISO9660_SECTOR_SIZE;
        uint32_t off = 0U;
        while (off < limit && count < max_entries) {
            uint8_t rec_len = sec[off];
            if (rec_len == 0U) break;
            if (off + rec_len > ISO9660_SECTOR_SIZE) break;

            uint8_t id_len = sec[off + 32U];
            const uint8_t *id_ptr = &sec[off + 33U];
            if (!(id_len == 1U && (id_ptr[0] == 0x00U || id_ptr[0] == 0x01U))) {
                char cname[128];
                iso_clean_name(id_ptr, id_len, cname, sizeof(cname));
                if (iso_wildcard_match(pattern, cname)) {
                    FAT32_ENUM_ENTRY *e = &out_entries[count++];
                    SIZE_T i = 0U;
                    while (cname[i] && i < 12U) { e->Name[i] = cname[i]; i++; }
                    e->Name[i] = '\0';
                    i = 0U;
                    while (cname[i] && i + 1U < sizeof(e->LongName)) {
                        e->LongName[i] = cname[i];
                        i++;
                    }
                    e->LongName[i] = '\0';
                    e->Attr = ISO_ATTR_READ_ONLY | ((sec[off + 25U] & 0x02U) ? ISO_ATTR_DIRECTORY : 0U);
                    e->Reserved = 0U;
                    e->FileSize = iso_le32(&sec[off + 10U]);
                }
            }
            off += rec_len;
        }
        if (remaining <= ISO9660_SECTOR_SIZE) break;
        remaining -= ISO9660_SECTOR_SIZE;
        cur_lba++;
    }

    *out_count = count;
    return STATUS_SUCCESS;
}

NTSTATUS Iso9660ReadWholeFile(PCSTR path, uint8_t **out_buf, SIZE_T *out_size) {
    if (!out_buf || !out_size) return STATUS_INVALID_PARAMETER;
    *out_buf = NULL;
    *out_size = 0U;

    ISO_NODE node;
    NTSTATUS st = iso_resolve_path(path, &node);
    if (!NT_SUCCESS(st)) return st;
    if (node.Flags & 0x02U) return STATUS_FILE_IS_A_DIRECTORY;
    if (node.DataLen > ISO_MAX_FILE_BYTES) return STATUS_NO_MEMORY;

    SIZE_T alloc_sz = (node.DataLen > 0U) ? (SIZE_T)node.DataLen : 1U;
    uint8_t *buf = (uint8_t *)iso_alloc(alloc_sz);
    if (!buf) return STATUS_NO_MEMORY;

    uint8_t sec[ISO9660_SECTOR_SIZE];
    uint32_t done = 0U;
    uint32_t cur_lba = node.ExtentLba;
    while (done < node.DataLen) {
        st = g_IsoReadFn(g_IsoCtx, cur_lba, sec);
        if (!NT_SUCCESS(st)) {
            iso_free(buf);
            return st;
        }
        uint32_t chunk = node.DataLen - done;
        if (chunk > ISO9660_SECTOR_SIZE) chunk = ISO9660_SECTOR_SIZE;
        for (uint32_t i = 0; i < chunk; ++i) {
            buf[done + i] = sec[i];
        }
        done += chunk;
        cur_lba++;
    }

    *out_buf = buf;
    *out_size = (SIZE_T)node.DataLen;
    return STATUS_SUCCESS;
}
