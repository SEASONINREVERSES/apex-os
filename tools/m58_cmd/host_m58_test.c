/* ============================================================================
 * Apex OS Milestone 58 — Host Unit Tests for CP/M-DOS Shell & Batch Engine
 * ============================================================================ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "apps/cmd/cmd_engine.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { fprintf(stderr, "[FAIL] %s (line %d)\n", msg, __LINE__); g_fail++; } \
} while (0)

int main(void) {
    CMD_STATE st;
    cmd_state_init(&st);

    /* 1. Environment variables & expansion */
    CHECK(cmd_env_set(&st, "FOO", "ApexOS") == 1, "SET FOO=ApexOS");
    CHECK(cmd_env_set(&st, "PATH", "C:\\APEX;C:\\APEX\\APPS") == 1, "SET PATH");
    char exp[CMD_MAX_LINE];
    cmd_expand_vars(&st, "Hello %FOO% in %CD% err=%ERRORLEVEL% %%", exp, sizeof(exp));
    CHECK(strcmp(exp, "Hello ApexOS in \\APEX err=0 %") == 0, "Expand %VAR%, %CD%, %ERRORLEVEL%, %%");

    st.LastErrorLevel = 5;
    cmd_expand_vars(&st, "rc=%ERRORLEVEL%", exp, sizeof(exp));
    CHECK(strcmp(exp, "rc=5") == 0, "Dynamic %ERRORLEVEL% expansion");

    CHECK(cmd_env_set(&st, "FOO", "") == 1, "Unset FOO");
    cmd_expand_vars(&st, "[%FOO%]", exp, sizeof(exp));
    CHECK(strcmp(exp, "[]") == 0, "Unset variable expands to empty");

    /* 2. DOS path canonicalization */
    char p[CMD_MAX_PATH];
    cmd_resolve_path("\\APEX", "C:\\APEX\\SUB\\..\\M58DIR\\test.txt", p, sizeof(p));
    CHECK(strcmp(p, "\\APEX\\M58DIR\\test.txt") == 0, "Resolve C:\\ with ..");

    cmd_resolve_path("\\APEX\\SUB", "..\\Long File.txt", p, sizeof(p));
    CHECK(strcmp(p, "\\APEX\\Long File.txt") == 0, "Resolve relative .. with space");

    cmd_resolve_path("\\APEX", "/", p, sizeof(p));
    CHECK(strcmp(p, "\\") == 0, "Resolve root slash");

    /* 3. Command parsing, comments, labels, and redirection */
    CMD_PARSED_LINE pl;
    cmd_parse_line("  @ECHO Hello World >> \"C:\\APEX\\out log.txt\"  ", &pl);
    CHECK(pl.Quiet == 1 && !pl.IsEmpty && !pl.IsComment, "Parse @ECHO quiet prefix");
    CHECK(pl.Argc == 3 && cmd_strieq(pl.Argv[0], "ECHO"), "Tokenize ECHO Hello World");
    CHECK(strcmp(pl.RestAfterCmd, "Hello World") == 0, "RestAfterCmd preserves spacing");
    CHECK(pl.RedirMode == 2 && strcmp(pl.RedirPath, "C:\\APEX\\out log.txt") == 0, "Extract >> quoted redirection");

    cmd_parse_line(":DONE_LABEL", &pl);
    CHECK(pl.IsLabel == 1 && strcmp(pl.Label, "DONE_LABEL") == 0, "Parse :LABEL");

    cmd_parse_line(":: double colon comment", &pl);
    CHECK(pl.IsComment == 1, "Parse :: comment");

    cmd_parse_line("REM standard batch remark", &pl);
    CHECK(pl.IsComment == 1, "Parse REM comment");

    cmd_parse_line("COPY \"a b.txt\" c.txt > log.txt", &pl);
    CHECK(pl.Argc == 3 && strcmp(pl.Argv[1], "a b.txt") == 0 && strcmp(pl.Argv[2], "c.txt") == 0, "Quoted args");
    CHECK(pl.RedirMode == 1 && strcmp(pl.RedirPath, "log.txt") == 0, "Overwrite > redirection");

    printf("[HOST M58 CMD] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
