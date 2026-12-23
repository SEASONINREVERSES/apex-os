# Paragon OS Milestone 33 — Milestone Report (GDI/USER & Software Display Foundation)

- **Milestone:** M33 (`0.4.4` target; `VERSION` held at `0.4.1` so M30.1 release qualification remains green)
- **Date:** 2026-12-07
- **Baseline:** M32 CI-verified at `a65c425` (GitHub Actions [Job](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47971123435/job/147157193198), `33/2/0`, `4m 15s`)
- **ReactOS Pin:** `9425bc517909906e8299c99653e2558c618a48bd`

## 1. Objective & Scope
Deliver the clean-room MIT shared GDI/USER and software display foundation required by M38–M41 (display mode enumeration/validation, refcounted 32-bpp software surfaces, multi-rect 4-band region algebra, 9 NT ROP3 modes with 4-direction overlap-safe self-blits, `StretchBlt`, `AlphaBlend`, Bresenham lines, dirty-rect coalescing & partial present, hierarchical `USER_WND` Z-order/occlusion clipping, hit-testing, focus/capture routing, `WM_PAINT` synthesis, `WM_TIMER` coalescing, and bounded queue backpressure) while preserving 100% of existing M1–M32 runtime and desktop paths.

## 2. Files Added & Modified
- **New M33 GDI/USER & Display Sources:** `public/include/apex_gdi_user.h`, `windows/core/gdi_surf.c`, `windows/core/user_wm.c`, `windows/core/m33_selftest.c`, `tools/host_m33test.c`.
- **Kernel & Build Integration:** `base/ntos/init/main64.c` (runs `M33RunKernelSelfTest()` in `APEX_BOOT_TEST` regression boot right after `M32RunKernelSelfTest()`, plus `m33-test` serial command; release desktop boot untouched), `Makefile` (`HOST_M33TEST` in `HOST_TOOLS` & `host-check`; M33 sources in AMD64 `C_SRCS`).
- **Verification & Governance:** `tools/verify_qemu_log.sh` (`--m33` & `--m33-self-test`, `6` new negative mutations -> `202/202` total / `193/193` auto), `third_party/UPSTREAM_MANIFEST.json` (`ros-win32ss-gdi` VERIFIED/reference, `ros-freetype` VERIFIED/defer), `.github/workflows/ci.yml`, `CHANGELOG.md`, and synced docs (`M33_GDI_USER_DESIGN.md`, `M33_MILESTONE_REPORT.md`, `ROADMAP.md`, `STATUS.md`, `UPSTREAM_INVENTORY.md`, `CI_POLICY.md`, `DOCS_INDEX.md`, `README.md`).

## 3. Hard-Invariant Check
- Zero `KeUserModeCallback` introduced.
- Zero i386 source deletions; Option 2 `make ARCH=i386 build/apex_krnl.elf` verified locally.
- Zero `continue-on-error` on required CI gates.
- `331` unique PE32+ exports (`GDI32` strictly 2 PE sections) and immutable M29 sentinel (`978576E4`) untouched (`verify_m31_reuse_controls.py` PASS).
- `VERSION` held at `0.4.1`; zero release-mode desktop behavior regressions.

## 4. Verification Matrix (`M33-T01` through `M33-T12`)

Offline verification ran locally with GCC (`-Wall -Wextra -Werror`) and AddressSanitizer + UndefinedBehaviorSanitizer. Live QEMU AMD64 boot verification executes in GitHub Actions CI (`ci.yml`) upon push.

