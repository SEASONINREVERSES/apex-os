#ifndef APEX_AUDIO_M37_H
#define APEX_AUDIO_M37_H

#include "apex_types.h"

/* ============================================================================
 * Apex OS Milestone 37 - Basic Full-Duplex Audio (AC'97 + PCM Mixer, M37-T01..T10)
 * Clean-room MIT implementation providing:
 *   1. Intel ICH AC'97 controller abstraction (NAM mixer + NABM 32-entry BDL)
 *   2. PCM format validation (8/16-bit, mono/stereo, VRA sample rates)
 *   3. Saturating 4-stream software mixer with per-stream & master volume/mute
 *   4. Simultaneous full-duplex WaveOut (playback) & WaveIn (capture) rings
 *   5. XRUN (underrun/overrun) silence/drop protection & clean reset
 * ============================================================================ */

#ifndef STATUS_BUFFER_TOO_SMALL
#define STATUS_BUFFER_TOO_SMALL        ((NTSTATUS)0xC0000023U)
#endif
#ifndef STATUS_INSUFFICIENT_RESOURCES
#define STATUS_INSUFFICIENT_RESOURCES  ((NTSTATUS)0xC000009AU)
#endif
#ifndef STATUS_DEVICE_NOT_READY
#define STATUS_DEVICE_NOT_READY        ((NTSTATUS)0xC00000A3U)
#endif
#ifndef STATUS_NOT_SUPPORTED
#define STATUS_NOT_SUPPORTED           ((NTSTATUS)0xC00000BBU)
#endif
#ifndef STATUS_MORE_ENTRIES
#define STATUS_MORE_ENTRIES            ((NTSTATUS)0x00000105U)
#endif

#define AC97_BDL_ENTRIES      32U
#define AC97_BDL_FLAG_IOC     0x8000U
#define AC97_BDL_FLAG_BUP     0x4000U

#define APEX_AUDIO_MAX_STREAMS 4U
#define APEX_AUDIO_RING_BYTES  4096U
#define APEX_AUDIO_DMA_FRAMES  128U  /* 128 stereo S16 frames = 512 bytes per DMA quantum */

typedef enum _APEX_AUDIO_DIR {
    APEX_AUDIO_DIR_OUT = 0,
    APEX_AUDIO_DIR_IN  = 1
} APEX_AUDIO_DIR;

typedef enum _APEX_AUDIO_STATE {
    APEX_AUDIO_STOPPED = 0,
    APEX_AUDIO_RUNNING = 1,
    APEX_AUDIO_PAUSED  = 2
} APEX_AUDIO_STATE;

typedef struct _APEX_PCM_FORMAT {
    uint32_t SampleRate;    /* 8000, 16000, 22050, 44100, 48000 */
    uint16_t Channels;      /* 1 (mono) or 2 (stereo) */
    uint16_t BitsPerSample; /* 8 or 16 */
} APEX_PCM_FORMAT;

typedef struct _AC97_BDL_ENTRY {
    uint32_t BufAddr;
    uint16_t SampleCount;
    uint16_t Flags;
} AC97_BDL_ENTRY;

typedef struct _APEX_AUDIO_STREAM {
    BOOLEAN          InUse;
    APEX_AUDIO_DIR   Dir;
    APEX_AUDIO_STATE State;
    APEX_PCM_FORMAT  Format;
    uint16_t         Volume; /* 0..256 (256 = unity gain 1.0) */
    BOOLEAN          Muted;
    uint8_t          Ring[APEX_AUDIO_RING_BYTES];
    uint32_t         Head;
    uint32_t         Tail;
    uint32_t         Count;
    uint64_t         BytesProcessed;
    uint32_t         Underruns;
    uint32_t         Overruns;
} APEX_AUDIO_STREAM;

