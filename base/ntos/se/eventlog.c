#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_eventlog.h"

static EVENT_RECORD g_Events[EVENTLOG_MAX_ENTRIES];
static ULONG        g_EventHead  = 0;
static ULONG        g_EventCount = 0;

void EventLogInitialize(void) {
    g_EventHead  = 0;
    g_EventCount = 0;
    EventLogWrite(6005U, EventInfo, "EventLog", "The Event log service was started.");
}

void EventLogWrite(ULONG event_id, EVENT_SEVERITY sev, PCSTR source, PCSTR message) {
    ULONG slot = (g_EventHead + g_EventCount) % EVENTLOG_MAX_ENTRIES;
    if (g_EventCount == EVENTLOG_MAX_ENTRIES) {
        g_EventHead = (g_EventHead + 1U) % EVENTLOG_MAX_ENTRIES;
    } else {
        g_EventCount++;
    }
    g_Events[slot].EventId  = event_id;
    g_Events[slot].Severity = sev;
    g_Events[slot].TickTime = KeQuerySystemTicks();
    g_Events[slot].Source   = source  ? source  : "Kernel";
    g_Events[slot].Message  = message ? message : "";
}

ULONG EventLogGetCount(void) {
    return g_EventCount;
}

void EventLogDump(void) {
    HalDisplayString("Apex Server Event Log (Entries=");
    HalPrintDec(g_EventCount);
    HalDisplayString("):\n");
    for (ULONG i = 0; i < g_EventCount; ++i) {
        ULONG idx = (g_EventHead + i) % EVENTLOG_MAX_ENTRIES;
        const EVENT_RECORD *r = &g_Events[idx];
        HalDisplayString("  [");
        HalDisplayString(r->Severity == EventError ? "ERR " :
                         (r->Severity == EventWarn ? "WARN" : "INFO"));
        HalDisplayString("] ID=");
        HalPrintDec(r->EventId);
        HalDisplayString(" T=");
        HalPrintDec((ULONG)r->TickTime);
        HalDisplayString(" [");
        HalDisplayString(r->Source);
        HalDisplayString("] ");
        HalDisplayString(r->Message);
        HalDisplayString("\n");
    }
}
