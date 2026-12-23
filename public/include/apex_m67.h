#ifndef APEX_M67_H
#define APEX_M67_H

#include "apex_types.h"

/* ============================================================================
 * Paragon OS Milestone 67 (v0.5.3 NT Fundamentals — WO-M67)
 * Scalable Per-Process Shadow GDI Tables (512+ Handles), Client-Side GDI
 * Batching, Zero-Copy CreateDIBSection, Integer/Fixed-Point DIB Engine,
 * Per-Thread Input Queues with Key-Up/Mouse-Up Headroom, Hung-Window Frosting,
 * Win32 Shell Contracts (SPI_SETWORKAREA, Z-Order Bands, WS_EX_LAYERED,
 * RegisterShellHookWindow, GetAncestor, WM_DISPLAYCHANGE/WM_DEVICECHANGE),
 * and Registry Change Notification + LastKnownGood ControlSet.
 * ============================================================================ */

#define M67_GDI_MAX_HANDLES          1024U
#define M67_GDI_HANDLE_BASE          0x67000000ULL
#define M67_GDI_BATCH_MAX_OPS        64U

#define M67_USER_MAX_WINDOWS         128U
#define M67_USER_MAX_QUEUES          64U
#define M67_USER_QUEUE_CAP           64U
#define M67_USER_UP_HEADROOM         16U   /* Reserved strictly for KEYUP/MOUSEUP */
#define M67_USER_MAX_SHELL_HOOKS     8U
#define M67_REG_MAX_WATCHERS         16U

/* GDI Object Types */
#define M67_GDI_OBJ_FREE             0U
#define M67_GDI_OBJ_DC               1U
#define M67_GDI_OBJ_DIB              2U
#define M67_GDI_OBJ_RGN              3U
#define M67_GDI_OBJ_PEN              4U
#define M67_GDI_OBJ_BRUSH            5U
#define M67_GDI_OBJ_FONT             6U
#define M67_GDI_OBJ_PALETTE          7U

/* Client-side GDI Batch Op Codes */
#define M67_BATCH_SET_TEXT_COLOR     1U
#define M67_BATCH_SET_BK_COLOR       2U
#define M67_BATCH_SET_BK_MODE        3U
#define M67_BATCH_SET_ROP2           4U
#define M67_BATCH_FILL_RECT          5U
#define M67_BATCH_DRAW_LINE          6U

/* Window Z-Order Bands */
#define M67_ZBAND_BOTTOM             0U   /* HWND_BOTTOM: wallpaper / desktop widgets */
#define M67_ZBAND_NORMAL             1U   /* Standard application windows */
#define M67_ZBAND_TOPMOST            2U   /* WS_EX_TOPMOST: panels / launchers / popups */

/* Win32 Style / ExStyle Flags */
#define M67_WS_CAPTION               0x00C00000U
#define M67_WS_VISIBLE               0x10000000U
#define M67_WS_CHILD                 0x40000000U
#define M67_WS_EX_TOPMOST            0x00000008U
#define M67_WS_EX_TOOLWINDOW         0x00000080U
#define M67_WS_EX_LAYERED            0x00080000U
#define M67_WS_EX_NOACTIVATE         0x08000000U

/* Layered Window Flags */
#define M67_LWA_COLORKEY             0x00000001U
#define M67_LWA_ALPHA                0x00000002U
#define M67_ULW_COLORKEY             0x00000001U
#define M67_ULW_ALPHA                0x00000002U
#define M67_AC_SRC_OVER              0x00U
#define M67_AC_SRC_ALPHA             0x01U

/* GetAncestor Flags */
#define M67_GA_PARENT                1U
#define M67_GA_ROOT                  2U
#define M67_GA_ROOTOWNER             3U

/* Shell Hook Notifications */
#define M67_WM_SHELLHOOK             0xC001U
#define M67_HSHELL_WINDOWCREATED     1U
#define M67_HSHELL_WINDOWDESTROYED   2U
#define M67_HSHELL_WINDOWACTIVATED   4U
#define M67_HSHELL_REDRAW            6U

/* Broadcast & Input Messages */
#define M67_WM_SETTINGCHANGE         0x001AU
#define M67_WM_DISPLAYCHANGE         0x007EU
#define M67_WM_KEYDOWN               0x0100U
#define M67_WM_KEYUP                 0x0101U
#define M67_WM_SYSKEYDOWN            0x0104U
#define M67_WM_SYSKEYUP              0x0105U
#define M67_WM_LBUTTONDOWN           0x0201U
#define M67_WM_LBUTTONUP             0x0202U
#define M67_WM_RBUTTONDOWN           0x0204U
#define M67_WM_RBUTTONUP             0x0205U
#define M67_WM_MBUTTONDOWN           0x0207U
#define M67_WM_MBUTTONUP             0x0208U
#define M67_WM_DEVICECHANGE          0x0219U
#define M67_DBT_DEVNODES_CHANGED     0x0007U

