#ifndef APEX_EVENTLOG_H
#define APEX_EVENTLOG_H

#include "apex_types.h"

#define EVENTLOG_MAX_ENTRIES 32U

typedef enum _EVENT_SEVERITY {
    EventInfo  = 0,
    EventWarn  = 1,
    EventError = 2
} EVENT_SEVERITY;

typedef struct _EVENT_RECORD {
    ULONG          EventId;
    EVENT_SEVERITY Severity;
    ULONGLONG      TickTime;
    PCSTR          Source;
    PCSTR          Message;
} EVENT_RECORD;

void  EventLogInitialize(void);
void  EventLogWrite(ULONG event_id, EVENT_SEVERITY sev, PCSTR source, PCSTR message);
ULONG EventLogGetCount(void);
void  EventLogDump(void);

#endif /* APEX_EVENTLOG_H */
