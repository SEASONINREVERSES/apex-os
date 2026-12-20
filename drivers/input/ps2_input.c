#include "apex_types.h"
#include "apex_hal.h"
#include "apex_io.h"
#include "apex_win32k.h"

#define PS2_DATA_PORT   0x60U
#define PS2_STATUS_PORT 0x64U
#define PS2_CMD_PORT    0x64U
#define PS2_KEY_Q_CAP   32U
#define PS2_MOUSE_Q_CAP 64U

#define RAW_MOD_LSHIFT  0x0001U
#define RAW_MOD_RSHIFT  0x0002U
#define RAW_MOD_LCTRL   0x0004U
#define RAW_MOD_RCTRL   0x0008U
#define RAW_MOD_LALT    0x0010U
#define RAW_MOD_RALT    0x0020U
#define RAW_MOD_LSUPER  0x0040U
#define RAW_MOD_RSUPER  0x0080U
#define RAW_MOD_CAPSHLD 0x0100U

typedef struct _PS2_KEY_EVT {
    ULONG Vk;
    ULONG Scancode;
    ULONG Seq;
    char  Ascii;
    UCHAR Modifiers;
    char  Pad[2];
} PS2_KEY_EVT;

typedef struct _PS2_MOUSE_EVT {
    LONG  X;
    LONG  Y;
    ULONG Seq;
    UCHAR Buttons;
    UCHAR Changed;
    UCHAR Pad[2];
} PS2_MOUSE_EVT;

static INPUT_STATE        g_Input;
static LONG               g_ScreenW = 800;
static LONG               g_ScreenH = 600;
static uint8_t            g_MouseCycle = 0;
static BOOLEAN            g_KeyExtPrefix = FALSE;
static uint16_t           g_ModRaw = 0;
static UCHAR              g_Modifiers = 0;
static BOOLEAN            g_CapsLock = FALSE;
static volatile BOOLEAN   g_SecureAttentionPending = FALSE;
static uint8_t            g_MousePacket[3];
static volatile ULONG     g_KeyHead = 0;
static volatile ULONG     g_KeyTail = 0;
static volatile ULONG     g_KeyCount = 0;
static PS2_KEY_EVT        g_KeyQueue[PS2_KEY_Q_CAP];
static volatile ULONG     g_MouseHead = 0;
static volatile ULONG     g_MouseTail = 0;
static volatile ULONG     g_MouseCount = 0;
static PS2_MOUSE_EVT      g_MouseQueue[PS2_MOUSE_Q_CAP];
static volatile ULONG     g_InputSeq = 0;

static inline uintptr_t ps2_irq_save(void) {
    uintptr_t flags;
    __asm__ __volatile__ ("pushf\n\tpop %0\n\tcli" : "=r"(flags) :: "memory");
    return flags;
}

static inline void ps2_irq_restore(uintptr_t flags) {
    __asm__ __volatile__ ("push %0\n\tpopf" :: "r"(flags) : "memory", "cc");
}

static void ps2_recompute_modifiers(void) {
    UCHAR m = 0U;
    if ((g_ModRaw & (RAW_MOD_LSHIFT | RAW_MOD_RSHIFT)) != 0U) m |= PS2_MOD_SHIFT;
    if ((g_ModRaw & (RAW_MOD_LCTRL  | RAW_MOD_RCTRL))  != 0U) m |= PS2_MOD_CTRL;
    if ((g_ModRaw & (RAW_MOD_LALT   | RAW_MOD_RALT))   != 0U) m |= PS2_MOD_ALT;
    if ((g_ModRaw & (RAW_MOD_LSUPER | RAW_MOD_RSUPER)) != 0U) m |= PS2_MOD_SUPER;
    if (g_CapsLock)                                           m |= PS2_MOD_CAPS;
    g_Modifiers = m;
    g_Input.Modifiers = m;
}

static void ps2_enqueue_key(ULONG vk, ULONG scancode, char ascii, UCHAR mods) {
    if (vk == 0U || g_KeyCount >= PS2_KEY_Q_CAP) return;
    ULONG t = g_KeyTail;
    g_InputSeq = g_InputSeq + 1U;
    g_KeyQueue[t].Vk        = vk;
    g_KeyQueue[t].Scancode  = scancode;
    g_KeyQueue[t].Seq       = g_InputSeq;
    g_KeyQueue[t].Ascii     = ascii;
    g_KeyQueue[t].Modifiers = mods;
    g_KeyQueue[t].Pad[0]    = 0;
    g_KeyQueue[t].Pad[1]    = 0;
    g_KeyTail  = (t + 1U) % PS2_KEY_Q_CAP;
    g_KeyCount = g_KeyCount + 1U;
}

