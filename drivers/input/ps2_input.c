#include "apex_types.h"
#include "apex_hal.h"
#include "apex_io.h"
#include "apex_win32k.h"

#define PS2_DATA_PORT   0x60U
#define PS2_STATUS_PORT 0x64U
#define PS2_CMD_PORT    0x64U

static INPUT_STATE g_Input;
static LONG        g_ScreenW = 800;
static LONG        g_ScreenH = 600;
static uint8_t     g_MouseCycle = 0;
static int8_t      g_MousePacket[3];

static const char g_ScancodeTable[128] = {
    0,  27, '1','2','3','4','5','6','7','8','9','0','-','=', '\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n', 0,
    'a','s','d','f','g','h','j','k','l',';','\'','`', 0, '\\',
    'z','x','c','v','b','n','m',',','.','/', 0, '*', 0, ' '
};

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

void Ps2InitializeInput(ULONG screen_w, ULONG screen_h) {
    g_ScreenW = (LONG)screen_w;
    g_ScreenH = (LONG)screen_h;
    g_Input.MouseX       = g_ScreenW / 2;
    g_Input.MouseY       = g_ScreenH / 2;
    g_Input.MouseButtons = 0;
    g_Input.LastKeyAscii = 0;
    g_Input.KeyPending   = FALSE;
    g_MouseCycle         = 0;

    /* Enable auxiliary PS/2 mouse device */
    ps2_wait_write();
    HalOutByte(PS2_CMD_PORT, 0xA8);

    /* Enable IRQ12 in controller command byte */
    ps2_wait_write();
    HalOutByte(PS2_CMD_PORT, 0x20);
    ps2_wait_read();
    uint8_t status = (uint8_t)((HalInByte(PS2_DATA_PORT) | 0x02U) & ~0x20U);
    ps2_wait_write();
    HalOutByte(PS2_CMD_PORT, 0x60);
    ps2_wait_write();
    HalOutByte(PS2_DATA_PORT, status);

    /* Set defaults and enable packet streaming */
    ps2_mouse_write(0xF6); ps2_wait_read(); (void)HalInByte(PS2_DATA_PORT);
    ps2_mouse_write(0xF4); ps2_wait_read(); (void)HalInByte(PS2_DATA_PORT);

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
    uint8_t sc = HalInByte(PS2_DATA_PORT);
    if ((sc & 0x80U) == 0 && sc < 128U) {
        char ch = g_ScancodeTable[sc];
        if (ch != 0) {
            g_Input.LastKeyAscii = ch;
            g_Input.KeyPending   = TRUE;
        }
    }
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