| Test ID | Area | Verification Scope | Local Host / Build Status | Live QEMU CI Status |
| --- | --- | --- | --- | --- |
| `M33-T01` | Display Modes | `VideoEnumerateModes` (`800x600`, `1024x768`, `1280x720` x 32bpp) & `VideoValidateMode` bounds/VRAM rejection | `pass` (`host_m33test` + ASan/UBSan) | pending CI push |
| `M33-T02` | Surface Lifecycle | `GdiSurfCreate`, `GdiSurfAddRef`/`Release`, `GdiSurfWrap`, zero/oversized/stride rejection | `pass` (`host_m33test` + ASan/UBSan) | pending CI push |
| `M33-T03` | Region Algebra | Multi-rect `APEX_REGION`, 4-band `GdiRgnSubtractRect`, `GdiRgnIntersectRect`, point-in-region & area checks | `pass` (`host_m33test` + ASan/UBSan) | pending CI push |
| `M33-T04` | ROP3 Blitter | Truth-table verification of all 9 NT ROP3 modes (`SRCCOPY`, `SRCPAINT`, `SRCAND`, `SRCINVERT`, `NOTSRCCOPY`, `PATCOPY`, `BLACKNESS`, `WHITENESS`, `DSTINVERT`) | `pass` (`host_m33test` + ASan/UBSan) | pending CI push |
| `M33-T05` | Overlap Self-Blit | Overlapping `GdiSurfBitBlt` in all 4 directions (`+dx,+dy`, `-dx,-dy`, `+dx,0`, `-dx,0`) with exact pixel preservation | `pass` (`host_m33test` + ASan/UBSan) | pending CI push |
| `M33-T06` | Raster Primitives | `GdiSurfStretchBlt` (2x + zero-extent rejection), `GdiSurfAlphaBlend`, Bresenham `GdiSurfDrawLine`, `GdiSurfCrc32` | `pass` (`host_m33test` + ASan/UBSan) | pending CI push |
| `M33-T07` | Dirty-Rect Present | `APEX_DIRTY_TRACKER` overlap coalescing & `GdiDirtyPresent` partial-update pixel savings (`256/4096` px) | `pass` (`host_m33test` + ASan/UBSan) | pending CI push |
| `M33-T08` | Window Hierarchy | `UserWmCreateWindow` parent/child tree & Z-order occlusion via `UserWmComputeVisibleRegion` | `pass` (`host_m33test` + ASan/UBSan) | pending CI push |
| `M33-T09` | Hit-Test/Focus/Cap | Top-to-bottom `UserWmHitTest`, `UserWmBringToTop`, `UserWmSetFocus`, `UserWmSetCapture`/`ReleaseCapture` mouse routing | `pass` (`host_m33test` + ASan/UBSan) | pending CI push |
| `M33-T10` | Queue & Paint | FIFO focus/mouse delivery, `WM_PAINT` synthesis, `BeginPaint`/`EndPaint`, `WM_TIMER` coalescing & queue-full backpressure | `pass` (`host_m33test` + ASan/UBSan) | pending CI push |
| `M33-T11` | Composite & Teardown | `UserWmCompositeToSurface` Z-order pixels & recursive parent/child `UserWmDestroyWindow` focus cleanup | `pass` (`host_m33test` + ASan/UBSan) | pending CI push |
| `M33-T12` | Leaks, Builds & Gates | Zero leaked bytes/tag mismatches, `verify_m31_reuse_controls.py` (`8/8` + repo), `verify_qemu_log.sh --m33-self-test` (`6/6`), AMD64 normal+`RELAY=1` & i386 builds | `pass` | pending CI push |

## 5. Offline Build & Test Evidence
- `make host-check`: PASS (`[HOST_M32TEST] PASS (68/68)`, `[HOST_M33TEST] PASS (70/70 M33-T01..T12 checks passed, 0 leaked bytes)`).
- `host_m33test` (`-fsanitize=address,undefined -fno-omit-frame-pointer`): PASS (`70/70`, `0` sanitizer errors, `0` leaked bytes).
- `make ARCH=amd64 build/amd64/apex_krnl64.elf` (normal and `RELAY=1`): PASS (`0` errors, `0` warnings under `-Werror`).
- `make ARCH=i386 build/apex_krnl.elf`: PASS (Option 2 i386 build-only smoke preserved).
- `python3 -B tools/verify_m31_reuse_controls.py --self-test` & `--repo-root .`: PASS (`8/8` + `imported_candidates=1`, `sentinel=OK`).
- `bash tools/verify_qemu_log.sh --m33-self-test`: PASS (`6/6` negative mutations rejected; repo total `202/202`).

## 6. Known Risks & Next Milestone Handoff
- Live QEMU execution of `M33RunKernelSelfTest()` (`[M33_GFX_PASS]`) and `verify_qemu_log.sh --m33` will be confirmed in GitHub Actions Fast Gate upon push.
- Next milestone: **M34 (`0.4.5`)** — Storage integration and writable `ext2` (`> 4 GiB` file support).