static const char g_ScancodeTable[128] = {
    0,  27, '1','2','3','4','5','6','7','8','9','0','-','=', '\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n', 0,
    'a','s','d','f','g','h','j','k','l',';','\'','`', 0, '\\',
    'z','x','c','v','b','n','m',',','.','/', 0, '*', 0, ' '
};

static const char g_ScancodeShiftTable[128] = {
    0,  27, '!','@','#','$','%','^','&','*','(',')','_','+', '\b',
    '\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n', 0,
    'A','S','D','F','G','H','J','K','L',':','"','~', 0, '|',
    'Z','X','C','V','B','N','M','<','>','?', 0, '*', 0, ' '
};

static ULONG scancode_to_vk(uint8_t sc, char base_ascii) {
    if (sc == 0x01U) return 0x1BU; /* VK_ESCAPE */
    if (sc == 0x1CU) return 0x0DU; /* VK_RETURN */
    if (sc == 0x0EU) return 0x08U; /* VK_BACK */
    if (sc == 0x0FU) return 0x09U; /* VK_TAB */
    if (sc == 0x39U) return 0x20U; /* VK_SPACE */
    if (sc >= 0x3BU && sc <= 0x44U) return 0x70U + (ULONG)(sc - 0x3BU); /* VK_F1..VK_F10 */
    if (sc == 0x57U) return 0x7AU; /* VK_F11 */
    if (sc == 0x58U) return 0x7BU; /* VK_F12 */
    if (base_ascii >= 'a' && base_ascii <= 'z') return (ULONG)(base_ascii - ('a' - 'A'));
    if (base_ascii >= '0' && base_ascii <= '9') return (ULONG)base_ascii;
    return (ULONG)(uint8_t)base_ascii;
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
    uintptr_t flags = ps2_irq_save();
    g_KeyHead = 0;
    g_KeyTail = 0;
    g_KeyCount = 0;
    g_Input.KeyPending = FALSE;
    g_Input.LastKeyAscii = 0;
    g_KeyExtPrefix = FALSE;
    ps2_irq_restore(flags);
}

void Ps2FlushMouseQueue(void) {
    uintptr_t flags = ps2_irq_save();
    g_MouseHead = 0;
    g_MouseTail = 0;
    g_MouseCount = 0;
    ps2_irq_restore(flags);
}

void Ps2ResetMousePosition(LONG x, LONG y) {
    uintptr_t flags = ps2_irq_save();
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (g_ScreenW > 0 && x >= g_ScreenW) x = g_ScreenW - 1;
    if (g_ScreenH > 0 && y >= g_ScreenH) y = g_ScreenH - 1;
    g_Input.MouseX = x;
    g_Input.MouseY = y;
    g_Input.MouseButtons = 0;
    g_MouseCycle = 0;
    g_MouseHead = 0;
    g_MouseTail = 0;
    g_MouseCount = 0;
    ps2_irq_restore(flags);
}

