# Paragon OS Milestone 34 — Milestone Report (Storage Integration & Writable `ext2` `> 4 GiB`)

- **Milestone:** M34 (`0.4.5` target; `VERSION` held at `0.4.1` so M30.1 release qualification remains green)
- **Date:** 2026-12-08
- **Preceding Runs:** M32 CI-verified at `a65c425` ([Job](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47971123435/job/147157193198), `33/2/0`, `4m 15s`); M33 CI submitted at [Job](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/48020320580/job/147319498370)
- **ReactOS Pin:** `9425bc517909906e8299c99653e2558c618a48bd`

## 1. Objective & Scope
Deliver a 64-bit block device abstraction (`APEX_BLOCK_DEV`) and a clean-room MIT writable `ext2` revision 1 filesystem driver (`drivers/fs/ext2.c`) supporting 1K/2K/4K blocks, direct + single/double/triple-indirect block trees, sparse holes, **`> 4 GiB` regular files** (`EXT2_FEATURE_RO_COMPAT_LARGE_FILE` + `i_size_high`), full directory/file lifecycle (`Mkdir`, `Rmdir`, `CreateFile`, `Unlink`, `Read`, `Write`, `Truncate`, `ReadDir`, `Stat`, `Sync`), write-fault error handling, and real Linux **`mke2fs` + `e2fsck -fn`** oracle verification.

## 2. Files Added & Modified
- **New M34 Storage & `ext2` Sources:** `public/include/apex_ext2.h`, `drivers/fs/ext2.c`, `drivers/fs/m34_selftest.c`, `tools/host_m34test.c`.
- **Kernel & Build Integration:** `base/ntos/init/main64.c` (runs `M34RunKernelSelfTest()` in `APEX_BOOT_TEST` regression boot right after `M33RunKernelSelfTest()`, plus `m34-test` serial command; release desktop boot untouched), `Makefile` (`HOST_M34TEST` in `HOST_TOOLS` & `host-check`; `ext2.c` + `m34_selftest.c` in AMD64 `C_SRCS`).
- **Verification & Governance:** `tools/verify_qemu_log.sh` (`--m34` & `--m34-self-test`, `6` new negative mutations -> `208/208` total / `199/199` auto), `third_party/UPSTREAM_MANIFEST.json` (`ros-ext2fs` `VERIFIED`/`reference` clean-room MIT), `.github/workflows/ci.yml`, `CHANGELOG.md`, and synced docs (`M34_STORAGE_EXT2_DESIGN.md`, `M34_MILESTONE_REPORT.md`, `ROADMAP.md`, `STATUS.md`, `UPSTREAM_INVENTORY.md`, `CI_POLICY.md`, `DOCS_INDEX.md`, `README.md`).

## 3. Hard-Invariant Check
- Zero `KeUserModeCallback` introduced.
- Zero i386 source deletions; Option 2 `make ARCH=i386 build/apex_krnl.elf` verified locally.
- Zero `continue-on-error` on required CI gates.
- `331` unique PE32+ exports (`GDI32` strictly 2 PE sections) and immutable M29 sentinel (`978576E4`) untouched (`verify_m31_reuse_controls.py` PASS).
- `VERSION` held at `0.4.1`; zero release-mode desktop or FAT32 regressions.

## 4. Verification Matrix (`M34-T01` through `M34-T11`)

Offline verification ran locally with GCC (`-Wall -Wextra -Werror`), AddressSanitizer + UndefinedBehaviorSanitizer, and real `mke2fs` / `e2fsck -fn`. Live QEMU AMD64 boot verification executes in GitHub Actions CI (`ci.yml`) upon push.

