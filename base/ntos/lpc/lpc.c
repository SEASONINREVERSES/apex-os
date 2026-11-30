#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_lpc.h"

#define LPC_POOL_TAG 0x2063704CU /* 'Lpc ' */

static LIST_ENTRY g_PortListHead;

static int str_eq(PCSTR a, PCSTR b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

void LpcInitialize(void) {
    InitializeListHead(&g_PortListHead);
    /* Pre-create Subsystem Server and Security Authority LPC ports (Contract Section 15.1 & 17.4) */
    PLPC_PORT dummy = NULL;
    LpcCreatePort("\\ApiPort", &dummy);
    LpcCreatePort("\\SeRmCommandPort", &dummy);
    LpcCreatePort("\\Pipe\\svcctl", &dummy);
}

NTSTATUS LpcCreatePort(PCSTR port_name, PLPC_PORT *out_port) {
    if (!port_name || !out_port) {
        return STATUS_INVALID_PARAMETER;
    }
    PLPC_PORT port = (PLPC_PORT)ExAllocatePoolWithTag(sizeof(LPC_PORT), LPC_POOL_TAG);
    if (!port) {
        return STATUS_NO_MEMORY;
    }
    uint8_t *raw = (uint8_t *)port;
    for (SIZE_T i = 0; i < sizeof(LPC_PORT); ++i) raw[i] = 0;

    port->PortName = port_name;
    InsertTailList(&g_PortListHead, &port->PortListEntry);
    *out_port = port;
    return STATUS_SUCCESS;
}

PLPC_PORT LpcLookupPort(PCSTR port_name) {
    if (!port_name) return NULL;
    for (PLIST_ENTRY e = g_PortListHead.Flink; e != &g_PortListHead; e = e->Flink) {
        PLPC_PORT p = CONTAINING_RECORD(e, LPC_PORT, PortListEntry);
        if (str_eq(p->PortName, port_name)) {
            return p;
        }
    }
    return NULL;
}

NTSTATUS LpcSendMessage(PLPC_PORT port, const LPC_MESSAGE *msg) {
    if (!port || !msg || msg->DataLength > LPC_MAX_DATA_LEN) {
        return STATUS_INVALID_PARAMETER;
    }
    if (port->Count >= LPC_QUEUE_CAPACITY) {
        return STATUS_NO_MEMORY;
    }
    port->Queue[port->Tail] = *msg;
    port->Tail = (port->Tail + 1U) % LPC_QUEUE_CAPACITY;
    port->Count++;
    port->TotalMessages++;
    return STATUS_SUCCESS;
}

NTSTATUS LpcReceiveMessage(PLPC_PORT port, PLPC_MESSAGE out_msg) {
    if (!port || !out_msg) {
        return STATUS_INVALID_PARAMETER;
    }
    if (port->Count == 0) {
        return STATUS_PENDING;
    }
    *out_msg = port->Queue[port->Head];
    port->Head = (port->Head + 1U) % LPC_QUEUE_CAPACITY;
    port->Count--;
    return STATUS_SUCCESS;
}

void LpcDumpPorts(void) {
    HalDisplayString("Active Kernel LPC Ports:\n");
    for (PLIST_ENTRY e = g_PortListHead.Flink; e != &g_PortListHead; e = e->Flink) {
        PLPC_PORT p = CONTAINING_RECORD(e, LPC_PORT, PortListEntry);
        HalDisplayString("  ");
        HalDisplayString(p->PortName);
        HalDisplayString(" (Queued=");
        HalPrintDec(p->Count);
        HalDisplayString(", Total=");
        HalPrintDec(p->TotalMessages);
        HalDisplayString(")\n");
    }
}
