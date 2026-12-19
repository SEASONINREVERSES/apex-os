#!/usr/bin/env python3
"""
Apex OS M49 — ICU-Free Upstream Qt 5.15.2 (win64_mingw81) Windows Reference Runner.

Runs on windows-latest with official upstream Qt 5.15.2 win64_mingw81 + MinGW 8.1.0:
  1. Compiles tools/m45_wo8/wo8_qt_ref.cpp -> WO8QT.EXE against genuine upstream Qt 5.15.2.
  2. Deploys the minimal ICU-free runtime closure (WO8QT.EXE, Qt5Core/Gui/Widgets,
     libgcc_s_seh-1, libstdc++-6, libwinpthread-1, platforms/qwindows.dll).
  3. Runs WO8QT.EXE live on native Windows NT:
     - Verifies platforms/qwindows.dll loaded in process module list.
     - Captures initial window via PrintWindow (PNG) and verifies blue (#1E50A0).
     - Sends real Win32 Space key, verifies green (#1E963C) + pixel delta.
     - Sends real WM_CLOSE and verifies clean exit code 0.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time
import json

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools" / "m45_wo8"))
import run_wo8_windows_ref as wo8  # type: ignore


def resolve_closure_multi(exe_path: Path, search_dirs: list[Path], objdump: Path, extra_roots: list[Path]) -> list[Path]:
    visited: set[str] = set()
    queue: list[Path] = [exe_path] + list(extra_roots)
    collected: dict[str, Path] = {}
    while queue:
        cur = queue.pop(0)
        out = wo8.run_cmd([str(objdump), "-p", str(cur)])
        for line in out.splitlines():
            s = line.strip()
            if s.startswith("DLL Name:"):
                dll_name = s.split(":", 1)[1].strip()
                key = dll_name.lower()
                if key in visited:
                    continue
                visited.add(key)
                for d in search_dirs:
                    cand = d / dll_name
                    if cand.is_file():
                        collected[dll_name] = cand
                        queue.append(cand)
                        break
    return [collected[k] for k in sorted(collected.keys(), key=str.lower)]


def main() -> int:
    ap = argparse.ArgumentParser(description="Build & run M49 ICU-free Qt 5.15.2 Windows reference")
    ap.add_argument("--src", required=True, help="Path to tools/m45_wo8/wo8_qt_ref.cpp")
    ap.add_argument("--qt-dir", required=True, help="Path to Qt 5.15.2 mingw81_64 root")
    ap.add_argument("--mingw-dir", required=True, help="Path to MinGW 8.1.0 x64 root")
    ap.add_argument("--out-dir", required=True, help="Output directory")
    args = ap.parse_args()

    src_path = Path(args.src).resolve()
    qt_dir = Path(args.qt_dir).resolve()
    mingw_dir = Path(args.mingw_dir).resolve()
    out_dir = Path(args.out_dir).resolve()
    bundle_dir = out_dir / "bundle"
    platforms_dir = bundle_dir / "platforms"
    platforms_dir.mkdir(parents=True, exist_ok=True)

    qt_bin = qt_dir / "bin"
    mingw_bin = mingw_dir / "bin"
    gxx = mingw_bin / "g++.exe"
    objdump = mingw_bin / "objdump.exe"
    qmake = qt_bin / "qmake.exe"

    if not gxx.is_file():
        raise FileNotFoundError(f"Missing g++.exe at {gxx}")
    if not qmake.is_file():
        raise FileNotFoundError(f"Missing qmake.exe at {qmake}")

    qt_inc = Path(wo8.run_cmd([str(qmake), "-query", "QT_INSTALL_HEADERS"]))
    qt_lib = Path(wo8.run_cmd([str(qmake), "-query", "QT_INSTALL_LIBS"]))
    qt_plugins = Path(wo8.run_cmd([str(qmake), "-query", "QT_INSTALL_PLUGINS"]))
    qt_ver = wo8.run_cmd([str(qmake), "-query", "QT_VERSION"])
    gxx_ver = wo8.run_cmd([str(gxx), "--version"]).splitlines()[0]

    qwindows_src = qt_plugins / "platforms" / "qwindows.dll"
    if not qwindows_src.is_file():
        raise FileNotFoundError(f"Missing qwindows.dll at {qwindows_src}")

    env = os.environ.copy()
    env["PATH"] = f"{mingw_bin};{qt_bin};{env.get('PATH', '')}"

    exe_path = bundle_dir / "WO8QT.EXE"
    compile_cmd = [
        str(gxx),
        "-std=c++17",
        "-O2",
        "-Wall",
        "-Wextra",
        "-mwindows",
        "-Wl,--no-insert-timestamp",
        f"-I{qt_inc}",
        f"-I{qt_inc / 'QtCore'}",
        f"-I{qt_inc / 'QtGui'}",
        f"-I{qt_inc / 'QtWidgets'}",
        str(src_path),
        f"-L{qt_lib}",
        "-lQt5Widgets",
        "-lQt5Gui",
        "-lQt5Core",
        "-o",
        str(exe_path),
    ]
    wo8.run_cmd(compile_cmd, env=env)

    qwindows_dst = platforms_dir / "qwindows.dll"
    shutil.copy2(qwindows_src, qwindows_dst)

    dlls = resolve_closure_multi(exe_path, [qt_bin, mingw_bin], objdump, [qwindows_dst])
    for d in dlls:
        shutil.copy2(d, bundle_dir / d.name)

    inventory: list[dict[str, object]] = []
    total_bytes = 0
    for fp in sorted(bundle_dir.rglob("*")):
        if fp.is_file():
            sz = fp.stat().st_size
            total_bytes += sz
            inventory.append({
                "relpath": fp.relative_to(bundle_dir).as_posix(),
                "bytes": sz,
                "sha256": wo8.sha256_file(fp),
            })

    # Assert ICU-free closure
    icu_files = [it["relpath"] for it in inventory if "icu" in str(it["relpath"]).lower()]
    if icu_files:
        raise AssertionError(f"Expected ICU-free Qt closure, found ICU files: {icu_files}")

    # Live Windows NT reference execution
    app_log = out_dir / "wo8_win_app.log"
    plugin_log = out_dir / "wo8_qt_plugins.log"
    run_env = os.environ.copy()
    run_env["PATH"] = str(bundle_dir) + ";" + r"C:\Windows\System32;C:\Windows"
    run_env["QT_DEBUG_PLUGINS"] = "1"
    run_env["QT_QPA_PLATFORM"] = "windows"
    run_env["QT_QPA_PLATFORM_PLUGIN_PATH"] = str(platforms_dir)

    _, _, user32, _ = wo8.configure_win32_ctypes()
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
        loaded_mods = wo8.enum_process_modules(proc.pid)
        qwindows_loaded = any(m.lower().endswith("qwindows.dll") for m in loaded_mods)

        w0, h0, rgb0 = wo8.capture_window_rgb(hwnd)
        wo8.write_png_rgb(out_dir / "wo8_win_before.png", w0, h0, rgb0)
        stats0 = wo8.analyze_rgb_band(w0, h0, rgb0)

        user32.PostMessageW(hwnd, WM_KEYDOWN, VK_SPACE, 0)
        time.sleep(0.05)
        user32.PostMessageW(hwnd, WM_KEYUP, VK_SPACE, 0)
        time.sleep(0.6)

        w1, h1, rgb1 = wo8.capture_window_rgb(hwnd)
        wo8.write_png_rgb(out_dir / "wo8_win_after.png", w1, h1, rgb1)
        stats1 = wo8.analyze_rgb_band(w1, h1, rgb1)

        changed_px = 0
        if (w0, h0) == (w1, h1):
            for i in range(w0 * h0):
                if rgb0[i * 3 : i * 3 + 3] != rgb1[i * 3 : i * 3 + 3]:
                    changed_px += 1

        user32.PostMessageW(hwnd, WM_CLOSE, 0, 0)
        exit_rc = proc.wait(timeout=15.0)

    app_log_text = app_log.read_text(encoding="utf-8", errors="replace") if app_log.is_file() else ""
    checks = {
        "icu_free_closure": True,
        "platform_plugin_loaded": bool(qwindows_loaded and "[WO8_QT] PLATFORM=windows" in app_log_text),
        "window_rendered_initial_blue": bool(stats0["blue_px"] >= 15000),
        "input_visible_state_change_green": bool(
            changed_px >= 15000 and stats1["green_px"] >= 15000 and "[WO8_QT] STATE_CHANGED=ACTIVE" in app_log_text
        ),
        "clean_close_exit_zero": bool(exit_rc == 0 and "[WO8_QT] CLEAN_CLOSE" in app_log_text),
    }
    passed = all(checks.values())

    report = {
        "schema": "apex-m49-wo8-windows-ref-v1",
        "status": "pass" if passed else "fail",
        "toolchain": {
            "compiler": gxx_ver,
            "qt_version": qt_ver,
            "qt_flavor": "official-win64_mingw81-icu-free",
        },
        "fixture": {
            "name": "WO8QT.EXE",
            "bytes": exe_path.stat().st_size,
            "sha256": wo8.sha256_file(exe_path),
            "qwindows_sha256": wo8.sha256_file(qwindows_dst),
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

    (out_dir / "wo8_windows_ref_report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(
        f"[M49_WIN_REF] status={report['status']} qt={qt_ver} files={len(inventory)} "
        f"total_bytes={total_bytes} changed_px={changed_px} exit_rc={exit_rc} checks={checks}",
        flush=True,
    )
    if not passed:
        raise SystemExit(1)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
