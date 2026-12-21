/* ============================================================================
 * Apex OS Milestone 58 — Header-Only CP/M-DOS Shell & Batch Engine
 * Shared by apps/cmd/apex_cmd.c (Ring 3 CMD.EXE) and host_m58_test.
 * ============================================================================ */
#ifndef APEX_CMD_ENGINE_H
#define APEX_CMD_ENGINE_H

#include <stdint.h>
#include <stddef.h>

#define CMD_MAX_VARS        24U
#define CMD_MAX_NAME        32U
#define CMD_MAX_VAL         160U
#define CMD_MAX_ARGS        16U
#define CMD_MAX_LINE        256U
#define CMD_MAX_PATH        192U

typedef struct _CMD_ENV_VAR {
    int  InUse;
    char Name[CMD_MAX_NAME];
    char Value[CMD_MAX_VAL];
} CMD_ENV_VAR;

typedef struct _CMD_STATE {
    CMD_ENV_VAR Vars[CMD_MAX_VARS];
    char        Cwd[CMD_MAX_PATH];
    int32_t     LastErrorLevel;
    int         EchoOn;
} CMD_STATE;

typedef struct _CMD_PARSED_LINE {
    int   Quiet;
    int   IsEmpty;
    int   IsComment;
    int   IsLabel;
    char  Label[CMD_MAX_NAME];
    int   RedirMode; /* 0 = none, 1 = overwrite (>), 2 = append (>>) */
    char  RedirPath[CMD_MAX_PATH];
    int   Argc;
    char  Argv[CMD_MAX_ARGS][CMD_MAX_VAL];
    char  RestAfterCmd[CMD_MAX_LINE];
} CMD_PARSED_LINE;

static inline char cmd_upper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

