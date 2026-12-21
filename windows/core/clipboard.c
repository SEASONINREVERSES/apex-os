/* ============================================================================
 * Apex OS Milestone 54 — Kernel-Backed Win32 Clipboard Store
 * Host-testable bounded format store (8 formats x 64 KiB) with automatic
 * CF_TEXT (1) <-> CF_UNICODETEXT (13) conversion.
 * ============================================================================ */

#include "apex_types.h"
#include "apex_clipboard.h"

typedef struct _APEX_CLIP_SLOT {
    BOOLEAN  InUse;
    uint32_t Format;
    uint32_t Length;
    uint8_t  Data[APEX_CLIP_MAX_BYTES];
} APEX_CLIP_SLOT;

static APEX_CLIP_SLOT g_ClipSlots[APEX_CLIP_MAX_FORMATS];
static BOOLEAN        g_ClipOpen      = FALSE;
static uint32_t       g_ClipOwnerPid  = 0U;
static uint64_t       g_ClipOwnerHwnd = 0ULL;

static void clip_zero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0U; i < n; ++i) p[i] = 0U;
}

static void clip_copy(void *dst, const void *src, SIZE_T n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (SIZE_T i = 0U; i < n; ++i) d[i] = s[i];
}

void ClipInit(void) {
    for (uint32_t i = 0U; i < APEX_CLIP_MAX_FORMATS; ++i) {
        g_ClipSlots[i].InUse  = FALSE;
        g_ClipSlots[i].Format = 0U;
        g_ClipSlots[i].Length = 0U;
    }
    g_ClipOpen      = FALSE;
    g_ClipOwnerPid  = 0U;
    g_ClipOwnerHwnd = 0ULL;
}

NTSTATUS ClipOpen(uint64_t owner_hwnd, uint32_t owner_pid) {
    if (g_ClipOpen && g_ClipOwnerPid != owner_pid) {
        return STATUS_ACCESS_DENIED;
    }
    g_ClipOpen      = TRUE;
    g_ClipOwnerPid  = owner_pid;
    g_ClipOwnerHwnd = owner_hwnd;
    return STATUS_SUCCESS;
}

NTSTATUS ClipClose(uint32_t owner_pid) {
    if (!g_ClipOpen) return STATUS_SUCCESS;
    if (g_ClipOwnerPid != owner_pid) return STATUS_ACCESS_DENIED;
    g_ClipOpen      = FALSE;
    g_ClipOwnerPid  = 0U;
    g_ClipOwnerHwnd = 0ULL;
    return STATUS_SUCCESS;
}

NTSTATUS ClipEmpty(uint32_t owner_pid) {
    if (!g_ClipOpen || g_ClipOwnerPid != owner_pid) return STATUS_ACCESS_DENIED;
    for (uint32_t i = 0U; i < APEX_CLIP_MAX_FORMATS; ++i) {
        g_ClipSlots[i].InUse  = FALSE;
        g_ClipSlots[i].Format = 0U;
        g_ClipSlots[i].Length = 0U;
    }
    return STATUS_SUCCESS;
}

static APEX_CLIP_SLOT *clip_find_or_alloc(uint32_t format) {
    APEX_CLIP_SLOT *free_slot = NULL;
    for (uint32_t i = 0U; i < APEX_CLIP_MAX_FORMATS; ++i) {
        if (g_ClipSlots[i].InUse && g_ClipSlots[i].Format == format) {
            return &g_ClipSlots[i];
        }
        if (!g_ClipSlots[i].InUse && !free_slot) {
            free_slot = &g_ClipSlots[i];
        }
    }
    if (free_slot) {
        free_slot->InUse  = TRUE;
        free_slot->Format = format;
        free_slot->Length = 0U;
    }
    return free_slot;
}

static APEX_CLIP_SLOT *clip_find(uint32_t format) {
    for (uint32_t i = 0U; i < APEX_CLIP_MAX_FORMATS; ++i) {
        if (g_ClipSlots[i].InUse && g_ClipSlots[i].Format == format) {
            return &g_ClipSlots[i];
        }
    }
    return NULL;
}

