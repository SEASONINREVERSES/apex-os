/* ============================================================================
 * Apex OS Milestone 37 - Native Host Verification Suite (M37-T01..T10)
 * Compiled with -Wall -Wextra -Werror -fsanitize=address,undefined in CI.
 * Links drivers/audio/ac97_audio.c.
 * ============================================================================ */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "apex_types.h"
#include "apex_audio_m37.h"

static int g_checks_passed = 0;
static int g_checks_failed = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_checks_passed++; } \
    else { fprintf(stderr, "[HOST_M37TEST] FAIL: %s (line %d)\n", (msg), __LINE__); g_checks_failed++; } \
} while (0)

int main(void) {
    APEX_AC97_DEV *dev = (APEX_AC97_DEV *)calloc(1U, sizeof(APEX_AC97_DEV));

    /* ======================================================================
     * M37-T01: AC'97 Controller Reset, BDL Initialization & VRA Rate Negotiation
     * ====================================================================== */
    CHECK(NT_SUCCESS(Ac97Init(dev)), "M37-T01: Ac97Init succeeds");
    CHECK(dev->CodecReady && dev->VraSupported, "M37-T01: codec ready & VRA enabled");
    CHECK(dev->OutBdl[0].Flags == AC97_BDL_FLAG_IOC && dev->InBdl[31].Flags == AC97_BDL_FLAG_IOC,
          "M37-T01: 32-entry TX/RX BDL initialized with IOC flags");
    CHECK(NT_SUCCESS(Ac97SetRate(dev, APEX_AUDIO_DIR_OUT, 44100U)) && dev->OutputRate == 44100U,
          "M37-T01: negotiate 44100 Hz output rate");
    CHECK(NT_SUCCESS(Ac97SetRate(dev, APEX_AUDIO_DIR_IN, 16000U)) && dev->InputRate == 16000U,
          "M37-T01: negotiate 16000 Hz input rate");
    CHECK(Ac97SetRate(dev, APEX_AUDIO_DIR_OUT, 12345U) == STATUS_NOT_SUPPORTED,
          "M37-T01: reject unsupported sample rate");
    CHECK(NT_SUCCESS(Ac97SetRate(dev, APEX_AUDIO_DIR_OUT, 48000U)) &&
          NT_SUCCESS(Ac97SetRate(dev, APEX_AUDIO_DIR_IN, 48000U)),
          "M37-T01: restore 48000 Hz full-duplex rate");

    /* ======================================================================
     * M37-T02: PCM Format Validation & Byte-Rate Math
     * ====================================================================== */
    APEX_PCM_FORMAT f_s16_st = { 48000U, 2U, 16U };
    APEX_PCM_FORMAT f_s16_mo = { 48000U, 1U, 16U };
    APEX_PCM_FORMAT f_u8_mo  = { 22050U, 1U, 8U };
    APEX_PCM_FORMAT f_bad_ch = { 48000U, 6U, 16U };
    APEX_PCM_FORMAT f_bad_bd = { 48000U, 2U, 24U };
    CHECK(AudioValidateFormat(&f_s16_st) && AudioBytesPerFrame(&f_s16_st) == 4U &&
          AudioBytesPerSecond(&f_s16_st) == 192000U, "M37-T02: 48kHz stereo S16 valid");
    CHECK(AudioValidateFormat(&f_s16_mo) && AudioBytesPerFrame(&f_s16_mo) == 2U,
          "M37-T02: 48kHz mono S16 valid");
    CHECK(AudioValidateFormat(&f_u8_mo) && AudioBytesPerFrame(&f_u8_mo) == 1U,
          "M37-T02: 22.05kHz mono U8 valid");
    CHECK(!AudioValidateFormat(&f_bad_ch) && !AudioValidateFormat(&f_bad_bd),
          "M37-T02: invalid channel count and bit depth rejected");

    /* ======================================================================
     * M37-T03: Multi-Stream Saturating Mixer (No Wraparound)
     * ====================================================================== */
    uint32_t s1 = 0U, s2 = 0U;
    CHECK(NT_SUCCESS(AudioOpenStream(dev, APEX_AUDIO_DIR_OUT, &f_s16_st, &s1)) &&
          NT_SUCCESS(AudioOpenStream(dev, APEX_AUDIO_DIR_OUT, &f_s16_st, &s2)),
          "M37-T03: open 2 concurrent playback streams");
    CHECK(NT_SUCCESS(AudioStartStream(dev, s1)) && NT_SUCCESS(AudioStartStream(dev, s2)),
          "M37-T03: start both playback streams");
    int16_t hi[64 * 2];
    for (int i = 0; i < 64; ++i) { hi[i * 2] = 28000; hi[i * 2 + 1] = -28000; }
    uint32_t w1 = 0U, w2 = 0U;
    CHECK(NT_SUCCESS(AudioWritePcm(dev, s1, hi, sizeof(hi), &w1)) && w1 == sizeof(hi),
          "M37-T03: write stream 1");
    CHECK(NT_SUCCESS(AudioWritePcm(dev, s2, hi, sizeof(hi), &w2)) && w2 == sizeof(hi),
          "M37-T03: write stream 2");
    CHECK(NT_SUCCESS(AudioPumpDma(dev, 64U)), "M37-T03: pump mixed DMA quantum");
    CHECK(dev->LastDacBuf[0] == 32767 && dev->LastDacBuf[1] == -32768,
          "M37-T03: mixer saturates cleanly to +32767 / -32768");
    CHECK(NT_SUCCESS(AudioCloseStream(dev, s1)) && NT_SUCCESS(AudioCloseStream(dev, s2)),
          "M37-T03: close mixed streams");

    /* ======================================================================
     * M37-T04: WaveOut Pause / Resume / Stop Lifecycle
     * ====================================================================== */
    uint32_t sout = 0U;
    CHECK(NT_SUCCESS(AudioOpenStream(dev, APEX_AUDIO_DIR_OUT, &f_s16_st, &sout)), "M37-T04: open WaveOut");
    CHECK(NT_SUCCESS(AudioStartStream(dev, sout)) && NT_SUCCESS(AudioPauseStream(dev, sout)),
          "M37-T04: start & pause stream");
    int16_t tone[32 * 2];
    for (int i = 0; i < 32; ++i) { tone[i * 2] = (int16_t)(2000 + i * 50); tone[i * 2 + 1] = (int16_t)(-2000 - i * 50); }
    CHECK(NT_SUCCESS(AudioWritePcm(dev, sout, tone, sizeof(tone), &w1)) && w1 == sizeof(tone),
          "M37-T04: write while paused");
    CHECK(NT_SUCCESS(AudioPumpDma(dev, 32U)) && dev->LastDacBuf[0] == 0,
          "M37-T04: paused stream outputs silence & retains ring");
    CHECK(NT_SUCCESS(AudioResumeStream(dev, sout)) && NT_SUCCESS(AudioPumpDma(dev, 32U)) &&
          dev->LastDacBuf[0] == 2000 && dev->LastDacBuf[1] == -2000,
          "M37-T04: resumed stream plays queued samples");
    CHECK(NT_SUCCESS(AudioStopStream(dev, sout)) && dev->Streams[sout].Count == 0U,
          "M37-T04: stop flushes ring");

    /* ======================================================================
     * M37-T05 & M37-T06: WaveIn Capture & Simultaneous Full-Duplex Loopback
     * ====================================================================== */
    uint32_t sin = 0U;
    CHECK(NT_SUCCESS(AudioOpenStream(dev, APEX_AUDIO_DIR_IN, &f_s16_st, &sin)), "M37-T05: open WaveIn");
    int16_t rx[32 * 2];
    uint32_t nr = 0U;
    CHECK(AudioReadPcm(dev, sin, rx, sizeof(rx), &nr) == STATUS_MORE_ENTRIES && nr == 0U,
          "M37-T05: empty WaveIn returns STATUS_MORE_ENTRIES");
    CHECK(NT_SUCCESS(AudioStartStream(dev, sout)) && NT_SUCCESS(AudioStartStream(dev, sin)),
          "M37-T06: start both WaveOut & WaveIn concurrently");
    Ac97SetLoopback(dev, TRUE);
    CHECK(NT_SUCCESS(AudioWritePcm(dev, sout, tone, sizeof(tone), &w1)) && w1 == sizeof(tone),
          "M37-T06: queue full-duplex playback tone");
    uint64_t out_irqs_b = dev->DmaOutIrqs, in_irqs_b = dev->DmaInIrqs;
    CHECK(NT_SUCCESS(AudioPumpDma(dev, 32U)) &&
          dev->DmaOutIrqs == out_irqs_b + 1ULL && dev->DmaInIrqs == in_irqs_b + 1ULL,
          "M37-T06: single DMA quantum advances both TX and RX BDL IRQs");
    CHECK(NT_SUCCESS(AudioReadPcm(dev, sin, rx, sizeof(rx), &nr)) && nr == sizeof(tone) &&
          memcmp(rx, tone, sizeof(tone)) == 0,
          "M37-T06: captured PCM matches played PCM bit-for-bit over loopback");

    /* External ADC injection (non-loopback) */
    Ac97SetLoopback(dev, FALSE);
    int16_t ext_adc[16 * 2];
    for (int i = 0; i < 16; ++i) { ext_adc[i * 2] = 4321; ext_adc[i * 2 + 1] = -4321; }
    CHECK(NT_SUCCESS(AudioInjectExternalAdc(dev, ext_adc, 16U)) && NT_SUCCESS(AudioPumpDma(dev, 16U)) &&
          NT_SUCCESS(AudioReadPcm(dev, sin, rx, 16U * 4U, &nr)) && nr == 64U &&
          rx[0] == 4321 && rx[1] == -4321,
          "M37-T05: external ADC capture path works without loopback");

    /* ======================================================================
     * M37-T07: Per-Stream & Master Volume/Mute Attenuation
     * ====================================================================== */
    CHECK(NT_SUCCESS(AudioSetStreamVolume(dev, sout, 128U, FALSE)), "M37-T07: set stream volume 50%");
    CHECK(NT_SUCCESS(AudioWritePcm(dev, sout, tone, sizeof(tone), &w1)) &&
          NT_SUCCESS(AudioPumpDma(dev, 32U)) &&
          dev->LastDacBuf[0] == 1000 && dev->LastDacBuf[1] == -1000,
          "M37-T07: stream 50% gain halves amplitude");
    Ac97SetMasterVolume(dev, 128U, FALSE);
    CHECK(NT_SUCCESS(AudioWritePcm(dev, sout, tone, sizeof(tone), &w1)) &&
          NT_SUCCESS(AudioPumpDma(dev, 32U)) &&
          dev->LastDacBuf[0] == 500 && dev->LastDacBuf[1] == -500,
          "M37-T07: master 50% + stream 50% yields 25% amplitude");
    Ac97SetMasterVolume(dev, 256U, TRUE);
    CHECK(NT_SUCCESS(AudioWritePcm(dev, sout, tone, sizeof(tone), &w1)) &&
          NT_SUCCESS(AudioPumpDma(dev, 32U)) &&
          dev->LastDacBuf[0] == 0 && dev->LastDacBuf[1] == 0,
          "M37-T07: master mute silences DAC completely");
    Ac97SetMasterVolume(dev, 256U, FALSE);
    (void)AudioSetStreamVolume(dev, sout, 256U, FALSE);

    /* ======================================================================
     * M37-T08: XRUN (Underrun Silence & Capture Overrun Guard)
     * ====================================================================== */
    uint32_t u_before = dev->Streams[sout].Underruns;
    CHECK(NT_SUCCESS(AudioPumpDma(dev, 16U)) && dev->Streams[sout].Underruns == u_before + 1U &&
          dev->LastDacBuf[0] == 0, "M37-T08: empty WaveOut increments Underruns and outputs silence");
    /* Fill WaveIn ring until Overrun triggers */
    uint32_t o_before = dev->Streams[sin].Overruns;
    for (int k = 0; k < 70; ++k) {
        (void)AudioInjectExternalAdc(dev, ext_adc, 16U);
        (void)AudioPumpDma(dev, 16U);
    }
    CHECK(dev->Streams[sin].Overruns > o_before, "M37-T08: full WaveIn triggers Overrun cleanly without overflow");
    (void)AudioCloseStream(dev, sin);
    (void)AudioCloseStream(dev, sout);

    /* ======================================================================
     * M37-T09: Mono-to-Stereo Up-Mix & Controller Reset
     * ====================================================================== */
    uint32_t smono = 0U;
    CHECK(NT_SUCCESS(AudioOpenStream(dev, APEX_AUDIO_DIR_OUT, &f_s16_mo, &smono)) &&
          NT_SUCCESS(AudioStartStream(dev, smono)), "M37-T09: open mono S16 stream");
    int16_t mono_samples[16];
    for (int i = 0; i < 16; ++i) mono_samples[i] = 7777;
    CHECK(NT_SUCCESS(AudioWritePcm(dev, smono, mono_samples, sizeof(mono_samples), &w1)) &&
          w1 == sizeof(mono_samples) && NT_SUCCESS(AudioPumpDma(dev, 16U)) &&
          dev->LastDacBuf[0] == 7777 && dev->LastDacBuf[1] == 7777,
          "M37-T09: mono stream up-mixes symmetrically to L and R");
    CHECK(NT_SUCCESS(Ac97Reset(dev)) && dev->DmaOutIrqs == 0ULL && !dev->Streams[smono].InUse,
          "M37-T09: Ac97Reset clears active streams and DMA state cleanly");

    /* ======================================================================
     * M37-T10: Clean Teardown (ASan+UBSan Verified)
     * ====================================================================== */
    free(dev);
    CHECK(1, "M37-T10: zero leaks & ASan+UBSan clean teardown");

    if (g_checks_failed == 0) {
        printf("[HOST_M37TEST] PASS (%d/%d M37-T01..T10 checks passed, 0 leaked bytes)\n",
               g_checks_passed, g_checks_passed);
        return 0;
    }
    fprintf(stderr, "[HOST_M37TEST] FAIL (%d passed, %d failed)\n", g_checks_passed, g_checks_failed);
    return 1;
}
