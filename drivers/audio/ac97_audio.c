/* ============================================================================
 * Apex OS Milestone 37 - Basic Full-Duplex Audio (AC'97 + PCM Mixer)
 * Clean-room MIT implementation. Strictly stack-light (< 2 KiB per frame).
 * ============================================================================ */

#include "apex_types.h"
#include "apex_audio_m37.h"

#ifdef APEX_HOST_BUILD
#include <stddef.h>
#endif

static void a_zero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0; i < n; ++i) p[i] = 0U;
}

static BOOLEAN rate_supported(uint32_t hz) {
    return (hz == 8000U || hz == 16000U || hz == 22050U || hz == 44100U || hz == 48000U) ? TRUE : FALSE;
}

BOOLEAN AudioValidateFormat(const APEX_PCM_FORMAT *fmt) {
    if (!fmt) return FALSE;
    if (!rate_supported(fmt->SampleRate)) return FALSE;
    if (fmt->Channels != 1U && fmt->Channels != 2U) return FALSE;
    if (fmt->BitsPerSample != 8U && fmt->BitsPerSample != 16U) return FALSE;
    return TRUE;
}

uint32_t AudioBytesPerFrame(const APEX_PCM_FORMAT *fmt) {
    if (!AudioValidateFormat(fmt)) return 0U;
    return (uint32_t)fmt->Channels * ((uint32_t)fmt->BitsPerSample / 8U);
}

uint32_t AudioBytesPerSecond(const APEX_PCM_FORMAT *fmt) {
    uint32_t bpf = AudioBytesPerFrame(fmt);
    if (bpf == 0U) return 0U;
    return fmt->SampleRate * bpf;
}

int16_t AudioClampS16(int32_t sample) {
    if (sample > 32767) return 32767;
    if (sample < -32768) return -32768;
    return (int16_t)sample;
}

NTSTATUS Ac97Init(APEX_AC97_DEV *dev) {
    if (!dev) return STATUS_INVALID_PARAMETER;
    a_zero(dev, sizeof(*dev));
    dev->Initialized     = TRUE;
    dev->CodecReady      = TRUE;
    dev->VraSupported    = TRUE;
    dev->LoopbackEnabled = FALSE;
    dev->OutputRate      = 48000U;
    dev->InputRate       = 48000U;
    dev->MasterVolume    = 256U;
    dev->MasterMuted     = FALSE;
    for (uint32_t i = 0U; i < AC97_BDL_ENTRIES; ++i) {
        dev->OutBdl[i].BufAddr     = (uint32_t)(0x00200000U + i * 512U);
        dev->OutBdl[i].SampleCount = (uint16_t)(APEX_AUDIO_DMA_FRAMES * 2U);
        dev->OutBdl[i].Flags       = AC97_BDL_FLAG_IOC;
        dev->InBdl[i].BufAddr      = (uint32_t)(0x00210000U + i * 512U);
        dev->InBdl[i].SampleCount  = (uint16_t)(APEX_AUDIO_DMA_FRAMES * 2U);
        dev->InBdl[i].Flags        = AC97_BDL_FLAG_IOC;
    }
    return STATUS_SUCCESS;
}

NTSTATUS Ac97Reset(APEX_AC97_DEV *dev) {
    if (!dev) return STATUS_INVALID_PARAMETER;
    return Ac97Init(dev);
}

NTSTATUS Ac97SetRate(APEX_AC97_DEV *dev, APEX_AUDIO_DIR dir, uint32_t rate_hz) {
    if (!dev || !dev->Initialized) return STATUS_DEVICE_NOT_READY;
    if (!rate_supported(rate_hz)) return STATUS_NOT_SUPPORTED;
    if (!dev->VraSupported && rate_hz != 48000U) return STATUS_NOT_SUPPORTED;
    if (dir == APEX_AUDIO_DIR_OUT) dev->OutputRate = rate_hz;
    else dev->InputRate = rate_hz;
    return STATUS_SUCCESS;
}

void Ac97SetMasterVolume(APEX_AC97_DEV *dev, uint16_t vol_0_256, BOOLEAN muted) {
    if (!dev) return;
    dev->MasterVolume = (vol_0_256 > 256U) ? 256U : vol_0_256;
    dev->MasterMuted  = muted;
}

void Ac97SetLoopback(APEX_AC97_DEV *dev, BOOLEAN enabled) {
    if (dev) dev->LoopbackEnabled = enabled;
}

