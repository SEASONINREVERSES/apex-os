# Paragon OS Milestone 37: Full-Duplex Audio Design (`0.4.8`)

## 1. Scope & ReactOS AC'97 / PortCls Audit
Milestone 37 delivers a clean-room MIT Intel ICH AC'97 full-duplex audio controller and multi-stream saturating PCM software mixer (`public/include/apex_audio_m37.h`, `drivers/audio/ac97_audio.c`).
- **`ros-ac97-audio` (`drivers/wdm/audio/drivers/ac97/` + `portcls/`):** Audited at ReactOS pin `9425bc517909906e8299c99653e2558c618a48bd` and recorded as `VERIFIED` / `reference` in `third_party/UPSTREAM_MANIFEST.json`. Rejected for import due to heavy C++ COM/PortCls dependency closure and mixed WDK sample/GPL-2.0 provenance risk.

## 2. 7-Row Full-Duplex Audio Contract Matrix

| Contract Area | Interface / Entrypoints | Deterministic Behavior & Invariants | Fault & Boundary Guarantees |
| :--- | :--- | :--- | :--- |
| **1. AC'97 Controller & VRA** | `Ac97Init`, `Ac97Reset`, `Ac97SetRate` | 32-entry NABM TX/RX Buffer Descriptor Lists (`IOC` flags), codec ready, Variable Rate Audio (`8000`–`48000 Hz`) | Unsupported sample rates return `STATUS_NOT_SUPPORTED`; `Ac97Reset` clears streams and DMA counters |
| **2. PCM Format Validator** | `AudioValidateFormat`, `AudioBytesPerFrame`, `AudioBytesPerSecond` | Validates `8`/`16`-bit PCM, mono/stereo (`1`/`2` ch), supported VRA rates, frame-aligned byte math | Rejects invalid channel counts (`>2`), unsupported bit depths, and unaligned writes |
| **3. Saturating Software Mixer** | `AudioPumpDma`, `AudioClampS16` | Mixes up to 4 concurrent streams into master stereo `S16_LE` DAC quantum with `[-32768, 32767]` clamping | Zero signed overflow wraparound under full-scale multi-stream peaks |
| **4. Playback (`WaveOut`)** | `AudioOpenStream`, `WritePcm`, `Start`, `Pause`, `Resume`, `Stop`, `Close` | Ring-buffered PCM playback, pause retains queued frames and outputs silence, stop flushes ring | Enforces frame alignment; advances `OutCiv`/`OutLvi` & `DmaOutIrqs` |
| **5. Capture (`WaveIn`)** | `AudioOpenStream`, `ReadPcm`, `AudioInjectExternalAdc` | Ring-buffered PCM capture from hardware ADC quantum, supports stereo/mono S16/U8 | Non-blocking empty capture returns `STATUS_MORE_ENTRIES` |
| **6. Full-Duplex Loopback** | `Ac97SetLoopback`, `AudioPumpDma` | Simultaneous single-quantum DAC -> ADC loopback feeding active `WaveIn` streams | Bit-exact PCM round-trip at unity gain; advances both TX & RX BDL IRQs |
| **7. Volume, Mute & XRUN** | `AudioSetStreamVolume`, `Ac97SetMasterVolume` | Per-stream & master fixed-point gain (`0..256`) + mute; empty playback outputs silence (`Underruns++`), full capture drops safely (`Overruns++`) | Strictly `< 4 KiB` stack per frame (`-Wstack-usage=4096 -Werror`); `0` leaked pool bytes |
