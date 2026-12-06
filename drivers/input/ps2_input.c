#include "apex_types.h"
#include "apex_hal.h"
#include "apex_io.h"
#include "apex_win32k.h"

#define PS2_DATA_PORT   0x60U
#define PS2_STATUS_PORT 0x64U
#define PS2_CMD_PORT    0x64U
#define PS2_KEY_Q_CAP   32U

typedef struct _PS2_KEY_EVT {
    ULONG Vk;
    ULONG Scancode;
    char  Ascii;
    char  Pad[3];
} PS2_KEY_EVT;

static INPUT_STATE        g_Input;
static LONG               g_ScreenW = 800;
static LONG               g_ScreenH = 600;
static uint8_t            g_MouseCycle = 0;
static int8_t             g_MousePacket[3];
static volatile ULONG     g_KeyHead = 0;
static volatile ULONG     g_KeyTail = 0;
static volatile ULONG     g_KeyCount = 0;
static PS2_KEY_EVT        g_KeyQueue[PS2_KEY_Q_CAP];

static const char g_ScancodeTable[128] = {
    0,  27, '1','2','3','4','5','6','7','8','9','0','-','=', '\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n', 0,
    'a','s','d','f','g','h','j','k','l',';','\'','`', 0, '\\',
    'z','x','c','v','b','n','m',',','.','/', 0, '*', 0, ' '
};

static ULONG scancode_to_vk(uint8_t sc, char ascii) {
    if (sc == 0x01U) return 0x1BU; /* VK_ESCAPE */
    if (sc == 0x1CU) return 0x0DU; /* VK_RETURN */
    if (sc == 0x0EU) return 0x08U; /* VK_BACK */
    if (sc == 0x0FU) return 0x09U; /* VK_TAB */
    if (sc == 0x39U) return 0x20U; /* VK_SPACE */
    if (ascii >= 'a' && ascii <= 'z') return (ULONG)(ascii - ('a' - 'A'));
    if (ascii >= '0' && ascii <= '9') return (ULONG)ascii;
    return (ULONG)(uint8_t)ascii;
}

static void ps2_wait_write(void) {
    for (ULONG i = 0; i < 100000U; ++i) {
        if ((HalInByte(PS2_STATUS_PORT) & 0x02U) == 0) return;
    }
}

static void ps2_wait_read(void) {
    for (ULONG i = 0; i < 100000U; ++i) {
        if ((HalInByte(PS2_STATUS_PORT) & 0x01U) != 0) return;
    }
}

static void ps2_mouse_write(uint8_t cmd) {
    ps2_wait_write();
    HalOutByte(PS2_CMD_PORT, 0xD4);
    ps2_wait_write();
    HalOutByte(PS2_DATA_PORT, cmd);
}

void Ps2FlushKeyQueue(void) {
    g_KeyHead = 0;
    g_KeyTail = 0;
    g_KeyCount = 0;
    g_Input.KeyPending = FALSE;
    g_Input.LastKeyAscii = 0;
}

