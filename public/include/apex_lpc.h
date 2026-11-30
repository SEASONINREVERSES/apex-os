#ifndef APEX_LPC_H
#define APEX_LPC_H

#include "apex_types.h"

#define LPC_MAX_DATA_LEN   256U /* Contract Section 4: inline payload < 256 bytes */
#define LPC_QUEUE_CAPACITY 16U

typedef struct _LPC_MESSAGE {
    USHORT DataLength;
    USHORT MessageType;
    ULONG  ClientPid;
    ULONG  ApiNumber;
    UCHAR  Data[LPC_MAX_DATA_LEN];
} LPC_MESSAGE, *PLPC_MESSAGE;

typedef struct _LPC_PORT {
    PCSTR       PortName;
    LPC_MESSAGE Queue[LPC_QUEUE_CAPACITY];
    ULONG       Head;
    ULONG       Tail;
    ULONG       Count;
    ULONG       TotalMessages;
    LIST_ENTRY  PortListEntry;
} LPC_PORT, *PLPC_PORT;

void      LpcInitialize(void);
NTSTATUS  LpcCreatePort(PCSTR port_name, PLPC_PORT *out_port);
PLPC_PORT LpcLookupPort(PCSTR port_name);
NTSTATUS  LpcSendMessage(PLPC_PORT port, const LPC_MESSAGE *msg);
NTSTATUS  LpcReceiveMessage(PLPC_PORT port, PLPC_MESSAGE out_msg);
void      LpcDumpPorts(void);

#endif /* APEX_LPC_H */
