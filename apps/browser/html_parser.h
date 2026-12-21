/* ============================================================================
 * Apex OS Milestone 57 — Header-Only CRT-Free URL, HTTP/1.1 & HTML/DOM Parser
 * Shared by APEXWEB.EXE (Ring 3) and host_m57_test (host unit tests).
 * ============================================================================ */
#ifndef APEX_HTML_PARSER_H
#define APEX_HTML_PARSER_H

#include <stdint.h>
#include <stddef.h>

#define APEX_WEB_MAX_LINKS      16U
#define APEX_WEB_MAX_HREF       128U
#define APEX_WEB_MAX_TITLE      128U
#define APEX_WEB_MAX_TEXT       512U

typedef struct _APEX_PARSED_URL {
    char     Scheme[16];
    char     Host[128];
    uint16_t Port;
    char     Path[256];
} APEX_PARSED_URL;

typedef struct _APEX_HTTP_RESPONSE {
    int32_t     StatusCode;
    const char *Body;
    size_t      BodyLen;
} APEX_HTTP_RESPONSE;

typedef struct _APEX_HTML_DOC {
    char     Title[APEX_WEB_MAX_TITLE];
    char     Text[APEX_WEB_MAX_TEXT];
    char     Links[APEX_WEB_MAX_LINKS][APEX_WEB_MAX_HREF];
    uint32_t LinkCount;
} APEX_HTML_DOC;

static inline char apex_tolower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static inline int apex_strncasecmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0U; i < n; ++i) {
        char ca = apex_tolower(a[i]);
        char cb = apex_tolower(b[i]);
        if (ca != cb) return (int)(unsigned char)ca - (int)(unsigned char)cb;
        if (ca == '\0') return 0;
    }
    return 0;
}

static inline int apex_url_parse(const char *url, APEX_PARSED_URL *out) {
    if (!url || !out) return 0;
    for (size_t i = 0U; i < sizeof(*out); ++i) ((uint8_t *)out)[i] = 0U;

    const char *p = url;
    if (apex_strncasecmp(p, "http://", 7U) == 0) {
        out->Scheme[0]='h'; out->Scheme[1]='t'; out->Scheme[2]='t'; out->Scheme[3]='p'; out->Scheme[4]='\0';
        out->Port = 80U;
        p += 7U;
    } else if (apex_strncasecmp(p, "https://", 8U) == 0) {
        out->Scheme[0]='h'; out->Scheme[1]='t'; out->Scheme[2]='t'; out->Scheme[3]='p'; out->Scheme[4]='s'; out->Scheme[5]='\0';
        out->Port = 443U;
        p += 8U;
    } else {
        return 0;
    }

    size_t hi = 0U;
    while (*p && *p != ':' && *p != '/' && hi + 1U < sizeof(out->Host)) {
        out->Host[hi++] = *p++;
    }
    out->Host[hi] = '\0';
    if (hi == 0U) return 0;

    if (*p == ':') {
        p++;
        uint32_t port = 0U;
        if (*p < '0' || *p > '9') return 0;
        while (*p >= '0' && *p <= '9') {
            port = port * 10U + (uint32_t)(*p - '0');
            if (port > 65535U) return 0;
            p++;
        }
        out->Port = (uint16_t)port;
    }

    if (*p == '/') {
        size_t pi = 0U;
        while (*p && pi + 1U < sizeof(out->Path)) {
            out->Path[pi++] = *p++;
        }
        out->Path[pi] = '\0';
    } else {
        out->Path[0] = '/';
        out->Path[1] = '\0';
    }
    return 1;
}

