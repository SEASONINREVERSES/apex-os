#ifndef APEX_K32_H
#define APEX_K32_H

#include "apex_types.h"

/* Win32 Code Pages */
#define APEX_CP_ACP             0U
#define APEX_CP_OEMCP           1U
#define APEX_CP_UTF7            65000U
#define APEX_CP_UTF8            65001U

/* Win32 Conversion Flags */
#define APEX_MB_ERR_INVALID_CHARS   0x00000008U
#define APEX_WC_ERR_INVALID_CHARS   0x00000080U

/* Common Win32 Error Codes */
#define APEX_ERROR_SUCCESS              0U
#define APEX_ERROR_INVALID_FUNCTION     1U
#define APEX_ERROR_FILE_NOT_FOUND       2U
#define APEX_ERROR_INVALID_HANDLE       6U
#define APEX_ERROR_NOT_ENOUGH_MEMORY    8U
#define APEX_ERROR_INVALID_PARAMETER    87U
#define APEX_ERROR_INSUFFICIENT_BUFFER  122U
#define APEX_ERROR_NO_UNICODE_TRANSLATION 1113U

#define APEX_K32_MAX_IOCTL_STUBS 32U

typedef BOOLEAN (*APEX_IOCTL_STUB_FN)(ULONG ioctl_code,
                                      const void *in_buf,
                                      ULONG in_len,
                                      void *out_buf,
                                      ULONG out_len,
                                      ULONG *bytes_returned);

void     K32Initialize(void);

/* Per-thread Win32 LastError */
ULONG    K32GetLastError(void);
void     K32SetLastError(ULONG err_code);

/* UTF-8 / ACP <-> UTF-16LE Conversion Engine (Phase 15B) */
int32_t  K32MultiByteToWideChar(ULONG codepage,
                                ULONG flags,
                                PCSTR src,
                                int32_t src_len,
                                uint16_t *dst,
                                int32_t dst_len);

int32_t  K32WideCharToMultiByte(ULONG codepage,
                                ULONG flags,
                                const uint16_t *src,
                                int32_t src_len,
                                char *dst,
                                int32_t dst_len,
                                PCSTR default_char,
                                BOOLEAN *used_default_char);

/* Native UTF-16LE (W-API) String Helpers */
ULONG    K32lstrlenW(const uint16_t *s);
uint16_t *K32lstrcpynW(uint16_t *dst, const uint16_t *src, ULONG max_chars);
int32_t  K32CompareStringOrdinalW(const uint16_t *a, const uint16_t *b, BOOLEAN ignore_case);

/* Compatibility DeviceIoControl Dispatcher with Noisy Unexpected-IOCTL Alerts */
NTSTATUS K32RegisterCompatIoctl(PCSTR device_tag,
                                ULONG ioctl_code,
                                APEX_IOCTL_STUB_FN handler);

BOOLEAN  K32DeviceIoControl(PCSTR device_tag,
                            ULONG ioctl_code,
                            const void *in_buf,
                            ULONG in_len,
                            void *out_buf,
                            ULONG out_len,
                            ULONG *bytes_returned);

ULONG    K32GetUnexpectedIoctlCount(void);

#endif /* APEX_K32_H */
