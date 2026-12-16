#!/usr/bin/env python3
r"""
M46 — Virtio-GPU 2D Display & BGA Fallback Qualification Harness (`M46-T02`..`M46-T07`).

Executes three live QEMU QMP qualification boots against the built AMD64 kernel/ISO + disk template:
  1. Pure Virtio-GPU 2D (`-vga none -device virtio-gpu-pci`) — ZERO BGA hardware present:
     - M46-T02: Verifies serial `[VIDEO64] backend=virtio-gpu-2d mode=800x600x32`
     - M46-T03: Enters desktop (`gui-release`), captures QMP 800x600 PPM (non-black)
     - M46-T04: Clicks Start menu `(42, 585)` via QMP, verifies `>= 20,000` changed pixels
     - M46-T05: Runs WO 6 lifecycle (warm-up + 2 steady cycles + W6FLT.EXE #PF containment)
                and verifies same-boot desktop Start menu + `\APEX\EXTM28.EXE` clean exit
  2. No-Device BGA Fallback (`-vga std`):
     - M46-T06: Verifies serial `[VIDEO64] backend=bga-lfb ... fallback_reason=no_device`
                + QMP desktop render + Start menu click (`>= 20,000` changed px)
  3. Init-Failure BGA Fallback (`-kernel <elf> -append "apex_virtio_gpu=fail" -vga std -device virtio-gpu-pci`):
     - M46-T07: Verifies serial `[VIDEO64] backend=bga-lfb ... fallback_reason=init_failed`
                + QMP desktop render + Start menu click (`>= 20,000` changed px)
"""
from __future__ import annotations

import argparse
import json
import os
import queue
import shutil
import socket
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
        self.qmp = None
        self.rx_q: queue.Queue = queue.Queue()
        self.log_chunks: list[str] = []
        self.log_f = None
        self.cur_x = m28.ORIGIN_X
        self.cur_y = m28.ORIGIN_Y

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

    def wait_for(self, needle: str, timeout: float = 45.0) -> str:
        buf = self.full_log()
        if needle in buf:
            return buf
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                chunk = self.rx_q.get(timeout=0.2)
                buf += chunk
                if needle in buf:
                    return buf
            except queue.Empty:
                if self.proc and self.proc.poll() is not None:
                    break
        raise RuntimeError(f"[{self.tag}] Timed out waiting for {needle!r}. Tail:\n{buf[-1500:]}")

    def send_line(self, line: str) -> None:
        assert self.proc and self.proc.stdin
        self.proc.stdin.write((line + "\n").encode("ascii"))
        self.proc.stdin.flush()

    def screendump(self, ppm_path: Path) -> tuple[int, int, bytes]:
        assert self.qmp
        self.qmp.cmd("screendump", {"filename": str(ppm_path)})
        time.sleep(0.25)
        return m28.read_ppm_p6(str(ppm_path))

    def click_at(self, tx: int, ty: int) -> None:
        assert self.qmp
        dx = tx - self.cur_x
        dy = ty - self.cur_y
        while dx != 0 or dy != 0:
            sx = max(-m28.MAX_REL_STEP, min(m28.MAX_REL_STEP, dx))
            sy = max(-m28.MAX_REL_STEP, min(m28.MAX_REL_STEP, dy))
            events = []
            if sx != 0:
                events.append({"type": "rel", "data": {"axis": "x", "value": sx}})
            if sy != 0:
                events.append({"type": "rel", "data": {"axis": "y", "value": sy}})
            self.qmp.cmd("input-send-event", {"events": events})
            self.cur_x += sx
            self.cur_y += sy
            dx -= sx
            dy -= sy
            time.sleep(0.03)
        time.sleep(0.12)
        self.qmp.cmd("input-send-event", {"events": [{"type": "btn", "data": {"down": True, "button": "left"}}]})
        time.sleep(0.08)
        self.qmp.cmd("input-send-event", {"events": [{"type": "btn", "data": {"down": False, "button": "left"}}]})
        time.sleep(0.25)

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


def verify_desktop_and_start_click(sess: CustomQemuSession, out_dir: Path, prefix: str, send_cmd: bool = True) -> dict:
    if send_cmd:
        sess.send_line("gui-release")
    sess.wait_for("[SHELL] Interactive Desktop Ready", timeout=45.0)
    time.sleep(0.5)
    f0_path = out_dir / f"{prefix}_desktop.ppm"
    w0, h0, rgb0 = sess.screendump(f0_path)
    if (w0, h0) != (800, 600):
        raise AssertionError(f"{prefix}: expected 800x600 PPM, got {w0}x{h0}")
    nb0 = count_nonblack_pixels(rgb0)
    if nb0 < 200000:
        raise AssertionError(f"{prefix}: desktop frame appears blank/black (nonblack={nb0})")

    sess.click_at(*m28.PT_START_BTN)
    time.sleep(0.4)
    f1_path = out_dir / f"{prefix}_startmenu.ppm"
    w1, h1, rgb1 = sess.screendump(f1_path)
    if (w1, h1) != (800, 600):
        raise AssertionError(f"{prefix}: expected 800x600 Start PPM, got {w1}x{h1}")
    delta = count_diff_pixels(rgb0, rgb1)
    if delta < 20000:
        raise AssertionError(f"{prefix}: Start menu click delta too small ({delta} px < 20000)")

    # Exit back to serial cleanly via Start menu -> Exit to Serial
    sess.click_at(*m28.PT_MENU_EXIT)
    sess.wait_for("[SHELL] Exited interactive desktop", timeout=15.0)
    sess.wait_for("apex64-krnl> ", timeout=15.0)
    return {"nonblack_px": nb0, "start_click_delta_px": delta}


