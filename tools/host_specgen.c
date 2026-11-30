#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_EXPORTS   256
#define MAX_ARGS      12
#define MAX_NAME_LEN  96
#define MAX_LINE_LEN  512

typedef struct _SPEC_EXPORT {
    int  ordinal;          /* -1 means '@' (auto-assigned) */
    char conv[16];         /* stdcall, cdecl, stub */
    char arch_filter[16];  /* "", "i386", "amd64" */
    char name[MAX_NAME_LEN];
    char target[MAX_NAME_LEN];
    char args[MAX_ARGS][16];
    int  arg_count;
} SPEC_EXPORT;

static SPEC_EXPORT g_Exports[MAX_EXPORTS];
static int         g_ExportCount = 0;

static char *trim(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    return s;
}

static const char *map_c_type(const char *spec_type, int is_amd64) {
    if (strcmp(spec_type, "ptr") == 0)    return "void *";
    if (strcmp(spec_type, "str") == 0)    return "const char *";
    if (strcmp(spec_type, "wstr") == 0)   return "const uint16_t *";
    if (strcmp(spec_type, "handle") == 0) return is_amd64 ? "uint64_t" : "uint32_t";
    if (strcmp(spec_type, "size") == 0)   return is_amd64 ? "uint64_t" : "uint32_t";
    if (strcmp(spec_type, "int64") == 0)  return "int64_t";
    if (strcmp(spec_type, "ulong") == 0)  return "uint32_t";
    return "int32_t";
}

static int arg_stack_bytes_i386(const char *spec_type) {
    if (strcmp(spec_type, "int64") == 0) return 8;
    return 4;
}

static int parse_spec_file(const char *path, const char *arch) {
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "host_specgen: cannot open '%s'\n", path);
        return 1;
    }

    char line[MAX_LINE_LEN];
    int line_no = 0;
    int next_ord = 1;

    while (fgets(line, sizeof(line), f)) {
        line_no++;
        char *p = trim(line);
        if (*p == '\0' || *p == '#' || *p == ';') continue;

        SPEC_EXPORT ex;
        memset(&ex, 0, sizeof(ex));
        ex.ordinal = -1;

        /* Token 1: ordinal or '@' */
        char *tok = p;
        while (*p && !isspace((unsigned char)*p)) p++;
        if (*p) *p++ = '\0';
        if (strcmp(tok, "@") == 0) {
            ex.ordinal = next_ord++;
        } else {
            ex.ordinal = atoi(tok);
            if (ex.ordinal <= 0) {
                fprintf(stderr, "host_specgen:%d: invalid ordinal '%s'\n", line_no, tok);
                fclose(f);
                return 1;
            }
            if (ex.ordinal >= next_ord) next_ord = ex.ordinal + 1;
        }

        /* Token 2: calling convention / stub */
        p = trim(p);
        tok = p;
        while (*p && !isspace((unsigned char)*p)) p++;
        if (*p) *p++ = '\0';
        snprintf(ex.conv, sizeof(ex.conv), "%s", tok);

        /* Optional flags like -arch=i386 or -arch=amd64 */
        p = trim(p);
        while (strncmp(p, "-arch=", 6) == 0) {
            char *flag = p + 6;
            while (*p && !isspace((unsigned char)*p)) p++;
            if (*p) *p++ = '\0';
            snprintf(ex.arch_filter, sizeof(ex.arch_filter), "%s", flag);
            p = trim(p);
        }

        /* Function name + optional (arg1 arg2 ...) */
        char *lparen = strchr(p, '(');
        if (lparen) {
            *lparen = '\0';
            snprintf(ex.name, sizeof(ex.name), "%s", trim(p));
            char *rparen = strchr(lparen + 1, ')');
            if (!rparen) {
                fprintf(stderr, "host_specgen:%d: missing ')'\n", line_no);
                fclose(f);
                return 1;
            }
            *rparen = '\0';
            char *ap = trim(lparen + 1);
            while (*ap && ex.arg_count < MAX_ARGS) {
                char *atok = ap;
                while (*ap && !isspace((unsigned char)*ap) && *ap != ',') ap++;
                if (*ap) *ap++ = '\0';
                if (*atok) {
                    snprintf(ex.args[ex.arg_count++], sizeof(ex.args[0]), "%s", atok);
                }
                while (*ap && (isspace((unsigned char)*ap) || *ap == ',')) ap++;
            }
            char *rest = trim(rparen + 1);
            if (*rest) {
                snprintf(ex.target, sizeof(ex.target), "%s", rest);
            } else {
                snprintf(ex.target, sizeof(ex.target), "%s", ex.name);
            }
        } else {
            char *sp = p;
            while (*sp && !isspace((unsigned char)*sp)) sp++;
            if (*sp) {
                *sp++ = '\0';
                snprintf(ex.name, sizeof(ex.name), "%s", trim(p));
                snprintf(ex.target, sizeof(ex.target), "%s", trim(sp));
            } else {
                snprintf(ex.name, sizeof(ex.name), "%s", trim(p));
                snprintf(ex.target, sizeof(ex.target), "%s", ex.name);
            }
        }

        if (ex.arch_filter[0] != '\0' && strcmp(ex.arch_filter, arch) != 0) {
            continue;
        }
        if (g_ExportCount >= MAX_EXPORTS) {
            fprintf(stderr, "host_specgen: too many exports (max %d)\n", MAX_EXPORTS);
            fclose(f);
            return 1;
        }
        g_Exports[g_ExportCount++] = ex;
    }

    fclose(f);
    return 0;
}