void Ps2InitializeInput(ULONG screen_w, ULONG screen_h) {
    g_ScreenW = (LONG)screen_w;
    g_ScreenH = (LONG)screen_h;
    g_Input.MouseX           = g_ScreenW / 2;
    g_Input.MouseY           = g_ScreenH / 2;
    g_Input.MouseButtons     = 0;
    g_Input.LastKeyAscii     = 0;
    g_Input.KeyPending       = FALSE;
    g_Input.Modifiers        = 0;
    g_ModRaw                 = 0;
    g_Modifiers              = 0;
    g_CapsLock               = FALSE;
    g_SecureAttentionPending = FALSE;
    g_MouseCycle             = 0;
    g_InputSeq               = 0;
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();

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
    /* Drain queued keyboard bytes in one IRQ so 0xE0 + scancode pairs never drop an edge */
    for (ULONG budget = 0; budget < 16U; ++budget) {
        uint8_t st = HalInByte(PS2_STATUS_PORT);
        if ((st & 0x01U) == 0U) break;
        if ((st & 0x20U) != 0U) break; /* Auxiliary mouse byte */
        uint8_t raw = HalInByte(PS2_DATA_PORT);
        if (raw == 0xE0U) {
            g_KeyExtPrefix = TRUE;
            continue;
        }
        if (raw == 0xE1U) {
            continue;
        }
        BOOLEAN ext = g_KeyExtPrefix;
        g_KeyExtPrefix = FALSE;
        BOOLEAN released = ((raw & 0x80U) != 0U);
        uint8_t sc = (uint8_t)(raw & 0x7FU);

        if (ext) {
            if (sc == 0x1DU) { /* Right Ctrl */
                if (released) g_ModRaw &= (uint16_t)~RAW_MOD_RCTRL;
                else          g_ModRaw |= RAW_MOD_RCTRL;
                ps2_recompute_modifiers();
                continue;
            }
            if (sc == 0x38U) { /* Right Alt (AltGr) */
                if (released) g_ModRaw &= (uint16_t)~RAW_MOD_RALT;
                else          g_ModRaw |= RAW_MOD_RALT;
                ps2_recompute_modifiers();
                continue;
            }
            if (sc == 0x5BU || sc == 0x5CU) { /* Left / Right Super (Win) */
                uint16_t bit = (sc == 0x5BU) ? RAW_MOD_LSUPER : RAW_MOD_RSUPER;
                BOOLEAN was_down = ((g_ModRaw & bit) != 0U);
                if (released) g_ModRaw &= (uint16_t)~bit;
                else          g_ModRaw |= bit;
                ps2_recompute_modifiers();
                if (!released && !was_down) {
                    ps2_enqueue_key(0x5BU, (ULONG)sc | 0x100U, 0, g_Modifiers);
                }
                continue;
            }
            if (released) {
                continue;
            }
            if (sc == 0x53U &&
                (g_Modifiers & (PS2_MOD_CTRL | PS2_MOD_ALT)) == (PS2_MOD_CTRL | PS2_MOD_ALT)) {
                g_SecureAttentionPending = TRUE;
                continue;
            }
            ULONG vk = 0U;
            switch (sc) {
                case 0x48U: vk = 0x26U; break; /* VK_UP */
                case 0x50U: vk = 0x28U; break; /* VK_DOWN */
                case 0x4BU: vk = 0x25U; break; /* VK_LEFT */
                case 0x4DU: vk = 0x27U; break; /* VK_RIGHT */
                case 0x47U: vk = 0x24U; break; /* VK_HOME */
                case 0x4FU: vk = 0x23U; break; /* VK_END */
                case 0x49U: vk = 0x21U; break; /* VK_PRIOR (PageUp) */
                case 0x51U: vk = 0x22U; break; /* VK_NEXT  (PageDown) */
                case 0x53U: vk = 0x2EU; break; /* VK_DELETE */
                case 0x5DU: vk = 0x5DU; break; /* VK_APPS (Context Menu key) */
                case 0x1CU: vk = 0x0DU; break; /* Numpad Enter */
                default:    vk = 0U;    break;
            }
            if (vk != 0U) {
                char ext_ch = (vk == 0x0DU && (g_Modifiers & (PS2_MOD_CTRL | PS2_MOD_ALT)) == 0U) ? '\r' : 0;
                ps2_enqueue_key(vk, (ULONG)sc | 0x100U, ext_ch, g_Modifiers);
            }
            continue;
        }

        /* Non-extended modifier make/break handling */
        if (sc == 0x2AU) { /* Left Shift */
            if (released) g_ModRaw &= (uint16_t)~RAW_MOD_LSHIFT;
            else          g_ModRaw |= RAW_MOD_LSHIFT;
            ps2_recompute_modifiers();
            continue;
        }
        if (sc == 0x36U) { /* Right Shift */
            if (released) g_ModRaw &= (uint16_t)~RAW_MOD_RSHIFT;
            else          g_ModRaw |= RAW_MOD_RSHIFT;
            ps2_recompute_modifiers();
            continue;
        }
        if (sc == 0x1DU) { /* Left Ctrl */
            if (released) g_ModRaw &= (uint16_t)~RAW_MOD_LCTRL;
            else          g_ModRaw |= RAW_MOD_LCTRL;
            ps2_recompute_modifiers();
            continue;
        }
        if (sc == 0x38U) { /* Left Alt */
            if (released) g_ModRaw &= (uint16_t)~RAW_MOD_LALT;
            else          g_ModRaw |= RAW_MOD_LALT;
            ps2_recompute_modifiers();
            continue;
        }
        if (sc == 0x3AU) { /* Caps Lock */
            if (released) {
                g_ModRaw &= (uint16_t)~RAW_MOD_CAPSHLD;
            } else if ((g_ModRaw & RAW_MOD_CAPSHLD) == 0U) {
                g_ModRaw |= RAW_MOD_CAPSHLD;
                g_CapsLock = g_CapsLock ? FALSE : TRUE;
            }
            ps2_recompute_modifiers();
            continue;
        }
        if (released) {
            continue;
        }

        /* Numpad Del (0x53) with Ctrl+Alt also latches secure attention */
        if (sc == 0x53U &&
            (g_Modifiers & (PS2_MOD_CTRL | PS2_MOD_ALT)) == (PS2_MOD_CTRL | PS2_MOD_ALT)) {
            g_SecureAttentionPending = TRUE;
            continue;
        }

        char base = g_ScancodeTable[sc];
        ULONG vk = scancode_to_vk(sc, base);
        char ch = base;
        BOOLEAN shift = ((g_Modifiers & PS2_MOD_SHIFT) != 0U);
        BOOLEAN caps  = ((g_Modifiers & PS2_MOD_CAPS)  != 0U);
        if (base >= 'a' && base <= 'z') {
            if (shift != caps) {
                ch = (char)(base - ('a' - 'A'));
            }
        } else if (shift && g_ScancodeShiftTable[sc] != 0) {
            ch = g_ScancodeShiftTable[sc];
        }
        if ((g_Modifiers & (PS2_MOD_CTRL | PS2_MOD_ALT)) != 0U) {
            ch = 0;
        }
        if (ch != 0) {
            g_Input.LastKeyAscii = ch;
            g_Input.KeyPending   = TRUE;
        }
        if (vk != 0U) {
            char q_ascii = (sc == 0x1CU && ch != 0) ? '\r' : ch;
            ps2_enqueue_key(vk, (ULONG)sc, q_ascii, g_Modifiers);
        }
    }
}