NTSTATUS ClipSetData(uint32_t owner_pid, uint32_t format, const void *data, uint32_t len) {
    if (!g_ClipOpen || g_ClipOwnerPid != owner_pid) return STATUS_ACCESS_DENIED;
    if (format == 0U || (!data && len > 0U) || len > APEX_CLIP_MAX_BYTES) {
        return STATUS_INVALID_PARAMETER;
    }

    APEX_CLIP_SLOT *slot = clip_find_or_alloc(format);
    if (!slot) return STATUS_NO_MEMORY;
    if (len > 0U) clip_copy(slot->Data, data, len);
    slot->Length = len;

    /* Synthesize CF_UNICODETEXT from CF_TEXT */
    if (format == APEX_CF_TEXT && len > 0U) {
        APEX_CLIP_SLOT *uslot = clip_find_or_alloc(APEX_CF_UNICODETEXT);
        if (uslot) {
            const uint8_t *src = (const uint8_t *)data;
            uint32_t max_chars = (APEX_CLIP_MAX_BYTES / 2U) - 1U;
            uint32_t n = 0U;
            while (n < len && n < max_chars && src[n] != 0U) {
                uslot->Data[n * 2U]      = src[n];
                uslot->Data[n * 2U + 1U] = 0U;
                n++;
            }
            uslot->Data[n * 2U]      = 0U;
            uslot->Data[n * 2U + 1U] = 0U;
            uslot->Length = (n + 1U) * 2U;
        }
    } else if (format == APEX_CF_UNICODETEXT && len >= 2U) {
        /* Synthesize CF_TEXT from CF_UNICODETEXT */
        APEX_CLIP_SLOT *aslot = clip_find_or_alloc(APEX_CF_TEXT);
        if (aslot) {
            const uint8_t *src = (const uint8_t *)data;
            uint32_t max_chars = APEX_CLIP_MAX_BYTES - 1U;
            uint32_t pairs = len / 2U;
            uint32_t n = 0U;
            while (n < pairs && n < max_chars) {
                uint16_t ch = (uint16_t)src[n * 2U] | ((uint16_t)src[n * 2U + 1U] << 8);
                if (ch == 0U) break;
                aslot->Data[n] = (ch < 128U) ? (uint8_t)ch : (uint8_t)'?';
                n++;
            }
            aslot->Data[n] = 0U;
            aslot->Length = n + 1U;
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS ClipGetData(uint32_t format, void *out_buf, uint32_t cap, uint32_t *out_len) {
    if (!out_len) return STATUS_INVALID_PARAMETER;
    *out_len = 0U;
    APEX_CLIP_SLOT *slot = clip_find(format);
    if (!slot) return STATUS_OBJECT_NAME_NOT_FOUND;

    *out_len = slot->Length;
    if (!out_buf || cap == 0U) return STATUS_SUCCESS;
    uint32_t to_copy = (slot->Length < cap) ? slot->Length : cap;
    clip_copy(out_buf, slot->Data, to_copy);
    if (to_copy < cap) clip_zero((uint8_t *)out_buf + to_copy, 1U);
    return STATUS_SUCCESS;
}

BOOLEAN ClipIsFormatAvailable(uint32_t format) {
    return clip_find(format) != NULL;
}

uint32_t ClipCountFormats(void) {
    uint32_t cnt = 0U;
    for (uint32_t i = 0U; i < APEX_CLIP_MAX_FORMATS; ++i) {
        if (g_ClipSlots[i].InUse) cnt++;
    }
    return cnt;
}

uint32_t ClipEnumFormats(uint32_t prev_fmt) {
    if (prev_fmt == 0U) {
        for (uint32_t i = 0U; i < APEX_CLIP_MAX_FORMATS; ++i) {
            if (g_ClipSlots[i].InUse) return g_ClipSlots[i].Format;
        }
        return 0U;
    }
    BOOLEAN found_prev = FALSE;
    for (uint32_t i = 0U; i < APEX_CLIP_MAX_FORMATS; ++i) {
        if (!g_ClipSlots[i].InUse) continue;
        if (found_prev) return g_ClipSlots[i].Format;
        if (g_ClipSlots[i].Format == prev_fmt) found_prev = TRUE;
    }
    return 0U;
}
