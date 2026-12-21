#!/usr/bin/env python3
"""
Apex OS Milestone 57 — Live QEMU SLIRP Browser Bring-Up CI Harness.

Starts a deterministic local HTTP/1.1 HTML server on 127.0.0.1:18057
(reachable from inside Apex OS at 10.0.2.2:18057 via QEMU SLIRP), boots
Apex OS with RTL8139 + SLIRP, runs `net-dhcp` + `run-pe \\QUAL\\APEXWEB.EXE`,
and verifies live HTML fetch, DOM title/link extraction, writable VFAT LFN
cache persistence, BCRYPT.DLL SHA-256 digest, and USER32.DLL Clipboard.
"""
import argparse
import http.server
import json
import os
import re
import select
import subprocess
import sys
import threading
import time


SAMPLE_HTML = (
    b"<!DOCTYPE html><html><head><title>Apex OS Web Portal</title></head>"
    b"<body><h1>Apex OS v0.5.1 Browser Bring-Up</h1>"
    b"<p>Links: <a href=\"/docs\">Docs</a> and "
    b"<a href=\"https://mozilla.org/MPL/2.0/\">MPL-2.0</a>.</p>"
    b"</body></html>\n"
)


class M57HttpServer:
    def __init__(self, port: int):
        self.port = port
        self.hits = 0
        parent = self

        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def do_GET(self):
                parent.hits += 1
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(SAMPLE_HTML)))
                self.send_header("Connection", "close")
                self.end_headers()
                self.wfile.write(SAMPLE_HTML)

            def log_message(self, fmt, *args):
                pass

        self.srv = http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler)
        self.thread = threading.Thread(target=self.srv.serve_forever, daemon=True)

    def start(self):
        self.thread.start()

    def stop(self):
        self.srv.shutdown()
        self.srv.server_close()


REQUIRED_MARKERS = [
    ("dhcp_bound",   r"\[M53_DHCP\]\s+status=BOUND\s+ip=10\.0\.2\.15"),
    ("dll_ws2",      r"\[LDR64\]\s+Dynamically loaded PE32\+ DLL \\APEX\\WS2_32\.DLL"),
    ("dll_bcrypt",   r"\[LDR64\]\s+Dynamically loaded PE32\+ DLL \\APEX\\BCRYPT\.DLL"),
    ("browser_pass", r'\[M57_BROWSER\]\s+PASS\s+http=200\s+title="Apex OS Web Portal"\s+links=2\s+cache_lfn=1\s+sha256=1\s+clip=1'),
    ("browser_exit", r"\[QUAL64\]\s+path=\\QUAL\\APEXWEB\.EXE\s+load_status=0x0000000000000000\s+exit_status=0x0000000000000000\s+entered=1"),
]


def evaluate_transcript(log: str, http_hits: int) -> dict:
    checks = {}
    for name, pat in REQUIRED_MARKERS:
        checks[name] = bool(re.search(pat, log))
    checks["host_http_hit"] = http_hits >= 1
    passed = all(checks.values())
    return {"passed": passed, "http_hits": http_hits, "checks": checks}


def self_test() -> int:
    sample_pass = "\n".join([
        "[M53_DHCP] status=BOUND ip=10.0.2.15 gw=10.0.2.2 dns=10.0.2.3",
        r"[LDR64] Dynamically loaded PE32+ DLL \APEX\WS2_32.DLL @ 0x00000001A4000000 bytes=12288 paged=1",
        r"[LDR64] Dynamically loaded PE32+ DLL \APEX\BCRYPT.DLL @ 0x00000001F0000000 bytes=8192 paged=1",
        '[M57_BROWSER] PASS http=200 title="Apex OS Web Portal" links=2 cache_lfn=1 sha256=1 clip=1',
        r"[QUAL64] path=\QUAL\APEXWEB.EXE load_status=0x0000000000000000 exit_status=0x0000000000000000 entered=1",
    ])
    res = evaluate_transcript(sample_pass, 1)
    assert res["passed"], f"Expected pass on synthetic transcript, got {res}"

    res2 = evaluate_transcript(sample_pass, 0)
    assert not res2["passed"] and not res2["checks"]["host_http_hit"]
    print("[M57 SELF-TEST] PASS")
    return 0


def send_cmd(proc: subprocess.Popen, cmd: str, wait_sec: float = 2.0, buf_list=None) -> str:
    assert proc.stdin is not None and proc.stdout is not None
    proc.stdin.write((cmd + "\r\n").encode("ascii"))
    proc.stdin.flush()
    end = time.time() + wait_sec
    chunk_out = []
    fd = proc.stdout.fileno()
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.1)
        if r:
            data = os.read(fd, 4096)
            if not data:
                break
            text = data.decode("latin1", errors="replace")
            chunk_out.append(text)
            if buf_list is not None:
                buf_list.append(text)
    return "".join(chunk_out)


def wait_for_prompt(proc: subprocess.Popen, timeout: float, buf_list) -> bool:
    assert proc.stdout is not None
    fd = proc.stdout.fileno()
    end = time.time() + timeout
    acc = ""
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.2)
        if r:
            data = os.read(fd, 4096)
            if not data:
                break
            text = data.decode("latin1", errors="replace")
            buf_list.append(text)
            acc += text
            if "apex64-krnl>" in acc or "apex64>" in acc or "ApeX64>" in acc or "apex>" in acc:
                return True
    return False


def run_qemu(iso: str, disk: str, http_port: int, timeout: int, json_out: str) -> int:
    srv = M57HttpServer(http_port)
    srv.start()
    cmd = [
        "qemu-system-x86_64",
        "-m", "512M",
        "-boot", "d",
        "-cdrom", iso,
        "-drive", f"file={disk},format=raw,if=ide,index=0",
        "-vga", "std",
        "-netdev", "user,id=net0",
        "-device", "rtl8139,netdev=net0",
        "-serial", "stdio",
        "-display", "none",
        "-no-reboot",
    ]
    print("[M57 QUAL] Launching QEMU:", " ".join(cmd), flush=True)
    proc = subprocess.Popen(
        cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )
    buf = []
    try:
        got_prompt = wait_for_prompt(proc, min(25.0, float(timeout)), buf)
        if not got_prompt:
            print("[M57 QUAL] WARNING: prompt not detected within initial timeout", flush=True)
        send_cmd(proc, "net-dhcp", 4.0, buf)
        send_cmd(proc, r"run-pe \QUAL\APEXWEB.EXE", 6.0, buf)
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
        srv.stop()

    transcript = "".join(buf)
    print("----- M57 SERIAL TRANSCRIPT START -----")
    print(transcript)
    print("----- M57 SERIAL TRANSCRIPT END -----")

    report = evaluate_transcript(transcript, srv.hits)
    report["transcript_len"] = len(transcript)
    if json_out:
        with open(json_out, "w", encoding="utf-8") as f:
            json.dump(report, f, indent=2)
    return 0 if report["passed"] else 1


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--iso", default="")
    ap.add_argument("--disk", default="")
    ap.add_argument("--http-port", type=int, default=18057)
    ap.add_argument("--timeout", type=int, default=60)
    ap.add_argument("--json-out", default="")
    args = ap.parse_args()

    if args.self_test:
        return self_test()
    if not (args.iso and args.disk):
        ap.error("--iso and --disk are required")
    return run_qemu(args.iso, args.disk, args.http_port, args.timeout, args.json_out)


if __name__ == "__main__":
    sys.exit(main())
