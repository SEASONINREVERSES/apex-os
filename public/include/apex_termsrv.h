#ifndef APEX_TERMSRV_H
#define APEX_TERMSRV_H

#include "apex_types.h"

#define MAX_SESSIONS 8U

typedef enum _SESSION_STATE {
    SessionUnused = 0,
    SessionServices,    /* Session 0: Non-interactive services */
    SessionActive,      /* Interactive console or remote session */
    SessionDisconnected
} SESSION_STATE;

typedef struct _MM_SESSION_SPACE {
    ULONG         SessionId;
    SESSION_STATE State;
    PCSTR         StationName;
    ULONG         SessionSpaceVaBase;
    ULONG         ProcessCount;
    BOOLEAN       IsRemote;
} MM_SESSION_SPACE, *PMM_SESSION_SPACE;

void     TermsrvInitialize(void);
NTSTATUS TermsrvCreateSession(PCSTR station_name, BOOLEAN is_remote, ULONG *out_session_id);
void     TermsrvResolveObjectPath(ULONG session_id, PCSTR name, char *out_buf, SIZE_T out_size);
void     TermsrvDumpSessions(void);

#endif /* APEX_TERMSRV_H */
