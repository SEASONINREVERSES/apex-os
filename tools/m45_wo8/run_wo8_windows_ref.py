#!/usr/bin/env python3
"""
Apex OS M45 WO 8 — Windows x64/MinGW-w64 PE Qt Reference Builder & Live Runner.

Runs on Windows (e.g. GitHub Actions windows-latest with MSYS2 MINGW64 + qt5-base):
  1. Compiles tools/m45_wo8/wo8_qt_ref.cpp -> WO8QT.EXE against pinned upstream Qt 5.
  2. Deploys the minimal runtime DLL closure (including platforms/qwindows.dll) and
     records exact toolchain, MSYS2 package provenance, and SHA-256 of every file.
  3. Launches WO8QT.EXE live on Windows with QT_DEBUG_PLUGINS=1:
     - Verifies platforms/qwindows.dll loaded in the live process module list.
     - Captures initial window via Win32 PrintWindow (PNG) and verifies blue (#1E50A0).
     - Sends real Win32 input (Space key via PostMessageW) and waits for repaint.
     - Captures post-input window via Win32 PrintWindow (PNG) and verifies pixel delta
       + green (#1E963C) state transition.
     - Sends real WM_CLOSE and verifies clean exit code 0.
"""

from __future__ import annotations

import argparse
import ctypes
from ctypes import wintypes
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import time
import zlib


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def write_png_rgb(path: Path, width: int, height: int, rgb_bytes: bytes) -> None:
    """Minimal dependency-free RGB PNG writer using stdlib zlib."""
    def png_chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    stride = width * 3
    raw = bytearray()
    for y in range(height):
        raw.append(0)  # filter type 0
        raw.extend(rgb_bytes[y * stride : (y + 1) * stride])

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=6)
    png = (
        b"\x89PNG\r\n\x1a\n"
        + png_chunk(b"IHDR", ihdr)
        + png_chunk(b"IDAT", idat)
        + png_chunk(b"IEND", b"")
    )
    path.write_bytes(png)


def run_cmd(cmd: list[str], env: dict[str, str] | None = None) -> str:
    res = subprocess.run(cmd, capture_output=True, text=True, env=env)
    if res.returncode != 0:
        raise RuntimeError(
            f"Command failed (rc={res.returncode}): {' '.join(cmd)}\n"
            f"STDOUT:\n{res.stdout}\nSTDERR:\n{res.stderr}"
        )
    return res.stdout.strip()


def resolve_mingw_dll_closure(exe_path: Path, mingw_bin: Path, extra_roots: list[Path]) -> list[Path]:
    """Use ldd (from MSYS2) or objdump to find all non-Windows-system DLLs needed."""
    visited: set[str] = set()
    queue: list[Path] = [exe_path] + list(extra_roots)
    collected: dict[str, Path] = {}

    objdump = mingw_bin / "objdump.exe"
    while queue:
        cur = queue.pop(0)
        out = run_cmd([str(objdump), "-p", str(cur)])
        for line in out.splitlines():
            line = line.strip()
            if line.startswith("DLL Name:"):
                dll_name = line.split(":", 1)[1].strip()
                key = dll_name.lower()
                if key in visited:
                    continue
                visited.add(key)
                cand = mingw_bin / dll_name
                if cand.is_file():
                    collected[dll_name] = cand
                    queue.append(cand)
    return [collected[k] for k in sorted(collected.keys(), key=str.lower)]