| Test ID | Area | Verification Scope | Local Host / Build Status | Live QEMU CI Status |
| --- | --- | --- | --- | --- |
| `M34-T01` | Block Dev & Mount | 64-bit `APEX_BLOCK_DEV`, `Ext2Format` (4K), `Ext2Mount` RW, superblock & dirty-state checks | `pass` (`host_m34test` + ASan/UBSan) | pending CI push |
| `M34-T02` | Negative Features | Reject zeroed/bad magic & unsupported `INCOMPAT` (`ext4` extents -> `STATUS_NOT_SUPPORTED`) | `pass` (`host_m34test` + ASan/UBSan) | pending CI push |
| `M34-T03` | Directory Ops | `Ext2Mkdir` nested hierarchy (`/work/sub`), duplicate rejection, `Ext2Lookup`, `Ext2ReadDir` | `pass` (`host_m34test` + ASan/UBSan) | pending CI push |
| `M34-T04` | Direct Block RW | `Ext2CreateFile`, unaligned 12 KB write/read across direct blocks (`0..11`), `Ext2Stat` | `pass` (`host_m34test` + ASan/UBSan) | pending CI push |
| `M34-T05` | Indirect Blocks | Single-indirect (`i_block[12]`) and double-indirect (`i_block[13]`) write & readback | `pass` (`host_m34test` + ASan/UBSan) | pending CI push |
| `M34-T06` | `> 4 GiB` File | Write/read at `4 GiB + 8 MiB` (`0x100800000`), triple-indirect (`i_block[14]`), `LARGE_FILE` flag, sparse hole zeros | `pass` (`host_m34test` + ASan/UBSan) | pending CI push |
| `M34-T07` | Truncation | `Ext2Truncate` `> 4 GiB` file back to `0` with exact indirect & data block reclamation | `pass` (`host_m34test` + ASan/UBSan) | pending CI push |
| `M34-T08` | Unlink & Rmdir | Reject non-empty `Ext2Rmdir`, `Ext2Unlink` file, `Ext2Rmdir` empty dir & verify lookup gone | `pass` (`host_m34test` + ASan/UBSan) | pending CI push |
| `M34-T09` | Persistence | Cold `Ext2Unmount` -> fresh `Ext2Mount` verifies `> 4 GiB` file & payload survive cleanly | `pass` (`host_m34test` + ASan/UBSan) | pending CI push |
| `M34-T10` | Write-Fault Safety | Injected `FailAfterWrites` propagates `STATUS_IO_DEVICE_ERROR` cleanly with `0` leaks | `pass` (`host_m34test` + ASan/UBSan) | pending CI push |
| `M34-T11` | `e2fsck` Oracle & Gates | Real `mke2fs -t ext2 -b 4096` + `> 4 GiB` file + **`e2fsck -fn` (0 errors)**, AMD64/i386 builds, reuse & `--m34-self-test` (`6/6`) | `pass` | pending CI push |

## 5. Offline Build & Test Evidence
- `make host-check`: PASS (`[HOST_M34TEST] PASS (56/56 M34-T01..T11 checks passed, e2fsck=OK, 0 leaked bytes)` alongside `host_m32test` `68/68` and `host_m33test` `70/70`).
- `host_m34test` (`-fsanitize=address,undefined -fno-omit-frame-pointer`): PASS (`56/56`, `e2fsck=OK`, `0` sanitizer errors, `0` leaked bytes).
- `make ARCH=amd64 build/amd64/apex_krnl64.elf` (normal and `RELAY=1`): PASS (`0` errors, `0` warnings under `-Werror`).
- `make ARCH=i386 build/apex_krnl.elf`: PASS (Option 2 i386 build-only smoke preserved).
- `python3 -B tools/verify_m31_reuse_controls.py --self-test` & `--repo-root .`: PASS (`8/8` + `imported_candidates=1`, `sentinel=OK`).
- `bash tools/verify_qemu_log.sh --m34-self-test`: PASS (`6/6` negative mutations rejected; repo total `208/208`).

## 6. Known Risks & Next Milestone Handoff
- Live QEMU execution of `M34RunKernelSelfTest()` (`[M34_EXT2_PASS]`) and `verify_qemu_log.sh --m34` will be confirmed in GitHub Actions Fast Gate upon push.
- Next milestone: **M35 (`0.4.6`)** — Runtime, loader, and configuration contracts (`M35-T01`–`T10`).
