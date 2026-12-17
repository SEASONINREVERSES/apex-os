# M46 Design & Interface Contract: `virtio-gpu` 2D Display Driver & Carryover Hygiene

**Status:** Authorized (Entry Contract Frozen — `2026-12-15`)  
**Branch:** `m46-virtio-gpu-2d` (based on `main` `104667fccfa5f04507c045664d96d8b737287cf0`)  
**Owner Authorization:** Approved by JW following joint Gemini + GPT-6.2 Sol roadmap review.

---

## 1. Frozen Scope & Device Subset (Entry Criteria)

- **Target Virtual Device:** Modern Virtio 1.0 PCI `virtio-gpu-pci` (`VID=0x1AF4`, `DID=0x1050`, PCI vendor-specific capability list `PCI_CAP_ID_VNDR=0x09` exposing `COMMON_CFG`, `NOTIFY_CFG`, `ISR_CFG`, and `DEVICE_CFG`).
- **Display Mode:** `800x600x32` (`VIRTIO_GPU_FORMAT_B8G8R8X8_UNORM = 2`, 32-bpp little-endian `0x00RRGGBB`, matching `win32k.sys` and BGA).
- **2D-Only Feature Subset:** `VIRTIO_F_VERSION_1` only. `VIRTIO_GPU_F_VIRGL` (3D) and `VIRTIO_GPU_F_EDID` are explicitly **out of scope** and never negotiated.
- **Control Queue (`controlq`, queue 0) Command Set:**
  1. `VIRTIO_GPU_CMD_GET_DISPLAY_INFO` (`0x0100`) — verify active pmode/scanout 0 dimensions.
  2. `VIRTIO_GPU_CMD_RESOURCE_CREATE_2D` (`0x0101`) — create 2D host resource (`resource_id=1`, `800x600`, `B8G8R8X8_UNORM`).
  3. `VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING` (`0x0106`) — attach page-backed guest RAM framebuffer (`469` 4 KiB pages = `1,920,000 B` backing store) via `virtio_gpu_mem_entry[]`.
  4. `VIRTIO_GPU_CMD_SET_SCANOUT` (`0x0103`) — bind `resource_id=1` to `scanout_id=0`.
  5. `VIRTIO_GPU_CMD_TRANSFER_TO_HOST_2D` (`0x0105`) — transfer dirty rect `(x, y, w, h)` or full frame `(0, 0, 800, 600)` to host resource.
  6. `VIRTIO_GPU_CMD_RESOURCE_FLUSH` (`0x0104`) — flush updated rect to QEMU display surface.
- **Automatic BGA Fallback & Failure Injection:**
  - Probe order in `VideoMiniportInitialize(800, 600)`: attempt `virtio-gpu-pci` first (unless kernel command line specifies `apex_virtio_gpu=fail` or `apex_virtio_gpu=off`), then fall back cleanly to Bochs BGA (`0x1234:0x1111` / `0x80EE:0xBEEF`), then headless serial if neither is present.
  - `apex_virtio_gpu=fail` forces a controlled initialization failure inside the `virtio-gpu` init path to prove deterministic teardown and clean BGA fallback without leaking pages or corrupting PCI state.
  - Serial telemetry logs the active backend explicitly:
    - `[VIDEO64] backend=virtio-gpu-2d mode=800x600x32 pci=<b:d.f> resource_id=1 scanout=0`
    - `[VIDEO64] backend=bga-lfb mode=800x600x32 lfb=0xFFFF900000000000` (with `fallback_reason=no_device` or `fallback_reason=init_failed`)

---

## 2. Mandatory 7-Row Interface Contract (`docs/ROADMAP.md` Binding Rule)