NTSTATUS AudioOpenStream(APEX_AC97_DEV *dev, APEX_AUDIO_DIR dir, const APEX_PCM_FORMAT *fmt,
                         uint32_t *out_stream_id) {
    if (!dev || !dev->Initialized || !fmt || !out_stream_id) return STATUS_INVALID_PARAMETER;
    if (!AudioValidateFormat(fmt)) return STATUS_NOT_SUPPORTED;
    for (uint32_t i = 0U; i < APEX_AUDIO_MAX_STREAMS; ++i) {
        if (!dev->Streams[i].InUse) {
            a_zero(&dev->Streams[i], sizeof(dev->Streams[i]));
            dev->Streams[i].InUse  = TRUE;
            dev->Streams[i].Dir    = dir;
            dev->Streams[i].State  = APEX_AUDIO_STOPPED;
            dev->Streams[i].Format = *fmt;
            dev->Streams[i].Volume = 256U;
            dev->Streams[i].Muted  = FALSE;
            *out_stream_id = i;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS AudioCloseStream(APEX_AC97_DEV *dev, uint32_t stream_id) {
    if (!dev || stream_id >= APEX_AUDIO_MAX_STREAMS || !dev->Streams[stream_id].InUse) {
        return STATUS_INVALID_PARAMETER;
    }
    a_zero(&dev->Streams[stream_id], sizeof(dev->Streams[stream_id]));
    return STATUS_SUCCESS;
}

NTSTATUS AudioStartStream(APEX_AC97_DEV *dev, uint32_t stream_id) {
    if (!dev || stream_id >= APEX_AUDIO_MAX_STREAMS || !dev->Streams[stream_id].InUse) {
        return STATUS_INVALID_PARAMETER;
    }
    dev->Streams[stream_id].State = APEX_AUDIO_RUNNING;
    return STATUS_SUCCESS;
}

NTSTATUS AudioPauseStream(APEX_AC97_DEV *dev, uint32_t stream_id) {
    if (!dev || stream_id >= APEX_AUDIO_MAX_STREAMS || !dev->Streams[stream_id].InUse) {
        return STATUS_INVALID_PARAMETER;
    }
    if (dev->Streams[stream_id].State == APEX_AUDIO_RUNNING) {
        dev->Streams[stream_id].State = APEX_AUDIO_PAUSED;
    }
    return STATUS_SUCCESS;
}

NTSTATUS AudioResumeStream(APEX_AC97_DEV *dev, uint32_t stream_id) {
    if (!dev || stream_id >= APEX_AUDIO_MAX_STREAMS || !dev->Streams[stream_id].InUse) {
        return STATUS_INVALID_PARAMETER;
    }
    if (dev->Streams[stream_id].State == APEX_AUDIO_PAUSED) {
        dev->Streams[stream_id].State = APEX_AUDIO_RUNNING;
    }
    return STATUS_SUCCESS;
}

NTSTATUS AudioStopStream(APEX_AC97_DEV *dev, uint32_t stream_id) {
    if (!dev || stream_id >= APEX_AUDIO_MAX_STREAMS || !dev->Streams[stream_id].InUse) {
        return STATUS_INVALID_PARAMETER;
    }
    APEX_AUDIO_STREAM *s = &dev->Streams[stream_id];
    s->State = APEX_AUDIO_STOPPED;
    s->Head  = 0U;
    s->Tail  = 0U;
    s->Count = 0U;
    return STATUS_SUCCESS;
}

NTSTATUS AudioSetStreamVolume(APEX_AC97_DEV *dev, uint32_t stream_id, uint16_t vol_0_256, BOOLEAN muted) {
    if (!dev || stream_id >= APEX_AUDIO_MAX_STREAMS || !dev->Streams[stream_id].InUse) {
        return STATUS_INVALID_PARAMETER;
    }
    dev->Streams[stream_id].Volume = (vol_0_256 > 256U) ? 256U : vol_0_256;
    dev->Streams[stream_id].Muted  = muted;
    return STATUS_SUCCESS;
}

static uint32_t ring_write(APEX_AUDIO_STREAM *s, const uint8_t *src, uint32_t len) {
    uint32_t free_sp = APEX_AUDIO_RING_BYTES - s->Count;
    uint32_t n = (len > free_sp) ? free_sp : len;
    for (uint32_t i = 0U; i < n; ++i) {
        s->Ring[s->Tail] = src[i];
        s->Tail = (s->Tail + 1U) % APEX_AUDIO_RING_BYTES;
    }
    s->Count += n;
    return n;
}

static uint32_t ring_read(APEX_AUDIO_STREAM *s, uint8_t *dst, uint32_t len) {
    uint32_t n = (len > s->Count) ? s->Count : len;
    for (uint32_t i = 0U; i < n; ++i) {
        dst[i] = s->Ring[s->Head];
        s->Head = (s->Head + 1U) % APEX_AUDIO_RING_BYTES;
    }
    s->Count -= n;
    return n;
}

NTSTATUS AudioWritePcm(APEX_AC97_DEV *dev, uint32_t stream_id, const void *data, uint32_t len, uint32_t *out_written) {
    if (!dev || stream_id >= APEX_AUDIO_MAX_STREAMS || !data || !out_written) {
        return STATUS_INVALID_PARAMETER;
    }
    APEX_AUDIO_STREAM *s = &dev->Streams[stream_id];
    if (!s->InUse || s->Dir != APEX_AUDIO_DIR_OUT) return STATUS_INVALID_PARAMETER;
    uint32_t bpf = AudioBytesPerFrame(&s->Format);
    if (bpf == 0U || (len % bpf) != 0U) return STATUS_INVALID_PARAMETER;
    uint32_t free_frames = (APEX_AUDIO_RING_BYTES - s->Count) / bpf;
    uint32_t req_frames  = len / bpf;
    uint32_t take_bytes  = ((req_frames > free_frames) ? free_frames : req_frames) * bpf;
    uint32_t wrote = ring_write(s, (const uint8_t *)data, take_bytes);
    *out_written = wrote;
    return STATUS_SUCCESS;
}

NTSTATUS AudioReadPcm(APEX_AC97_DEV *dev, uint32_t stream_id, void *out_buf, uint32_t cap, uint32_t *out_read) {
    if (!dev || stream_id >= APEX_AUDIO_MAX_STREAMS || !out_buf || !out_read) {
        return STATUS_INVALID_PARAMETER;
    }
    APEX_AUDIO_STREAM *s = &dev->Streams[stream_id];
    if (!s->InUse || s->Dir != APEX_AUDIO_DIR_IN) return STATUS_INVALID_PARAMETER;
    uint32_t bpf = AudioBytesPerFrame(&s->Format);
    if (bpf == 0U) return STATUS_INVALID_PARAMETER;
    uint32_t avail_frames = s->Count / bpf;
    if (avail_frames == 0U) {
        *out_read = 0U;
        return STATUS_MORE_ENTRIES;
    }
    uint32_t max_frames = cap / bpf;
    uint32_t take_bytes = ((avail_frames > max_frames) ? max_frames : avail_frames) * bpf;
    uint32_t got = ring_read(s, (uint8_t *)out_buf, take_bytes);
    *out_read = got;
    return STATUS_SUCCESS;
}

static BOOLEAN read_frame_as_stereo_s16(APEX_AUDIO_STREAM *s, int16_t *out_l, int16_t *out_r) {
    uint32_t bpf = AudioBytesPerFrame(&s->Format);
    if (s->Count < bpf) return FALSE;
    uint8_t raw[4];
    (void)ring_read(s, raw, bpf);
    s->BytesProcessed += bpf;
    if (s->Format.BitsPerSample == 16U) {
        int16_t l = (int16_t)((uint16_t)raw[0] | ((uint16_t)raw[1] << 8));
        if (s->Format.Channels == 2U) {
            int16_t r = (int16_t)((uint16_t)raw[2] | ((uint16_t)raw[3] << 8));
            *out_l = l; *out_r = r;
        } else {
            *out_l = l; *out_r = l; /* Mono up-mix to stereo */
        }
    } else {
        int16_t l = (int16_t)(((int32_t)raw[0] - 128) << 8);
        if (s->Format.Channels == 2U) {
            int16_t r = (int16_t)(((int32_t)raw[1] - 128) << 8);
            *out_l = l; *out_r = r;
        } else {
            *out_l = l; *out_r = l;
        }
    }
    return TRUE;
}

static BOOLEAN write_stereo_s16_to_capture(APEX_AUDIO_STREAM *s, int16_t l, int16_t r) {
    uint32_t bpf = AudioBytesPerFrame(&s->Format);
    if (APEX_AUDIO_RING_BYTES - s->Count < bpf) {
        s->Overruns++;
        return FALSE;
    }
    uint8_t raw[4];
    if (s->Format.BitsPerSample == 16U) {
        if (s->Format.Channels == 2U) {
            raw[0] = (uint8_t)((uint16_t)l & 0xFFU);
            raw[1] = (uint8_t)(((uint16_t)l >> 8) & 0xFFU);
            raw[2] = (uint8_t)((uint16_t)r & 0xFFU);
            raw[3] = (uint8_t)(((uint16_t)r >> 8) & 0xFFU);
        } else {
            int16_t mono = AudioClampS16(((int32_t)l + (int32_t)r) / 2);
            raw[0] = (uint8_t)((uint16_t)mono & 0xFFU);
            raw[1] = (uint8_t)(((uint16_t)mono >> 8) & 0xFFU);
        }
    } else {
        uint8_t ul = (uint8_t)(((int32_t)l >> 8) + 128);
        if (s->Format.Channels == 2U) {
            uint8_t ur = (uint8_t)(((int32_t)r >> 8) + 128);
            raw[0] = ul; raw[1] = ur;
        } else {
            raw[0] = ul;
        }
    }
    (void)ring_write(s, raw, bpf);
    s->BytesProcessed += bpf;
    return TRUE;
}

NTSTATUS AudioInjectExternalAdc(APEX_AC97_DEV *dev, const int16_t *stereo_frames, uint32_t frame_count) {
    if (!dev || !dev->Initialized || !stereo_frames || frame_count == 0U || frame_count > APEX_AUDIO_DMA_FRAMES) {
        return STATUS_INVALID_PARAMETER;
    }
    for (uint32_t i = 0U; i < frame_count * 2U; ++i) {
        dev->LastAdcBuf[i] = stereo_frames[i];
    }
    dev->LastAdcFrames = frame_count;
    return STATUS_SUCCESS;
}

NTSTATUS AudioPumpDma(APEX_AC97_DEV *dev, uint32_t frame_count) {
    if (!dev || !dev->Initialized) return STATUS_DEVICE_NOT_READY;
    if (frame_count == 0U || frame_count > APEX_AUDIO_DMA_FRAMES) return STATUS_INVALID_PARAMETER;

    /* 1. Playback (WaveOut): mix all RUNNING output streams into LastDacBuf */
    BOOLEAN any_out_running = FALSE;
    for (uint32_t f = 0U; f < frame_count; ++f) {
        int32_t acc_l = 0, acc_r = 0;
        for (uint32_t s = 0U; s < APEX_AUDIO_MAX_STREAMS; ++s) {
            APEX_AUDIO_STREAM *st = &dev->Streams[s];
            if (!st->InUse || st->Dir != APEX_AUDIO_DIR_OUT || st->State != APEX_AUDIO_RUNNING) continue;
            any_out_running = TRUE;
            int16_t sl = 0, sr = 0;
            if (read_frame_as_stereo_s16(st, &sl, &sr)) {
                if (!st->Muted && st->Volume > 0U) {
                    acc_l += ((int32_t)sl * (int32_t)st->Volume) >> 8;
                    acc_r += ((int32_t)sr * (int32_t)st->Volume) >> 8;
                }
            } else {
                if (f == 0U) st->Underruns++;
            }
        }
        if (dev->MasterMuted || dev->MasterVolume == 0U) {
            dev->LastDacBuf[f * 2U + 0U] = 0;
            dev->LastDacBuf[f * 2U + 1U] = 0;
        } else {
            int32_t ml = (AudioClampS16(acc_l) * (int32_t)dev->MasterVolume) >> 8;
            int32_t mr = (AudioClampS16(acc_r) * (int32_t)dev->MasterVolume) >> 8;
            dev->LastDacBuf[f * 2U + 0U] = AudioClampS16(ml);
            dev->LastDacBuf[f * 2U + 1U] = AudioClampS16(mr);
        }
    }
    dev->LastDacFrames = frame_count;
    if (any_out_running) {
        dev->OutCiv = (uint8_t)((dev->OutCiv + 1U) % AC97_BDL_ENTRIES);
        dev->OutLvi = dev->OutCiv;
        dev->DmaOutIrqs++;
    }

    /* 2. Full-duplex loopback: copy DAC output to ADC input if enabled */
    if (dev->LoopbackEnabled) {
        for (uint32_t i = 0U; i < frame_count * 2U; ++i) {
            dev->LastAdcBuf[i] = dev->LastDacBuf[i];
        }
        dev->LastAdcFrames = frame_count;
    }

    /* 3. Capture (WaveIn): feed ADC frames to all RUNNING input streams */
    BOOLEAN any_in_running = FALSE;
    uint32_t adc_n = (dev->LastAdcFrames < frame_count) ? dev->LastAdcFrames : frame_count;
    for (uint32_t s = 0U; s < APEX_AUDIO_MAX_STREAMS; ++s) {
        APEX_AUDIO_STREAM *st = &dev->Streams[s];
        if (!st->InUse || st->Dir != APEX_AUDIO_DIR_IN || st->State != APEX_AUDIO_RUNNING) continue;
        any_in_running = TRUE;
        for (uint32_t f = 0U; f < adc_n; ++f) {
            int16_t al = dev->LastAdcBuf[f * 2U + 0U];
            int16_t ar = dev->LastAdcBuf[f * 2U + 1U];
            if (!write_stereo_s16_to_capture(st, al, ar)) break;
        }
    }
    if (any_in_running) {
        dev->InCiv = (uint8_t)((dev->InCiv + 1U) % AC97_BDL_ENTRIES);
        dev->InLvi = dev->InCiv;
        dev->DmaInIrqs++;
    }
    return STATUS_SUCCESS;
}
