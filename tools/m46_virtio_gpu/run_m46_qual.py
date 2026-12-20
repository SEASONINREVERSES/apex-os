#!/usr/bin/env python3
r"""
M46 — Virtio-GPU 2D Display & BGA Fallback Qualification Harness (`M46-T02`..`M46-T07`).

Executes four live QEMU QMP qualification boots against the built AMD64 ISO + disk template:
  1a. Pure Virtio-GPU 2D Release Boot (`-vga none -device virtio-gpu-pci`) — ZERO BGA hardware present:
      - M46-T02: Verifies serial `[VIDEO64] backend=virtio-gpu-2d mode=800x600x32`
      - M46-T03: Verifies release desktop (`[SHELL] READY wnd=2`), captures QMP 800x600 PPM (non-black)
      - M46-T04: Clicks Start menu `(42, 585)` via QMP, verifies `>= 20,000` changed pixels
  1b. Pure Virtio-GPU 2D Diag + WO 6 Lifecycle Boot (`-vga none -device virtio-gpu-pci`, GRUB `d`):
      - M46-T05: Runs WO 6 lifecycle (warm-up + 2 steady cycles + W6FLT.EXE #PF containment)
                 and verifies same-boot post-fault `gui-release` desktop render + Start menu click
                 + independent `\APEX\EXTM28.EXE` launch/clean-exit + desktop restore
  2.  No-Device BGA Fallback (`-vga std`):
      - M46-T06: Verifies serial `[VIDEO64] backend=bga-lfb ... fallback_reason=no_device`
                 + QMP desktop render + Start menu click (`>= 20,000` changed px)
  3.  Init-Failure BGA Fallback (`-vga std -device virtio-gpu-pci` with GRUB cmdline `apex_virtio_gpu=fail`):
      - M46-T07: Verifies serial `[VIDEO64] backend=bga-lfb ... fallback_reason=init_failed`
                 + QMP desktop render + Start menu click (`>= 20,000` changed px)
"""
from __future__ import annotations

import argparse
import json
import os
import queue
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
TOOLS_DIR = SCRIPT_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))
if str(TOOLS_DIR / "m45_wo6") not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR / "m45_wo6"))

import run_m28_qmp as m28  # noqa: E402
import run_wo6_lifecycle as wo6  # noqa: E402


