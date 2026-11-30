# Project Monolith: Apex OS

An experimental, clean-room dual-architecture (`i386` + `amd64`) Windows NT/2000/Server 2003-inspired operating system and Win32 compatibility-layer development platform.

> **Project Maturity:** Apex OS currently boots dual-arch kernels, runs Ring 3 PE32+ demo executables (`NATIVE.EXE`, `CMD.EXE`, `GUIAPP.EXE`), and renders a double-buffered BGA `800x600x32` desktop with 13 kernel-linked built-in apps. External Windows, Wine, and Qt 5.15 binary compatibility is **in progress**—see [docs/STATUS.md](docs/STATUS.md) for an honest component-by-component breakdown.

## Repository Layout

- `base/` — Multiboot bootloaders (`i386` & `amd64`), HAL, NT Executive (`ke`, `mm`, `ob`, `ps`, `io`, `cm`, `lpc`, `se`), OOBE installer, `ntdll`, and declarative `.spec` tables (`kernel32`, `user32`, `gdi32`, `advapi32`, `ws2_32`).
- `drivers/` — ATA PIO, FAT32, TJF (MFT/WAL), BGA `800x600x32` framebuffer, PS/2 input, ACPI.
- `windows/`, `shell/`, `apps/` — Double-buffered `win32k.sys` compositor, DejaVu fonts, Adwaita icons, desktop shell, and 13 kernel-linked built-in apps.
- `lib/` — Shared freestanding libraries compiled for both Stage-1 host tests and target kernels (`apex_cmlib`, `apex_tjflib`, `apex_seh`, `apex_test`, `apex_ldr`, `apex_k32`, `apex_win32`, `apex_compat`).
- `net/`, `com/`, `termsrv/`, `mergedcomponents/`, `tools/`, `public/include/` — NDIS/RTL8139 + ARP/ICMP/AFD stack, COM ABI, Terminal Services, registry/staging manifests, and build/test tools.
- `docs/` — [STATUS.md](docs/STATUS.md) (component maturity), [ARCHITECTURE.md](docs/ARCHITECTURE.md), and [ROADMAP.md](docs/ROADMAP.md).
- `patches/` — Reserved for Apex-specific diffs against out-of-tree upstream sources fetched via `tools/fetch_upstream_sources.sh`.

## Quick Build

    make host-check
    make ARCH=i386
    make ARCH=amd64

Cross-compile with Clang/LLD (including from ARM64 hosts; x86_64-asm host tests are automatically gated on non-x86_64 hosts):

    make host-check TOOLCHAIN=clang
    make ARCH=i386 TOOLCHAIN=clang
    make ARCH=amd64 TOOLCHAIN=clang

Enable return-value and `LastError` API call tracing:

    make ARCH=amd64 RELAY=1

## Licensing

Core Apex OS source code is licensed under the [MIT License](LICENSE) and kept strictly separate from out-of-tree upstream sources. See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