/* NT Status fallbacks for host builds */
#ifndef STATUS_TIMEOUT
#define STATUS_TIMEOUT               ((NTSTATUS)0x00000102L)
#endif
#ifndef STATUS_ACCESS_DENIED
#define STATUS_ACCESS_DENIED         ((NTSTATUS)0xC0000022L)
#endif

typedef struct _M67_RECT {
    int32_t Left;
    int32_t Top;
    int32_t Right;
    int32_t Bottom;
} M67_RECT;

typedef struct _M67_GDI_BATCH_OP {
    uint32_t OpCode;
    uint32_t Pad;
    uint64_t Hdc;
    int32_t  P0;
    int32_t  P1;
    int32_t  P2;
    int32_t  P3;
    uint32_t Color;
    uint32_t Flags;
} M67_GDI_BATCH_OP;

typedef struct _M67_DIB_CREATE_REQ {
    int32_t  Width;
    int32_t  Height;
    uint32_t BitCount;
    uint32_t Flags;
    uint64_t OutHandle;
    uint64_t OutBitsPtr;
    uint32_t OutStride;
    uint32_t OutSizeBytes;
} M67_DIB_CREATE_REQ;

typedef struct _M67_WND_CREATE_REQ {
    uint64_t ParentHwnd;
    uint64_t OwnerHwnd;
    uint32_t Style;
    uint32_t ExStyle;
    int32_t  X;
    int32_t  Y;
    int32_t  Width;
    int32_t  Height;
    uint32_t OwnerTid;
    uint32_t Pad;
    char     Title[64];
    uint64_t OutHwnd;
} M67_WND_CREATE_REQ;

typedef struct _M67_LAYERED_REQ {
    uint64_t Hwnd;
    uint32_t ColorKey;
    uint8_t  Alpha;
    uint8_t  BlendOp;
    uint8_t  AlphaFormat;
    uint8_t  Reserved;
    uint32_t Flags;
    uint32_t SrcStride;
    uint64_t SrcArgbPtr;   /* Optional user/kernel ARGB32 source buffer */
    int32_t  Width;
    int32_t  Height;
} M67_LAYERED_REQ;

typedef struct _M67_MSG {
    uint64_t Hwnd;
    uint32_t Message;
    uint32_t Pad;
    uint64_t WParam;
    uint64_t LParam;
} M67_MSG;

typedef struct _M67_SEND_TIMEOUT_REQ {
    uint64_t Hwnd;
    uint32_t Message;
    uint32_t TimeoutMs;
    uint64_t WParam;
    uint64_t LParam;
    uint64_t OutResult;
} M67_SEND_TIMEOUT_REQ;

typedef struct _M67_WIN32K_STATS {
    uint32_t ActiveGdiHandles;
    uint32_t PeakGdiHandles;
    uint32_t ActiveDibs;
    uint32_t CrossProcessDenied;
    uint32_t BatchFlushes;
    uint32_t BatchedOpsExecuted;
    uint32_t ActiveWindows;
    uint32_t RegisteredShellHooks;
    uint32_t ShellEventsDelivered;
    uint32_t LayeredComposites;
    uint32_t OpaqueFastPathBlits;
    uint32_t QueueNormalDrops;
    uint32_t QueueUpPreserved;
    uint32_t HungWindowsFrosted;
    uint32_t CrossThreadAttaches;
    uint32_t DisplayChangeBroadcasts;
    uint32_t DeviceChangeBroadcasts;
    uint32_t RegNotifyWakeups;
    M67_RECT WorkArea;
    int32_t  ScreenWidth;
    int32_t  ScreenHeight;
    uint32_t CurrentControlSet;
    uint32_t LastKnownGoodSet;
} M67_WIN32K_STATS;

/* ============================================================================
 * Public M67 API (Kernel + Host ASan/UBSan)
 * ============================================================================ */
void     M67Initialize(int32_t screen_w, int32_t screen_h);

/* Scalable GDI Handle Table & Per-Process Ownership */
NTSTATUS Gdi67CreateObject(uint32_t pid, uint32_t obj_type, uint64_t *out_handle);
NTSTATUS Gdi67ValidateHandle(uint32_t pid, uint64_t handle, uint32_t expected_type);
NTSTATUS Gdi67DeleteObject(uint32_t pid, uint64_t handle);
NTSTATUS Gdi67CreateDibSection(uint32_t pid, int32_t width, int32_t height, uint32_t bpp,
                               uint64_t *out_handle, void **out_bits, uint32_t *out_stride,
                               uint32_t *out_bytes);