class CustomQemuSession:
    def __init__(self, qemu_bin: str, cmd_extra: list[str], disk_img: str, log_path: str, timeout: int, tag: str):
        self.qemu_bin = qemu_bin
        self.cmd_extra = cmd_extra
        self.disk_img = disk_img
        self.log_path = log_path
        self.timeout = timeout
        self.tag = tag
        self.sock_dir = tempfile.mkdtemp(prefix=f"apex_{tag}_")
        self.qmp_sock = os.path.join(self.sock_dir, "qmp.sock")
        self.proc = None
        self.qmp: m28.QmpClient | None = None
        self.mouse: m28.MouseDriver | None = None
        self.rx_q: queue.Queue = queue.Queue()
        self.log_chunks: list[str] = []
        self.log_f = None

    def start(self) -> None:
        self.log_f = open(self.log_path, "w", encoding="utf-8", errors="replace")
        cmd = [
            self.qemu_bin,
            "-m", "256M",
            "-display", "none",
            "-drive", f"file={self.disk_img},format=raw,if=ide,index=0,media=disk",
            "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
            "-qmp", f"unix:{self.qmp_sock},server,nowait",
            "-serial", "stdio",
            "-no-reboot",
        ] + self.cmd_extra
        self.proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
        )
        t = threading.Thread(target=self._reader, daemon=True)
        t.start()
        deadline = time.time() + 15.0
        while time.time() < deadline:
            if os.path.exists(self.qmp_sock):
                try:
                    self.qmp = m28.QmpClient(self.qmp_sock)
                    self.mouse = m28.MouseDriver(self.qmp, m28.ORIGIN_X, m28.ORIGIN_Y)
                    return
                except OSError:
                    pass
            time.sleep(0.1)
        raise RuntimeError(f"[{self.tag}] Timed out waiting for QMP socket")

    def _reader(self) -> None:
        assert self.proc and self.proc.stdout
        while True:
            chunk = self.proc.stdout.read(256)
            if not chunk:
                break
            text = chunk.decode("utf-8", errors="replace")
            self.log_chunks.append(text)
            if self.log_f:
                self.log_f.write(text)
                self.log_f.flush()
            self.rx_q.put(text)

    def full_log(self) -> str:
        return "".join(self.log_chunks)

    def wait_for(self, needle: str, timeout: float = 45.0, start_offset: int = 0) -> str:
        buf = self.full_log()
        if needle in buf[start_offset:]:
            return buf
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                _ = self.rx_q.get(timeout=0.2)
            except queue.Empty:
                if self.proc and self.proc.poll() is not None:
                    break
            buf = self.full_log()
            if needle in buf[start_offset:]:
                return buf
        raise RuntimeError(f"[{self.tag}] Timed out waiting for {needle!r}. Tail:\n{buf[-1500:]}")

    def send_raw(self, data: str) -> None:
        assert self.proc and self.proc.stdin
        self.proc.stdin.write(data.encode("ascii"))
        self.proc.stdin.flush()

    def send_line(self, line: str) -> None:
        self.send_raw(line + "\n")

    def screendump(self, ppm_path: Path) -> tuple[int, int, bytes]:
        assert self.qmp
        raw = self.qmp.screendump(str(ppm_path))
        return m28.parse_ppm_p6(raw)

    def reset_mouse_origin(self) -> None:
        assert self.mouse
        self.mouse.x = m28.ORIGIN_X
        self.mouse.y = m28.ORIGIN_Y

    def click_at(self, tx: int, ty: int) -> None:
        assert self.mouse
        self.mouse.click(tx, ty)

    def close(self) -> int:
        rc = -1
        if self.qmp:
            try:
                self.qmp.close()
            except Exception:
                pass
        if self.proc:
            if self.proc.poll() is None:
                self.proc.terminate()
                try:
                    rc = self.proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    self.proc.kill()
                    rc = self.proc.wait()
            else:
                rc = self.proc.returncode
        if self.log_f:
            self.log_f.close()
        shutil.rmtree(self.sock_dir, ignore_errors=True)
        return rc


def count_nonblack_pixels(rgb: bytes) -> int:
    nonblack = 0
    for i in range(0, len(rgb), 3):
        if rgb[i] != 0 or rgb[i + 1] != 0 or rgb[i + 2] != 0:
            nonblack += 1
    return nonblack


def count_diff_pixels(rgb_a: bytes, rgb_b: bytes) -> int:
    diff = 0
    for i in range(0, len(rgb_a), 3):
        if rgb_a[i] != rgb_b[i] or rgb_a[i + 1] != rgb_b[i + 1] or rgb_a[i + 2] != rgb_b[i + 2]:
            diff += 1
    return diff