BOOLEAN Ps2PopKeyEventEx(ULONG *out_vk, ULONG *out_scancode, char *out_ascii, UCHAR *out_mods) {
    uintptr_t flags = ps2_irq_save();
    if (g_KeyCount == 0U) {
        ps2_irq_restore(flags);
        return FALSE;
    }
    ULONG h = g_KeyHead;
    if (out_vk)       *out_vk       = g_KeyQueue[h].Vk;
    if (out_scancode) *out_scancode = g_KeyQueue[h].Scancode;
    if (out_ascii)    *out_ascii    = g_KeyQueue[h].Ascii;
    if (out_mods)     *out_mods     = g_KeyQueue[h].Modifiers;
    g_KeyHead  = (h + 1U) % PS2_KEY_Q_CAP;
    g_KeyCount = g_KeyCount - 1U;
    ps2_irq_restore(flags);
    return TRUE;
}

BOOLEAN Ps2PopKeyEvent(ULONG *out_vk, ULONG *out_scancode, char *out_ascii) {
    return Ps2PopKeyEventEx(out_vk, out_scancode, out_ascii, NULL);
}

UCHAR Ps2GetModifiers(void) {
    uintptr_t flags = ps2_irq_save();
    UCHAR m = g_Modifiers;
    ps2_irq_restore(flags);
    return m;
}

BOOLEAN Ps2HasSecureAttention(void) {
    uintptr_t flags = ps2_irq_save();
    BOOLEAN p = g_SecureAttentionPending;
    ps2_irq_restore(flags);
    return p;
}

BOOLEAN Ps2ConsumeSecureAttention(void) {
    uintptr_t flags = ps2_irq_save();
    BOOLEAN p = g_SecureAttentionPending;
    g_SecureAttentionPending = FALSE;
    ps2_irq_restore(flags);
    return p;
}

