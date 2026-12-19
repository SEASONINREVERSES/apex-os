# Apex OS / Ape X `v0.5.0` Release Notes (PRE-PROMOTION DRAFT)

> **PRE-PROMOTION DRAFT — NOT TAGGED OR PUBLISHED.** `VERSION` remains `0.4.5` until the final single-SHA `release-candidate.yml` qualification run completes and the project owner (JW) explicitly authorizes version bump, tagging, and publication.

## Highlights Since `v0.4.5`

- **PCI `virtio-gpu` 2D Display Driver & Automatic BGA Fallback (M46):** Added a modern Virtio 1.0 PCI `virtio-gpu-pci` 2D scanout driver (`800x600x32`, `B8G8R8X8_UNORM`) with Ring 3 dirty-rect flushing (`SYSCALL64_USER_END_PAINT`), automatic fallback to Bochs BGA (`no_device` and `apex_virtio_gpu=fail`), and deterministic offline `APEX_BUILD_ID`. Qualified with same-boot post-fault `EXTM28.EXE` desktop recovery on pure `virtio-gpu-pci`.
- **Large-Image Streaming PE64 Loader, VFAT LFN, TLS & x64 Unwind (M47):** Added read-only VFAT LFN resolution, `O(1)`-pool page-backed streaming PE64 image loading (`>= 34 MiB` at `~286 KiB` peak kernel pool), a `2.5 GiB` rebase VA arena with `IMAGE_FILE_RELOCS_STRIPPED` fixed-base enforcement, topological `DllMain` attach/reverse detach, PE32+ static TLS (dir 9), and guest-usable x64 `.pdata`/`UNWIND_INFO` virtual unwinding (`RtlAddFunctionTable`/`RtlLookupFunctionEntry`/`RtlVirtualUnwind`).
- **Reproducible Offline Upstream Wine `10.0` PE64 DLLs (M48):** Pinned unmodified upstream `wine-10.0` (`2e9cb99369e5`, `LGPL-2.1-or-later`) `SHLWAPI.DLL` and `VERSION.DLL`, built deterministically offline (`Build 1 == Build 2`) with a full `LGPL-2.1` corresponding-source bundle, zero-leak WO 6 teardown, and native Windows NT parity.
- **Live Upstream ICU-Free Qt `5.15.2` Qualification (M49):** Closed 100% of OS imports (`8` PEs, `21` OS DLLs, `1,129` refs, `0` missing) across `671` append-only core DLL exports (preserving all `331` locked `v0.4.5` ordinals) and `15` reproducible MIT Tier 2 DLLs (`102` exports). Pinned official ICU-free Qt `5.15.2` (`WO8QT.EXE` + `platforms/qwindows.dll`) renders, responds to real PS/2 `Space` (`63,456` `#1E50A0` → `#1E963C` pixels) and `Escape` (`rc=0`), tears down with `0` leaks, and recovers same-boot `gui-release` desktop on **both** BGA `800x600x32` and pure `virtio-gpu` 2D.
- **Hermetic Offline Release Media & Hardening (M45 + M50):** Digest-pinned offline `--network=none` double-build media reproducibility (`WO 7`), GNU Make `4.3+` grouped targets & header depfiles (`WO 3`), locked core DLL ABI enforcement (`WO 5`), mandatory `WO 6` lifecycle & post-fault desktop gating, and unified exact-bundle M46–M49 qualification inside `release-candidate.yml`.

## Explicit Support Boundaries & Known Limitations

- **QEMU VM Preview Only:** Qualified in QEMU (`-vga std` BGA `800x600x32` and `-vga none -device virtio-gpu-pci` 2D `800x600x32`); no 3D, dynamic resize, or bare-metal physical GPU claims.
- **Qt `5.15.2` Licensing Boundary:** Upstream Qt `5.15.2` (`LGPL-3.0-only`) is verified strictly in CI qualification and is **not** shipped inside the base release archive/ISO/disk template.
- **Networking & Audio:** Isolated-peer UDP RTL8139 networking only (no Ring 3 Winsock TCP/DNS/DHCP/Internet) and playback-only Intel ICH AC'97 audio (no capture/full-duplex).
- **Termux GNU Make `4.3+`:** Currently **`unqualified`** on-device (Ubuntu x86_64 GNU Make `4.3+` verified in CI).
- **Shelved / Deprecated:** exFAT remains shelved and removed; standalone i386 remains frozen at `i386-freeze-v0.2.38c`.

## Corresponding Source & License Notices

Original Apex OS code and the 15 M49 Tier 2 DLLs are MIT-licensed (`LICENSE`). Unmodified copyleft components ship with their full license texts and corresponding source per `THIRD_PARTY_LICENSES.md`: GNU GRUB `2.14` (`GPL-3.0-or-later`), ReactOS `null.c` (`GPL-2.0-or-later`), and upstream Wine `10.0` selective PE64 DLLs (`LGPL-2.1-or-later`).