static void make_upper_ident(const char *module, char *out, size_t out_sz) {
    size_t j = 0;
    for (size_t i = 0; module[i] && j + 1 < out_sz; ++i) {
        if (module[i] == '.') break;
        out[j++] = (char)toupper((unsigned char)module[i]);
    }
    out[j] = '\0';
}

static int emit_def(const char *path, const char *module, int is_amd64) {
    FILE *f = fopen(path, "w");
    if (!f) return 1;
    fprintf(f, "; Auto-generated by host_specgen for %s (%s)\n", module, is_amd64 ? "amd64" : "i386");
    fprintf(f, "LIBRARY %s\n", module);
    fprintf(f, "EXPORTS\n");
    for (int i = 0; i < g_ExportCount; ++i) {
        const SPEC_EXPORT *ex = &g_Exports[i];
        if (!is_amd64 && strcmp(ex->conv, "stdcall") == 0) {
            int bytes = 0;
            for (int a = 0; a < ex->arg_count; ++a) bytes += arg_stack_bytes_i386(ex->args[a]);
            fprintf(f, "  %s@%d @%d\n", ex->name, bytes, ex->ordinal);
        } else {
            fprintf(f, "  %s @%d\n", ex->name, ex->ordinal);
        }
    }
    fclose(f);
    return 0;
}

static int emit_header(const char *path, const char *module, int is_amd64, int with_relay) {
    FILE *f = fopen(path, "w");
    if (!f) return 1;

    char upper[64];
    make_upper_ident(module, upper, sizeof(upper));

    int stub_count = 0;
    for (int i = 0; i < g_ExportCount; ++i) {
        if (strcmp(g_Exports[i].conv, "stub") == 0) stub_count++;
    }

    fprintf(f, "/* Auto-generated by host_specgen for %s (%s) */\n", module, is_amd64 ? "amd64" : "i386");
    fprintf(f, "#ifndef APEX_GEN_%s_EXPORTS_H\n", upper);
    fprintf(f, "#define APEX_GEN_%s_EXPORTS_H\n\n", upper);
    fprintf(f, "#include <stdint.h>\n\n");
    fprintf(f, "#define %s_EXPORT_COUNT  %dU\n", upper, g_ExportCount);
    fprintf(f, "#define %s_STUB_COUNT    %dU\n", upper, stub_count);
    fprintf(f, "#define %s_RELAY_ENABLED %dU\n\n", upper, with_relay ? 1 : 0);

    fprintf(f, "typedef struct _APEX_%s_EXPORT_DESC {\n", upper);
    fprintf(f, "    uint32_t    Ordinal;\n");
    fprintf(f, "    uint32_t    ArgCount;\n");
    fprintf(f, "    uint8_t     IsStub;\n");
    fprintf(f, "    const char *Name;\n");
    fprintf(f, "} APEX_%s_EXPORT_DESC;\n\n", upper);

    fprintf(f, "extern const APEX_%s_EXPORT_DESC g_%sExportTable[%s_EXPORT_COUNT];\n\n",
            upper, upper, upper);
    fprintf(f, "#endif /* APEX_GEN_%s_EXPORTS_H */\n", upper);
    fclose(f);
    return 0;
}