| Contract Axis | Specification |
| :--- | :--- |
| **ABI** | Kernel-internal C11 video miniport interface in `public/include/apex_win32k.h`: `VideoMiniportInitialize(ULONG w, ULONG h)`, `VideoGetModeInfo(void)`, `VideoPresentRect(LONG x, LONG y, LONG w, LONG h)`, `VideoPresentFull(void)`, and `VIDEO_BACKEND_TYPE` (`VideoBackendNone`, `VideoBackendBga`, `VideoBackendVirtioGpu2d`). Zero changes to Ring 3 PE32+ DLL ABI (`331` locked exports untouched). |
| **Execution context** | `VideoMiniportInitialize` runs at `PASSIVE_LEVEL` during early AMD64 kernel boot after `PciEnumerateBus()` and physical/virtual memory init. `VideoPresentRect`/`VideoPresentFull` run from `win32k.sys` (`EngPresentFrame`, `EngUpdateCursorOverlay`, and direct-draw flush points) at `PASSIVE_LEVEL` with serialized controlq polling (no re-entrant IRQ submission). |
| **Ownership** | `drivers/video/virtio_gpu.c` exclusively owns the PCI device (`VID=0x1AF4, DID=0x1050`), mapped MMIO capability windows, `controlq` descriptor/avail/used rings, DMA command/response buffers, and the `469`-page backing framebuffer. `win32k.sys` receives a non-owning `uint32_t *Framebuffer` pointer via `VideoGetModeInfo()`. |
| **Asynchrony** | Synchronous polling on `controlq` used-ring index with a bounded spin timeout for every command (`GET_DISPLAY_INFO`, `CREATE_2D`, `ATTACH_BACKING`, `SET_SCANOUT`, `TRANSFER_TO_HOST_2D`, `RESOURCE_FLUSH`). Command timeout aborts the operation cleanly and marks the backend faulted rather than hanging the kernel. |
| **Failure** | Any PCI cap discovery failure, `FEATURES_OK` rejection, allocation failure, command timeout, non-`OK_NODATA`/`OK_DISPLAY_INFO` response, or `apex_virtio_gpu=fail` injection resets the virtio device (`status=0`), frees all allocated backing/queue pages, leaves `g_VideoMode.HardwareBacked=FALSE`, and returns an error so `VideoMiniportInitialize` falls back to BGA cleanly. |
| **Teardown** | On init failure or shutdown, reset virtio device status register to `0`, unmap MMIO windows if temporary, and release all allocated DMA/framebuffer pages (`0` PFN/pool leaks). |
| **Coverage** | Host unit tests (`host_m46test.c`: PCI cap parser, virtqueue ring layout, command/response validation, init-failure rollback) + live QEMU QMP qualification (`M46-T01`–`M46-T08`) covering pure `-vga none -device virtio-gpu-pci`, `-vga std` no-device fallback, `-vga std -device virtio-gpu-pci` with `apex_virtio_gpu=fail` init-failure fallback, real PS/2 pointer/keyboard visual change, and WO 6 same-boot desktop recovery. |

---

## 3. Separate Carryover Commit: Deterministic Offline `build_id`

Per joint peer review, deterministic `build_id` stamping is implemented as a **separate, independent commit** decoupled from `virtio-gpu` driver code:
- Inject `APEX_BUILD_ID="git-${SOURCE_SHA}"` as an explicit declared build input into the offline WO 7 container invocation in `.github/workflows/release-candidate.yml` and `tools/m45_wo7/verify_wo7_repro.py`.
- Verify that both clean offline builds embed the exact same `[BOOT64] build_id=git-<40-hex-sha> version=0.4.5` identity and remain bit-for-bit identical across all 5 release artifacts.

---

## 4. Exit Gate & Test Matrix (`M46-T01`–`M46-T08`)

| Test ID | Verification Target | Pass Criterion |
| :--- | :--- | :--- |
| `M46-T01` | Host unit tests (`host_m46test`) | PCI capability parsing, virtqueue ring descriptors, response codes, and init-failure cleanup pass with ASan+UBSan |
| `M46-T02` | Pure `virtio-gpu-pci` boot (`-vga none -device virtio-gpu-pci`) | Serial logs `backend=virtio-gpu-2d`; no BGA hardware exists in VM, proving genuine virtio-gpu scanout |
| `M46-T03` | Live `virtio-gpu` desktop render (QMP `screendump`) | Non-black `800x600` desktop frame captured via QMP matching expected taskbar/wallpaper geometry |
| `M46-T04` | Real input + visible response on `virtio-gpu` | PS/2 mouse click on Start menu (or keyboard `Win`/`Ctrl+Esc`) produces expected visible pixel delta via `TRANSFER_TO_HOST_2D` + `RESOURCE_FLUSH` |
| `M46-T05` | Same-boot WO 6 lifecycle & desktop recovery on `virtio-gpu` | WO 6 `0 B` pool delta, `0` PFN/handle leaks, `#PF` containment, and same-boot desktop Start menu + `\APEX\EXTM28.EXE` clean exit |
| `M46-T06` | Clean BGA fallback (no virtio-gpu device: `-vga std`) | Serial logs `backend=bga-lfb fallback_reason=no_device`; BGA desktop renders and passes QMP click check |
| `M46-T07` | Clean BGA fallback (init failure: `-vga std -device virtio-gpu-pci` + `apex_virtio_gpu=fail`) | Virtio-gpu aborts cleanly with `0` leaked pages; serial logs `backend=bga-lfb fallback_reason=init_failed`; BGA desktop passes QMP |
| `M46-T08` | Separate deterministic `build_id` commit + WO 7 double-build | Both offline container builds embed `build_id=git-<sha>` and remain byte-identical (`0` manifest errors, `0` metadata exceptions) |