BOOLEAN Ps2PopLegacyAppKey(char *out_ascii, BOOLEAN *out_close) {
    if (out_ascii) *out_ascii = 0;
    if (out_close) *out_close = FALSE;
    if (Ps2HasSecureAttention()) {
        if (out_close) *out_close = TRUE;
        return TRUE;
    }
    ULONG vk = 0, sc = 0;
    char ch = 0;
    UCHAR mods = 0;
    while (Ps2PopKeyEventEx(&vk, &sc, &ch, &mods)) {
        (void)sc;
        g_Input.KeyPending = FALSE;
        if (vk == 0x73U && (mods & PS2_MOD_ALT) != 0U) {
            if (out_close) *out_close = TRUE;
            return TRUE;
        }
        if ((vk == 0x1BU && (mods & PS2_MOD_CTRL) == 0U) || ch == 27) {
            if (out_ascii) *out_ascii = 27;
            if (out_close) *out_close = TRUE;
            return TRUE;
        }
        if (ch != 0) {
            if (out_ascii) *out_ascii = ch;
            return TRUE;
        }
    }
    if (g_Input.KeyPending) {
        uintptr_t flags = ps2_irq_save();
        char lk = g_Input.LastKeyAscii;
        g_Input.KeyPending = FALSE;
        ps2_irq_restore(flags);
        if (lk == 27 && out_close) *out_close = TRUE;
        if (out_ascii) *out_ascii = lk;
        return (lk != 0);
    }
    return FALSE;
}

static void ps2_push_mouse_event(LONG x, LONG y, UCHAR buttons, UCHAR changed) {
    /* Coalesce consecutive pure-move events only when no key arrived in between */
    if (changed == 0U && g_MouseCount > 0U) {
        ULONG last = (g_MouseTail + PS2_MOUSE_Q_CAP - 1U) % PS2_MOUSE_Q_CAP;
        if (g_MouseQueue[last].Changed == 0U && g_MouseQueue[last].Seq == g_InputSeq) {
            g_MouseQueue[last].X       = x;
            g_MouseQueue[last].Y       = y;
            g_MouseQueue[last].Buttons = buttons;
            return;
        }
    }
    if (g_MouseCount >= PS2_MOUSE_Q_CAP) {
        /* If full and a button edge arrives, overwrite latest pure-move tail if possible */
        if (changed != 0U) {
            ULONG last = (g_MouseTail + PS2_MOUSE_Q_CAP - 1U) % PS2_MOUSE_Q_CAP;
            if (g_MouseQueue[last].Changed == 0U) {
                g_InputSeq = g_InputSeq + 1U;
                g_MouseQueue[last].X       = x;
                g_MouseQueue[last].Y       = y;
                g_MouseQueue[last].Seq     = g_InputSeq;
                g_MouseQueue[last].Buttons = buttons;
                g_MouseQueue[last].Changed = changed;
            }
        }
        return;
    }
    ULONG t = g_MouseTail;
    g_InputSeq = g_InputSeq + 1U;
    g_MouseQueue[t].X       = x;
    g_MouseQueue[t].Y       = y;
    g_MouseQueue[t].Seq     = g_InputSeq;
    g_MouseQueue[t].Buttons = buttons;
    g_MouseQueue[t].Changed = changed;
    g_MouseQueue[t].Pad[0]  = 0U;
    g_MouseQueue[t].Pad[1]  = 0U;
    g_MouseTail  = (t + 1U) % PS2_MOUSE_Q_CAP;
    g_MouseCount = g_MouseCount + 1U;
}

void Ps2HandleMouseIrq(void) {
    uint8_t st = HalInByte(PS2_STATUS_PORT);
    if ((st & 0x21U) != 0x21U) return; /* Require OBF + AUX (IRQ12) */
    uint8_t data = HalInByte(PS2_DATA_PORT);
    if (g_MouseCycle == 0 && (data & 0x08U) == 0) {
        return; /* Sync bit check */
    }
    g_MousePacket[g_MouseCycle++] = data;
    if (g_MouseCycle == 3) {
        g_MouseCycle = 0;
        uint8_t b0 = g_MousePacket[0];
        uint8_t b1 = g_MousePacket[1];
        uint8_t b2 = g_MousePacket[2];
        if ((b0 & 0xC0U) != 0U) {
            return; /* Drop overflow packet cleanly */
        }
        UCHAR prev_btn = g_Input.MouseButtons;
        LONG  prev_x   = g_Input.MouseX;
        LONG  prev_y   = g_Input.MouseY;

        LONG dx = (LONG)b1 - ((b0 & 0x10U) ? 256 : 0);
        LONG dy = (LONG)b2 - ((b0 & 0x20U) ? 256 : 0);

        UCHAR new_btn = (UCHAR)(b0 & 0x07U);
        LONG  new_x   = prev_x + dx;
        LONG  new_y   = prev_y - dy; /* PS/2 +Y is up; framebuffer +Y is down */

        if (new_x < 0) new_x = 0;
        if (new_y < 0) new_y = 0;
        if (new_x >= g_ScreenW) new_x = g_ScreenW - 1;
        if (new_y >= g_ScreenH) new_y = g_ScreenH - 1;

        g_Input.MouseButtons = new_btn;
        g_Input.MouseX       = new_x;
        g_Input.MouseY       = new_y;

        UCHAR changed = (UCHAR)(prev_btn ^ new_btn);
        if (changed != 0U || new_x != prev_x || new_y != prev_y) {
            ps2_push_mouse_event(new_x, new_y, new_btn, changed);
        }
    }
}