static int emit_stubs(const char *path, const char *hdr_basename, const char *module,
                      int is_amd64, int with_relay) {
    FILE *f = fopen(path, "w");
    if (!f) return 1;

    char upper[64];
    make_upper_ident(module, upper, sizeof(upper));

    fprintf(f, "/* Auto-generated by host_specgen for %s (%s) */\n", module, is_amd64 ? "amd64" : "i386");
    fprintf(f, "#include <stdint.h>\n");
    fprintf(f, "#include \"%s\"\n\n", hdr_basename);
    fprintf(f, "extern void HalDisplayString(const char *s);\n\n");

    if (with_relay) {
        fprintf(f, "static void __spec_relay_hex64(uint64_t val) {\n");
        fprintf(f, "    static const char hx[] = \"0123456789ABCDEF\";\n");
        fprintf(f, "    char buf[19];\n");
        fprintf(f, "    buf[0] = '0'; buf[1] = 'x';\n");
        fprintf(f, "    for (int i = 0; i < 16; ++i) {\n");
        fprintf(f, "        buf[2 + i] = hx[(val >> ((15 - i) * 4)) & 0xFU];\n");
        fprintf(f, "    }\n");
        fprintf(f, "    buf[18] = '\\0';\n");
        fprintf(f, "    HalDisplayString(buf);\n");
        fprintf(f, "}\n\n");
    }

    fprintf(f, "const APEX_%s_EXPORT_DESC g_%sExportTable[%s_EXPORT_COUNT] = {\n",
            upper, upper, upper);
    for (int i = 0; i < g_ExportCount; ++i) {
        const SPEC_EXPORT *ex = &g_Exports[i];
        int is_stub = (strcmp(ex->conv, "stub") == 0) ? 1 : 0;
        fprintf(f, "    { %dU, %dU, %dU, \"%s\" }%s\n",
                ex->ordinal, ex->arg_count, is_stub, ex->name,
                (i + 1 < g_ExportCount) ? "," : "");
    }
    fprintf(f, "};\n\n");

    for (int i = 0; i < g_ExportCount; ++i) {
        const SPEC_EXPORT *ex = &g_Exports[i];
        if (strcmp(ex->conv, "stub") == 0) {
            fprintf(f, "int32_t __stub_%s_%s(", upper, ex->name);
            if (ex->arg_count == 0) {
                fprintf(f, "void");
            } else {
                for (int a = 0; a < ex->arg_count; ++a) {
                    fprintf(f, "%s%s a%d", (a > 0) ? ", " : "", map_c_type(ex->args[a], is_amd64), a);
                }
            }
            fprintf(f, ") {\n");
            for (int a = 0; a < ex->arg_count; ++a) {
                fprintf(f, "    (void)a%d;\n", a);
            }
            fprintf(f, "    HalDisplayString(\"[STUB] %s!%s called (STATUS_NOT_IMPLEMENTED)\\n\");\n",
                    module, ex->name);
            fprintf(f, "    return (int32_t)0xC0000002L;\n");
            fprintf(f, "}\n\n");
        } else if (with_relay) {
            /* Phase 15B: Entry tracer logging typed arguments */
            fprintf(f, "void __relay_enter_%s_%s(", upper, ex->name);
            if (ex->arg_count == 0) {
                fprintf(f, "void");
            } else {
                for (int a = 0; a < ex->arg_count; ++a) {
                    fprintf(f, "%s%s a%d", (a > 0) ? ", " : "", map_c_type(ex->args[a], is_amd64), a);
                }
            }
            fprintf(f, ") {\n");
            fprintf(f, "    HalDisplayString(\"[RELAY] -> %s!%s(\");\n", module, ex->name);
            for (int a = 0; a < ex->arg_count; ++a) {
                if (a > 0) fprintf(f, "    HalDisplayString(\", \");\n");
                if (strcmp(ex->args[a], "ptr") == 0 ||
                    strcmp(ex->args[a], "str") == 0 ||
                    strcmp(ex->args[a], "wstr") == 0) {
                    fprintf(f, "    __spec_relay_hex64((uint64_t)(uintptr_t)a%d);\n", a);
                } else {
                    fprintf(f, "    __spec_relay_hex64((uint64_t)a%d);\n", a);
                }
            }
            fprintf(f, "    HalDisplayString(\")\\n\");\n");
            fprintf(f, "}\n\n");

            /* Phase 15B: Exit tracer logging return value + LastError for silent-divergence detection */
            fprintf(f, "int64_t __relay_leave_%s_%s(int64_t ret_val, uint32_t last_err) {\n",
                    upper, ex->name);
            fprintf(f, "    HalDisplayString(\"[RELAY] <- %s!%s ret=\");\n", module, ex->name);
            fprintf(f, "    __spec_relay_hex64((uint64_t)ret_val);\n");
            fprintf(f, "    HalDisplayString(\" last_err=\");\n");
            fprintf(f, "    __spec_relay_hex64((uint64_t)last_err);\n");
            fprintf(f, "    HalDisplayString(\"\\n\");\n");
            fprintf(f, "    return ret_val;\n");
            fprintf(f, "}\n\n");

            /* Legacy entry-only symbol retained for compatibility */
            fprintf(f, "void __relay_trace_%s_%s(void) {\n", upper, ex->name);
            fprintf(f, "    HalDisplayString(\"[RELAY] -> %s!%s\\n\");\n", module, ex->name);
            fprintf(f, "}\n\n");
        }
    }

    fclose(f);
    return 0;
}

