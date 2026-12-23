# Paragon OS Milestone 37 Report (`0.4.8` Target — Basic Full-Duplex Audio)

## 1. Summary
Milestone 37 implements and verifies the clean-room MIT Intel ICH AC'97 full-duplex controller and saturating PCM software mixer (`public/include/apex_audio_m37.h`, `drivers/audio/ac97_audio.c`), kernel-mode self-test (`drivers/audio/m37_selftest.c`), native ASan+UBSan host test suite (`tools/host_m37test.c`), and QEMU serial log verifier (`tools/verify_qemu_log.sh --m37` & `--m37-self-test`). `VERSION` remains held at `0.4.1` so M30.1 release-bundle checks stay green.

## 2. Verification Matrix (`M37-T01`–`T10`)

| Test ID | Scope | Offline Verification Result |
| :--- | :--- | :--- |
| **M37-T01** | AC'97 Init, 32-entry TX/RX BDL & VRA sample rate negotiation | **PASS** (`host_m37test` ASan+UBSan + kernel self-test `ac97=OK`) |
| **M37-T02** | PCM format validation (`S16_LE`/`U8`, mono/stereo) & byte-rate math | **PASS** (`host_m37test` ASan+UBSan + kernel self-test `fmt=OK`) |
| **M37-T03** | Multi-stream saturating mixer (`+32767` / `-32768` clamping) | **PASS** (`host_m37test` ASan+UBSan + kernel self-test `mix=OK`) |
| **M37-T04** | `WaveOut` playback lifecycle (`Start`/`Pause`/`Resume`/`Stop`) | **PASS** (`host_m37test` ASan+UBSan + kernel self-test `out=OK`) |
| **M37-T05** | `WaveIn` capture ring, empty `STATUS_MORE_ENTRIES` & external ADC | **PASS** (`host_m37test` ASan+UBSan + kernel self-test `in=OK`) |
| **M37-T06** | Simultaneous full-duplex loopback (bit-exact DAC -> ADC round-trip) | **PASS** (`host_m37test` ASan+UBSan + kernel self-test `duplex=OK`) |
| **M37-T07** | Per-stream & master volume (`0..256`) and mute attenuation | **PASS** (`host_m37test` ASan+UBSan + kernel self-test `vol=OK`) |
| **M37-T08** | XRUN handling (underrun silence & capture overrun bounds protection) | **PASS** (`host_m37test` ASan+UBSan + kernel self-test `xrun=OK`) |
| **M37-T09** | Mono-to-stereo up-mix & clean controller `Ac97Reset` | **PASS** (`host_m37test` ASan+UBSan + kernel self-test `reset=OK`) |
| **M37-T10** | Zero pool/page leaks, `< 4 KiB` stack frames & negative verifier (`6/6`) | **PASS** (`41/41` host checks, `0` leaked bytes; `6/6` negative mutations -> `226/226` total / `217/217` auto) |

## 3. Offline Build & Gate Evidence
- `host_m37test_asan` (`-Wall -Wextra -Werror -fsanitize=address,undefined`): **`41/41` PASS, `0` leaked bytes**.
- `-Wstack-usage=4096 -Werror` on `drivers/audio/ac97_audio.c` and `drivers/audio/m37_selftest.c`: **PASS** (`0` warnings).
- `make host-check`: **PASS** (all 15 host test suites including `host_m37test`).
- `make ARCH=amd64 build/amd64/apex_krnl64.elf` (normal + `RELAY=1`) & `make ARCH=i386 build/apex_krnl.elf`: **PASS** (`0` warnings).
- `tools/verify_m31_reuse_controls.py` (`--self-test` + `--repo-root .`): **PASS** (`8/8` negative mutations rejected).
- `tools/verify_qemu_log.sh --m37-self-test`: **PASS** (`6/6` negative mutations rejected -> **`226/226`** total / **`217/217`** automatic on `main`).
- Live GitHub Actions CI run: pending push of M37 commit.
