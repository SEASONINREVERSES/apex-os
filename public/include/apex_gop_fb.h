#ifndef APEX_GOP_FB_H
#define APEX_GOP_FB_H

#include "apex_types.h"
#include "apex_win32k.h"

void     GopFbRegisterBootFramebuffer(uint64_t phys_addr, ULONG width, ULONG height, ULONG pitch_bytes, ULONG bpp);
BOOLEAN  GopFbIsAvailable(void);
NTSTATUS GopFbInitialize(PVIDEO_MODE_INFO out_mode);

#endif /* APEX_GOP_FB_H */