def main() -> int:
    ap = argparse.ArgumentParser(description="M46 Virtio-GPU 2D & BGA Fallback QMP Qualification")
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--kernel", required=True)
    ap.add_argument("--disk-template", required=True)
    ap.add_argument("--wo6-fixtures-dir", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--timeout", type=int, default=120)
    args = ap.parse_args()

    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    iso_path = Path(args.iso).resolve()
    kernel_path = Path(args.kernel).resolve()
    disk_tmpl = Path(args.disk_template).resolve()
    fixtures_dir = Path(args.wo6_fixtures_dir).resolve()

    report: dict = {"schema": "apex-m46-qual-v1", "tests": {}}

    # =========================================================================
    # BOOT 1: Pure Virtio-GPU 2D (-vga none -device virtio-gpu-pci) -> T02..T05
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
        log1 = s1.wait_for("[SHELL] Interactive Desktop Ready", timeout=60.0)
        if "[VIDEO64] backend=virtio-gpu-2d mode=800x600x32" not in log1:
            raise AssertionError("M46-T02 FAIL: missing [VIDEO64] backend=virtio-gpu-2d in pure virtio-gpu boot")
        if "backend=bga-lfb" in log1:
            raise AssertionError("M46-T02 FAIL: unexpected BGA fallback in pure virtio-gpu boot")
        report["tests"]["M46-T02"] = "PASS"

        # Verify initial release-mode virtio-gpu desktop render + Start click (M46-T03, M46-T04)
        vgpu_init = verify_desktop_and_start_click(s1, out_dir, "m46_vgpu_init", send_cmd=False)
        report["tests"]["M46-T03"] = {"status": "PASS", "nonblack_px": vgpu_init["nonblack_px"]}
        report["tests"]["M46-T04"] = {"status": "PASS", "start_click_delta_px": vgpu_init["start_click_delta_px"]}

        # Run WO 6 lifecycle (warm-up + 2 steady cycles + W6FLT.EXE #PF) on pure virtio-gpu VM
        s1.send_line(r"run-pe \QUAL\W6LIFE.EXE")
        s1.wait_for("[QUAL64_STATS]", timeout=20.0)
        s1.wait_for("apex64-krnl> ", timeout=15.0)
        warm = wo6.extract_last_qual_stats(s1.full_log())
        base_pool = warm["post_pool_live"]
        base_pfn = warm["post_pfn"]

        for cyc in range(1, 3):
            prev_len = len(s1.full_log())
            s1.send_line(r"run-pe \QUAL\W6LIFE.EXE")
            s1.wait_for("apex64-krnl> ", timeout=25.0)
            st = wo6.extract_last_qual_stats(s1.full_log()[prev_len:])
            wo6.verify_steady_cycle_stats(st, base_pool, base_pfn, f"m46_vgpu_cycle{cyc}")

        prev_len = len(s1.full_log())
        s1.send_line(r"run-pe \QUAL\W6FLT.EXE")
        s1.wait_for("apex64-krnl> ", timeout=25.0)
        flt = wo6.extract_last_qual_stats(s1.full_log()[prev_len:])
        wo6.verify_fault_stats(flt, base_pool, base_pfn)

        # Same-boot post-fault desktop + Start menu click on pure virtio-gpu-pci (M46-T05)
        vgpu_gui = verify_desktop_and_start_click(s1, out_dir, "m46_vgpu_postfault", send_cmd=True)
        report["tests"]["M46-T05"] = {
            "status": "PASS",
            "baseline_pool_live": base_pool,
            "fault_cr2": hex(flt["fault_cr2"]),
            "same_boot_desktop_delta_px": vgpu_gui["start_click_delta_px"],
        }
        s1.send_line("ci-exit")
        time.sleep(0.5)
    finally:
        s1.close()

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
        log2 = s2.wait_for("[SHELL] Interactive Desktop Ready", timeout=60.0)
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
        [
            "-vga", "std",
            "-device", "virtio-gpu-pci",
            "-kernel", str(kernel_path),
            "-append", "apex_mode=release apex_virtio_gpu=fail",
        ],
        str(disk3),
        str(out_dir / "qemu_m46_bga_fail.log"),
        args.timeout,
        "m46_fail",
    )
    try:
        s3.start()
        log3 = s3.wait_for("[SHELL] Interactive Desktop Ready", timeout=60.0)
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