typedef struct _APEX_AC97_DEV {
    BOOLEAN           Initialized;
    BOOLEAN           CodecReady;
    BOOLEAN           VraSupported;
    BOOLEAN           LoopbackEnabled;
    uint32_t          OutputRate;
    uint32_t          InputRate;
    uint16_t          MasterVolume; /* 0..256 (256 = unity) */
    BOOLEAN           MasterMuted;
    /* NABM Buffer Descriptor Lists (Out & In) */
    AC97_BDL_ENTRY    OutBdl[AC97_BDL_ENTRIES];
    AC97_BDL_ENTRY    InBdl[AC97_BDL_ENTRIES];
    uint8_t           OutCiv;
    uint8_t           OutLvi;
    uint8_t           InCiv;
    uint8_t           InLvi;
    uint64_t          DmaOutIrqs;
    uint64_t          DmaInIrqs;
    /* Hardware DAC/ADC DMA staging buffers (stereo S16_LE) */
    int16_t           LastDacBuf[APEX_AUDIO_DMA_FRAMES * 2U];
    int16_t           LastAdcBuf[APEX_AUDIO_DMA_FRAMES * 2U];
    uint32_t          LastDacFrames;
    uint32_t          LastAdcFrames;
    /* Active software streams */
    APEX_AUDIO_STREAM Streams[APEX_AUDIO_MAX_STREAMS];
} APEX_AC97_DEV;

/* Controller lifecycle & controls */
NTSTATUS Ac97Init(APEX_AC97_DEV *dev);
NTSTATUS Ac97Reset(APEX_AC97_DEV *dev);
NTSTATUS Ac97SetRate(APEX_AC97_DEV *dev, APEX_AUDIO_DIR dir, uint32_t rate_hz);
void     Ac97SetMasterVolume(APEX_AC97_DEV *dev, uint16_t vol_0_256, BOOLEAN muted);
void     Ac97SetLoopback(APEX_AC97_DEV *dev, BOOLEAN enabled);

/* Format & software mixer helpers */
BOOLEAN  AudioValidateFormat(const APEX_PCM_FORMAT *fmt);
uint32_t AudioBytesPerFrame(const APEX_PCM_FORMAT *fmt);
uint32_t AudioBytesPerSecond(const APEX_PCM_FORMAT *fmt);
int16_t  AudioClampS16(int32_t sample);

/* Stream lifecycle & I/O */
NTSTATUS AudioOpenStream(APEX_AC97_DEV *dev, APEX_AUDIO_DIR dir, const APEX_PCM_FORMAT *fmt,
                         uint32_t *out_stream_id);
NTSTATUS AudioCloseStream(APEX_AC97_DEV *dev, uint32_t stream_id);
NTSTATUS AudioStartStream(APEX_AC97_DEV *dev, uint32_t stream_id);
NTSTATUS AudioPauseStream(APEX_AC97_DEV *dev, uint32_t stream_id);
NTSTATUS AudioResumeStream(APEX_AC97_DEV *dev, uint32_t stream_id);
NTSTATUS AudioStopStream(APEX_AC97_DEV *dev, uint32_t stream_id);
NTSTATUS AudioSetStreamVolume(APEX_AC97_DEV *dev, uint32_t stream_id, uint16_t vol_0_256, BOOLEAN muted);

NTSTATUS AudioWritePcm(APEX_AC97_DEV *dev, uint32_t stream_id, const void *data, uint32_t len, uint32_t *out_written);
NTSTATUS AudioReadPcm(APEX_AC97_DEV *dev, uint32_t stream_id, void *out_buf, uint32_t cap, uint32_t *out_read);

/* Full-duplex DMA pump (runs 1 hardware quantum: mixes DAC, loops/captures ADC) */
NTSTATUS AudioInjectExternalAdc(APEX_AC97_DEV *dev, const int16_t *stereo_frames, uint32_t frame_count);
NTSTATUS AudioPumpDma(APEX_AC97_DEV *dev, uint32_t frame_count);

/* Kernel M37 self-test entrypoint */
BOOLEAN M37RunKernelSelfTest(void);

#endif /* APEX_AUDIO_M37_H */
