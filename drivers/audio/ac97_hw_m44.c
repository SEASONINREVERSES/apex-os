/* ============================================================================
 * Apex OS Milestone 44-09 — Emulated Intel ICH AC'97 Playback Driver & Qual
 * MIT-licensed playback-only hardware DMA qualification driver for Intel
 * 82801AA ICH AC'97 (PCI 0x8086:0x2415) on AMD64.
 *
 * Scope: PLAYBACK-ONLY (48,000 Hz, 2-channel stereo, signed 16-bit LE).
 * No microphone/ADC hardware capture or full-duplex hardware device path is
 * programmed or claimed.
 *
 * Signal generation uses a pure-integer linearly interpolated quarter-sine
 * lookup table (Left = 440 Hz, Right = 880 Hz, peak 16,384, 256-frame edge
 * fade) mixed in 128-frame quanta through APEX_AC97_DEV (drivers/audio/
 * ac97_audio.c) into physically contiguous <4 GiB DMA descriptor buffers.
 *
 * Serial commands:
 *   - m44-audio-qual
 *   - m44-audio-qual mute
 * ============================================================================ */

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "apex_drv.h"
#include "apex_audio_m37.h"
#include "arch/amd64/apex_arch64.h"
#include "apex_m44_qual.h"

#define M44_AUDIO_TAG             0x4134344DU /* 'M44A' */
#define M44_AC97_VENDOR           0x8086U
#define M44_AC97_DEVICE           0x2415U

/* Native Audio Mixer (NAM, BAR0 I/O space) registers */
#define NAM_REG_RESET             0x00U
#define NAM_REG_MASTER_VOL        0x02U
#define NAM_REG_MONO_VOL          0x06U
#define NAM_REG_PCM_OUT_VOL       0x18U
#define NAM_REG_EXT_AUDIO_ID      0x28U
#define NAM_REG_EXT_AUDIO_CTRL    0x2AU
#define NAM_REG_PCM_FRONT_RATE    0x2CU
#define NAM_REG_VENDOR_ID1        0x7CU
#define NAM_REG_VENDOR_ID2        0x7EU

/* Native Audio Bus Master (NABM, BAR1 I/O space) registers */
#define NABM_PO_BDBAR             0x10U
#define NABM_PO_CIV               0x14U
#define NABM_PO_LVI               0x15U
#define NABM_PO_SR                0x16U
#define NABM_PO_PICB              0x18U
#define NABM_PO_CR                0x1BU
#define NABM_GLOB_CNT             0x2CU
#define NABM_GLOB_STA             0x30U

#define NABM_SR_DCH               0x0001U
#define NABM_SR_LVBCI             0x0004U
#define NABM_SR_CLEAR_MASK        0x001CU

#define NABM_CR_RPBM              0x01U
#define NABM_CR_RR                0x02U

#define NABM_GLOB_CNT_COLD_RESET  0x00000002U
#define NABM_GLOB_STA_PRI_READY   0x00000100U

#define M44_SAMPLE_RATE           48000U
#define M44_TONE_DESCS            16U
#define M44_FRAMES_PER_DESC       2048U /* 2048 stereo S16 frames = 8192 B = 2 pages */
#define M44_TONE_FRAMES           (M44_TONE_DESCS * M44_FRAMES_PER_DESC) /* 32768 frames (~682.7 ms) */
#define M44_PAD_FRAMES            1024U /* 1024 zero stereo frames = 4096 B = 1 page */
#define M44_TOTAL_DESCS           (M44_TONE_DESCS + 1U) /* 17 descriptors (indices 0..16) */
#define M44_PCM_PAGES             ((M44_TONE_DESCS * 2U) + 1U) /* 33 pages = 135,168 bytes */
#define M44_FADE_FRAMES           256U
#define M44_TONE_AMP              16384 /* 50% full-scale S16 peak */

/* Exact phase increments = round(freq_hz * 2^32 / 48000) */
#define M44_PHASE_INC_440HZ       39370534U
#define M44_PHASE_INC_880HZ       78741067U

#define M44_CODEC_READY_TICKS     100ULL
#define M44_DMA_TIMEOUT_TICKS     2400ULL /* 12 s ceiling at 200 Hz PIT */
#define M44_DMA_TAIL_TICKS        12ULL   /* ~60 ms drain margin for host WAV timer */