int main(int argc, char **argv) {
    const char *spec_path   = NULL;
    const char *module_name = NULL;
    const char *arch        = "i386";
    const char *def_path    = NULL;
    const char *stubs_path  = NULL;
    const char *hdr_path    = NULL;
    int         with_relay  = 0;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--spec") == 0 && i + 1 < argc)        spec_path   = argv[++i];
        else if (strcmp(argv[i], "--module") == 0 && i + 1 < argc) module_name = argv[++i];
        else if (strcmp(argv[i], "--arch") == 0 && i + 1 < argc)   arch        = argv[++i];
        else if (strcmp(argv[i], "--def") == 0 && i + 1 < argc)    def_path    = argv[++i];
        else if (strcmp(argv[i], "--stubs") == 0 && i + 1 < argc)  stubs_path  = argv[++i];
        else if (strcmp(argv[i], "--header") == 0 && i + 1 < argc) hdr_path    = argv[++i];
        else if (strcmp(argv[i], "--relay") == 0)                  with_relay  = 1;
    }

    if (!spec_path || !module_name || !def_path || !stubs_path || !hdr_path) {
        fprintf(stderr, "Usage: %s --spec <in.spec> --module <name.dll> --arch <i386|amd64> "
                        "--def <out.def> --stubs <out_stubs.c> --header <out.h> [--relay]\n", argv[0]);
        return 1;
    }

    int is_amd64 = (strcmp(arch, "amd64") == 0);
    if (parse_spec_file(spec_path, arch) != 0) return 1;

    const char *hdr_base = strrchr(hdr_path, '/');
    hdr_base = hdr_base ? (hdr_base + 1) : hdr_path;

    if (emit_def(def_path, module_name, is_amd64) != 0 ||
        emit_header(hdr_path, module_name, is_amd64, with_relay) != 0 ||
        emit_stubs(stubs_path, hdr_base, module_name, is_amd64, with_relay) != 0) {
        fprintf(stderr, "host_specgen: failed writing outputs\n");
        return 1;
    }

    printf("[HOST_SPECGEN] %s (%s): %d exports emitted%s\n",
           module_name, arch, g_ExportCount, with_relay ? " [WITH_RELAY+RET]" : "");
    return 0;
}