static inline int apex_http_parse_response(const char *raw, size_t len, APEX_HTTP_RESPONSE *out) {
    if (!raw || len < 12U || !out) return 0;
    out->StatusCode = 0;
    out->Body = (const char *)0;
    out->BodyLen = 0U;

    if (apex_strncasecmp(raw, "HTTP/", 5U) != 0) return 0;
    size_t i = 5U;
    while (i < len && raw[i] != ' ' && raw[i] != '\r' && raw[i] != '\n') i++;
    if (i >= len || raw[i] != ' ') return 0;
    while (i < len && raw[i] == ' ') i++;

    int32_t code = 0;
    int digits = 0;
    while (i < len && raw[i] >= '0' && raw[i] <= '9' && digits < 3) {
        code = code * 10 + (int32_t)(raw[i] - '0');
        i++;
        digits++;
    }
    if (digits != 3) return 0;
    out->StatusCode = code;

    /* Locate header/body separator (\r\n\r\n or \n\n) */
    for (size_t j = i; j + 3U < len; ++j) {
        if (raw[j] == '\r' && raw[j + 1U] == '\n' && raw[j + 2U] == '\r' && raw[j + 3U] == '\n') {
            out->Body = raw + j + 4U;
            out->BodyLen = len - (j + 4U);
            return 1;
        }
    }
    for (size_t j = i; j + 1U < len; ++j) {
        if (raw[j] == '\n' && raw[j + 1U] == '\n') {
            out->Body = raw + j + 2U;
            out->BodyLen = len - (j + 2U);
            return 1;
        }
    }
    return 0;
}

static inline void apex_html_parse(const char *html, size_t len, APEX_HTML_DOC *doc) {
    if (!doc) return;
    for (size_t i = 0U; i < sizeof(*doc); ++i) ((uint8_t *)doc)[i] = 0U;
    if (!html || len == 0U) return;

    int in_title = 0;
    size_t ti = 0U, tx = 0U;
    size_t i = 0U;

    while (i < len) {
        if (html[i] == '<') {
            size_t tag_start = i + 1U;
            size_t tag_end = tag_start;
            while (tag_end < len && html[tag_end] != '>') tag_end++;
            if (tag_end >= len) break;

            size_t tlen = tag_end - tag_start;
            const char *t = html + tag_start;

            if (tlen >= 5U && apex_strncasecmp(t, "title", 5U) == 0 && (tlen == 5U || t[5] == ' ')) {
                in_title = 1;
            } else if (tlen >= 6U && apex_strncasecmp(t, "/title", 6U) == 0) {
                in_title = 0;
            } else if (tlen >= 2U && apex_tolower(t[0]) == 'a' && (t[1] == ' ' || t[1] == '\t')) {
                /* Extract href="..." or href='...' */
                for (size_t k = 2U; k + 5U < tlen; ++k) {
                    if (apex_strncasecmp(t + k, "href=", 5U) == 0) {
                        size_t v = k + 5U;
                        char q = 0;
                        if (v < tlen && (t[v] == '"' || t[v] == '\'')) {
                            q = t[v++];
                        }
                        if (doc->LinkCount < APEX_WEB_MAX_LINKS) {
                            size_t hi = 0U;
                            while (v < tlen && hi + 1U < APEX_WEB_MAX_HREF) {
                                if (q ? (t[v] == q) : (t[v] == ' ' || t[v] == '\t')) break;
                                doc->Links[doc->LinkCount][hi++] = t[v++];
                            }
                            doc->Links[doc->LinkCount][hi] = '\0';
                            if (hi > 0U) doc->LinkCount++;
                        }
                        break;
                    }
                }
            }
            i = tag_end + 1U;
        } else {
            char c = html[i++];
            if (in_title) {
                if (c != '\r' && c != '\n' && ti + 1U < APEX_WEB_MAX_TITLE) {
                    doc->Title[ti++] = c;
                }
            } else {
                if (c == '\r' || c == '\n' || c == '\t') c = ' ';
                if (c == ' ' && (tx == 0U || doc->Text[tx - 1U] == ' ')) continue;
                if (tx + 1U < APEX_WEB_MAX_TEXT) {
                    doc->Text[tx++] = c;
                }
            }
        }
    }
    doc->Title[ti] = '\0';
    while (tx > 0U && doc->Text[tx - 1U] == ' ') tx--;
    doc->Text[tx] = '\0';
}

#endif /* APEX_HTML_PARSER_H */