static const int16_t k_QuarterSine[65] = {
        0,   804,  1608,  2410,  3212,  4011,  4808,  5602,
     6393,  7179,  7962,  8739,  9512, 10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
    18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
    27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971,
    32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
    32767
};

static inline uint8_t ac97_inb(uint16_t port) {
    uint8_t val;
    __asm__ __volatile__ ("inb %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static inline uint16_t ac97_inw(uint16_t port) {
    uint16_t val;
    __asm__ __volatile__ ("inw %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static inline uint32_t ac97_inl(uint16_t port) {
    uint32_t val;
    __asm__ __volatile__ ("inl %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static inline void ac97_outb(uint16_t port, uint8_t val) {
    __asm__ __volatile__ ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline void ac97_outw(uint16_t port, uint16_t val) {
    __asm__ __volatile__ ("outw %0, %1" : : "a"(val), "Nd"(port));
}

static inline void ac97_outl(uint16_t port, uint32_t val) {
    __asm__ __volatile__ ("outl %0, %1" : : "a"(val), "Nd"(port));
}

static uint64_t ac97_now_ticks(void) {
    return (uint64_t)KeGetPcr64()->TickCount;
}

static void ac97_wait_step(void) {
    uint64_t rflags = 0ULL;
    __asm__ __volatile__ ("pushfq; popq %0" : "=r"(rflags));
    if ((rflags & 0x200ULL) != 0ULL) {
        __asm__ __volatile__ ("hlt");
    } else {
        __asm__ __volatile__ ("pause");
    }
}

static void ac97_put_hex16(uint16_t v) {
    static const char k_hex[] = "0123456789ABCDEF";
    Hal64PutChar(k_hex[(v >> 12) & 0x0FU]);
    Hal64PutChar(k_hex[(v >> 8) & 0x0FU]);
    Hal64PutChar(k_hex[(v >> 4) & 0x0FU]);
    Hal64PutChar(k_hex[v & 0x0FU]);
}

static void ac97_put_hex32(uint32_t v) {
    ac97_put_hex16((uint16_t)(v >> 16));
    ac97_put_hex16((uint16_t)(v & 0xFFFFU));
}

static uint32_t fnv1a_update(uint32_t hash, const void *data, uint32_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (uint32_t i = 0U; i < len; ++i) {
        hash ^= (uint32_t)p[i];
        hash *= 16777619U;
    }
    return hash;
}

/* Linearly interpolated quarter-sine wave returning [-32767, +32767]. */
static int16_t ac97_sine_q16(uint32_t phase_u32) {
    uint32_t quad = phase_u32 >> 30;
    uint32_t within = (phase_u32 >> 16) & 0x3FFFU; /* 0..16383 across pi/2 */
    if ((quad & 1U) != 0U) {
        within = 0x4000U - within;
    }
    uint32_t idx = within >> 8; /* 0..64 */
    uint32_t frac = within & 0xFFU;
    int32_t val;
    if (idx >= 64U) {
        val = (int32_t)k_QuarterSine[64];
    } else {
        int32_t y0 = (int32_t)k_QuarterSine[idx];
        int32_t y1 = (int32_t)k_QuarterSine[idx + 1U];
        val = y0 + (((y1 - y0) * (int32_t)frac) >> 8);
    }
    if ((quad & 2U) != 0U) {
        val = -val;
    }
    return (int16_t)val;
}

static BOOLEAN ac97_reset_po_channel(uint16_t nabm) {
    ac97_outb((uint16_t)(nabm + NABM_PO_CR), 0x00U);
    ac97_outb((uint16_t)(nabm + NABM_PO_CR), NABM_CR_RR);
    for (uint32_t w = 0U; w < 100000U; ++w) {
        if ((ac97_inb((uint16_t)(nabm + NABM_PO_CR)) & NABM_CR_RR) == 0U) {
            return TRUE;
        }
        __asm__ __volatile__ ("pause");
    }
    return FALSE;
}

BOOLEAN M44RunAudioQual(BOOLEAN muted) {
    APEX_POOL_STATS pool_before;
    ExQueryPoolStats(&pool_before);
    uint64_t pages_before = Mm64GetActivePages();

    (void)PciEnumerateBus();
    const PCI_DEVICE_INFO *pci_dev = PciFindDeviceById(M44_AC97_VENDOR, M44_AC97_DEVICE);
    if (!pci_dev || !pci_dev->Bars[0].Present || !pci_dev->Bars[0].IsIo ||
        !pci_dev->Bars[1].Present || !pci_dev->Bars[1].IsIo ||
        pci_dev->Bars[0].BaseAddress == 0ULL || pci_dev->Bars[1].BaseAddress == 0ULL) {
        APEX_POOL_STATS pool_after;
        ExQueryPoolStats(&pool_after);
        uint64_t pages_after = Mm64GetActivePages();
        BOOLEAN clean = (pool_after.AllocatedBytes == pool_before.AllocatedBytes) &&
                        (pages_after == pages_before);
        Hal64Puts("[M44_AUDIO_QUAL_DONE] status=NO_DEVICE hw_present=0 scope=playback_only muted=");
        Hal64PrintDec(muted ? 1ULL : 0ULL);
        Hal64Puts(" leaks=");
        Hal64PrintDec(clean ? 0ULL : 1ULL);
        Hal64Puts("\n");
        return FALSE;
    }

    uint16_t nam = (uint16_t)pci_dev->Bars[0].BaseAddress;
    uint16_t nabm = (uint16_t)pci_dev->Bars[1].BaseAddress;
    PciEnableBusMaster(pci_dev);

    /* Release AC'97 cold reset (2-ch, 16-bit PCM out) and wait for Primary Codec Ready. */
    ac97_outl((uint16_t)(nabm + NABM_GLOB_CNT), NABM_GLOB_CNT_COLD_RESET);
    BOOLEAN codec_ready = FALSE;
    uint64_t t_ready = ac97_now_ticks();
    while ((ac97_now_ticks() - t_ready) < M44_CODEC_READY_TICKS) {
        if ((ac97_inl((uint16_t)(nabm + NABM_GLOB_STA)) & NABM_GLOB_STA_PRI_READY) != 0U) {
            codec_ready = TRUE;
            break;
        }
        ac97_wait_step();
    }
    if (!codec_ready) {
        Hal64Puts("[M44_AUDIO_QUAL_DONE] status=FAIL hw_present=1 scope=playback_only reason=codec_not_ready leaks=0\n");
        return FALSE;
    }

    /* Reset NAM mixer and configure playback-only gain / mute registers. */
    ac97_outw((uint16_t)(nam + NAM_REG_RESET), 0x0001U);
    ac97_outw((uint16_t)(nam + NAM_REG_MONO_VOL), 0x8000U);
    uint16_t vol_reg = muted ? 0x8000U : 0x0000U;
    ac97_outw((uint16_t)(nam + NAM_REG_MASTER_VOL), vol_reg);
    ac97_outw((uint16_t)(nam + NAM_REG_PCM_OUT_VOL), vol_reg);

    uint16_t ext_id = ac97_inw((uint16_t)(nam + NAM_REG_EXT_AUDIO_ID));
    uint32_t actual_rate = M44_SAMPLE_RATE;
    if ((ext_id & 0x0001U) != 0U) {
        uint16_t ext_ctrl = ac97_inw((uint16_t)(nam + NAM_REG_EXT_AUDIO_CTRL));
        ac97_outw((uint16_t)(nam + NAM_REG_EXT_AUDIO_CTRL), (uint16_t)(ext_ctrl | 0x0001U));
        ac97_outw((uint16_t)(nam + NAM_REG_PCM_FRONT_RATE), (uint16_t)M44_SAMPLE_RATE);
        actual_rate = (uint32_t)ac97_inw((uint16_t)(nam + NAM_REG_PCM_FRONT_RATE));
    }
    uint16_t vid1 = ac97_inw((uint16_t)(nam + NAM_REG_VENDOR_ID1));
    uint16_t vid2 = ac97_inw((uint16_t)(nam + NAM_REG_VENDOR_ID2));

    Hal64Puts("[M44_AUDIO_QUAL_DEV] driver=ac97_hw_m44 vendor=0x");
    ac97_put_hex16(pci_dev->VendorId);
    Hal64Puts(" device=0x");
    ac97_put_hex16(pci_dev->DeviceId);
    Hal64Puts(" bus=");       Hal64PrintDec(pci_dev->Bus);
    Hal64Puts(" dev=");       Hal64PrintDec(pci_dev->Device);
    Hal64Puts(" fn=");        Hal64PrintDec(pci_dev->Function);
    Hal64Puts(" irq=");       Hal64PrintDec(pci_dev->IrqLine);
    Hal64Puts(" nam_io=0x");  ac97_put_hex16(nam);
    Hal64Puts(" nabm_io=0x"); ac97_put_hex16(nabm);
    Hal64Puts(" codec_id1=0x"); ac97_put_hex16(vid1);
    Hal64Puts(" codec_id2=0x"); ac97_put_hex16(vid2);
    Hal64Puts(" ext_id=0x");  ac97_put_hex16(ext_id);
    Hal64Puts(" rate=");      Hal64PrintDec(actual_rate);
    Hal64Puts(" scope=playback_only\n");

    APEX_AC97_DEV *mix = (APEX_AC97_DEV *)ExAllocatePoolWithTag(sizeof(APEX_AC97_DEV), M44_AUDIO_TAG);
    uint64_t bdl_phys = Mm64AllocContiguousPhys(1U, 0xFFFFFFFFULL, 0ULL);
    uint64_t pcm_phys = Mm64AllocContiguousPhys(M44_PCM_PAGES, 0xFFFFFFFFULL, 0ULL);
    if (!mix || bdl_phys == 0ULL || pcm_phys == 0ULL ||
        bdl_phys > 0xFFFFFFFFULL || (pcm_phys + ((uint64_t)M44_PCM_PAGES * 4096ULL) - 1ULL) > 0xFFFFFFFFULL) {
        if (mix) ExFreePoolWithTag(mix, M44_AUDIO_TAG);
        if (bdl_phys != 0ULL) Mm64FreeContiguousPhys(bdl_phys, 1U);
        if (pcm_phys != 0ULL) Mm64FreeContiguousPhys(pcm_phys, M44_PCM_PAGES);
        ac97_outw((uint16_t)(nam + NAM_REG_MASTER_VOL), 0x8000U);
        ac97_outw((uint16_t)(nam + NAM_REG_PCM_OUT_VOL), 0x8000U);
        Hal64Puts("[M44_AUDIO_QUAL_DONE] status=FAIL hw_present=1 scope=playback_only reason=dma_alloc leaks=0\n");
        return FALSE;
    }

    volatile AC97_BDL_ENTRY *bdl = (volatile AC97_BDL_ENTRY *)(uintptr_t)(DIRECT_PHYS_MAP_BASE + bdl_phys);
    int16_t *pcm = (int16_t *)(uintptr_t)(DIRECT_PHYS_MAP_BASE + pcm_phys);

    for (uint32_t i = 0U; i < AC97_BDL_ENTRIES; ++i) {
        bdl[i].BufAddr = 0U;
        bdl[i].SampleCount = 0U;
        bdl[i].Flags = 0U;
    }

    /* Mix deterministic 440 Hz (L) / 880 Hz (R) stereo sine via APEX_AC97_DEV. */
    APEX_PCM_FORMAT fmt = { M44_SAMPLE_RATE, 2U, 16U };
    uint32_t stream_id = 0U;
    BOOLEAN ok_mix = NT_SUCCESS(Ac97Init(mix)) &&
                     NT_SUCCESS(Ac97SetRate(mix, APEX_AUDIO_DIR_OUT, M44_SAMPLE_RATE));
    Ac97SetLoopback(mix, FALSE);
    Ac97SetMasterVolume(mix, 256U, muted);
    if (ok_mix) {
        ok_mix = NT_SUCCESS(AudioOpenStream(mix, APEX_AUDIO_DIR_OUT, &fmt, &stream_id)) &&
                 NT_SUCCESS(AudioStartStream(mix, stream_id));
    }

    uint32_t phase_l = 0U;
    uint32_t phase_r = 0U;
    uint32_t input_fnv = 2166136261U;
    uint32_t mixed_fnv = 2166136261U;
    int16_t quantum_in[APEX_AUDIO_DMA_FRAMES * 2U];
    uint32_t total_quanta = M44_TONE_FRAMES / APEX_AUDIO_DMA_FRAMES;
    uint32_t frame_idx = 0U;

    for (uint32_t q = 0U; q < total_quanta && ok_mix; ++q) {
        for (uint32_t f = 0U; f < APEX_AUDIO_DMA_FRAMES; ++f) {
            int32_t env = (int32_t)M44_FADE_FRAMES;
            if (frame_idx < M44_FADE_FRAMES) {
                env = (int32_t)frame_idx;
            } else if (frame_idx >= (M44_TONE_FRAMES - M44_FADE_FRAMES)) {
                env = (int32_t)((M44_TONE_FRAMES - 1U) - frame_idx);
            }
            int32_t sl = ((int32_t)ac97_sine_q16(phase_l) * M44_TONE_AMP) >> 15;
            int32_t sr = ((int32_t)ac97_sine_q16(phase_r) * M44_TONE_AMP) >> 15;
            sl = (sl * env) / (int32_t)M44_FADE_FRAMES;
            sr = (sr * env) / (int32_t)M44_FADE_FRAMES;
            quantum_in[f * 2U + 0U] = (int16_t)sl;
            quantum_in[f * 2U + 1U] = (int16_t)sr;
            phase_l += M44_PHASE_INC_440HZ;
            phase_r += M44_PHASE_INC_880HZ;
            frame_idx++;
        }
        uint32_t bytes = APEX_AUDIO_DMA_FRAMES * 4U;
        uint32_t written = 0U;
        input_fnv = fnv1a_update(input_fnv, quantum_in, bytes);
        if (!NT_SUCCESS(AudioWritePcm(mix, stream_id, quantum_in, bytes, &written)) ||
            written != bytes ||
            !NT_SUCCESS(AudioPumpDma(mix, APEX_AUDIO_DMA_FRAMES))) {
            ok_mix = FALSE;
            break;
        }
        int16_t *dst = pcm + ((q * APEX_AUDIO_DMA_FRAMES) * 2U);
        for (uint32_t s = 0U; s < APEX_AUDIO_DMA_FRAMES * 2U; ++s) {
            dst[s] = mix->LastDacBuf[s];
        }
        mixed_fnv = fnv1a_update(mixed_fnv, mix->LastDacBuf, bytes);
    }

    /* Zero-fill the trailing pad descriptor for clean ramp-out before DMA halt. */
    int16_t *pad_dst = pcm + (M44_TONE_FRAMES * 2U);
    for (uint32_t s = 0U; s < M44_PAD_FRAMES * 2U; ++s) {
        pad_dst[s] = 0;
    }

    uint32_t underruns = mix->Streams[stream_id].Underruns;
    uint64_t mix_quanta = mix->DmaOutIrqs;
    if (underruns != 0U || mix_quanta != (uint64_t)total_quanta) {
        ok_mix = FALSE;
    }

    (void)AudioStopStream(mix, stream_id);
    (void)AudioCloseStream(mix, stream_id);

    Hal64Puts("[M44_AUDIO_QUAL_MIX] muted=");      Hal64PrintDec(muted ? 1ULL : 0ULL);
    Hal64Puts(" tone_frames=");                     Hal64PrintDec(M44_TONE_FRAMES);
    Hal64Puts(" pad_frames=");                      Hal64PrintDec(M44_PAD_FRAMES);
    Hal64Puts(" left_hz=440 right_hz=880 quanta="); Hal64PrintDec(mix_quanta);
    Hal64Puts(" underruns=");                       Hal64PrintDec(underruns);
    Hal64Puts(" input_fnv1a=0x");                   ac97_put_hex32(input_fnv);
    Hal64Puts(" mixed_fnv1a=0x");                   ac97_put_hex32(mixed_fnv);
    Hal64Puts("\n");

    /* Populate AC'97 PCM-Out BDL: SampleCount counts 16-bit mono samples (2 per stereo frame). */
    for (uint32_t i = 0U; i < M44_TONE_DESCS; ++i) {
        bdl[i].BufAddr = (uint32_t)(pcm_phys + ((uint64_t)i * M44_FRAMES_PER_DESC * 4ULL));
        bdl[i].SampleCount = (uint16_t)(M44_FRAMES_PER_DESC * 2U); /* 4096 16-bit samples */
        bdl[i].Flags = AC97_BDL_FLAG_IOC;
    }
    bdl[M44_TONE_DESCS].BufAddr = (uint32_t)(pcm_phys + ((uint64_t)M44_TONE_FRAMES * 4ULL));
    bdl[M44_TONE_DESCS].SampleCount = (uint16_t)(M44_PAD_FRAMES * 2U); /* 2048 16-bit samples */
    bdl[M44_TONE_DESCS].Flags = AC97_BDL_FLAG_IOC | AC97_BDL_FLAG_BUP;

    BOOLEAN ok_reset = ac97_reset_po_channel(nabm);
    ac97_outw((uint16_t)(nabm + NABM_PO_SR), NABM_SR_CLEAR_MASK);
    __asm__ __volatile__ ("mfence" ::: "memory");
    ac97_outl((uint16_t)(nabm + NABM_PO_BDBAR), (uint32_t)bdl_phys);
    uint8_t last_valid = (uint8_t)(M44_TOTAL_DESCS - 1U);
    ac97_outb((uint16_t)(nabm + NABM_PO_LVI), last_valid);

    uint8_t start_civ = ac97_inb((uint16_t)(nabm + NABM_PO_CIV));
    uint8_t prev_civ = start_civ;
    uint8_t max_civ = start_civ;
    uint8_t end_civ = start_civ;
    uint32_t civ_steps = 0U;
    uint16_t final_sr = 0U;
    BOOLEAN completed = FALSE;

    uint64_t t0 = ac97_now_ticks();
    if (ok_mix && ok_reset) {
        ac97_outb((uint16_t)(nabm + NABM_PO_CR), NABM_CR_RPBM);
        while ((ac97_now_ticks() - t0) < M44_DMA_TIMEOUT_TICKS) {
            uint8_t civ = ac97_inb((uint16_t)(nabm + NABM_PO_CIV));
            uint16_t sr = ac97_inw((uint16_t)(nabm + NABM_PO_SR));
            uint16_t picb = ac97_inw((uint16_t)(nabm + NABM_PO_PICB));
            if (civ != prev_civ) {
                civ_steps++;
                prev_civ = civ;
            }
            if (civ > max_civ) {
                max_civ = civ;
            }
            end_civ = civ;
            final_sr = sr;
            if (max_civ >= last_valid &&
                ((sr & NABM_SR_DCH) != 0U || ((sr & NABM_SR_LVBCI) != 0U && picb == 0U))) {
                completed = TRUE;
                break;
            }
            ac97_wait_step();
        }
        uint64_t t_tail = ac97_now_ticks();
        while ((ac97_now_ticks() - t_tail) < M44_DMA_TAIL_TICKS) {
            ac97_wait_step();
        }
    }
    uint64_t dt = ac97_now_ticks() - t0;

    ac97_outw((uint16_t)(nabm + NABM_PO_SR), NABM_SR_CLEAR_MASK);
    (void)ac97_reset_po_channel(nabm);
    ac97_outw((uint16_t)(nam + NAM_REG_MASTER_VOL), 0x8000U);
    ac97_outw((uint16_t)(nam + NAM_REG_PCM_OUT_VOL), 0x8000U);

    ExFreePoolWithTag(mix, M44_AUDIO_TAG);
    Mm64FreeContiguousPhys(pcm_phys, M44_PCM_PAGES);
    Mm64FreeContiguousPhys(bdl_phys, 1U);

    APEX_POOL_STATS pool_after;
    ExQueryPoolStats(&pool_after);
    uint64_t pages_after = Mm64GetActivePages();
    BOOLEAN ok_leaks = (pool_after.AllocatedBytes == pool_before.AllocatedBytes) &&
                       (pages_after == pages_before);
    BOOLEAN ok_dma = ok_reset && completed && (max_civ >= last_valid) && (civ_steps >= 2U);
    BOOLEAN all_ok = ok_mix && ok_dma && ok_leaks && (actual_rate == M44_SAMPLE_RATE);

    Hal64Puts("[M44_AUDIO_QUAL_DMA] bdl_entries="); Hal64PrintDec(M44_TOTAL_DESCS);
    Hal64Puts(" start_civ=");  Hal64PrintDec(start_civ);
    Hal64Puts(" max_civ=");    Hal64PrintDec(max_civ);
    Hal64Puts(" end_civ=");    Hal64PrintDec(end_civ);
    Hal64Puts(" civ_steps=");  Hal64PrintDec(civ_steps);
    Hal64Puts(" final_sr=0x"); ac97_put_hex16(final_sr);
    Hal64Puts(" completed=");  Hal64PrintDec(completed ? 1ULL : 0ULL);
    Hal64Puts(" ticks=");      Hal64PrintDec(dt);
    Hal64Puts("\n");

    Hal64Puts("[M44_AUDIO_QUAL_DONE] status=");
    Hal64Puts(all_ok ? "PASS" : "FAIL");
    Hal64Puts(" hw_present=1 scope=playback_only muted=");
    Hal64PrintDec(muted ? 1ULL : 0ULL);
    Hal64Puts(" leaks=");
    Hal64PrintDec(ok_leaks ? 0ULL : 1ULL);
    Hal64Puts("\n");
    return all_ok;
}
