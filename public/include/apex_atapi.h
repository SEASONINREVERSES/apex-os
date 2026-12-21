#ifndef APEX_ATAPI_H
#define APEX_ATAPI_H

#include "apex_types.h"

#define ATAPI_SECTOR_SIZE 2048U

typedef struct _APEX_ATAPI_INFO {
    BOOLEAN  Present;
    uint16_t IoBase;
    uint16_t CtrlBase;
    uint8_t  DriveSel; /* 0xA0 = Master, 0xB0 = Slave */
    char     Model[41];
} APEX_ATAPI_INFO;

NTSTATUS AtapiDriverEntry(void);
BOOLEAN  AtapiIsPresent(void);
const APEX_ATAPI_INFO *AtapiGetInfo(void);
NTSTATUS AtapiReadSector2048(uint32_t lba, void *buf2048);

#endif /* APEX_ATAPI_H */