def verify_desktop_and_start_click(
    sess: CustomQemuSession,
    out_dir: Path,
    prefix: str,
    send_cmd: bool = True,
    verify_extm28: bool = False,
) -> dict:
    if send_cmd:
        off = len(sess.full_log())
        sess.send_line("gui-release")
        sess.wait_for("[SHELL] READY wnd=2", timeout=45.0, start_offset=off)
    # Kernel resets PS/2 mouse position to (ORIGIN_X, ORIGIN_Y) right before [SHELL] READY wnd=2
    sess.reset_mouse_origin()
    time.sleep(0.4)

    f0_path = out_dir / f"{prefix}_desktop.ppm"
    w0, h0, rgb0 = sess.screendump(f0_path)
    if (w0, h0) != (800, 600):
        raise AssertionError(f"{prefix}: expected 800x600 PPM, got {w0}x{h0}")
    nb0 = count_nonblack_pixels(rgb0)
    if nb0 < 200000:
        raise AssertionError(f"{prefix}: desktop frame appears blank/black (nonblack={nb0})")

    off_sm = len(sess.full_log())
    sess.click_at(*m28.PT_START_BTN)
    sess.wait_for("[SHELL] START_MENU open=1", timeout=15.0, start_offset=off_sm)
    time.sleep(0.25)

    f1_path = out_dir / f"{prefix}_startmenu.ppm"
    w1, h1, rgb1 = sess.screendump(f1_path)
    if (w1, h1) != (800, 600):
        raise AssertionError(f"{prefix}: expected 800x600 Start PPM, got {w1}x{h1}")
    delta = count_diff_pixels(rgb0, rgb1)
    if delta < 20000:
        raise AssertionError(f"{prefix}: Start menu click delta too small ({delta} px < 20000)")

    result: dict = {"nonblack_px": nb0, "start_click_delta_px": delta}

    if verify_extm28:
        # Launch independent app (\APEX\EXTM28.EXE DOC STUDIO) via Start menu
        off_app = len(sess.full_log())
        sess.click_at(*m28.PT_MENU_EXTM28)
        sess.wait_for("[EXTM28_READY]", timeout=30.0, start_offset=off_app)
        time.sleep(0.35)

        assert sess.qmp
        f2_path = out_dir / f"{prefix}_extm28.ppm"
        raw_app = sess.qmp.screendump(str(f2_path))
        m28.validate_app_idle(raw_app)

        # Close EXTM28.EXE cleanly via window close button
        off_cls = len(sess.full_log())
        sess.click_at(*m28.PT_WIN_CLOSE)
        sess.wait_for("[EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0", timeout=25.0, start_offset=off_cls)
        sess.wait_for("[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1", timeout=20.0, start_offset=off_cls)
        time.sleep(0.25)

        # Re-open Start menu before exiting back to serial
        off_sm2 = len(sess.full_log())
        sess.click_at(*m28.PT_START_BTN)
        sess.wait_for("[SHELL] START_MENU open=1", timeout=15.0, start_offset=off_sm2)
        time.sleep(0.25)

        result["independent_app"] = "\\APEX\\EXTM28.EXE"
        result["extm28_clean_exit"] = True
        result["desktop_restored_clean"] = True

    # Exit back to serial cleanly via Start menu -> Exit to Serial
    off_ex = len(sess.full_log())
    sess.click_at(*m28.PT_MENU_EXIT)
    sess.wait_for("[SHELL] EXIT clean=1", timeout=20.0, start_offset=off_ex)
    sess.wait_for("apex64-krnl>", timeout=20.0, start_offset=off_ex)
    return result