def configure_win32_ctypes() -> tuple[ctypes.WinDLL, ctypes.WinDLL, ctypes.WinDLL, ctypes.WinDLL]:
    kernel32 = ctypes.windll.kernel32
    psapi = ctypes.windll.psapi
    user32 = ctypes.windll.user32
    gdi32 = ctypes.windll.gdi32

    kernel32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
    kernel32.OpenProcess.restype = wintypes.HANDLE
    kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
    kernel32.CloseHandle.restype = wintypes.BOOL

    psapi.EnumProcessModules.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD)]
    psapi.EnumProcessModules.restype = wintypes.BOOL
    psapi.GetModuleFileNameExW.argtypes = [wintypes.HANDLE, wintypes.HMODULE, wintypes.LPWSTR, wintypes.DWORD]
    psapi.GetModuleFileNameExW.restype = wintypes.DWORD

    user32.FindWindowW.argtypes = [wintypes.LPCWSTR, wintypes.LPCWSTR]
    user32.FindWindowW.restype = wintypes.HWND
    user32.GetWindowRect.argtypes = [wintypes.HWND, ctypes.c_void_p]
    user32.GetWindowRect.restype = wintypes.BOOL
    user32.GetWindowDC.argtypes = [wintypes.HWND]
    user32.GetWindowDC.restype = wintypes.HDC
    user32.ReleaseDC.argtypes = [wintypes.HWND, wintypes.HDC]
    user32.ReleaseDC.restype = ctypes.c_int
    user32.PrintWindow.argtypes = [wintypes.HWND, wintypes.HDC, wintypes.UINT]
    user32.PrintWindow.restype = wintypes.BOOL
    user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
    user32.PostMessageW.restype = wintypes.BOOL

    gdi32.CreateCompatibleDC.argtypes = [wintypes.HDC]
    gdi32.CreateCompatibleDC.restype = wintypes.HDC
    gdi32.CreateCompatibleBitmap.argtypes = [wintypes.HDC, ctypes.c_int, ctypes.c_int]
    gdi32.CreateCompatibleBitmap.restype = wintypes.HBITMAP
    gdi32.SelectObject.argtypes = [wintypes.HDC, wintypes.HGDIOBJ]
    gdi32.SelectObject.restype = wintypes.HGDIOBJ
    gdi32.DeleteObject.argtypes = [wintypes.HGDIOBJ]
    gdi32.DeleteObject.restype = wintypes.BOOL
    gdi32.DeleteDC.argtypes = [wintypes.HDC]
    gdi32.DeleteDC.restype = wintypes.BOOL
    gdi32.GetDIBits.argtypes = [wintypes.HDC, wintypes.HBITMAP, wintypes.UINT, wintypes.UINT, ctypes.c_void_p, ctypes.c_void_p, wintypes.UINT]
    gdi32.GetDIBits.restype = ctypes.c_int

    return kernel32, psapi, user32, gdi32


def capture_window_rgb(hwnd: int) -> tuple[int, int, bytes]:
    """Capture a Win32 window's RGB pixels via PrintWindow + GetDIBits."""
    _, _, user32, gdi32 = configure_win32_ctypes()

    class RECT(ctypes.Structure):
        _fields_ = [("left", wintypes.LONG), ("top", wintypes.LONG),
                    ("right", wintypes.LONG), ("bottom", wintypes.LONG)]

    class BITMAPINFOHEADER(ctypes.Structure):
        _fields_ = [
            ("biSize", wintypes.DWORD),
            ("biWidth", wintypes.LONG),
            ("biHeight", wintypes.LONG),
            ("biPlanes", wintypes.WORD),
            ("biBitCount", wintypes.WORD),
            ("biCompression", wintypes.DWORD),
            ("biSizeImage", wintypes.DWORD),
            ("biXPelsPerMeter", wintypes.LONG),
            ("biYPelsPerMeter", wintypes.LONG),
            ("biClrUsed", wintypes.DWORD),
            ("biClrImportant", wintypes.DWORD),
        ]

    rc = RECT()
    if not user32.GetWindowRect(hwnd, ctypes.byref(rc)):
        raise RuntimeError("GetWindowRect failed")
    w = rc.right - rc.left
    h = rc.bottom - rc.top
    if w <= 0 or h <= 0:
        raise RuntimeError(f"Invalid window geometry {w}x{h}")

    hdc_win = user32.GetWindowDC(hwnd)
    hdc_mem = gdi32.CreateCompatibleDC(hdc_win)
    hbmp = gdi32.CreateCompatibleBitmap(hdc_win, w, h)
    old_obj = gdi32.SelectObject(hdc_mem, hbmp)

    # PW_RENDERFULLCONTENT = 2 (works reliably even on headless/virtualized desktops)
    ok = user32.PrintWindow(hwnd, hdc_mem, 2)
    if not ok:
        ok = user32.PrintWindow(hwnd, hdc_mem, 0)
    if not ok:
        raise RuntimeError("PrintWindow failed")

    bmi = BITMAPINFOHEADER()
    bmi.biSize = ctypes.sizeof(BITMAPINFOHEADER)
    bmi.biWidth = w
    bmi.biHeight = -h  # top-down DIB
    bmi.biPlanes = 1
    bmi.biBitCount = 32
    bmi.biCompression = 0  # BI_RGB

    buf = ctypes.create_string_buffer(w * h * 4)
    lines = gdi32.GetDIBits(hdc_mem, hbmp, 0, h, buf, ctypes.byref(bmi), 0)

    gdi32.SelectObject(hdc_mem, old_obj)
    gdi32.DeleteObject(hbmp)
    gdi32.DeleteDC(hdc_mem)
    user32.ReleaseDC(hwnd, hdc_win)

    if lines != h:
        raise RuntimeError(f"GetDIBits returned {lines} lines (expected {h})")

    raw = buf.raw
    rgb = bytearray(w * h * 3)
    for i in range(w * h):
        b = raw[i * 4 + 0]
        g = raw[i * 4 + 1]
        r = raw[i * 4 + 2]
        rgb[i * 3 + 0] = r
        rgb[i * 3 + 1] = g
        rgb[i * 3 + 2] = b
    return w, h, bytes(rgb)


