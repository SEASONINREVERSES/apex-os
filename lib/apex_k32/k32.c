#include "apex_k32.h"

#ifdef APEX_HOST_BUILD
#include <stdio.h>
static void k32_log(const char *s) {
    if (s) fputs(s, stdout);
}
static void k32_log_hex(ULONG v) {
    printf("0x%08X", (unsigned)v);
}
static void k32_log_dec(ULONG v) {
    printf("%u", (unsigned)v);
}
#else
#include "apex_hal.h"
static void k32_log(const char *s) {
    HalDisplayString(s);
}
static void k32_log_hex(ULONG v) {
    HalPrintHex(v);
}
static void k32_log_dec(ULONG v) {
    HalPrintDec(v);
}
#endif

typedef struct _K32_IOCTL_ENTRY {
    BOOLEAN            InUse;
    char               DeviceTag[32];
    ULONG              IoctlCode;
    APEX_IOCTL_STUB_FN Handler;
} K32_IOCTL_ENTRY;

static ULONG           g_LastError = APEX_ERROR_SUCCESS;
static K32_IOCTL_ENTRY g_IoctlStubs[APEX_K32_MAX_IOCTL_STUBS];
static ULONG           g_UnexpectedIoctlCount = 0;

static char ascii_tolower(char c) {
    if (c >= 'A' && c <= 'Z') return (char)(c + ('a' - 'A'));
    return c;
}