void Ps2InitializeInput(ULONG screen_w, ULONG screen_h) {
    g_ScreenW = (LONG)screen_w;
    g_ScreenH = (LONG)screen_h;
    g_Input.MouseX       = g_ScreenW / 2;
    g_Input.MouseY       = g_ScreenH / 2;
    g_Input.MouseButtons = 0;
    g_Input.LastKeyAscii = 0;
    g_Input.KeyPending   = FALSE;
    g_MouseCycle         = 0;
    Ps2FlushKeyQueue();

    /* Enable first PS/2 keyboard port and auxiliary PS/2 mouse port */
    ps2_wait_write();
    HalOutByte(PS2_CMD_PORT, 0xAE);
    ps2_wait_write();
    HalOutByte(PS2_CMD_PORT, 0xA8);

    /* Enable IRQ1 (keyboard) & IRQ12 (mouse) in controller command byte */
    ps2_wait_write();
    HalOutByte(PS2_CMD_PORT, 0x20);
    ps2_wait_read();
    uint8_t status = (uint8_t)((HalInByte(PS2_DATA_PORT) | 0x03U) & ~0x30U);
    ps2_wait_write();
    HalOutByte(PS2_CMD_PORT, 0x60);
    ps2_wait_write();
    HalOutByte(PS2_DATA_PORT, status);

    /* Set mouse defaults and enable packet streaming */
    ps2_mouse_write(0xF6); ps2_wait_read(); (void)HalInByte(PS2_DATA_PORT);
    ps2_mouse_write(0xF4); ps2_wait_read(); (void)HalInByte(PS2_DATA_PORT);

    /* Drain any stale controller output bytes */
    for (ULONG d = 0; d < 32U; ++d) {
        if ((HalInByte(PS2_STATUS_PORT) & 0x01U) == 0) break;
        (void)HalInByte(PS2_DATA_PORT);
    }

    HalEnableSystemInterrupt(1);  /* IRQ1: Keyboard */
    HalEnableSystemInterrupt(12); /* IRQ12: Mouse */

    PDRIVER_OBJECT drv = IoCreateDriver("i8042prt.sys");
    if (drv) {
        PDEVICE_OBJECT dev = NULL;
        IoCreateDevice(drv, 0, "\\Device\\KeyboardClass0", DO_BUFFERED_IO, &dev);
        IoCreateDevice(drv, 0, "\\Device\\PointerClass0",  DO_BUFFERED_IO, &dev);
    }
}

void Ps2HandleKeyboardIrq(void) {
    uint8_t st = HalInByte(PS2_STATUS_PORT);
    if ((st & 0x01U) == 0) return;
    if ((st & 0x20U) != 0) return; /* Auxiliary mouse byte */
    uint8_t sc = HalInByte(PS2_DATA_PORT);
    if ((sc & 0x80U) == 0 && sc < 128U) {
        char ch = g_ScancodeTable[sc];
        ULONG vk = scancode_to_vk(sc, ch);
        if (ch != 0) {
            g_Input.LastKeyAscii = ch;
            g_Input.KeyPending   = TRUE;
        }
        if (vk != 0 && g_KeyCount < PS2_KEY_Q_CAP) {
            ULONG t = g_KeyTail;
            g_KeyQueue[t].Vk       = vk;
            g_KeyQueue[t].Scancode = (ULONG)sc;
            g_KeyQueue[t].Ascii    = (sc == 0x1CU) ? '\r' : ch;
            g_KeyTail  = (t + 1U) % PS2_KEY_Q_CAP;
            g_KeyCount = g_KeyCount + 1U;
        }
    }
}

BOOLEAN Ps2PopKeyEvent(ULONG *out_vk, ULONG *out_scancode, char *out_ascii) {
    if (g_KeyCount == 0) return FALSE;
    ULONG h = g_KeyHead;
    if (out_vk)       *out_vk       = g_KeyQueue[h].Vk;
    if (out_scancode) *out_scancode = g_KeyQueue[h].Scancode;
    if (out_ascii)    *out_ascii    = g_KeyQueue[h].Ascii;
    g_KeyHead  = (h + 1U) % PS2_KEY_Q_CAP;
    g_KeyCount = g_KeyCount - 1U;
    return TRUE;
}

void Ps2HandleMouseIrq(void) {
    uint8_t data = HalInByte(PS2_DATA_PORT);
    if (g_MouseCycle == 0 && (data & 0x08U) == 0) {
        return; /* Sync bit check */
    }
    g_MousePacket[g_MouseCycle++] = (int8_t)data;
    if (g_MouseCycle == 3) {
        g_MouseCycle = 0;
        g_Input.MouseButtons = (UCHAR)(g_MousePacket[0] & 0x07U);
        g_Input.MouseX += (LONG)g_MousePacket[1];
        g_Input.MouseY -= (LONG)g_MousePacket[2];

        if (g_Input.MouseX < 0) g_Input.MouseX = 0;
        if (g_Input.MouseY < 0) g_Input.MouseY = 0;
        if (g_Input.MouseX >= g_ScreenW) g_Input.MouseX = g_ScreenW - 1;
        if (g_Input.MouseY >= g_ScreenH) g_Input.MouseY = g_ScreenH - 1;
    }
}

PINPUT_STATE Ps2GetInputState(void) {
    return &g_Input;
}
