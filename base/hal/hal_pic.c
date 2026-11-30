#include "apex_hal.h"
#include "apex_arch.h"

#define PIC1_CMD  0x20U
#define PIC1_DATA 0x21U
#define PIC2_CMD  0xA0U
#define PIC2_DATA 0xA1U
#define PIC_EOI   0x20U

static uint16_t g_PicEnabledMask = 0xFFFFU; /* 1 = masked (disabled) */
static KIRQL    g_CurrentIrql    = HIGH_LEVEL;

static void pic_apply_masks(KIRQL irql) {
    uint16_t effective = g_PicEnabledMask;

    if (irql >= HIGH_LEVEL) {
        effective = 0xFFFFU;
    } else if (irql >= CLOCK_LEVEL) {
        /* Mask everything except nothing below clock */
        effective = 0xFFFFU;
    } else if (irql >= DIRQL_BASE) {
        /* Mask IRQs at or below this DIRQL priority */
        ULONG irq_cutoff = (ULONG)(irql - DIRQL_BASE);
        if (irq_cutoff < 16U) {
            uint16_t dirql_mask = (uint16_t)(0xFFFFU << irq_cutoff);
            effective |= dirql_mask;
        }
    }

    HalOutByte(PIC1_DATA, (uint8_t)(effective & 0xFFU));
    HalOutByte(PIC2_DATA, (uint8_t)((effective >> 8) & 0xFFU));
}

void HalInitializePic(void) {
    /* ICW1: start cascade init sequence */
    HalOutByte(PIC1_CMD, 0x11); HalIoWait();
    HalOutByte(PIC2_CMD, 0x11); HalIoWait();

    /* ICW2: remap IRQ 0..7 -> 0x20..0x27, IRQ 8..15 -> 0x28..0x2F */
    HalOutByte(PIC1_DATA, 0x20); HalIoWait();
    HalOutByte(PIC2_DATA, 0x28); HalIoWait();

    /* ICW3: slave PIC at IRQ2 */
    HalOutByte(PIC1_DATA, 0x04); HalIoWait();
    HalOutByte(PIC2_DATA, 0x02); HalIoWait();

    /* ICW4: 8086 mode */
    HalOutByte(PIC1_DATA, 0x01); HalIoWait();
    HalOutByte(PIC2_DATA, 0x01); HalIoWait();

    /* Start with all IRQs masked until drivers/clock enable them */
    g_PicEnabledMask = 0xFFFFU;
    pic_apply_masks(g_CurrentIrql);
}

void HalEnableSystemInterrupt(ULONG irq) {
    if (irq >= 16U) {
        return;
    }
    g_PicEnabledMask &= (uint16_t)~(1U << irq);
    if (irq >= 8U) {
        g_PicEnabledMask &= (uint16_t)~(1U << 2); /* Unmask cascade IRQ2 */
    }
    pic_apply_masks(g_CurrentIrql);
}

void HalDisableSystemInterrupt(ULONG irq) {
    if (irq >= 16U) {
        return;
    }
    g_PicEnabledMask |= (uint16_t)(1U << irq);
    pic_apply_masks(g_CurrentIrql);
}

void HalEndSystemInterrupt(ULONG irq) {
    if (irq >= 8U) {
        HalOutByte(PIC2_CMD, PIC_EOI);
    }
    HalOutByte(PIC1_CMD, PIC_EOI);
}

KIRQL KeGetCurrentIrql(void) {
    return g_CurrentIrql;
}

KIRQL KeRaiseIrql(KIRQL new_irql) {
    KIRQL old_irql = g_CurrentIrql;
    if (new_irql > old_irql) {
        g_CurrentIrql = new_irql;
        KeGetPcr()->Irql = new_irql;
        pic_apply_masks(new_irql);
    }
    return old_irql;
}

void KeLowerIrql(KIRQL old_irql) {
    if (old_irql < g_CurrentIrql) {
        g_CurrentIrql = old_irql;
        KeGetPcr()->Irql = old_irql;
        pic_apply_masks(old_irql);
    }
}

void KeInitializeSpinLock(PKSPIN_LOCK lock) {
    if (lock) {
        *lock = 0;
    }
}

KIRQL KfAcquireSpinLock(PKSPIN_LOCK lock) {
    KIRQL old_irql = KeRaiseIrql(DISPATCH_LEVEL);
    while (__sync_lock_test_and_set(lock, 1U) != 0U) {
        __asm__ __volatile__ ("pause");
    }
    return old_irql;
}

void KfReleaseSpinLock(PKSPIN_LOCK lock, KIRQL old_irql) {
    __sync_lock_release(lock);
    KeLowerIrql(old_irql);
}
