#ifndef APEX_WIN32K_H
#define APEX_WIN32K_H

#include "apex_types.h"

/* Shadow SSDT (Table 1) Syscall Ordinals */
#define SYSCALL_USER_CREATE_WINDOW   0x1000U
#define SYSCALL_USER_DESTROY_WINDOW  0x1001U
#define SYSCALL_USER_POST_MESSAGE    0x1002U
#define SYSCALL_USER_GET_MESSAGE     0x1003U
#define SYSCALL_GDI_PAT_BLT          0x1004U
#define SYSCALL_GDI_TEXT_OUT         0x1005U

/* Window Messages */
#define WM_NULL                      0x0000U
#define WM_CREATE                    0x0001U
#define WM_DESTROY                   0x0002U
#define WM_SETFOCUS                  0x0007U
#define WM_KILLFOCUS                 0x0008U
#define WM_PAINT                     0x000FU
#define WM_CLOSE                     0x0010U
#define WM_KEYDOWN                   0x0100U
#define WM_TIMER                     0x0113U
#define WM_MOUSEMOVE                 0x0200U
#define WM_LBUTTONDOWN               0x0201U
#define WM_LBUTTONUP                 0x0202U
#define WM_RBUTTONDOWN               0x0204U
#define WM_RBUTTONUP                 0x0205U

#define MK_LBUTTON                   0x0001U
#define MK_RBUTTON                   0x0002U
#define MK_MBUTTON                   0x0010U

/* Window Style Flags */
#define WS_VISIBLE                   0x10000000U
#define WS_CAPTION                   0x00C00000U
#define WS_BORDER                    0x00800000U

typedef ULONG HWND;
typedef ULONG HWINSTA;
typedef ULONG HDESK;

typedef struct _MSG {
    HWND  Hwnd;
    ULONG Message;
    ULONG WParam;
    ULONG LParam;
    ULONG Time;
} MSG, *PMSG;

typedef enum _VIDEO_BACKEND_TYPE {
    VideoBackendNone        = 0,
    VideoBackendBga         = 1,
    VideoBackendVirtioGpu2d = 2,
    VideoBackendUefiGop     = 3
} VIDEO_BACKEND_TYPE;

#define VIDEO_VIRTIO_AUTO 0U
#define VIDEO_VIRTIO_FAIL 1U
#define VIDEO_VIRTIO_OFF  2U

typedef struct _VIDEO_MODE_INFO {
    ULONG              Width;
    ULONG              Height;
    ULONG              PitchBytes;
    ULONG              Bpp;
    uint64_t           PhysBase;
    uint32_t          *Framebuffer;
    BOOLEAN            HardwareBacked;
    VIDEO_BACKEND_TYPE Backend;
} VIDEO_MODE_INFO, *PVIDEO_MODE_INFO;

/* Video Miniport (Virtio-GPU 2D with BGA / VBE fallback) */
NTSTATUS         VideoMiniportInitialize(ULONG width, ULONG height);
NTSTATUS         VideoSetMode(ULONG width, ULONG height);
NTSTATUS         VirtioGpuSetMode(ULONG width, ULONG height, PVIDEO_MODE_INFO out_mode);
PVIDEO_MODE_INFO VideoGetModeInfo(void);
void             VideoPresentRect(LONG x, LONG y, LONG w, LONG h);
void             VideoPresentFull(void);
void             VideoSetVirtioGpuMode(ULONG mode);
ULONG            VideoGetVirtioGpuMode(void);
PCSTR            VideoGetFallbackReason(void);
NTSTATUS         VirtioGpuInitialize(ULONG width, ULONG height, PVIDEO_MODE_INFO out_mode, BOOLEAN *out_init_failed);
void             VirtioGpuPresentRect(LONG x, LONG y, LONG w, LONG h);
BOOLEAN          VirtioGpuIsActive(void);
ULONG            VirtioGpuGetFlushCount(void);
void             VirtioGpuGetPciLocation(uint8_t *out_bus, uint8_t *out_dev, uint8_t *out_func);

/* PS/2 Keyboard & Mouse Input Driver */
#define PS2_MOD_SHIFT  0x01U
#define PS2_MOD_CTRL   0x02U
#define PS2_MOD_ALT    0x04U
#define PS2_MOD_SUPER  0x08U
#define PS2_MOD_CAPS   0x10U

typedef struct _INPUT_STATE {
    LONG    MouseX;
    LONG    MouseY;
    UCHAR   MouseButtons;
    char    LastKeyAscii;
    BOOLEAN KeyPending;
    UCHAR   Modifiers;
} INPUT_STATE, *PINPUT_STATE;

void         Ps2InitializeInput(ULONG screen_w, ULONG screen_h);
void         Ps2HandleKeyboardIrq(void);
void         Ps2HandleMouseIrq(void);
PINPUT_STATE Ps2GetInputState(void);
BOOLEAN      Ps2PopKeyEvent(ULONG *out_vk, ULONG *out_scancode, char *out_ascii);
BOOLEAN      Ps2PopKeyEventEx(ULONG *out_vk, ULONG *out_scancode, char *out_ascii, UCHAR *out_mods);
UCHAR        Ps2GetModifiers(void);
BOOLEAN      Ps2HasSecureAttention(void);
BOOLEAN      Ps2ConsumeSecureAttention(void);
BOOLEAN      Ps2PopLegacyAppKey(char *out_ascii, BOOLEAN *out_close);
void         Ps2FlushKeyQueue(void);
BOOLEAN      Ps2PopMouseEvent(LONG *out_x, LONG *out_y, UCHAR *out_buttons, UCHAR *out_changed);
ULONG        Ps2PeekNextInputKind(void);
void         Ps2FlushMouseQueue(void);
void         Ps2ResetMousePosition(LONG x, LONG y);
void         Ps2SetScreenBounds(ULONG screen_w, ULONG screen_h);
void         Ps2InjectKeyEvent(ULONG vk, ULONG scancode, char ascii, UCHAR mods);
void         Ps2InjectMouseDelta(LONG dx, LONG dy, UCHAR buttons);