def enum_process_modules(pid: int) -> list[str]:
    """Return list of loaded module file paths in a live Windows process."""
    kernel32, psapi, _, _ = configure_win32_ctypes()

    PROCESS_QUERY_INFORMATION = 0x0400
    PROCESS_VM_READ = 0x0010
    hproc = kernel32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, pid)
    if not hproc:
        return []
    try:
        arr = (wintypes.HMODULE * 512)()
        needed = wintypes.DWORD()
        if not psapi.EnumProcessModules(hproc, arr, ctypes.sizeof(arr), ctypes.byref(needed)):
            return []
        count = min(512, needed.value // ctypes.sizeof(wintypes.HMODULE))
        mods: list[str] = []
        buf = ctypes.create_unicode_buffer(512)
        for i in range(count):
            if psapi.GetModuleFileNameExW(hproc, arr[i], buf, 512):
                mods.append(buf.value)
        return mods
    finally:
        kernel32.CloseHandle(hproc)


def analyze_rgb_band(w: int, h: int, rgb: bytes) -> dict[str, int]:
    """Count pixels matching expected blue (#1E50A0) or green (#1E963C) window background."""
    blue_px = 0
    green_px = 0
    for i in range(w * h):
        r = rgb[i * 3 + 0]
        g = rgb[i * 3 + 1]
        b = rgb[i * 3 + 2]
        if abs(r - 0x1E) <= 20 and abs(g - 0x50) <= 20 and abs(b - 0xA0) <= 20:
            blue_px += 1
        elif abs(r - 0x1E) <= 20 and abs(g - 0x96) <= 20 and abs(b - 0x3C) <= 20:
            green_px += 1
    return {"blue_px": blue_px, "green_px": green_px, "total_px": w * h}


def main() -> int:
    ap = argparse.ArgumentParser(description="Build & run WO 8 Windows x64/MinGW-w64 PE Qt reference")
    ap.add_argument("--src", required=True, help="Path to wo8_qt_ref.cpp")
    ap.add_argument("--mingw-root", default=r"C:\msys64\mingw64", help="MSYS2 MINGW64 prefix")
    ap.add_argument("--out-dir", required=True, help="Output directory for bundle and report")
    args = ap.parse_args()

    src_path = Path(args.src).resolve()
    mingw_root = Path(args.mingw_root).resolve()
    if not (mingw_root / "bin" / "g++.exe").is_file():
        found = shutil.which("qmake") or shutil.which("g++")
        if found:
            mingw_root = Path(found).resolve().parent.parent
    mingw_bin = mingw_root / "bin"
    out_dir = Path(args.out_dir).resolve()
    bundle_dir = out_dir / "bundle"
    platforms_dir = bundle_dir / "platforms"
    platforms_dir.mkdir(parents=True, exist_ok=True)

    gxx = mingw_bin / "g++.exe"
    pkg_config = mingw_bin / "pkg-config.exe"
    qmake = mingw_bin / "qmake.exe"
    if qmake.is_file():
        qt_plugins = Path(run_cmd([str(qmake), "-query", "QT_INSTALL_PLUGINS"]))
        qwindows_src = qt_plugins / "platforms" / "qwindows.dll"
    else:
        qwindows_src = mingw_root / "share" / "qt5" / "plugins" / "platforms" / "qwindows.dll"
    if not qwindows_src.is_file():
        raise FileNotFoundError(f"Expected upstream qwindows.dll at {qwindows_src} (mingw_root={mingw_root})")

    env = os.environ.copy()
    env["PATH"] = f"{mingw_bin};{env.get('PATH', '')}"
    env["PKG_CONFIG_PATH"] = str(mingw_root / "lib" / "pkgconfig")

    qt_cflags = run_cmd([str(pkg_config), "--cflags", "Qt5Widgets"], env=env).split()
    qt_libs = run_cmd([str(pkg_config), "--libs", "Qt5Widgets"], env=env).split()
    qt_ver = run_cmd([str(pkg_config), "--modversion", "Qt5Widgets"], env=env)
    gxx_ver = run_cmd([str(gxx), "--version"], env=env).splitlines()[0]

    exe_path = bundle_dir / "WO8QT.EXE"
    compile_cmd = [
        str(gxx),
        "-std=c++17",
        "-O2",
        "-Wall",
        "-Wextra",
        "-mwindows",
        "-Wl,--no-insert-timestamp",
        str(src_path),
        *qt_cflags,
        *qt_libs,
        "-o",
        str(exe_path),
    ]
    run_cmd(compile_cmd, env=env)

    qwindows_dst = platforms_dir / "qwindows.dll"
    shutil.copy2(qwindows_src, qwindows_dst)

    dlls = resolve_mingw_dll_closure(exe_path, mingw_bin, [qwindows_dst])
    for d in dlls:
        shutil.copy2(d, bundle_dir / d.name)

    # Record MSYS2 package provenance if pacman is available
    pacman_pkgs: dict[str, str] = {}
    pacman = mingw_root.parent / "usr" / "bin" / "pacman.exe"
    if pacman.is_file():
        for pkg in ("mingw-w64-x86_64-qt5-base", "mingw-w64-x86_64-gcc", "mingw-w64-x86_64-gcc-libs"):
            r = subprocess.run([str(pacman), "-Q", pkg], capture_output=True, text=True)
            if r.returncode == 0:
                pacman_pkgs[pkg] = r.stdout.strip()

    # Build file inventory with SHA-256
    inventory: list[dict[str, object]] = []
    total_bytes = 0
    for fp in sorted(bundle_dir.rglob("*")):
        if fp.is_file():
            sz = fp.stat().st_size
            total_bytes += sz
            inventory.append({
                "relpath": fp.relative_to(bundle_dir).as_posix(),
                "bytes": sz,
                "sha256": sha256_file(fp),
            })

    # Live Windows reference execution
    app_log = out_dir / "wo8_win_app.log"
    plugin_log = out_dir / "wo8_qt_plugins.log"
    run_env = os.environ.copy()
    run_env["PATH"] = str(bundle_dir) + ";" + r"C:\Windows\System32;C:\Windows"
    run_env["QT_DEBUG_PLUGINS"] = "1"
    run_env["QT_QPA_PLATFORM"] = "windows"
    run_env["QT_QPA_PLATFORM_PLUGIN_PATH"] = str(platforms_dir)

    _, _, user32, _ = configure_win32_ctypes()
    WM_KEYDOWN = 0x0100
    WM_KEYUP = 0x0101
    WM_CLOSE = 0x0010
    VK_SPACE = 0x20

    with plugin_log.open("wb") as plog_f:
        proc = subprocess.Popen(
            [str(exe_path), "--log", str(app_log)],
            cwd=str(bundle_dir),
            env=run_env,
            stdout=plog_f,
            stderr=subprocess.STDOUT,
        )

        hwnd = 0
        t_end = time.monotonic() + 20.0
        while time.monotonic() < t_end:
            hwnd = user32.FindWindowW(None, "Apex WO8 Qt Reference")
            if hwnd:
                break
            if proc.poll() is not None:
                raise RuntimeError(f"WO8QT.EXE exited prematurely with rc={proc.returncode}")
            time.sleep(0.1)
        if not hwnd:
            proc.kill()
            raise TimeoutError("Timed out waiting for 'Apex WO8 Qt Reference' window on Windows")

        time.sleep(0.5)
        loaded_mods = enum_process_modules(proc.pid)
        qwindows_loaded = any(m.lower().endswith("qwindows.dll") for m in loaded_mods)

        w0, h0, rgb0 = capture_window_rgb(hwnd)
        write_png_rgb(out_dir / "wo8_win_before.png", w0, h0, rgb0)
        stats0 = analyze_rgb_band(w0, h0, rgb0)

        # Send real Win32 Space key input to toggle IDLE -> ACTIVE
        user32.PostMessageW(hwnd, WM_KEYDOWN, VK_SPACE, 0)
        time.sleep(0.05)
        user32.PostMessageW(hwnd, WM_KEYUP, VK_SPACE, 0)
        time.sleep(0.6)

        w1, h1, rgb1 = capture_window_rgb(hwnd)
        write_png_rgb(out_dir / "wo8_win_after.png", w1, h1, rgb1)
        stats1 = analyze_rgb_band(w1, h1, rgb1)

        changed_px = 0
        if (w0, h0) == (w1, h1):
            for i in range(w0 * h0):
                if rgb0[i * 3 : i * 3 + 3] != rgb1[i * 3 : i * 3 + 3]:
                    changed_px += 1

        # Send real WM_CLOSE and verify clean exit
        user32.PostMessageW(hwnd, WM_CLOSE, 0, 0)
        exit_rc = proc.wait(timeout=15.0)

    app_log_text = app_log.read_text(encoding="utf-8", errors="replace") if app_log.is_file() else ""
    plugin_log_text = plugin_log.read_text(encoding="utf-8", errors="replace") if plugin_log.is_file() else ""

    checks = {
        "platform_plugin_loaded": bool(qwindows_loaded and "qwindows.dll" in plugin_log_text.lower() and "[WO8_QT] PLATFORM=windows" in app_log_text),
        "window_rendered_initial_blue": bool(stats0["blue_px"] >= 15000),
        "input_visible_state_change_green": bool(changed_px >= 15000 and stats1["green_px"] >= 15000 and "[WO8_QT] STATE_CHANGED=ACTIVE" in app_log_text),
        "clean_close_exit_zero": bool(exit_rc == 0 and "[WO8_QT] CLEAN_CLOSE" in app_log_text),
    }
    passed = all(checks.values())

    report = {
        "schema": "apex-m45-wo8-windows-ref-v1",
        "status": "pass" if passed else "fail",
        "toolchain": {
            "compiler": gxx_ver,
            "qt_version": qt_ver,
            "pacman_packages": pacman_pkgs,
        },
        "fixture": {
            "name": "WO8QT.EXE",
            "bytes": exe_path.stat().st_size,
            "sha256": sha256_file(exe_path),
            "qwindows_sha256": sha256_file(qwindows_dst),
        },
        "deployment_closure": {
            "file_count": len(inventory),
            "total_bytes": total_bytes,
            "files": inventory,
        },
        "live_windows_reference": {
            "window_geometry": f"{w0}x{h0}",
            "before_stats": stats0,
            "after_stats": stats1,
            "changed_pixels": changed_px,
            "exit_code": exit_rc,
            "qwindows_in_process_modules": qwindows_loaded,
            "app_log_lines": app_log_text.splitlines(),
            "checks": checks,
        },
    }

    report_path = out_dir / "wo8_windows_ref_report.json"
    report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(
        f"[WO8_WIN_REF] status={report['status']} qt={qt_ver} files={len(inventory)} "
        f"total_bytes={total_bytes} changed_px={changed_px} exit_rc={exit_rc}",
        flush=True,
    )
    if not passed:
        raise SystemExit(1)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
