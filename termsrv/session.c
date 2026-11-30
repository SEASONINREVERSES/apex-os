#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ob.h"
#include "apex_termsrv.h"

static MM_SESSION_SPACE g_Sessions[MAX_SESSIONS];

static void append_str(char *dst, SIZE_T *pos, SIZE_T max_sz, PCSTR src) {
    while (*src && (*pos + 1U) < max_sz) {
        dst[(*pos)++] = *src++;
    }
    dst[*pos] = '\0';
}

void TermsrvInitialize(void) {
    for (ULONG i = 0; i < MAX_SESSIONS; ++i) {
        g_Sessions[i].SessionId          = i;
        g_Sessions[i].State              = SessionUnused;
        g_Sessions[i].StationName        = NULL;
        g_Sessions[i].SessionSpaceVaBase = 0xBF000000U - (i * 0x01000000U);
        g_Sessions[i].ProcessCount       = 0;
        g_Sessions[i].IsRemote           = FALSE;
    }

    /* Session 0: Non-interactive System Services (Contract Section 19.1) */
    g_Sessions[0].State        = SessionServices;
    g_Sessions[0].StationName  = "Services";
    g_Sessions[0].ProcessCount = 1;

    /* Session 1: Interactive Console Desktop */
    g_Sessions[1].State        = SessionActive;
    g_Sessions[1].StationName  = "Console";
    g_Sessions[1].ProcessCount = 1;

    /* Create \Sessions directory in Object Manager namespace */
    POBJECT_DIRECTORY sess_dir = NULL;
    if (NT_SUCCESS(ObCreateObject(ObTypeDirectory, sizeof(OBJECT_DIRECTORY),
                                  "Sessions", OBJ_PERMANENT, (PVOID *)&sess_dir))) {
        InitializeListHead(&sess_dir->ChildrenHead);
        sess_dir->EntryCount = 0;
        ObInsertObject(sess_dir, "\\");
    }
}

NTSTATUS TermsrvCreateSession(PCSTR station_name, BOOLEAN is_remote, ULONG *out_session_id) {
    for (ULONG i = 2; i < MAX_SESSIONS; ++i) {
        if (g_Sessions[i].State == SessionUnused) {
            g_Sessions[i].State        = SessionActive;
            g_Sessions[i].StationName  = station_name ? station_name : "RDP-Tcp";
            g_Sessions[i].ProcessCount = 0;
            g_Sessions[i].IsRemote     = is_remote;
            if (out_session_id) *out_session_id = i;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NO_MEMORY;
}

void TermsrvResolveObjectPath(ULONG session_id, PCSTR name, char *out_buf, SIZE_T out_size) {
    if (!name || !out_buf || out_size < 32U) return;
    SIZE_T pos = 0;
    out_buf[0] = '\0';

    /* Contract Section 19.1: Global\ -> \BaseNamedObjects; otherwise -> \Sessions\<N>\BaseNamedObjects */
    if (name[0] == 'G' && name[1] == 'l' && name[2] == 'o' &&
        name[3] == 'b' && name[4] == 'a' && name[5] == 'l' && name[6] == '\\') {
        append_str(out_buf, &pos, out_size, "\\BaseNamedObjects\\");
        append_str(out_buf, &pos, out_size, name + 7);
    } else {
        append_str(out_buf, &pos, out_size, "\\Sessions\\");
        if (pos + 2 < out_size) {
            out_buf[pos++] = (char)('0' + (session_id % 10U));
            out_buf[pos]   = '\0';
        }
        append_str(out_buf, &pos, out_size, "\\BaseNamedObjects\\");
        append_str(out_buf, &pos, out_size, name);
    }
}

void TermsrvDumpSessions(void) {
    HalDisplayString("Multi-Session Isolation Table (MM_SESSION_SPACE):\n");
    for (ULONG i = 0; i < MAX_SESSIONS; ++i) {
        if (g_Sessions[i].State != SessionUnused) {
            HalDisplayString("  Session "); HalPrintDec(g_Sessions[i].SessionId);
            HalDisplayString(" ["); HalDisplayString(g_Sessions[i].StationName);
            HalDisplayString(", Space="); HalPrintHex(g_Sessions[i].SessionSpaceVaBase);
            HalDisplayString(g_Sessions[i].IsRemote ? ", Remote]\n" : ", Local]\n");
        }
    }
}
