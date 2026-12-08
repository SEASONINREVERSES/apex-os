#include "apex_wine_m38.h"

/* ============================================================================
 * Milestone 38 (0.4.9): Original MIT C11 implementation of Win32/Wine
 * shlwapi.dll and version.dll contracts + PE32+ dependency-closure auditor.
 * Zero libc/Linux runtime dependencies; freestanding-safe (<4 KiB stack).
 * ============================================================================ */

static APEX_M38_STATS g_M38Stats;

static char m38_tolower(char c) {
    if (c >= 'A' && c <= 'Z') {
        return (char)(c + ('a' - 'A'));
    }
    return c;
}

static uint32_t m38_strlen(const char *s) {
    uint32_t n = 0U;
    if (!s) return 0U;
    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static int m38_stricmp(const char *a, const char *b) {
    if (!a || !b) return (a == b) ? 0 : -1;
    while (*a && *b) {
        char ca = m38_tolower(*a);
        char cb = m38_tolower(*b);
        if (ca != cb) return (int)(unsigned char)ca - (int)(unsigned char)cb;
        a++;
        b++;
    }
    return (int)(unsigned char)m38_tolower(*a) - (int)(unsigned char)m38_tolower(*b);
}

static BOOLEAN m38_str_contains_ci(const char *hay, const char *needle) {
    uint32_t nlen;
    if (!hay || !needle) return FALSE;
    nlen = m38_strlen(needle);
    if (nlen == 0U) return TRUE;
    for (uint32_t i = 0U; hay[i] != '\0'; ++i) {
        uint32_t j = 0U;
        while (j < nlen && hay[i + j] != '\0' &&
               m38_tolower(hay[i + j]) == m38_tolower(needle[j])) {
            j++;
        }
        if (j == nlen) return TRUE;
    }
    return FALSE;
}

static void m38_copy_str(char *dst, uint32_t cap, const char *src) {
    uint32_t i = 0U;
    if (!dst || cap == 0U) return;
    if (src) {
        while (src[i] != '\0' && i + 1U < cap) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static void m38_memcpy(void *dst, const void *src, uint32_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint32_t i = 0U; i < n; ++i) {
        d[i] = s[i];
    }
}

static void m38_memset(void *dst, uint8_t v, uint32_t n) {
    uint8_t *d = (uint8_t *)dst;
    for (uint32_t i = 0U; i < n; ++i) {
        d[i] = v;
    }
}

static uint16_t m38_rd16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t m38_rd32(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void m38_wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static uint32_t m38_align4(uint32_t off) {
    return (off + 3U) & ~3U;
}

void ApexM38ResetStats(void) {
    m38_memset(&g_M38Stats, 0, (uint32_t)sizeof(g_M38Stats));
}

void ApexM38GetStats(APEX_M38_STATS *out_stats) {
    if (!out_stats) return;
    *out_stats = g_M38Stats;
}

/* ============================================================================
 * DLL #1: shlwapi.dll path and string contracts
 * ============================================================================ */

const char *ApexShlwapiPathFindFileNameA(const char *path) {
    const char *last_sep = NULL;
    const char *p;
    g_M38Stats.ShlwapiCalls++;
    if (!path) return NULL;
    p = path;
    while (*p != '\0') {
        if ((*p == '\\' || *p == '/') && p[1] != '\0') {
            last_sep = p;
        }
        p++;
    }
    if (last_sep) {
        return last_sep + 1;
    }
    return path;
}

const char *ApexShlwapiPathFindExtensionA(const char *path) {
    const char *dot = NULL;
    const char *p;
    g_M38Stats.ShlwapiCalls++;
    if (!path) return NULL;
    p = path;
    while (*p != '\0') {
        if (*p == '.') {
            dot = p;
        } else if (*p == '\\' || *p == '/' || *p == ' ') {
            dot = NULL;
        }
        p++;
    }
    return dot ? dot : p;
}

BOOLEAN ApexShlwapiPathRemoveFileSpecA(char *path) {
    char *last_sep = NULL;
    char *p;
    g_M38Stats.ShlwapiCalls++;
    if (!path || path[0] == '\0') return FALSE;
    p = path;
    while (*p != '\0') {
        if (*p == '\\' || *p == '/') {
            last_sep = p;
        }
        p++;
    }
    if (!last_sep) {
        path[0] = '\0';
        return TRUE;
    }
    /* Preserve root slash in "C:\" or "\" */
    if (last_sep == path) {
        if (last_sep[1] == '\0') return FALSE;
        last_sep[1] = '\0';
        return TRUE;
    }
    if (last_sep == path + 2 && path[1] == ':') {
        if (last_sep[1] == '\0') return FALSE;
        last_sep[1] = '\0';
        return TRUE;
    }
    *last_sep = '\0';
    return TRUE;
}

BOOLEAN ApexShlwapiPathIsRelativeA(const char *path) {
    g_M38Stats.ShlwapiCalls++;
    if (!path || path[0] == '\0') return TRUE;
    if (path[0] == '\\' || path[0] == '/') return FALSE;
    if (((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) &&
        path[1] == ':' && (path[2] == '\\' || path[2] == '/')) {
        return FALSE;
    }
    return TRUE;
}

BOOLEAN ApexShlwapiPathCanonicalizeA(char *dst, const char *src) {
    const char *segs[64];
    uint32_t seg_lens[64];
    uint32_t seg_count = 0U;
    uint32_t pos = 0U;
    uint32_t out_pos = 0U;
    BOOLEAN has_drive = FALSE;
    BOOLEAN is_abs = FALSE;
    char drive_letter = '\0';

    g_M38Stats.ShlwapiCalls++;
    if (!dst || !src) return FALSE;
    if (src[0] == '\0') {
        dst[0] = '\\';
        dst[1] = '\0';
        return TRUE;
    }

    if (((src[0] >= 'A' && src[0] <= 'Z') || (src[0] >= 'a' && src[0] <= 'z')) &&
        src[1] == ':') {
        has_drive = TRUE;
        drive_letter = src[0];
        pos = 2U;
        if (src[pos] == '\\' || src[pos] == '/') {
            is_abs = TRUE;
            pos++;
        }
    } else if (src[0] == '\\' || src[0] == '/') {
        is_abs = TRUE;
        pos = 1U;
    }

    while (src[pos] != '\0') {
        uint32_t start;
        uint32_t len;
        while (src[pos] == '\\' || src[pos] == '/') {
            pos++;
        }
        if (src[pos] == '\0') break;
        start = pos;
        while (src[pos] != '\0' && src[pos] != '\\' && src[pos] != '/') {
            pos++;
        }
        len = pos - start;
        if (len == 1U && src[start] == '.') {
            continue;
        }
        if (len == 2U && src[start] == '.' && src[start + 1U] == '.') {
            if (seg_count > 0U &&
                !(seg_lens[seg_count - 1U] == 2U &&
                  segs[seg_count - 1U][0] == '.' &&
                  segs[seg_count - 1U][1] == '.')) {
                seg_count--;
            } else if (!is_abs && seg_count < 64U) {
                segs[seg_count] = &src[start];
                seg_lens[seg_count] = 2U;
                seg_count++;
            }
            continue;
        }
        if (seg_count >= 64U) return FALSE;
        segs[seg_count] = &src[start];
        seg_lens[seg_count] = len;
        seg_count++;
    }

    if (has_drive) {
        if (out_pos + 2U >= APEX_M38_MAX_PATH) return FALSE;
        dst[out_pos++] = drive_letter;
        dst[out_pos++] = ':';
    }
    if (is_abs) {
        if (out_pos + 1U >= APEX_M38_MAX_PATH) return FALSE;
        dst[out_pos++] = '\\';
    }
    for (uint32_t i = 0U; i < seg_count; ++i) {
        if (i > 0U) {
            if (out_pos + 1U >= APEX_M38_MAX_PATH) return FALSE;
            dst[out_pos++] = '\\';
        }
        if (out_pos + seg_lens[i] >= APEX_M38_MAX_PATH) return FALSE;
        m38_memcpy(&dst[out_pos], segs[i], seg_lens[i]);
        out_pos += seg_lens[i];
    }
    if (out_pos == 0U) {
        dst[out_pos++] = '.';
    }
    dst[out_pos] = '\0';
    return TRUE;
}

char *ApexShlwapiPathCombineA(char *dst, const char *dir, const char *file) {
    char tmp[APEX_M38_MAX_PATH];
    uint32_t pos = 0U;

    g_M38Stats.ShlwapiCalls++;
    if (!dst) return NULL;
    if (!dir && !file) {
        dst[0] = '\0';
        return NULL;
    }
    if (!file || file[0] == '\0') {
        return ApexShlwapiPathCanonicalizeA(dst, dir) ? dst : NULL;
    }
    if (!dir || dir[0] == '\0' || !ApexShlwapiPathIsRelativeA(file)) {
        return ApexShlwapiPathCanonicalizeA(dst, file) ? dst : NULL;
    }

    uint32_t dlen = m38_strlen(dir);
    uint32_t flen = m38_strlen(file);
    BOOLEAN need_sep = (dlen > 0U && dir[dlen - 1U] != '\\' && dir[dlen - 1U] != '/');
    if (dlen + (need_sep ? 1U : 0U) + flen >= APEX_M38_MAX_PATH) {
        return NULL;
    }
    m38_memcpy(&tmp[pos], dir, dlen);
    pos += dlen;
    if (need_sep) {
        tmp[pos++] = '\\';
    }
    m38_memcpy(&tmp[pos], file, flen);
    pos += flen;
    tmp[pos] = '\0';

    if (!ApexShlwapiPathCanonicalizeA(dst, tmp)) {
        return NULL;
    }
    return dst;
}

static BOOLEAN m38_wild_match(const char *str, const char *pat, uint32_t pat_len) {
    uint32_t si = 0U;
    uint32_t pi = 0U;
    uint32_t star_p = 0xFFFFFFFFU;
    uint32_t star_s = 0U;

    while (str[si] != '\0') {
        if (pi < pat_len && (pat[pi] == '?' || m38_tolower(pat[pi]) == m38_tolower(str[si]))) {
            si++;
            pi++;
        } else if (pi < pat_len && pat[pi] == '*') {
            star_p = pi++;
            star_s = si;
        } else if (star_p != 0xFFFFFFFFU) {
            pi = star_p + 1U;
            si = ++star_s;
        } else {
            return FALSE;
        }
    }
    while (pi < pat_len && pat[pi] == '*') {
        pi++;
    }
    return (pi == pat_len) ? TRUE : FALSE;
}

BOOLEAN ApexShlwapiPathMatchSpecA(const char *file, const char *spec) {
    uint32_t pos = 0U;
    g_M38Stats.ShlwapiCalls++;
    if (!file || !spec) return FALSE;
    while (spec[pos] != '\0') {
        while (spec[pos] == ' ' || spec[pos] == ';') {
            pos++;
        }
        if (spec[pos] == '\0') break;
        uint32_t start = pos;
        while (spec[pos] != '\0' && spec[pos] != ';') {
            pos++;
        }
        uint32_t end = pos;
        while (end > start && spec[end - 1U] == ' ') {
            end--;
        }
        if (end > start && m38_wild_match(file, &spec[start], end - start)) {
            return TRUE;
        }
    }
    return FALSE;
}

const char *ApexShlwapiStrStrIA(const char *haystack, const char *needle) {
    uint32_t nlen;
    g_M38Stats.ShlwapiCalls++;
    if (!haystack || !needle) return NULL;
    nlen = m38_strlen(needle);
    if (nlen == 0U) return haystack;
    for (uint32_t i = 0U; haystack[i] != '\0'; ++i) {
        uint32_t j = 0U;
        while (j < nlen && haystack[i + j] != '\0' &&
               m38_tolower(haystack[i + j]) == m38_tolower(needle[j])) {
            j++;
        }
        if (j == nlen) return &haystack[i];
    }
    return NULL;
}

const char *ApexShlwapiStrChrIA(const char *str, char ch) {
    char target = m38_tolower(ch);
    g_M38Stats.ShlwapiCalls++;
    if (!str) return NULL;
    while (*str != '\0') {
        if (m38_tolower(*str) == target) return str;
        str++;
    }
    return (ch == '\0') ? str : NULL;
}

BOOLEAN ApexShlwapiStrToIntExA(const char *str, uint32_t flags, int32_t *out_val) {
    uint32_t pos = 0U;
    BOOLEAN neg = FALSE;
    uint64_t acc = 0U;
    BOOLEAN any_digit = FALSE;

    g_M38Stats.ShlwapiCalls++;
    if (!str || !out_val) return FALSE;
    while (str[pos] == ' ' || str[pos] == '\t') {
        pos++;
    }
    if ((flags & APEX_STIF_SUPPORT_HEX) &&
        str[pos] == '0' && (str[pos + 1U] == 'x' || str[pos + 1U] == 'X')) {
        pos += 2U;
        while (str[pos] != '\0') {
            uint32_t d;
            char c = str[pos];
            if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
            else if (c >= 'a' && c <= 'f') d = (uint32_t)(10 + (c - 'a'));
            else if (c >= 'A' && c <= 'F') d = (uint32_t)(10 + (c - 'A'));
            else break;
            acc = (acc << 4) | d;
            if (acc > 0xFFFFFFFFULL) return FALSE;
            any_digit = TRUE;
            pos++;
        }
        if (!any_digit) return FALSE;
        *out_val = (int32_t)(uint32_t)acc;
        return TRUE;
    }

    if (str[pos] == '-') {
        neg = TRUE;
        pos++;
    } else if (str[pos] == '+') {
        pos++;
    }
    while (str[pos] >= '0' && str[pos] <= '9') {
        acc = acc * 10ULL + (uint64_t)(str[pos] - '0');
        if (acc > 0x80000000ULL) return FALSE;
        any_digit = TRUE;
        pos++;
    }
    if (!any_digit) return FALSE;
    if (neg) {
        if (acc > 0x80000000ULL) return FALSE;
        *out_val = (acc == 0x80000000ULL) ? (int32_t)0x80000000 : -(int32_t)acc;
    } else {
        if (acc > 0x7FFFFFFFULL) return FALSE;
        *out_val = (int32_t)acc;
    }
    return TRUE;
}

/* ============================================================================
 * DLL #2: version.dll VS_VERSIONINFO binary resource builder & parser
 * ============================================================================ */

static uint32_t m38_append_utf16_ascii(uint8_t *buf, uint32_t cap, uint32_t off, const char *s) {
    uint32_t i = 0U;
    if (!s) s = "";
    while (s[i] != '\0') {
        if (off + 2U > cap) return 0U;
        m38_wr16(&buf[off], (uint16_t)(unsigned char)s[i]);
        off += 2U;
        i++;
    }
    if (off + 2U > cap) return 0U;
    m38_wr16(&buf[off], 0U);
    return off + 2U;
}

static uint32_t m38_append_string_entry(uint8_t *buf, uint32_t cap, uint32_t off,
                                        const char *key, const char *val) {
    uint32_t start = m38_align4(off);
    uint32_t cur = start;
    uint32_t val_wchars = m38_strlen(val) + 1U;
    if (cur + 6U > cap) return 0U;
    m38_memset(&buf[off], 0, start - off);
    m38_wr16(&buf[cur + 2U], (uint16_t)val_wchars);
    m38_wr16(&buf[cur + 4U], 1U); /* wType = 1 (text) */
    cur += 6U;
    cur = m38_append_utf16_ascii(buf, cap, cur, key);
    if (cur == 0U) return 0U;
    {
        uint32_t aligned = m38_align4(cur);
        if (aligned > cap) return 0U;
        m38_memset(&buf[cur], 0, aligned - cur);
        cur = aligned;
    }
    cur = m38_append_utf16_ascii(buf, cap, cur, val);
    if (cur == 0U) return 0U;
    m38_wr16(&buf[start], (uint16_t)(cur - start));
    return cur;
}

static void m38_hex4(char out[5], uint16_t v) {
    static const char hex[] = "0123456789ABCDEF";
    out[0] = hex[(v >> 12) & 0xFU];
    out[1] = hex[(v >> 8) & 0xFU];
    out[2] = hex[(v >> 4) & 0xFU];
    out[3] = hex[v & 0xFU];
    out[4] = '\0';
}

uint32_t ApexVersionBuildResourceBlob(
    uint8_t       *out_buf,
    uint32_t       out_cap,
    uint32_t       file_ver_ms,
    uint32_t       file_ver_ls,
    uint32_t       prod_ver_ms,
    uint32_t       prod_ver_ls,
    uint16_t       lang_id,
    uint16_t       codepage,
    const char    *company_name,
    const char    *file_desc,
    const char    *file_ver_str,
    const char    *product_name
) {
    uint32_t cur = 0U;
    uint32_t sfi_start, st_start, vfi_start, var_start;
    char lang_hex[9];
    APEX_VS_FIXEDFILEINFO ffi;

    if (!out_buf || out_cap < 128U) return 0U;
    m38_memset(out_buf, 0, out_cap);

    /* Root VS_VERSION_INFO node */
    m38_wr16(&out_buf[2], (uint16_t)sizeof(APEX_VS_FIXEDFILEINFO));
    m38_wr16(&out_buf[4], 0U); /* binary */
    cur = m38_append_utf16_ascii(out_buf, out_cap, 6U, "VS_VERSION_INFO");
    if (cur == 0U) return 0U;
    cur = m38_align4(cur);
    if (cur + (uint32_t)sizeof(APEX_VS_FIXEDFILEINFO) > out_cap) return 0U;

    m38_memset(&ffi, 0, (uint32_t)sizeof(ffi));
    ffi.dwSignature        = APEX_VS_FFI_SIGNATURE;
    ffi.dwStrucVersion     = APEX_VS_FFI_STRUCVERSION;
    ffi.dwFileVersionMS    = file_ver_ms;
    ffi.dwFileVersionLS    = file_ver_ls;
    ffi.dwProductVersionMS = prod_ver_ms;
    ffi.dwProductVersionLS = prod_ver_ls;
    ffi.dwFileFlagsMask    = 0x3FU;
    ffi.dwFileFlags        = 0U;
    ffi.dwFileOS           = APEX_VOS_NT_WINDOWS32;
    ffi.dwFileType         = APEX_VFT_DLL;
    m38_memcpy(&out_buf[cur], &ffi, (uint32_t)sizeof(ffi));
    cur += (uint32_t)sizeof(ffi);

    /* StringFileInfo */
    sfi_start = m38_align4(cur);
    cur = sfi_start;
    if (cur + 6U > out_cap) return 0U;
    m38_wr16(&out_buf[cur + 2U], 0U);
    m38_wr16(&out_buf[cur + 4U], 1U);
    cur = m38_append_utf16_ascii(out_buf, out_cap, cur + 6U, "StringFileInfo");
    if (cur == 0U) return 0U;

    /* StringTable (lang+codepage 8 hex chars) */
    m38_hex4(&lang_hex[0], lang_id);
    m38_hex4(&lang_hex[4], codepage);
    lang_hex[8] = '\0';

    st_start = m38_align4(cur);
    cur = st_start;
    if (cur + 6U > out_cap) return 0U;
    m38_wr16(&out_buf[cur + 2U], 0U);
    m38_wr16(&out_buf[cur + 4U], 1U);
    cur = m38_append_utf16_ascii(out_buf, out_cap, cur + 6U, lang_hex);
    if (cur == 0U) return 0U;

    cur = m38_append_string_entry(out_buf, out_cap, cur, "CompanyName", company_name ? company_name : "");
    if (cur == 0U) return 0U;
    cur = m38_append_string_entry(out_buf, out_cap, cur, "FileDescription", file_desc ? file_desc : "");
    if (cur == 0U) return 0U;
    cur = m38_append_string_entry(out_buf, out_cap, cur, "FileVersion", file_ver_str ? file_ver_str : "");
    if (cur == 0U) return 0U;
    cur = m38_append_string_entry(out_buf, out_cap, cur, "ProductName", product_name ? product_name : "");
    if (cur == 0U) return 0U;

    m38_wr16(&out_buf[st_start], (uint16_t)(cur - st_start));
    m38_wr16(&out_buf[sfi_start], (uint16_t)(cur - sfi_start));

    /* VarFileInfo -> Translation */
    vfi_start = m38_align4(cur);
    cur = vfi_start;
    if (cur + 6U > out_cap) return 0U;
    m38_wr16(&out_buf[cur + 2U], 0U);
    m38_wr16(&out_buf[cur + 4U], 1U);
    cur = m38_append_utf16_ascii(out_buf, out_cap, cur + 6U, "VarFileInfo");
    if (cur == 0U) return 0U;

    var_start = m38_align4(cur);
    cur = var_start;
    if (cur + 6U > out_cap) return 0U;
    m38_wr16(&out_buf[cur + 2U], 4U); /* 4 bytes = sizeof(LANGANDCODEPAGE) */
    m38_wr16(&out_buf[cur + 4U], 0U); /* binary */
    cur = m38_append_utf16_ascii(out_buf, out_cap, cur + 6U, "Translation");
    if (cur == 0U) return 0U;
    cur = m38_align4(cur);
    if (cur + 4U > out_cap) return 0U;
    m38_wr16(&out_buf[cur], lang_id);
    m38_wr16(&out_buf[cur + 2U], codepage);
    cur += 4U;

    m38_wr16(&out_buf[var_start], (uint16_t)(cur - var_start));
    m38_wr16(&out_buf[vfi_start], (uint16_t)(cur - vfi_start));
    m38_wr16(&out_buf[0], (uint16_t)cur);
    return cur;
}

static BOOLEAN m38_utf16_eq_ascii_ci(const uint8_t *u16, uint32_t max_bytes,
                                     const char *ascii, uint32_t ascii_len,
                                     uint32_t *out_key_bytes) {
    uint32_t i = 0U;
    while (i * 2U + 2U <= max_bytes) {
        uint16_t wc = m38_rd16(&u16[i * 2U]);
        if (wc == 0U) {
            if (out_key_bytes) *out_key_bytes = (i + 1U) * 2U;
            return (i == ascii_len) ? TRUE : FALSE;
        }
        if (i >= ascii_len || wc > 0x7FU ||
            m38_tolower((char)wc) != m38_tolower(ascii[i])) {
            return FALSE;
        }
        i++;
    }
    return FALSE;
}

typedef struct _M38_VER_NODE {
    uint32_t Start;
    uint32_t Length;
    uint16_t ValueLength;
    uint16_t Type;
    uint32_t ValOffset;
    uint32_t ValBytes;
    uint32_t ChildStart;
} M38_VER_NODE;

static BOOLEAN m38_parse_ver_node(const uint8_t *base, uint32_t total_len,
                                  uint32_t off, uint32_t limit, M38_VER_NODE *out) {
    uint16_t wlen, wval, wtype;
    uint32_t pos;
    if (off + 6U > limit || limit > total_len) return FALSE;
    wlen  = m38_rd16(&base[off]);
    wval  = m38_rd16(&base[off + 2U]);
    wtype = m38_rd16(&base[off + 4U]);
    if (wlen < 6U || off + wlen > limit) return FALSE;

    pos = off + 6U;
    while (pos + 2U <= off + wlen) {
        uint16_t wc = m38_rd16(&base[pos]);
        pos += 2U;
        if (wc == 0U) break;
    }
    if (pos > off + wlen) return FALSE;
    pos = m38_align4(pos);
    if (pos > off + wlen) return FALSE;

    uint32_t val_bytes = (wtype == 1U) ? ((uint32_t)wval * 2U) : (uint32_t)wval;
    if (pos + val_bytes > off + wlen) return FALSE;

    out->Start       = off;
    out->Length      = wlen;
    out->ValueLength = wval;
    out->Type        = wtype;
    out->ValOffset   = pos;
    out->ValBytes    = val_bytes;
    out->ChildStart  = m38_align4(pos + val_bytes);
    return TRUE;
}

uint32_t ApexVersionGetInfoSizeFromBuffer(const uint8_t *blob, uint32_t blob_len, uint32_t *out_handle) {
    M38_VER_NODE root;
    uint32_t key_bytes = 0U;
    g_M38Stats.VersionCalls++;
    if (out_handle) *out_handle = 0U;
    if (!blob || blob_len < 64U) return 0U;
    if (!m38_parse_ver_node(blob, blob_len, 0U, blob_len, &root)) return 0U;
    if (!m38_utf16_eq_ascii_ci(&blob[6], root.Length - 6U, "VS_VERSION_INFO", 15U, &key_bytes)) {
        return 0U;
    }
    if (root.ValBytes < (uint32_t)sizeof(APEX_VS_FIXEDFILEINFO)) return 0U;
    if (m38_rd32(&blob[root.ValOffset]) != APEX_VS_FFI_SIGNATURE) return 0U;
    return root.Length;
}

BOOLEAN ApexVersionGetInfoFromBuffer(const uint8_t *blob, uint32_t blob_len, uint32_t dst_len, void *dst) {
    uint32_t sz;
    g_M38Stats.VersionCalls++;
    if (!blob || !dst) return FALSE;
    sz = ApexVersionGetInfoSizeFromBuffer(blob, blob_len, NULL);
    if (sz == 0U || dst_len < sz) return FALSE;
    m38_memcpy(dst, blob, sz);
    return TRUE;
}

BOOLEAN ApexVersionQueryValueA(const void *block, uint32_t block_len, const char *sub_block,
                               const void **out_buf, uint32_t *out_len) {
    const uint8_t *base = (const uint8_t *)block;
    M38_VER_NODE cur;
    uint32_t pos = 0U;

    g_M38Stats.VersionCalls++;
    if (!base || block_len < 64U || !sub_block || !out_buf || !out_len) return FALSE;
    if (ApexVersionGetInfoSizeFromBuffer(base, block_len, NULL) == 0U) return FALSE;
    if (!m38_parse_ver_node(base, block_len, 0U, block_len, &cur)) return FALSE;

    if (sub_block[0] == '\\' && sub_block[1] == '\0') {
        *out_buf = &base[cur.ValOffset];
        *out_len = cur.ValueLength;
        return TRUE;
    }
    if (sub_block[0] == '\\') pos = 1U;

    while (sub_block[pos] != '\0') {
        uint32_t seg_start = pos;
        uint32_t seg_len;
        BOOLEAN found = FALSE;
        uint32_t child_off = cur.ChildStart;
        uint32_t parent_end = cur.Start + cur.Length;

        while (sub_block[pos] != '\0' && sub_block[pos] != '\\') {
            pos++;
        }
        seg_len = pos - seg_start;
        if (sub_block[pos] == '\\') pos++;
        if (seg_len == 0U) return FALSE;

        while (child_off + 6U <= parent_end) {
            M38_VER_NODE child;
            uint32_t kb = 0U;
            if (!m38_parse_ver_node(base, block_len, child_off, parent_end, &child)) {
                return FALSE;
            }
            if (m38_utf16_eq_ascii_ci(&base[child.Start + 6U], child.Length - 6U,
                                      &sub_block[seg_start], seg_len, &kb)) {
                cur = child;
                found = TRUE;
                break;
            }
            child_off = m38_align4(child.Start + child.Length);
        }
        if (!found) return FALSE;
    }

    *out_buf = &base[cur.ValOffset];
    *out_len = cur.ValueLength;
    return TRUE;
}

BOOLEAN ApexVersionQueryStringA(const void *block, uint32_t block_len, const char *sub_block,
                                char *out_ascii, uint32_t out_cap) {
    const void *val_ptr = NULL;
    uint32_t val_wchars = 0U;
    const uint8_t *u16;
    uint32_t i = 0U;

    if (!out_ascii || out_cap == 0U) return FALSE;
    if (!ApexVersionQueryValueA(block, block_len, sub_block, &val_ptr, &val_wchars)) {
        return FALSE;
    }
    u16 = (const uint8_t *)val_ptr;
    while (i < val_wchars && i + 1U < out_cap) {
        uint16_t wc = m38_rd16(&u16[i * 2U]);
        if (wc == 0U) break;
        out_ascii[i] = (wc <= 0x7FU) ? (char)wc : '?';
        i++;
    }
    out_ascii[i] = '\0';
    return TRUE;
}

uint32_t ApexVersionVerLanguageNameA(uint32_t lang_id, char *out_buf, uint32_t buf_cch) {
    const char *name = "Language Neutral";
    uint32_t len;
    g_M38Stats.VersionCalls++;
    if (!out_buf || buf_cch == 0U) return 0U;
    switch (lang_id & 0xFFFFU) {
        case 0x0409U: name = "English (United States)"; break;
        case 0x0809U: name = "English (United Kingdom)"; break;
        case 0x0407U: name = "German (Germany)"; break;
        case 0x040CU: name = "French (France)"; break;
        case 0x0411U: name = "Japanese (Japan)"; break;
        case 0x0C0AU: name = "Spanish (Spain)"; break;
        default:      name = "Language Neutral"; break;
    }
    m38_copy_str(out_buf, buf_cch, name);
    len = m38_strlen(out_buf);
    return len;
}

/* ============================================================================
 * Dependency Closure, Native Core Protection & PE32+ Image Verification
 * ============================================================================ */

BOOLEAN ApexWineIsForbiddenLinuxDep(const char *dll_name) {
    static const char *const kForbidden[] = {
        "libc.so", "libm.so", "libpthread", "libdl.so", "ld-linux",
        "libwine", "wineserver", "ntdll.so", "win32u.so", "libstdc++"
    };
    if (!dll_name || dll_name[0] == '\0') return FALSE;
    for (uint32_t i = 0U; i < (uint32_t)(sizeof(kForbidden) / sizeof(kForbidden[0])); ++i) {
        if (m38_str_contains_ci(dll_name, kForbidden[i])) {
            return TRUE;
        }
    }
    return FALSE;
}

BOOLEAN ApexWineIsNativeCoreDll(const char *dll_name) {
    static const char *const kCore[] = {
        "ntdll.dll", "kernelbase.dll", "kernel32.dll",
        "user32.dll", "gdi32.dll", "advapi32.dll"
    };
    if (!dll_name) return FALSE;
    for (uint32_t i = 0U; i < (uint32_t)(sizeof(kCore) / sizeof(kCore[0])); ++i) {
        if (m38_stricmp(dll_name, kCore[i]) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

BOOLEAN ApexWineAuditDependencies(const APEX_WINE_DLL_DESCRIPTOR *desc,
                                  char *err_buf, uint32_t err_cap) {
    if (err_buf && err_cap > 0U) err_buf[0] = '\0';
    if (!desc || !desc->Name || desc->Name[0] == '\0') {
        m38_copy_str(err_buf, err_cap, "missing DLL descriptor");
        return FALSE;
    }
    if (desc->OverridesNativeCore || ApexWineIsNativeCoreDll(desc->Name)) {
        m38_copy_str(err_buf, err_cap, "Wine layer must not override ApexNativeCore DLL");
        return FALSE;
    }
    if (desc->ImportCount > APEX_WINE_MAX_IMPORTS) {
        m38_copy_str(err_buf, err_cap, "import count exceeds bound");
        return FALSE;
    }
    for (uint32_t i = 0U; i < desc->ImportCount; ++i) {
        const char *imp = desc->Imports[i];
        if (!imp || imp[0] == '\0') {
            m38_copy_str(err_buf, err_cap, "empty import entry");
            return FALSE;
        }
        if (ApexWineIsForbiddenLinuxDep(imp)) {
            m38_copy_str(err_buf, err_cap, "forbidden Linux/Wine Unix runtime dependency");
            return FALSE;
        }
        if (!ApexWineIsNativeCoreDll(imp) &&
            m38_stricmp(imp, "msvcrt.dll") != 0 &&
            m38_stricmp(imp, "shlwapi.dll") != 0 &&
            m38_stricmp(imp, "version.dll") != 0) {
            m38_copy_str(err_buf, err_cap, "unqualified external DLL dependency");
            return FALSE;
        }
    }
    if (desc->Status == APEX_WINE_STATUS_RUNTIME_QUALIFIED && desc->ExportCount == 0U) {
        m38_copy_str(err_buf, err_cap, "runtime-qualified DLL must export >=1 symbol");
        return FALSE;
    }
    return TRUE;
}

static uint32_t m38_rva_to_off(const uint8_t *pe, uint32_t pe_len,
                               uint32_t sec_table_off, uint16_t num_secs, uint32_t rva) {
    for (uint16_t i = 0U; i < num_secs; ++i) {
        uint32_t so = sec_table_off + (uint32_t)i * 40U;
        if (so + 40U > pe_len) return 0xFFFFFFFFU;
        uint32_t vsize = m38_rd32(&pe[so + 8U]);
        uint32_t vaddr = m38_rd32(&pe[so + 12U]);
        uint32_t rsize = m38_rd32(&pe[so + 16U]);
        uint32_t rptr  = m38_rd32(&pe[so + 20U]);
        uint32_t span  = (vsize > rsize) ? vsize : rsize;
        if (rva >= vaddr && rva < vaddr + span) {
            uint32_t delta = rva - vaddr;
            if (delta < rsize && rptr + delta < pe_len) {
                return rptr + delta;
            }
        }
    }
    return (rva < pe_len) ? rva : 0xFFFFFFFFU;
}

BOOLEAN ApexWineVerifyPeImage(const uint8_t *pe_img, uint32_t pe_len,
                              const char *const *expected_exports, uint32_t expected_count,
                              APEX_M38_PE_AUDIT *out_audit) {
    APEX_M38_PE_AUDIT res;
    uint32_t pe_off, opt_off, sec_off;
    uint16_t machine, num_secs, opt_size, magic;
    uint32_t num_rvas, exp_rva, imp_rva;

    g_M38Stats.PeAudits++;
    m38_memset(&res, 0, (uint32_t)sizeof(res));
    if (out_audit) *out_audit = res;
    if (!pe_img || pe_len < 0x100U) return FALSE;
    if (pe_img[0] != 'M' || pe_img[1] != 'Z') return FALSE;

    pe_off = m38_rd32(&pe_img[0x3C]);
    if (pe_off + 24U > pe_len) return FALSE;
    if (pe_img[pe_off] != 'P' || pe_img[pe_off + 1U] != 'E' ||
        pe_img[pe_off + 2U] != 0 || pe_img[pe_off + 3U] != 0) {
        return FALSE;
    }
    machine  = m38_rd16(&pe_img[pe_off + 4U]);
    num_secs = m38_rd16(&pe_img[pe_off + 6U]);
    opt_size = m38_rd16(&pe_img[pe_off + 20U]);
    if (machine != 0x8664U || opt_size < 112U) return FALSE;

    opt_off = pe_off + 24U;
    if (opt_off + opt_size > pe_len) return FALSE;
    magic = m38_rd16(&pe_img[opt_off]);
    if (magic != 0x020BU) return FALSE; /* PE32+ */
    res.ValidPe32Plus = TRUE;

    sec_off  = opt_off + opt_size;
    num_rvas = m38_rd32(&pe_img[opt_off + 108U]);
    exp_rva  = (num_rvas >= 1U && opt_size >= 120U) ? m38_rd32(&pe_img[opt_off + 112U]) : 0U;
    imp_rva  = (num_rvas >= 2U && opt_size >= 128U) ? m38_rd32(&pe_img[opt_off + 120U]) : 0U;

    if (exp_rva != 0U) {
        uint32_t eo = m38_rva_to_off(pe_img, pe_len, sec_off, num_secs, exp_rva);
        if (eo != 0xFFFFFFFFU && eo + 40U <= pe_len) {
            uint32_t num_names = m38_rd32(&pe_img[eo + 24U]);
            uint32_t names_rva = m38_rd32(&pe_img[eo + 32U]);
            uint32_t names_off = m38_rva_to_off(pe_img, pe_len, sec_off, num_secs, names_rva);
            res.ExportCount = num_names;
            if (names_off != 0xFFFFFFFFU && expected_exports && expected_count > 0U) {
                for (uint32_t e = 0U; e < expected_count; ++e) {
                    BOOLEAN matched = FALSE;
                    for (uint32_t i = 0U; i < num_names && names_off + i * 4U + 4U <= pe_len; ++i) {
                        uint32_t nrva = m38_rd32(&pe_img[names_off + i * 4U]);
                        uint32_t noff = m38_rva_to_off(pe_img, pe_len, sec_off, num_secs, nrva);
                        if (noff != 0xFFFFFFFFU &&
                            m38_stricmp((const char *)&pe_img[noff], expected_exports[e]) == 0) {
                            matched = TRUE;
                            break;
                        }
                    }
                    if (matched) res.MatchedExports++;
                }
            }
        }
    }

    if (imp_rva != 0U) {
        uint32_t io = m38_rva_to_off(pe_img, pe_len, sec_off, num_secs, imp_rva);
        while (io != 0xFFFFFFFFU && io + 20U <= pe_len) {
            uint32_t name_rva = m38_rd32(&pe_img[io + 12U]);
            uint32_t ilt_rva  = m38_rd32(&pe_img[io]);
            uint32_t iat_rva  = m38_rd32(&pe_img[io + 16U]);
            if (name_rva == 0U && ilt_rva == 0U && iat_rva == 0U) break;
            if (name_rva != 0U) {
                uint32_t noff = m38_rva_to_off(pe_img, pe_len, sec_off, num_secs, name_rva);
                if (noff != 0xFFFFFFFFU) {
                    res.ImportDllCount++;
                    if (ApexWineIsForbiddenLinuxDep((const char *)&pe_img[noff])) {
                        res.HasForbiddenLinuxImport = TRUE;
                    }
                }
            }
            io += 20U;
        }
    }

    if (out_audit) *out_audit = res;
    if (!res.ValidPe32Plus || res.HasForbiddenLinuxImport) return FALSE;
    if (expected_count > 0U && res.MatchedExports != expected_count) return FALSE;
    return TRUE;
}