BOOLEAN Ps2PopMouseEvent(LONG *out_x, LONG *out_y, UCHAR *out_buttons, UCHAR *out_changed) {
    uintptr_t flags = ps2_irq_save();
    if (g_MouseCount == 0) {
        ps2_irq_restore(flags);
        return FALSE;
    }
    ULONG h = g_MouseHead;
    if (out_x)       *out_x       = g_MouseQueue[h].X;
    if (out_y)       *out_y       = g_MouseQueue[h].Y;
    if (out_buttons) *out_buttons = g_MouseQueue[h].Buttons;
    if (out_changed) *out_changed = g_MouseQueue[h].Changed;
    g_MouseHead  = (h + 1U) % PS2_MOUSE_Q_CAP;
    g_MouseCount = g_MouseCount - 1U;
    ps2_irq_restore(flags);
    return TRUE;
}

ULONG Ps2PeekNextInputKind(void) {
    uintptr_t flags = ps2_irq_save();
    ULONG mc = g_MouseCount;
    ULONG kc = g_KeyCount;
    ULONG kind = 0U;
    if (mc != 0U && kc == 0U) {
        kind = 1U;
    } else if (mc == 0U && kc != 0U) {
        kind = 2U;
    } else if (mc != 0U && kc != 0U) {
        ULONG mseq = g_MouseQueue[g_MouseHead].Seq;
        ULONG kseq = g_KeyQueue[g_KeyHead].Seq;
        kind = ((LONG)(mseq - kseq) <= 0) ? 1U : 2U;
    }
    ps2_irq_restore(flags);
    return kind;
}

PINPUT_STATE Ps2GetInputState(void) {
    return &g_Input;
}

void Ps2SetScreenBounds(ULONG screen_w, ULONG screen_h) {
    uintptr_t flags = ps2_irq_save();
    if (screen_w > 0U) g_ScreenW = (LONG)screen_w;
    if (screen_h > 0U) g_ScreenH = (LONG)screen_h;
    if (g_Input.MouseX >= g_ScreenW) g_Input.MouseX = g_ScreenW - 1;
    if (g_Input.MouseY >= g_ScreenH) g_Input.MouseY = g_ScreenH - 1;
    ps2_irq_restore(flags);
}

void Ps2InjectKeyEvent(ULONG vk, ULONG scancode, char ascii, UCHAR mods) {
    uintptr_t flags = ps2_irq_save();
    g_Modifiers = mods;
    g_Input.Modifiers = mods;
    if (ascii != 0) {
        g_Input.LastKeyAscii = ascii;
        g_Input.KeyPending   = TRUE;
    }
    ps2_enqueue_key(vk, scancode, ascii, mods);
    ps2_irq_restore(flags);
}

void Ps2InjectMouseDelta(LONG dx, LONG dy, UCHAR buttons) {
    uintptr_t flags = ps2_irq_save();
    LONG new_x = g_Input.MouseX + dx;
    LONG new_y = g_Input.MouseY + dy;
    if (new_x < 0) new_x = 0;
    if (new_y < 0) new_y = 0;
    if (g_ScreenW > 0 && new_x >= g_ScreenW) new_x = g_ScreenW - 1;
    if (g_ScreenH > 0 && new_y >= g_ScreenH) new_y = g_ScreenH - 1;
    UCHAR changed = (UCHAR)(g_Input.MouseButtons ^ (buttons & 0x07U));
    g_Input.MouseX       = new_x;
    g_Input.MouseY       = new_y;
    g_Input.MouseButtons = (UCHAR)(buttons & 0x07U);
    ps2_push_mouse_event(new_x, new_y, g_Input.MouseButtons, changed);
    ps2_irq_restore(flags);
}
