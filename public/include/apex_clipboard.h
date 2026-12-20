/* ============================================================================
 * Apex OS Milestone 54 — Kernel-Backed Win32 Clipboard
 * Supports CF_TEXT (1), CF_UNICODETEXT (13), and custom registered formats
 * with automatic CF_TEXT <-> CF_UNICODETEXT synthesis.
 * ============================================================================ */
#ifndef APEX_CLIPBOARD_H
#define APEX_CLIPBOARD_H

#include "apex_types.h"

#define APEX_CF_TEXT            1U
#define APEX_CF_UNICODETEXT     13U
#define APEX_CLIP_MAX_FORMATS   8U
#define APEX_CLIP_MAX_BYTES     65536U

void     ClipInit(void);
NTSTATUS ClipOpen(uint64_t owner_hwnd, uint32_t owner_pid);
NTSTATUS ClipClose(uint32_t owner_pid);
NTSTATUS ClipEmpty(uint32_t owner_pid);
NTSTATUS ClipSetData(uint32_t owner_pid, uint32_t format, const void *data, uint32_t len);
NTSTATUS ClipGetData(uint32_t format, void *out_buf, uint32_t cap, uint32_t *out_len);
BOOLEAN  ClipIsFormatAvailable(uint32_t format);
uint32_t ClipCountFormats(void);
uint32_t ClipEnumFormats(uint32_t prev_fmt);

#endif /* APEX_CLIPBOARD_H */