/* Kernel Graphics Engine & Interactive Window Manager (Phase 9) */
#define HIT_NONE        0
#define HIT_CLIENT      1
#define HIT_TITLEBAR    2
#define HIT_CLOSE_BTN   3

NTSTATUS Win32kInitialize(void);
HWND     Win32kCreateWindow(PCSTR title, LONG x, LONG y, LONG w, LONG h, ULONG style);
void     Win32kDestroyWindow(HWND hwnd);
void     Win32kSetWindowTextLines(HWND hwnd, PCSTR l1, PCSTR l2, PCSTR l3);
void     Win32kMoveWindow(HWND hwnd, LONG new_x, LONG new_y);
void     Win32kBringToFront(HWND hwnd);
HWND     Win32kHitTest(LONG mx, LONG my, int *out_region, LONG *out_rel_x, LONG *out_rel_y);
HWND     Win32kCycleActiveWindow(void);
void     Win32kSetStartMenuOpen(BOOLEAN open);
BOOLEAN  Win32kIsStartMenuOpen(void);
void     Win32kSetContextMenu(BOOLEAN open, LONG x, LONG y);
BOOLEAN  Win32kIsContextMenuOpen(void);
BOOLEAN  Win32kGetContextMenuRect(LONG *out_x, LONG *out_y, LONG *out_w, LONG *out_h);
void     Win32kPostMessage(HWND hwnd, ULONG msg, ULONG wparam, ULONG lparam);
BOOLEAN  Win32kPeekMessage(PMSG out_msg);
void     Win32kCompositeDesktop(void);
void     Win32kDumpState(void);
ULONG    Win32kGetActiveWindowCount(void);
BOOLEAN  Win32kGetWindowClientRect(HWND hwnd, LONG *out_x, LONG *out_y, LONG *out_w, LONG *out_h);
BOOLEAN  Win32kGetWindowOuterRect(HWND hwnd, LONG *out_x, LONG *out_y, LONG *out_w, LONG *out_h);
ULONG    Win32kGetWindowZOrder(HWND hwnd);
HWND     Win32kGetActiveWindow(void);
void     Win32kSetActiveWindow(HWND hwnd);
HWND     Win32kGetTopmostWindow(void);
BOOLEAN  Win32kIsPointOccluded(HWND hwnd, LONG sx, LONG sy);
void     Win32kFillRectClipped(HWND hwnd, LONG sx, LONG sy, LONG sw, LONG sh, uint32_t argb);
void     Win32kDrawTextClipped(HWND hwnd, LONG sx, LONG sy, PCSTR text, uint32_t fg_argb, uint32_t bg_argb);
void     Win32kDrawTextRectClipped(HWND hwnd, LONG clip_x0, LONG clip_y0, LONG clip_x1, LONG clip_y1,
                                   LONG sx, LONG sy, PCSTR text, uint32_t fg_argb, uint32_t bg_argb);
void     Win32kBlitBufferClipped(HWND hwnd, LONG dst_sx, LONG dst_sy, LONG w, LONG h,
                                 const uint32_t *src_pixels, LONG src_w, LONG src_h,
                                 BOOLEAN src_bottom_up, LONG src_x, LONG src_y, uint32_t rop);
void     Win32kResetMessageQueue(void);

/* Eng* 2D Software Rasterizer */
void      EngFillRect(LONG x, LONG y, LONG w, LONG h, uint32_t argb);
void      EngDrawRect(LONG x, LONG y, LONG w, LONG h, uint32_t argb);
void      EngDrawText(LONG x, LONG y, PCSTR text, uint32_t fg_argb, uint32_t bg_argb);
uint32_t *EngBeginFrame(void);
void      EngPresentFrame(uint32_t *saved_hw_fb);
BOOLEAN   EngUpdateCursorOverlay(LONG prev_mx, LONG prev_my, LONG mx, LONG my, uint32_t accent);

/* Desktop Shell & Service Control Manager */
typedef NTSTATUS (*APEX_SHELL_LAUNCH_FN)(PCSTR path, NTSTATUS *out_exit, BOOLEAN *out_clean);
void     ScmInitializeServices(void);
void     ScmDumpServices(void);
void     ShellRegisterExternalLauncher(APEX_SHELL_LAUNCH_FN fn);
NTSTATUS ShellLaunchExternalApp(PCSTR path, NTSTATUS *out_exit, BOOLEAN *out_clean);
BOOLEAN  ShellGetLastExitClean(void);
void     ShellSetReleaseMode(BOOLEAN release_mode);
BOOLEAN  ShellIsReleaseMode(void);
void     ShellSetRuntimeMissingCount(ULONG missing_count);
ULONG    ShellGetRuntimeMissingCount(void);
void     ShellRunInteractiveDesktop(void);

#endif /* APEX_WIN32K_H */
