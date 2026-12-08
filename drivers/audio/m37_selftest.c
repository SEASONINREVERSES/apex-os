/* ============================================================================
 * Apex OS Milestone 37 - Kernel-Mode Full-Duplex Audio Self-Test
 * Runs during APEX_BOOT_TEST regression boot and via 'm37-test' serial command.
 * Emits: [M37_AUDIO_PASS] ac97=OK fmt=OK mix=OK out=OK in=OK duplex=OK vol=OK xrun=OK reset=OK leaks=0
 * ============================================================================ */

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "arch/amd64/apex_arch64.h"
#include "apex_drv.h"
#include "apex_audio_m37.h"

#define M37_ST_TAG 0x5437334DU /* 'M37T' */

BOOLEAN M37RunKernelSelfTest(void) {
    HalDisplayString("[M37] Running AC'97 full-duplex audio & PCM mixer self-test...\n");
    APEX_POOL_STATS pool_before;
    ExQueryPoolStats(&pool_before);
    uint64_t pages_before = Mm64GetActivePages();

    BOOLEAN ok_ac97 = FALSE, ok_fmt = FALSE, ok_mix = FALSE, ok_out = FALSE;
    BOOLEAN ok_in = FALSE, ok_duplex = FALSE, ok_vol = FALSE, ok_xrun = FALSE, ok_reset = FALSE;

    APEX_AC97_DEV *dev = (APEX_AC97_DEV *)ExAllocatePoolWithTag(sizeof(APEX_AC97_DEV), M37_ST_TAG);
    int16_t *tx_buf = (int16_t *)ExAllocatePoolWithTag(64U * 2U * sizeof(int16_t), M37_ST_TAG);
    int16_t *rx_buf = (int16_t *)ExAllocatePoolWithTag(64U * 2U * sizeof(int16_t), M37_ST_TAG);
    if (!dev || !tx_buf || !rx_buf) {
        if (dev) ExFreePoolWithTag(dev, M37_ST_TAG);
        if (tx_buf) ExFreePoolWithTag(tx_buf, M37_ST_TAG);
        if (rx_buf) ExFreePoolWithTag(rx_buf, M37_ST_TAG);
        HalDisplayString("[M37_AUDIO_FAIL] pool_alloc\n");
        return FALSE;
    }

    /* 1. AC'97 Init & VRA rate negotiation */
    if (NT_SUCCESS(Ac97Init(dev)) && dev->CodecReady &&
        NT_SUCCESS(Ac97SetRate(dev, APEX_AUDIO_DIR_OUT, 44100U)) &&
        Ac97SetRate(dev, APEX_AUDIO_DIR_OUT, 12345U) == STATUS_NOT_SUPPORTED &&
        NT_SUCCESS(Ac97SetRate(dev, APEX_AUDIO_DIR_OUT, 48000U))) {
        ok_ac97 = TRUE;
    }

    /* 2. PCM Format validation */
    APEX_PCM_FORMAT f_stereo = { 48000U, 2U, 16U };
    APEX_PCM_FORMAT f_bad    = { 48000U, 3U, 16U };
    if (ok_ac97 && AudioValidateFormat(&f_stereo) && !AudioValidateFormat(&f_bad) &&
        AudioBytesPerFrame(&f_stereo) == 4U && AudioBytesPerSecond(&f_stereo) == 192000U) {
        ok_fmt = TRUE;
    }

    /* 3. Saturating 2-stream software mixer */
    uint32_t s1 = 0U, s2 = 0U;
    if (ok_fmt &&
        NT_SUCCESS(AudioOpenStream(dev, APEX_AUDIO_DIR_OUT, &f_stereo, &s1)) &&
        NT_SUCCESS(AudioOpenStream(dev, APEX_AUDIO_DIR_OUT, &f_stereo, &s2)) &&
        NT_SUCCESS(AudioStartStream(dev, s1)) && NT_SUCCESS(AudioStartStream(dev, s2))) {
        for (uint32_t i = 0U; i < 32U; ++i) {
            tx_buf[i * 2U + 0U] = 25000;
            tx_buf[i * 2U + 1U] = -25000;
        }
        uint32_t w1 = 0U, w2 = 0U;
        if (NT_SUCCESS(AudioWritePcm(dev, s1, tx_buf, 32U * 4U, &w1)) && w1 == 128U &&
            NT_SUCCESS(AudioWritePcm(dev, s2, tx_buf, 32U * 4U, &w2)) && w2 == 128U &&
            NT_SUCCESS(AudioPumpDma(dev, 32U)) &&
            dev->LastDacBuf[0] == 32767 && dev->LastDacBuf[1] == -32768) {
            ok_mix = TRUE;
        }
        (void)AudioCloseStream(dev, s2);
        (void)AudioCloseStream(dev, s1);
    }

    /* 4, 5, 6. WaveOut + WaveIn + Full-Duplex Loopback */
    uint32_t sout = 0U, sin = 0U;
    if (ok_mix &&
        NT_SUCCESS(AudioOpenStream(dev, APEX_AUDIO_DIR_OUT, &f_stereo, &sout)) &&
        NT_SUCCESS(AudioOpenStream(dev, APEX_AUDIO_DIR_IN, &f_stereo, &sin)) &&
        NT_SUCCESS(AudioStartStream(dev, sout)) && NT_SUCCESS(AudioStartStream(dev, sin))) {
        Ac97SetLoopback(dev, TRUE);
        for (uint32_t i = 0U; i < 32U; ++i) {
            tx_buf[i * 2U + 0U] = (int16_t)(1000 + (int32_t)(i * 100U));
            tx_buf[i * 2U + 1U] = (int16_t)(-1000 - (int32_t)(i * 100U));
        }
        uint32_t nw = 0U, nr = 0U;
        if (NT_SUCCESS(AudioWritePcm(dev, sout, tx_buf, 32U * 4U, &nw)) && nw == 128U &&
            NT_SUCCESS(AudioPumpDma(dev, 32U)) && dev->DmaOutIrqs > 0ULL && dev->DmaInIrqs > 0ULL) {
            ok_out = TRUE;
            if (NT_SUCCESS(AudioReadPcm(dev, sin, rx_buf, 32U * 4U, &nr)) && nr == 128U) {
                ok_in = TRUE;
                BOOLEAN match = TRUE;
                for (uint32_t i = 0U; i < 64U; ++i) {
                    if (rx_buf[i] != tx_buf[i]) match = FALSE;
                }
                ok_duplex = match;
            }
        }

        /* 7. Volume & Mute attenuation */
        if (ok_duplex) {
            Ac97SetMasterVolume(dev, 128U, FALSE); /* 50% */
            if (NT_SUCCESS(AudioWritePcm(dev, sout, tx_buf, 32U * 4U, &nw)) &&
                NT_SUCCESS(AudioPumpDma(dev, 32U)) &&
                dev->LastDacBuf[0] == 500 && dev->LastDacBuf[1] == -500) {
                Ac97SetMasterVolume(dev, 256U, TRUE); /* Muted */
                if (NT_SUCCESS(AudioWritePcm(dev, sout, tx_buf, 32U * 4U, &nw)) &&
                    NT_SUCCESS(AudioPumpDma(dev, 32U)) &&
                    dev->LastDacBuf[0] == 0 && dev->LastDacBuf[1] == 0) {
                    ok_vol = TRUE;
                }
            }
            Ac97SetMasterVolume(dev, 256U, FALSE);
        }

        /* 8. Underrun silence & recovery */
        if (ok_vol) {
            uint32_t u_before = dev->Streams[sout].Underruns;
            if (NT_SUCCESS(AudioPumpDma(dev, 16U)) &&
                dev->Streams[sout].Underruns == u_before + 1U &&
                dev->LastDacBuf[0] == 0) {
                ok_xrun = TRUE;
            }
        }
        (void)AudioCloseStream(dev, sin);
        (void)AudioCloseStream(dev, sout);
    }

    /* 9. Clean controller reset */
    if (ok_xrun && NT_SUCCESS(Ac97Reset(dev)) &&
        dev->DmaOutIrqs == 0ULL && dev->DmaInIrqs == 0ULL && !dev->LoopbackEnabled) {
        ok_reset = TRUE;
    }

    ExFreePoolWithTag(rx_buf, M37_ST_TAG);
    ExFreePoolWithTag(tx_buf, M37_ST_TAG);
    ExFreePoolWithTag(dev, M37_ST_TAG);

    APEX_POOL_STATS pool_after;
    ExQueryPoolStats(&pool_after);
    uint64_t pages_after = Mm64GetActivePages();
    BOOLEAN ok_leaks = (pool_after.AllocatedBytes == pool_before.AllocatedBytes) &&
                       (pages_after == pages_before);

    if (ok_ac97 && ok_fmt && ok_mix && ok_out && ok_in &&
        ok_duplex && ok_vol && ok_xrun && ok_reset && ok_leaks) {
        HalDisplayString("[M37_AUDIO_PASS] ac97=OK fmt=OK mix=OK out=OK in=OK duplex=OK vol=OK xrun=OK reset=OK leaks=0\n");
        return TRUE;
    }

    HalDisplayString("[M37_AUDIO_FAIL] ");
    if (!ok_ac97)   HalDisplayString("ac97 ");
    if (!ok_fmt)    HalDisplayString("fmt ");
    if (!ok_mix)    HalDisplayString("mix ");
    if (!ok_out)    HalDisplayString("out ");
    if (!ok_in)     HalDisplayString("in ");
    if (!ok_duplex) HalDisplayString("duplex ");
    if (!ok_vol)    HalDisplayString("vol ");
    if (!ok_xrun)   HalDisplayString("xrun ");
    if (!ok_reset)  HalDisplayString("reset ");
    if (!ok_leaks)  HalDisplayString("leaks ");
    HalDisplayString("\n");
    return FALSE;
}