static BOOLEAN str_ieq(PCSTR a, PCSTR b) {
    if (!a || !b) return FALSE;
    while (*a && *b) {
        if (ascii_tolower(*a) != ascii_tolower(*b)) return FALSE;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0') ? TRUE : FALSE;
}

static void str_copy_n(char *dst, PCSTR src, SIZE_T max_sz) {
    if (!dst || max_sz == 0) return;
    SIZE_T i = 0;
    if (src) {
        while (src[i] && i + 1 < max_sz) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static ULONG str_len_a(PCSTR s) {
    ULONG n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

void K32Initialize(void) {
    g_LastError = APEX_ERROR_SUCCESS;
    g_UnexpectedIoctlCount = 0;
    for (ULONG i = 0; i < APEX_K32_MAX_IOCTL_STUBS; ++i) {
        g_IoctlStubs[i].InUse     = FALSE;
        g_IoctlStubs[i].IoctlCode = 0;
        g_IoctlStubs[i].Handler   = NULL;
        g_IoctlStubs[i].DeviceTag[0] = '\0';
    }
}

ULONG K32GetLastError(void) {
    return g_LastError;
}

void K32SetLastError(ULONG err_code) {
    g_LastError = err_code;
}

/* =========================================================================
 * UTF-8 / ACP -> UTF-16LE (MultiByteToWideChar)
 * ========================================================================= */
int32_t K32MultiByteToWideChar(ULONG codepage,
                               ULONG flags,
                               PCSTR src,
                               int32_t src_len,
                               uint16_t *dst,
                               int32_t dst_len) {
    if (!src || src_len == 0 || dst_len < 0) {
        K32SetLastError(APEX_ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (dst_len > 0 && !dst) {
        K32SetLastError(APEX_ERROR_INVALID_PARAMETER);
        return 0;
    }

    BOOLEAN include_nul = FALSE;
    ULONG   in_bytes    = 0;
    if (src_len < 0) {
        in_bytes    = str_len_a(src);
        include_nul = TRUE;
    } else {
        in_bytes = (ULONG)src_len;
    }

    ULONG   out_idx   = 0;
    BOOLEAN count_only = (dst_len == 0) ? TRUE : FALSE;
    BOOLEAN strict     = ((flags & APEX_MB_ERR_INVALID_CHARS) != 0U) ? TRUE : FALSE;

    if (codepage == APEX_CP_UTF8) {
        ULONG i = 0;
        while (i < in_bytes) {
            uint8_t  b0 = (uint8_t)src[i];
            uint32_t cp = 0;
            ULONG    seq_len = 0;

            if (b0 < 0x80U) {
                cp = b0;
                seq_len = 1;
            } else if ((b0 & 0xE0U) == 0xC0U) {
                if (i + 1 >= in_bytes) {
                    if (strict) { K32SetLastError(APEX_ERROR_NO_UNICODE_TRANSLATION); return 0; }
                    cp = 0xFFFD; seq_len = 1;
                } else {
                    uint8_t b1 = (uint8_t)src[i + 1];
                    if ((b1 & 0xC0U) != 0x80U) {
                        if (strict) { K32SetLastError(APEX_ERROR_NO_UNICODE_TRANSLATION); return 0; }
                        cp = 0xFFFD; seq_len = 1;
                    } else {
                        cp = ((uint32_t)(b0 & 0x1FU) << 6) | (uint32_t)(b1 & 0x3FU);
                        if (cp < 0x80U) { /* Overlong encoding */
                            if (strict) { K32SetLastError(APEX_ERROR_NO_UNICODE_TRANSLATION); return 0; }
                            cp = 0xFFFD;
                        }
                        seq_len = 2;
                    }
                }
            } else if ((b0 & 0xF0U) == 0xE0U) {
                if (i + 2 >= in_bytes) {
                    if (strict) { K32SetLastError(APEX_ERROR_NO_UNICODE_TRANSLATION); return 0; }
                    cp = 0xFFFD; seq_len = 1;
                } else {
                    uint8_t b1 = (uint8_t)src[i + 1];
                    uint8_t b2 = (uint8_t)src[i + 2];
                    if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U) {
                        if (strict) { K32SetLastError(APEX_ERROR_NO_UNICODE_TRANSLATION); return 0; }
                        cp = 0xFFFD; seq_len = 1;
                    } else {
                        cp = ((uint32_t)(b0 & 0x0FU) << 12) |
                             ((uint32_t)(b1 & 0x3FU) << 6)  |
                             (uint32_t)(b2 & 0x3FU);
                        if (cp < 0x800U || (cp >= 0xD800U && cp <= 0xDFFFU)) {
                            if (strict) { K32SetLastError(APEX_ERROR_NO_UNICODE_TRANSLATION); return 0; }
                            cp = 0xFFFD;
                        }
                        seq_len = 3;
                    }
                }
            } else if ((b0 & 0xF8U) == 0xF0U) {
                if (i + 3 >= in_bytes) {
                    if (strict) { K32SetLastError(APEX_ERROR_NO_UNICODE_TRANSLATION); return 0; }
                    cp = 0xFFFD; seq_len = 1;
                } else {
                    uint8_t b1 = (uint8_t)src[i + 1];
                    uint8_t b2 = (uint8_t)src[i + 2];
                    uint8_t b3 = (uint8_t)src[i + 3];
                    if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U || (b3 & 0xC0U) != 0x80U) {
                        if (strict) { K32SetLastError(APEX_ERROR_NO_UNICODE_TRANSLATION); return 0; }
                        cp = 0xFFFD; seq_len = 1;
                    } else {
                        cp = ((uint32_t)(b0 & 0x07U) << 18) |
                             ((uint32_t)(b1 & 0x3FU) << 12) |
                             ((uint32_t)(b2 & 0x3FU) << 6)  |
                             (uint32_t)(b3 & 0x3FU);
                        if (cp < 0x10000U || cp > 0x10FFFFU) {
                            if (strict) { K32SetLastError(APEX_ERROR_NO_UNICODE_TRANSLATION); return 0; }
                            cp = 0xFFFD;
                        }
                        seq_len = 4;
                    }
                }
            } else {
                if (strict) { K32SetLastError(APEX_ERROR_NO_UNICODE_TRANSLATION); return 0; }
                cp = 0xFFFD;
                seq_len = 1;
            }

            if (cp <= 0xFFFFU) {
                if (!count_only) {
                    if (out_idx >= (ULONG)dst_len) {
                        K32SetLastError(APEX_ERROR_INSUFFICIENT_BUFFER);
                        return 0;
                    }
                    dst[out_idx] = (uint16_t)cp;
                }
                out_idx++;
            } else {
                uint32_t adj = cp - 0x10000U;
                uint16_t hi  = (uint16_t)(0xD800U + (adj >> 10));
                uint16_t lo  = (uint16_t)(0xDC00U + (adj & 0x3FFU));
                if (!count_only) {
                    if (out_idx + 1U >= (ULONG)dst_len) {
                        K32SetLastError(APEX_ERROR_INSUFFICIENT_BUFFER);
                        return 0;
                    }
                    dst[out_idx]      = hi;
                    dst[out_idx + 1U] = lo;
                }
                out_idx += 2U;
            }
            i += seq_len;
        }
    } else if (codepage == APEX_CP_ACP || codepage == APEX_CP_OEMCP || codepage == 1252U) {
        for (ULONG i = 0; i < in_bytes; ++i) {
            if (!count_only) {
                if (out_idx >= (ULONG)dst_len) {
                    K32SetLastError(APEX_ERROR_INSUFFICIENT_BUFFER);
                    return 0;
                }
                dst[out_idx] = (uint16_t)(uint8_t)src[i];
            }
            out_idx++;
        }
    } else {
        K32SetLastError(APEX_ERROR_INVALID_PARAMETER);
        return 0;
    }

    if (include_nul) {
        if (!count_only) {
            if (out_idx >= (ULONG)dst_len) {
                K32SetLastError(APEX_ERROR_INSUFFICIENT_BUFFER);
                return 0;
            }
            dst[out_idx] = 0;
        }
        out_idx++;
    }

    K32SetLastError(APEX_ERROR_SUCCESS);
    return (int32_t)out_idx;
}

/* =========================================================================
 * UTF-16LE -> UTF-8 / ACP (WideCharToMultiByte)
 * ========================================================================= */
int32_t K32WideCharToMultiByte(ULONG codepage,
                               ULONG flags,
                               const uint16_t *src,
                               int32_t src_len,
                               char *dst,
                               int32_t dst_len,
                               PCSTR default_char,
                               BOOLEAN *used_default_char) {
    if (!src || src_len == 0 || dst_len < 0) {
        K32SetLastError(APEX_ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (dst_len > 0 && !dst) {
        K32SetLastError(APEX_ERROR_INVALID_PARAMETER);
        return 0;
    }
    /* Per Win32 spec, default_char/used_default_char must be NULL for CP_UTF8 */
    if (codepage == APEX_CP_UTF8 && (default_char != NULL || used_default_char != NULL)) {
        K32SetLastError(APEX_ERROR_INVALID_PARAMETER);
        return 0;
    }

    if (used_default_char) *used_default_char = FALSE;

    BOOLEAN include_nul = FALSE;
    ULONG   in_units    = 0;
    if (src_len < 0) {
        in_units    = K32lstrlenW(src);
        include_nul = TRUE;
    } else {
        in_units = (ULONG)src_len;
    }

    ULONG   out_idx    = 0;
    BOOLEAN count_only = (dst_len == 0) ? TRUE : FALSE;
    BOOLEAN strict     = ((flags & APEX_WC_ERR_INVALID_CHARS) != 0U) ? TRUE : FALSE;
    char    def_ch     = (default_char && default_char[0]) ? default_char[0] : '?';

    if (codepage == APEX_CP_UTF8) {
        ULONG i = 0;
        while (i < in_units) {
            uint32_t cp = src[i];
            if (cp >= 0xD800U && cp <= 0xDBFFU) {
                if (i + 1 < in_units && src[i + 1] >= 0xDC00U && src[i + 1] <= 0xDFFFU) {
                    cp = 0x10000U + (((cp - 0xD800U) << 10) | (uint32_t)(src[i + 1] - 0xDC00U));
                    i += 2;
                } else {
                    if (strict) { K32SetLastError(APEX_ERROR_NO_UNICODE_TRANSLATION); return 0; }
                    cp = 0xFFFD;
                    i++;
                }
            } else if (cp >= 0xDC00U && cp <= 0xDFFFU) {
                if (strict) { K32SetLastError(APEX_ERROR_NO_UNICODE_TRANSLATION); return 0; }
                cp = 0xFFFD;
                i++;
            } else {
                i++;
            }

            uint8_t tmp[4];
            ULONG   n = 0;
            if (cp < 0x80U) {
                tmp[0] = (uint8_t)cp;
                n = 1;
            } else if (cp < 0x800U) {
                tmp[0] = (uint8_t)(0xC0U | (cp >> 6));
                tmp[1] = (uint8_t)(0x80U | (cp & 0x3FU));
                n = 2;
            } else if (cp < 0x10000U) {
                tmp[0] = (uint8_t)(0xE0U | (cp >> 12));
                tmp[1] = (uint8_t)(0x80U | ((cp >> 6) & 0x3FU));
                tmp[2] = (uint8_t)(0x80U | (cp & 0x3FU));
                n = 3;
            } else {
                tmp[0] = (uint8_t)(0xF0U | (cp >> 18));
                tmp[1] = (uint8_t)(0x80U | ((cp >> 12) & 0x3FU));
                tmp[2] = (uint8_t)(0x80U | ((cp >> 6) & 0x3FU));
                tmp[3] = (uint8_t)(0x80U | (cp & 0x3FU));
                n = 4;
            }

            if (!count_only) {
                if (out_idx + n > (ULONG)dst_len) {
                    K32SetLastError(APEX_ERROR_INSUFFICIENT_BUFFER);
                    return 0;
                }
                for (ULONG k = 0; k < n; ++k) dst[out_idx + k] = (char)tmp[k];
            }
            out_idx += n;
        }
    } else if (codepage == APEX_CP_ACP || codepage == APEX_CP_OEMCP || codepage == 1252U) {
        for (ULONG i = 0; i < in_units; ++i) {
            uint16_t wc = src[i];
            char     ch;
            if (wc <= 0x00FFU) {
                ch = (char)(uint8_t)wc;
            } else {
                ch = def_ch;
                if (used_default_char) *used_default_char = TRUE;
            }
            if (!count_only) {
                if (out_idx >= (ULONG)dst_len) {
                    K32SetLastError(APEX_ERROR_INSUFFICIENT_BUFFER);
                    return 0;
                }
                dst[out_idx] = ch;
            }
            out_idx++;
        }
    } else {
        K32SetLastError(APEX_ERROR_INVALID_PARAMETER);
        return 0;
    }

    if (include_nul) {
        if (!count_only) {
            if (out_idx >= (ULONG)dst_len) {
                K32SetLastError(APEX_ERROR_INSUFFICIENT_BUFFER);
                return 0;
            }
            dst[out_idx] = '\0';
        }
        out_idx++;
    }

    K32SetLastError(APEX_ERROR_SUCCESS);
    return (int32_t)out_idx;
}

/* =========================================================================
 * Native UTF-16LE (W-API) String Helpers
 * ========================================================================= */
ULONG K32lstrlenW(const uint16_t *s) {
    ULONG n = 0;
    if (!s) return 0;
    while (s[n] != 0) n++;
    return n;
}

uint16_t *K32lstrcpynW(uint16_t *dst, const uint16_t *src, ULONG max_chars) {
    if (!dst || max_chars == 0) return dst;
    ULONG i = 0;
    if (src) {
        while (src[i] != 0 && i + 1 < max_chars) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = 0;
    return dst;
}

int32_t K32CompareStringOrdinalW(const uint16_t *a, const uint16_t *b, BOOLEAN ignore_case) {
    if (!a || !b) return (a == b) ? 0 : (a ? 1 : -1);
    while (*a && *b) {
        uint16_t ca = *a++;
        uint16_t cb = *b++;
        if (ignore_case) {
            if (ca >= 'A' && ca <= 'Z') ca = (uint16_t)(ca + ('a' - 'A'));
            if (cb >= 'A' && cb <= 'Z') cb = (uint16_t)(cb + ('a' - 'A'));
        }
        if (ca != cb) return (ca < cb) ? -1 : 1;
    }
    if (*a == *b) return 0;
    return (*a < *b) ? -1 : 1;
}

/* =========================================================================
 * Compatibility DeviceIoControl Dispatcher with Noisy Unexpected-IOCTL Alerts
 * ========================================================================= */
NTSTATUS K32RegisterCompatIoctl(PCSTR device_tag,
                                ULONG ioctl_code,
                                APEX_IOCTL_STUB_FN handler) {
    if (!device_tag || !handler) return STATUS_INVALID_PARAMETER;
    for (ULONG i = 0; i < APEX_K32_MAX_IOCTL_STUBS; ++i) {
        if (!g_IoctlStubs[i].InUse) {
            g_IoctlStubs[i].InUse     = TRUE;
            g_IoctlStubs[i].IoctlCode = ioctl_code;
            g_IoctlStubs[i].Handler   = handler;
            str_copy_n(g_IoctlStubs[i].DeviceTag, device_tag, sizeof(g_IoctlStubs[i].DeviceTag));
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NO_MEMORY;
}

BOOLEAN K32DeviceIoControl(PCSTR device_tag,
                           ULONG ioctl_code,
                           const void *in_buf,
                           ULONG in_len,
                           void *out_buf,
                           ULONG out_len,
                           ULONG *bytes_returned) {
    if (bytes_returned) *bytes_returned = 0;
    const char *tag = device_tag ? device_tag : "(unnamed)";

    for (ULONG i = 0; i < APEX_K32_MAX_IOCTL_STUBS; ++i) {
        if (g_IoctlStubs[i].InUse &&
            g_IoctlStubs[i].IoctlCode == ioctl_code &&
            str_ieq(g_IoctlStubs[i].DeviceTag, tag)) {
            BOOLEAN ok = g_IoctlStubs[i].Handler(ioctl_code, in_buf, in_len,
                                                 out_buf, out_len, bytes_returned);
            K32SetLastError(ok ? APEX_ERROR_SUCCESS : APEX_ERROR_INVALID_FUNCTION);
            return ok;
        }
    }

    g_UnexpectedIoctlCount++;
    k32_log("[IOCTL-UNEXPECTED] Device=");
    k32_log(tag);
    k32_log(" Code=");
    k32_log_hex(ioctl_code);
    k32_log(" InLen=");
    k32_log_dec(in_len);
    k32_log(" OutLen=");
    k32_log_dec(out_len);
    k32_log(" (returning FALSE, LastError=ERROR_INVALID_FUNCTION)\n");
    K32SetLastError(APEX_ERROR_INVALID_FUNCTION);
    return FALSE;
}

ULONG K32GetUnexpectedIoctlCount(void) {
    return g_UnexpectedIoctlCount;
}
