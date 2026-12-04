# Auberon-OS Roadmap: Milestones 18–21 (v0.2.34 Baseline)

This roadmap builds on **v0.2.34** (Milestones 1–17 complete and verified green in CI across `amd64` and `i386` primary/fallback boot paths). It prioritizes **reliability first, then useful application workflows**, while keeping `amd64` as the primary feature-development target and deferring SMP, Wine, and Qt until Milestone 21 passes.

Every milestone preserves all existing `amd64` and `i386` CI checks (including `pentium3,+nx`, `pentium3` PAE-no-NX, and `pentium` no-PAE halt) and retains all guest serial logs as CI artifacts under `if: always()`.

## Milestone 18 — Writable FAT32 Application Files

**Objective:** Allow an externally compiled `amd64` MinGW-w64 program to create, write, overwrite/truncate, close, and reread files on the existing FAT32 disk image safely and deterministically.

### Bounded Scope & Non-Goals
- Fixed test directory (`\APEX\`) and 8.3 short filenames.
- Supported creation dispositions: `CREATE_ALWAYS`, `CREATE_NEW`, `OPEN_EXISTING`, `TRUNCATE_EXISTING`.
- Long filenames (LFN), subdirectory creation, rename, deletion, and crash-consistency journaling are explicitly out of scope for M18.

### Acceptance Tests
1. **Multi-cluster create/write/close/reopen:** An external `amd64` MinGW-w64 program creates a file, writes a deterministic payload spanning at least two clusters (>1 cluster boundary), closes it, reopens it, and verifies exact byte content and size.
2. **Multi-cluster overwrite/truncation (`CREATE_ALWAYS`):** Reopening an existing multi-cluster file with `CREATE_ALWAYS` reclaims its prior cluster chain cleanly, writes a shorter or different payload, and leaves zero orphaned clusters.
3. **0-byte file handling:** Creating, closing, and reopening a 0-byte file succeeds and reports size `0` with immediate EOF on read.
4. **Rootless host-side disk verification (CI):** Install `dosfstools` and `mtools` in GitHub Actions; run `fsck.fat -n -v build/amd64/apex_disk64.img` to validate FAT32 structural integrity and `mcopy -i build/amd64/apex_disk64.img ::/APEX/OUT.TXT - | sha256sum` to verify exact bytes without `sudo mount`.
5. **Fresh guest boot persistence:** A second QEMU boot using the modified disk image reads the persisted file and confirms matching bytes and size.
6. **Error & injected-failure paths:** Nonexistent paths, unsupported creation modes, invalid handles, full/insufficient disk space, and a defined injected write failure return errors without falsely reporting success and leave the filesystem in its documented state.
7. **Regression preservation:** All existing M12–M17 and `i386` checks remain green.

## Milestone 19 — Child Processes & Redirected Stdout

**Objective:** Allow an `amd64` parent process to spawn an externally compiled child PE32+ executable with arguments, capture its stdout through an anonymous pipe, and observe its exit code.

### Acceptance Tests
1. **Dual-CR3 process isolation:** Parent and child execute in distinct 4-level PML4 address spaces (`CR3`), with isolated user virtual memory and zero cross-process page leakage.
2. **PFN frame-reclamation baseline:** Repeated child launches verify **0 leaked physical frames** (`PFN` baseline before vs. after child exit and handle close).
3. **Stdout capture & payload > pipe_buffer blocking test:** Parent captures child stdout cleanly, including a test where child output exceeds the kernel pipe buffer capacity and blocks/wakes cleanly under timer preemption while the parent drains concurrently.
4. **Exit status & error paths:** Nonzero child exit status is accurately retrieved via `GetExitCodeProcess`; launching a missing executable fails cleanly with `ERROR_FILE_NOT_FOUND` and zero leaked resources.

## Milestone 20 — First External Ring 3 GUI Application

**Objective:** Run a separately compiled `amd64` MinGW-w64 Windows GUI executable through a complete window lifecycle (`RegisterClassW`/`CreateWindowExW` -> message pump -> `BeginPaint`/`EndPaint` GDI render -> input event -> `DestroyWindow`/`PostQuitMessage` -> clean resource teardown).

### Locked Architecture & Verification Harness
- **Ring 3 Message Pump (No `KeUserModeCallback`):** `USER32.DLL` implements `GetMessageW`/`DispatchMessageW` by pulling queued window/input messages via syscall and invoking `WndProc` directly in Ring 3—avoiding Ring 0-to-Ring 3 kernel callback re-entrancy complexity.
- **Serial-Synced Headless QMP Harness (No Sleep-Based Screenshots):** Launch QEMU in CI with `-display none -vga std -qmp unix:/tmp/apex_qmp.sock,server,nowait` driven by a Python harness reading serial output:
  1. Wait for `[M20_PAINTED]` on serial.
  2. Issue QMP `qmp_capabilities` + `screendump` (`m20_frame1.ppm`) and validate exact RGB pixel regions in pure Python (PPM P6 3-line ASCII header + raw RGB bytes; zero PIL/ImageMagick dependency).
  3. Issue QMP `send-key` (`ret`), wait for `[M20_INPUT_ACK]` on serial, capture `m20_frame2.ppm`, and assert the expected pixel delta.
  4. Verify clean window close, process exit `0`, and `0` leaked GDI/window/page resources.

## Milestone 21 — Integrated Application Workflow

**Objective:** Combine storage (M18), child processes & redirected stdout (M19), concurrency (M17), and external Ring 3 GUI (M20) in one repeatable end-to-end test using a real third-party binary.

### Acceptance Tests
1. **Real third-party child (`XXD.EXE` from M16):** A Ring 3 orchestrator opens an input file from FAT32, spawns **unmodified `XXD.EXE`** as a child process with redirected stdout, captures its hex-dump output, writes the result to a new FAT32 file, and displays a status/summary window in Ring 3 GUI (verified via QMP `screendump`).
2. **Reboot verification:** A fresh guest boot plus host `fsck.fat -n -v` / `mcopy` verifies the written output file matches `XXD.EXE`'s expected bytes.
3. **Repeat & leak check:** Running the workflow repeatedly produces **0 leaked pages/frames/handles**.
4. **Injected failure check:** An injected storage or child-launch failure surfaces cleanly to the orchestrator without corrupting FAT32 or leaking resources.
