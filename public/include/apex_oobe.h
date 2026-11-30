#ifndef APEX_OOBE_H
#define APEX_OOBE_H

#include "apex_types.h"

typedef struct _APEX_USER_PROFILE {
    BOOLEAN SetupCompleted;
    char    ComputerName[32];
    char    Username[32];
    char    Password[32];
} APEX_USER_PROFILE, *PAPEX_USER_PROFILE;

const APEX_USER_PROFILE *OobeGetUserProfile(void);
BOOLEAN                  OobeIsCompleted(void);
BOOLEAN                  OobeRunGraphicalSetup(void);

#endif /* APEX_OOBE_H */