static inline int cmd_strieq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (cmd_upper(*a) != cmd_upper(*b)) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static inline void cmd_strcpy_lim(char *dst, size_t dst_sz, const char *src) {
    if (!dst || dst_sz == 0U) return;
    size_t i = 0U;
    if (src) {
        while (src[i] && i + 1U < dst_sz) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static inline size_t cmd_strlen(const char *s) {
    size_t n = 0U;
    if (!s) return 0U;
    while (s[n]) n++;
    return n;
}

static inline void cmd_u32_to_str(uint32_t v, char *out, size_t out_sz) {
    char tmp[16];
    size_t i = 0U;
    if (out_sz < 2U) return;
    if (v == 0U) { out[0] = '0'; out[1] = '\0'; return; }
    while (v > 0U && i < 15U) {
        tmp[i++] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    size_t j = 0U;
    while (j < i && j + 1U < out_sz) {
        out[j] = tmp[i - 1U - j];
        j++;
    }
    out[j] = '\0';
}

static inline void cmd_state_init(CMD_STATE *st) {
    for (size_t i = 0U; i < sizeof(*st); ++i) ((uint8_t *)st)[i] = 0U;
    cmd_strcpy_lim(st->Cwd, sizeof(st->Cwd), "\\APEX");
    st->LastErrorLevel = 0;
    st->EchoOn = 1;
}

static inline int cmd_env_set(CMD_STATE *st, const char *name, const char *val) {
    if (!st || !name || !name[0]) return 0;
    int free_idx = -1;
    for (uint32_t i = 0U; i < CMD_MAX_VARS; ++i) {
        if (st->Vars[i].InUse && cmd_strieq(st->Vars[i].Name, name)) {
            if (!val || !val[0]) {
                st->Vars[i].InUse = 0;
                return 1;
            }
            cmd_strcpy_lim(st->Vars[i].Value, sizeof(st->Vars[i].Value), val);
            return 1;
        }
        if (!st->Vars[i].InUse && free_idx < 0) free_idx = (int)i;
    }
    if (!val || !val[0]) return 1;
    if (free_idx < 0) return 0;
    st->Vars[free_idx].InUse = 1;
    cmd_strcpy_lim(st->Vars[free_idx].Name, CMD_MAX_NAME, name);
    cmd_strcpy_lim(st->Vars[free_idx].Value, CMD_MAX_VAL, val);
    return 1;
}

static inline const char *cmd_env_get(const CMD_STATE *st, const char *name, char *scratch, size_t scratch_sz) {
    if (!st || !name) return (const char *)0;
    if (cmd_strieq(name, "CD")) return st->Cwd;
    if (cmd_strieq(name, "ERRORLEVEL") && scratch && scratch_sz >= 12U) {
        int32_t v = st->LastErrorLevel;
        if (v < 0) v = 0;
        cmd_u32_to_str((uint32_t)v, scratch, scratch_sz);
        return scratch;
    }
    for (uint32_t i = 0U; i < CMD_MAX_VARS; ++i) {
        if (st->Vars[i].InUse && cmd_strieq(st->Vars[i].Name, name)) {
            return st->Vars[i].Value;
        }
    }
    return (const char *)0;
}

static inline void cmd_expand_vars(const CMD_STATE *st, const char *in, char *out, size_t out_sz) {
    size_t o = 0U;
    size_t i = 0U;
    char scratch[16];
    while (in && in[i] && o + 1U < out_sz) {
        if (in[i] == '%') {
            if (in[i + 1U] == '%') {
                out[o++] = '%';
                i += 2U;
                continue;
            }
            size_t end = i + 1U;
            while (in[end] && in[end] != '%' && (end - i - 1U) < CMD_MAX_NAME - 1U) end++;
            if (in[end] == '%' && end > i + 1U) {
                char vname[CMD_MAX_NAME];
                size_t k = 0U;
                for (size_t j = i + 1U; j < end; ++j) vname[k++] = in[j];
                vname[k] = '\0';
                const char *val = cmd_env_get(st, vname, scratch, sizeof(scratch));
                if (val) {
                    for (size_t j = 0U; val[j] && o + 1U < out_sz; ++j) out[o++] = val[j];
                }
                i = end + 1U;
                continue;
            }
        }
        out[o++] = in[i++];
    }
    out[o] = '\0';
}

/* Canonicalizes DOS paths (C:\APEX\SUB, ..\DIR, foo.txt) into \APEX\... */
static inline void cmd_resolve_path(const char *cwd, const char *raw, char *out, size_t out_sz) {
    char combined[CMD_MAX_PATH * 2U];
    size_t ci = 0U;

    const char *p = raw ? raw : "";
    /* Strip optional drive prefix like C: */
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':') {
        p += 2U;
    }

    if (p[0] == '\\' || p[0] == '/') {
        while (*p && ci + 1U < sizeof(combined)) {
            combined[ci++] = (*p == '/') ? '\\' : *p;
            p++;
        }
    } else {
        const char *c = (cwd && cwd[0]) ? cwd : "\\";
        while (*c && ci + 1U < sizeof(combined)) {
            combined[ci++] = (*c == '/') ? '\\' : *c;
            c++;
        }
        if (ci == 0U || combined[ci - 1U] != '\\') {
            if (ci + 1U < sizeof(combined)) combined[ci++] = '\\';
        }
        while (*p && ci + 1U < sizeof(combined)) {
            combined[ci++] = (*p == '/') ? '\\' : *p;
            p++;
        }
    }
    combined[ci] = '\0';

    /* Normalize segments handling '.' and '..' */
    char segs[16][64];
    uint32_t sc = 0U;
    size_t i = 0U;
    while (combined[i]) {
        while (combined[i] == '\\') i++;
        if (!combined[i]) break;
        char seg[64];
        size_t si = 0U;
        while (combined[i] && combined[i] != '\\' && si + 1U < sizeof(seg)) {
            seg[si++] = combined[i++];
        }
        seg[si] = '\0';
        if (seg[0] == '.' && seg[1] == '\0') {
            continue;
        } else if (seg[0] == '.' && seg[1] == '.' && seg[2] == '\0') {
            if (sc > 0U) sc--;
        } else if (sc < 16U) {
            cmd_strcpy_lim(segs[sc++], 64U, seg);
        }
    }

    if (sc == 0U) {
        cmd_strcpy_lim(out, out_sz, "\\");
        return;
    }
    size_t o = 0U;
    for (uint32_t s = 0U; s < sc; ++s) {
        if (o + 1U < out_sz) out[o++] = '\\';
        for (size_t k = 0U; segs[s][k] && o + 1U < out_sz; ++k) {
            out[o++] = segs[s][k];
        }
    }
    out[o] = '\0';
}

static inline void cmd_parse_line(const char *raw_line, CMD_PARSED_LINE *out) {
    for (size_t i = 0U; i < sizeof(*out); ++i) ((uint8_t *)out)[i] = 0U;
    if (!raw_line) { out->IsEmpty = 1; return; }

    size_t i = 0U;
    while (raw_line[i] == ' ' || raw_line[i] == '\t') i++;
    if (raw_line[i] == '\0' || raw_line[i] == '\r' || raw_line[i] == '\n') {
        out->IsEmpty = 1;
        return;
    }
    if (raw_line[i] == '@') {
        out->Quiet = 1;
        i++;
        while (raw_line[i] == ' ' || raw_line[i] == '\t') i++;
    }
    if (raw_line[i] == ':') {
        if (raw_line[i + 1U] == ':') {
            out->IsComment = 1;
            return;
        }
        out->IsLabel = 1;
        i++;
        size_t li = 0U;
        while (raw_line[i] && raw_line[i] != ' ' && raw_line[i] != '\t' &&
               raw_line[i] != '\r' && raw_line[i] != '\n' && li + 1U < CMD_MAX_NAME) {
            out->Label[li++] = raw_line[i++];
        }
        out->Label[li] = '\0';
        return;
    }

    /* Extract optional > or >> redirection outside quotes */
    char clean[CMD_MAX_LINE];
    size_t ci = 0U;
    int in_q = 0;
    size_t p = i;
    while (raw_line[p] && raw_line[p] != '\r' && raw_line[p] != '\n') {
        if (raw_line[p] == '"') {
            in_q = !in_q;
            if (ci + 1U < sizeof(clean)) clean[ci++] = raw_line[p++];
            continue;
        }
        if (!in_q && raw_line[p] == '>') {
            out->RedirMode = (raw_line[p + 1U] == '>') ? 2 : 1;
            p += (out->RedirMode == 2) ? 2U : 1U;
            while (raw_line[p] == ' ' || raw_line[p] == '\t') p++;
            size_t ri = 0U;
            int rq = 0;
            if (raw_line[p] == '"') { rq = 1; p++; }
            while (raw_line[p] && raw_line[p] != '\r' && raw_line[p] != '\n' && ri + 1U < CMD_MAX_PATH) {
                if (rq ? (raw_line[p] == '"') : (raw_line[p] == ' ' || raw_line[p] == '\t')) break;
                out->RedirPath[ri++] = raw_line[p++];
            }
            out->RedirPath[ri] = '\0';
            break;
        }
        if (ci + 1U < sizeof(clean)) clean[ci++] = raw_line[p++];
    }
    while (ci > 0U && (clean[ci - 1U] == ' ' || clean[ci - 1U] == '\t')) ci--;
    clean[ci] = '\0';

    /* Tokenize clean command */
    size_t k = 0U;
    while (clean[k] && out->Argc < (int)CMD_MAX_ARGS) {
        while (clean[k] == ' ' || clean[k] == '\t') k++;
        if (!clean[k]) break;

        if (out->Argc == 1) {
            cmd_strcpy_lim(out->RestAfterCmd, sizeof(out->RestAfterCmd), clean + k);
        }

        size_t ti = 0U;
        int q = 0;
        while (clean[k] && ti + 1U < CMD_MAX_VAL) {
            if (clean[k] == '"') {
                q = !q;
                k++;
                continue;
            }
            if (!q && (clean[k] == ' ' || clean[k] == '\t')) break;
            out->Argv[out->Argc][ti++] = clean[k++];
        }
        out->Argv[out->Argc][ti] = '\0';
        out->Argc++;
    }

    if (out->Argc == 0) {
        out->IsEmpty = 1;
    } else if (cmd_strieq(out->Argv[0], "REM")) {
        out->IsComment = 1;
    }
}

#endif /* APEX_CMD_ENGINE_H */
