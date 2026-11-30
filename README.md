# Project Monolith: Apex OS

Clean-room dual-architecture (`i386` + `amd64`) Windows NT/2000/Server 2003-inspired operating system featuring a two-stage host/target build system, Ring 3 SSE/SSE2 support, a double-buffered BGA `800x600x32` desktop (`win32k.sys`), 13 built-in native FOSS apps, and Tier 1–3 Win32 / selective Wine LGPL-2.1 / Qt 5.15 LTS compatibility infrastructure.

## Repository Layout

- `base/` — Multiboot bootloaders (`i386` & `amd64`), HAL, NT Executive (`ke`, `mm`, `ob`, `ps`, `io`, `cm`, `lpc`, `se`), OOBE installer, `ntdll`, and declarative `.spec` subsystem tables (`kernel32`, `user32`, `gdi32`, `advapi32`, `ws2_32`).
- `drivers/` — ATA PIO, FAT32, TJF (MFT/WAL), BGA `800x600x32` framebuffer, PS/2 input, ACPI.
- `windows/` — Double-buffered `win32k.sys` compositor, DejaVu alpha-blended font engine, Adwaita icon renderer, themes, wallpapers, splash screen.
- `shell/` & `apps/` — Interactive desktop shell and 13 built-in native FOSS apps.
- `lib/` — Freestanding shared libraries compiled identically for Stage-1 host tests and both kernels (`apex_cmlib`, `apex_tjflib`, `apex_seh`, `apex_test`, `apex_ldr`, `apex_k32`, `apex_win32`, `apex_compat`).
- `net/`, `com/`, `termsrv/`, `mergedcomponents/`, `tools/`, `public/include/` — NDIS/RTL8139 + TCP/IPv4/AFD stack, COM ABI, Terminal Services, registry/staging manifests, and host build/test tools.
- `docs/` — Architecture specification and phased compatibility roadmap.
- `patches/` — Reserved for Apex-specific upstream diffs (upstream trees are fetched out-of-tree via `tools/fetch_upstream_sources.sh` into git-ignored `third_party/`).

## Quick Build (Linux x86_64)

    make host-check
    make ARCH=i386
    make ARCH=amd64

Cross-compile with Clang/LLD (including from ARM64 hosts):

    make ARCH=i386 TOOLCHAIN=clang
    make ARCH=amd64 TOOLCHAIN=clang

Enable return-value and `LastError` API call tracing:

    make ARCH=amd64 RELAY=1

## Out-of-Tree Upstream Sources

To fetch optional upstream compatibility sources (`third_party/` is git-ignored to keep core history lean):

    ./tools/fetch_upstream_sources.sh

## Licensing & Clean-Room Boundary

The Apex OS core (`base/`, `drivers/`, `windows/`, `shell/`, `apps/`, `lib/`, `net/`, `com/`, `termsrv/`, `tools/`) is clean-room source code and strictly sealed from Wine internal headers. `ws2_32.dll` is owned by Apex-Native Core (backed by `net/tcpip` AFD sockets). See `THIRD_PARTY_LICENSES.md` for all external asset and optional upstream runtime licenses.