uint32_t Gdi67CleanupProcess(uint32_t pid);

/* Client-Side GDI Batching & Integer DIB Engine */
NTSTATUS Gdi67ExecuteBatch(uint32_t pid, const M67_GDI_BATCH_OP *ops, uint32_t count,
                           uint32_t *out_executed);
void     Gdi67FillRectTopLeft(uint32_t *dst, int32_t dst_w, int32_t dst_h,
                              const M67_RECT *rc, uint32_t argb);
uint32_t Gdi67DrawLineGIQ(uint32_t *dst, int32_t dst_w, int32_t dst_h,
                          int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t argb);
void     Gdi67CompositeArgbOver(uint32_t *dst, int32_t dst_w, int32_t dst_h,
                                const uint32_t *src, int32_t src_w, int32_t src_h,
                                int32_t dst_x, int32_t dst_y,
                                uint8_t const_alpha, BOOLEAN per_pixel_alpha,
                                BOOLEAN use_colorkey, uint32_t colorkey);

/* Per-Thread Input Queues, Headroom, AttachThreadInput & Hung Windows */
NTSTATUS User67PostThreadMsg(uint32_t tid, const M67_MSG *msg);
NTSTATUS User67PeekThreadMsg(uint32_t tid, M67_MSG *out_msg, BOOLEAN remove);
NTSTATUS User67AttachThreadInput(uint32_t tid_attach, uint32_t tid_target, BOOLEAN attach);
BOOLEAN  User67AreThreadsAttached(uint32_t tid_a, uint32_t tid_b);
NTSTATUS User67MarkThreadHung(uint32_t tid, BOOLEAN hung);
BOOLEAN  User67IsWindowHung(uint64_t hwnd);
NTSTATUS User67SendMessageTimeout(uint64_t hwnd, uint32_t msg, uint64_t wp, uint64_t lp,
                                  uint32_t timeout_ms, uint64_t *out_res);

/* Shell Contracts: Windows, Z-Bands, Work Area, Layered Alpha, Shell Hooks */
NTSTATUS User67CreateWindow(uint32_t pid, uint32_t tid, const M67_WND_CREATE_REQ *req,
                            uint64_t *out_hwnd);
NTSTATUS User67DestroyWindow(uint32_t pid, uint64_t hwnd);
uint32_t User67CleanupThread(uint32_t tid);
uint32_t User67CleanupProcess(uint32_t pid);
uint64_t User67GetAncestor(uint64_t hwnd, uint32_t ga_flags);
NTSTATUS User67SetWorkArea(const M67_RECT *rc, BOOLEAN broadcast_change);
void     User67GetWorkArea(M67_RECT *out_rc);
NTSTATUS User67ComputeMaximizedRect(uint64_t hwnd, M67_RECT *out_rc);
NTSTATUS User67ClickWindow(uint64_t hwnd);
uint64_t User67GetForegroundWindow(void);
NTSTATUS User67SetForegroundWindow(uint64_t hwnd);
uint32_t User67GetWindowZBand(uint64_t hwnd);
uint32_t User67EnumTaskbarWindows(uint64_t *out_hwnds, uint32_t cap);
NTSTATUS User67SetLayeredAttributes(uint32_t pid, uint64_t hwnd, uint32_t colorkey,
                                    uint8_t alpha, uint32_t flags);
NTSTATUS User67UpdateLayeredWindow(uint32_t pid, const M67_LAYERED_REQ *req,
                                   uint32_t *target_fb, int32_t fb_w, int32_t fb_h);
NTSTATUS User67RegisterShellHookWindow(uint64_t hwnd);
NTSTATUS User67DeregisterShellHookWindow(uint64_t hwnd);
void     User67BroadcastDisplayChange(int32_t new_w, int32_t new_h, uint32_t bpp);
void     User67BroadcastDeviceChange(uint32_t event_code);

/* Registry Change Notification & LastKnownGood ControlSet */
NTSTATUS Cm67RegisterNotify(const char *key_path, uint32_t tid);
uint32_t Cm67SignalKeyChange(const char *key_path);
BOOLEAN  Cm67ConsumeNotify(uint32_t tid);
void     Cm67SetControlSetState(uint32_t current_set, uint32_t lkg_set, BOOLEAN boot_ok);
uint32_t Cm67RollbackToLkg(void);

/* Diagnostics */
void     M67GetStats(M67_WIN32K_STATS *out);
#ifndef APEX_HOST_BUILD
void     M67DumpStats(void);
BOOLEAN  M67RunKernelSelftest(void);
#endif

#endif /* APEX_M67_H */
