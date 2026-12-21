# M59: ATAPI CD-ROM Driver & Read-Only ISO9660 (`D:\`)

## Goal
Provide native ATAPI CD-ROM sector reading and a read-only ISO9660 filesystem mounted as `D:\` for both the kernel shell and Ring 3 Win32 user-space applications (`CMD.EXE`, `APEXEXP.EXE`, and installer/qualification tools), without altering any locked `v0.4.5` DLL ordinals.

## Architecture
1. **ATAPI CD-ROM PIO Driver (`public/include/apex_atapi.h`, `drivers/storage/atapi.c`)**
   - Probes Secondary Master (`0x170`/`0x376`, drive `0xA0`), Secondary Slave (`0x170`/`0x376`, drive `0xB0`), and Primary Slave (`0x1F0`/`0x3F6`, drive `0xB0`), leaving Primary Master (`0x1F0`/`0xA0`) untouched for the `C:\` HDD.
   - Detects ATAPI signature (`0x14`/`0xEB` or `0x69`/`0x96`) and issues `IDENTIFY PACKET DEVICE` (`0xA1`) to extract model string.
   - Reads 2048-byte logical blocks via `PACKET` (`0xA0`) wrapping SCSI `READ(12)` (`0xA8`, 12-byte CDB) with `LBA` big-endian and `sector_count = 1` per transfer.
2. **Read-Only ISO9660 Filesystem (`public/include/apex_iso9660.h`, `drivers/fs/iso9660.c`)**
   - Supports both live ATAPI block callback (kernel) and injected memory-buffer block callback (`APEX_HOST_BUILD` unit tests).
   - Parses Primary Volume Descriptor (PVD, type `1`, `"CD001"`, version `1`) starting at LBA 16, extracts Volume ID, Volume Space Size, Logical Block Size (`2048`), and Root Directory Record.
   - Supports directory traversal, wildcard enumeration (`Iso9660EnumDirectory` populating `FAT32_ENUM_ENTRY` for seamless Win32 `FindFirstFileA`/`FindNextFileA`), `Iso9660GetAttributes`, and whole-file reads (`Iso9660ReadWholeFile` stripping `;1` version suffixes and matching case-insensitively).
   - Strictly read-only: write/delete/mkdir/rmdir/move requests targeting `D:\` return `STATUS_ACCESS_DENIED`.
3. **Kernel & Ring 3 `D:\` Integration (`base/ntos/ke/amd64/arch64.c`, `base/ntos/init/main64.c`)**
   - Kernel boots ATAPI probe + `Iso9660MountAtapi()` automatically and exposes `cd-info`, `cd-ls [path]`, and `cd-cat <path>` commands in the diagnostic shell.
   - Ring 3 syscalls (`CreateFileA`, `ReadFile`, `GetFileAttributesA`, `FindFirstFileA`/`FindNextFileA`/`FindClose`) transparently recognize `D:\` (and `\CDROM\`) paths and route read/list/stat operations to `Iso9660*`, while denying mutations.
4. **Qualification & CI Gate (`tools/m59_cdrom/`, `.github/workflows/m59-atapi-cdrom-iso9660.yml`)**
   - Host C unit tests (`host_m59_test.c`) construct a valid in-memory ISO9660 image with PVD, root directory, subdirectory, and files, testing mount, stat, enum, wildcard match, and read.
   - Live QEMU qualification (`M59CD.EXE` + `run_m59_qual.py`) boots the live GRUB ISO (`-cdrom`) + FAT32 HDD (`-hda`), verifies `cd-info` & `cd-ls`, then executes Ring 3 `M59CD.EXE` reading `\BOOT\GRUB\GRUB.CFG` and listing `D:\` from user space, plus `D:\` write-protection enforcement.