def main() -> int:
    ap = argparse.ArgumentParser(description="M46 Virtio-GPU 2D & BGA Fallback QMP Qualification")
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--kernel", required=False, default="")
    ap.add_argument("--disk-template", required=True)
    ap.add_argument("--wo6-fixtures-dir", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--timeout", type=int, default=120)
    args = ap.parse_args()

    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    iso_path = Path(args.iso).resolve()
    _ = Path(args.kernel).resolve() if args.kernel else None
    disk_tmpl = Path(args.disk_template).resolve()
    fixtures_dir = Path(args.wo6_fixtures_dir).resolve()

    report: dict = {"schema": "apex-m46-qual-v1", "tests": {}}

    # =========================================================================
    # BOOT 1a: Pure Virtio-GPU 2D Release Boot (-vga none -device virtio-gpu-pci) -> T02..T04
    # =========================================================================
    disk1 = out_dir / "m46_virtio_disk.img"
    wo6.stage_option_a_disk(disk_tmpl, disk1, fixtures_dir)
    s1 = CustomQemuSession(
        args.qemu,
        ["-vga", "none", "-device", "virtio-gpu-pci", "-cdrom", str(iso_path), "-boot", "d"],
        str(disk1),
        str(out_dir / "qemu_m46_virtio_gpu.log"),
        args.timeout,
        "m46_vgpu",
    )
    try:
        s1.start()
        log1 = s1.wait_for("[SHELL] READY wnd=2", timeout=60.0)
        if "[VIDEO64] backend=virtio-gpu-2d mode=800x600x32" not in log1:
            raise AssertionError("M46-T02 FAIL: missing [VIDEO64] backend=virtio-gpu-2d in pure virtio-gpu boot")
        if "backend=bga-lfb" in log1:
            raise AssertionError("M46-T02 FAIL: unexpected BGA fallback in pure virtio-gpu boot")
        report["tests"]["M46-T02"] = "PASS"

        # Verify initial release-mode virtio-gpu desktop render + Start click (M46-T03, M46-T04)
        vgpu_init = verify_desktop_and_start_click(s1, out_dir, "m46_vgpu_init", send_cmd=False)
        report["tests"]["M46-T03"] = {"status": "PASS", "nonblack_px": vgpu_init["nonblack_px"]}
        report["tests"]["M46-T04"] = {"status": "PASS", "start_click_delta_px": vgpu_init["start_click_delta_px"]}
        s1.send_line("ci-exit")
        time.sleep(0.5)
    finally:
        s1.close()

    # =========================================================================
    # BOOT 1b: Pure Virtio-GPU 2D Diag + WO 6 Lifecycle + Post-Fault Desktop -> M46-T05
    # =========================================================================
    s1b = CustomQemuSession(
        args.qemu,
        ["-vga", "none", "-device", "virtio-gpu-pci", "-cdrom", str(iso_path), "-boot", "d"],
        str(disk1),
        str(out_dir / "qemu_m46_virtio_gpu_wo6.log"),
        args.timeout,
        "m46_vgpu_wo6",
    )
    try:
        s1b.start()
        s1b.wait_for("Diagnostic Serial Shell", timeout=25.0)
        time.sleep(0.15)
        s1b.send_raw("d")
        log1b = s1b.wait_for("apex64-krnl>", timeout=45.0)
        if "[VIDEO64] backend=virtio-gpu-2d mode=800x600x32" not in log1b:
            raise AssertionError("M46-T05 FAIL: missing [VIDEO64] backend=virtio-gpu-2d in diag boot")

        # Run WO 6 lifecycle (warm-up + 2 steady cycles + W6FLT.EXE #PF) on pure virtio-gpu VM
        off = len(s1b.full_log())
        s1b.send_line(r"run-pe \QUAL\W6LIFE.EXE")
        s1b.wait_for("[QUAL64_STATS]", timeout=30.0, start_offset=off)
        s1b.wait_for("apex64-krnl>", timeout=20.0, start_offset=off)
        warm = wo6.extract_last_qual_stats(s1b.full_log()[off:])
        base_pool = warm["post_pool_live"]
        base_pfn = warm["post_pfn"]

        for cyc in range(1, 3):
            off = len(s1b.full_log())
            s1b.send_line(r"run-pe \QUAL\W6LIFE.EXE")
            s1b.wait_for("[QUAL64_STATS]", timeout=30.0, start_offset=off)
            s1b.wait_for("apex64-krnl>", timeout=20.0, start_offset=off)
            st = wo6.extract_last_qual_stats(s1b.full_log()[off:])
            wo6.verify_steady_cycle_stats(st, base_pool, base_pfn, f"m46_vgpu_cycle{cyc}")

        off = len(s1b.full_log())
        s1b.send_line(r"run-pe \QUAL\W6FLT.EXE")
        s1b.wait_for("[QUAL64_STATS]", timeout=30.0, start_offset=off)
        s1b.wait_for("apex64-krnl>", timeout=20.0, start_offset=off)
        flt = wo6.extract_last_qual_stats(s1b.full_log()[off:])
        wo6.verify_fault_stats(flt, base_pool, base_pfn)

        # Same-boot post-fault desktop + Start menu click + EXTM28.EXE parity on pure virtio-gpu-pci (M46-T05)
        vgpu_gui = verify_desktop_and_start_click(
            s1b, out_dir, "m46_vgpu_postfault", send_cmd=True, verify_extm28=True
        )
        report["tests"]["M46-T05"] = {
            "status": "PASS",
            "baseline_pool_live": base_pool,
            "fault_cr2": hex(flt["fault_cr2"]),
            "same_boot_desktop_delta_px": vgpu_gui["start_click_delta_px"],
            "independent_app": vgpu_gui["independent_app"],
            "extm28_clean_exit": vgpu_gui["extm28_clean_exit"],
            "desktop_restored_clean": vgpu_gui["desktop_restored_clean"],
        }
        s1b.send_line("ci-exit")
        time.sleep(0.5)
    finally:
        s1b.close()

    # =========================================================================
    # BOOT 2: No-Device BGA Fallback (-vga std) -> M46-T06
    # =========================================================================
    disk2 = out_dir / "m46_bga_nodev_disk.img"
    shutil.copy2(disk_tmpl, disk2)
    s2 = CustomQemuSession(
        args.qemu,
        ["-vga", "std", "-cdrom", str(iso_path), "-boot", "d"],
        str(disk2),
        str(out_dir / "qemu_m46_bga_nodev.log"),
        args.timeout,
        "m46_nodev",
    )
    try:
        s2.start()
        log2 = s2.wait_for("[SHELL] READY wnd=2", timeout=60.0)
        if "[VIDEO64] backend=bga-lfb mode=800x600x32 lfb=0xFFFF900000000000 fallback_reason=no_device" not in log2:
            raise AssertionError("M46-T06 FAIL: missing expected no_device BGA fallback telemetry")
        bga_nodev_gui = verify_desktop_and_start_click(s2, out_dir, "m46_bga_nodev", send_cmd=False)
        report["tests"]["M46-T06"] = {"status": "PASS", **bga_nodev_gui}
        s2.send_line("ci-exit")
        time.sleep(0.5)
    finally:
        s2.close()

    # =========================================================================
    # BOOT 3: Init-Failure BGA Fallback (-vga std -device virtio-gpu-pci + apex_virtio_gpu=fail) -> M46-T07
    # =========================================================================
    disk3 = out_dir / "m46_bga_fail_disk.img"
    shutil.copy2(disk_tmpl, disk3)
    s3 = CustomQemuSession(
        args.qemu,
        ["-vga", "std", "-device", "virtio-gpu-pci", "-cdrom", str(iso_path), "-boot", "d"],
        str(disk3),
        str(out_dir / "qemu_m46_bga_fail.log"),
        args.timeout,
        "m46_fail",
    )
    try:
        s3.start()
        # Enter GRUB serial command line and pass apex_virtio_gpu=fail to multiboot cmdline
        s3.wait_for("Diagnostic Serial Shell", timeout=25.0)
        time.sleep(0.15)
        s3.send_raw("c")
        s3.wait_for("grub>", timeout=10.0)
        off_g = len(s3.full_log())
        s3.send_raw("multiboot /boot/apex_krnl64.elf apex_mode=release apex_virtio_gpu=fail\r")
        s3.wait_for("grub>", timeout=15.0, start_offset=off_g)
        s3.send_raw("boot\r")

        log3 = s3.wait_for("[SHELL] READY wnd=2", timeout=60.0)
        if "[VIDEO64] backend=bga-lfb mode=800x600x32 lfb=0xFFFF900000000000 fallback_reason=init_failed" not in log3:
            raise AssertionError("M46-T07 FAIL: missing expected init_failed BGA fallback telemetry")
        bga_fail_gui = verify_desktop_and_start_click(s3, out_dir, "m46_bga_fail", send_cmd=False)
        report["tests"]["M46-T07"] = {"status": "PASS", **bga_fail_gui}
        s3.send_line("ci-exit")
        time.sleep(0.5)
    finally:
        s3.close()

    report_path = out_dir / "m46_qual_report.json"
    report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))
    print("[M46_QUAL PASS] M46-T02..M46-T07 all verified.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
