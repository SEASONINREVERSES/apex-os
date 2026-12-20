#!/usr/bin/env python3
"""Apex OS M53 — Live QEMU Internet & Ring 3 WinSock2 Qualification Harness.

Starts deterministic host HTTP/1.0 (127.0.0.1:18053) and UDP echo (127.0.0.1:19053)
servers, boots Apex OS ISO in headless QEMU with `-netdev user,id=net0 -device rtl8139,netdev=net0`,
and executes:
  1. `net-dhcp` (live DHCPv4 4-way lease from QEMU SLIRP -> 10.0.2.15, gw 10.0.2.2, dns 10.0.2.3)
  2. `net-info` (adapter telemetry)
  3. `run-pe \\QUAL\\M53NET.EXE` (Ring 3 PE32+ app using IPHLPAPI.DLL + WS2_32.DLL for TCP HTTP + UDP echo)
  4. `ci-exit` (clean guest shutdown)
"""

import argparse
import http.server
import json
import os
import select
import socket
import subprocess
import sys
import threading
import time

PROMPT = "apex64-krnl>"
REQUIRED_MARKERS = [
    "[M53_DHCP] status=BOUND",
    "[M53_NET_INFO] hw=1 dhcp=1",
    "[M53_WINSOCK_TEST] PASS",
]


def evaluate_serial_log(log_text: str, http_hits: int, udp_hits: int) -> dict:
    missing = [m for m in REQUIRED_MARKERS if m not in log_text]
    has_panic = ("*** STOP:" in log_text) or ("KERNEL PANIC" in log_text)
    passed = (len(missing) == 0) and (not has_panic) and (http_hits >= 1) and (udp_hits >= 1)
    return {
        "passed": passed,
        "missing_markers": missing,
        "has_panic": has_panic,
        "http_hits": http_hits,
        "udp_hits": udp_hits,
    }


class M53HttpServer:
    def __init__(self, port: int):
        self.port = port
        self.hits = 0
        outer = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                outer.hits += 1
                body = b"APEX_M53_HTTP_OK_2026\n"
                self.send_response(200)
                self.send_header("Content-Type", "text/plain")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, fmt, *args):
                pass

        self.srv = http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler)
        self.thread = threading.Thread(target=self.srv.serve_forever, daemon=True)

    def start(self):
        self.thread.start()

    def stop(self):
        self.srv.shutdown()
        self.srv.server_close()


class M53UdpEchoServer:
    def __init__(self, port: int):
        self.port = port
        self.hits = 0
        self.stop_evt = threading.Event()
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", port))
        self.sock.settimeout(0.2)
        self.thread = threading.Thread(target=self._run, daemon=True)

    def _run(self):
        while not self.stop_evt.is_set():
            try:
                data, addr = self.sock.recvfrom(1500)
            except socket.timeout:
                continue
            except OSError:
                break
            if b"APEX_M53_UDP_PING" in data:
                self.hits += 1
                self.sock.sendto(b"APEX_M53_UDP_PONG", addr)

    def start(self):
        self.thread.start()

    def stop(self):
        self.stop_evt.set()
        try:
            self.sock.close()
        except OSError:
            pass


def read_until_prompt(proc, buf: bytearray, timeout: float, seen_prompts: int) -> int:
    deadline = time.monotonic() + timeout
    fd = proc.stdout.fileno()
    while time.monotonic() < deadline:
        if proc.poll() is not None:
            break
        r, _, _ = select.select([fd], [], [], 0.1)
        if r:
            chunk = os.read(fd, 4096)
            if not chunk:
                break
            buf.extend(chunk)
            text = buf.decode("latin1", errors="replace")
            if text.count(PROMPT) > seen_prompts:
                return text.count(PROMPT)
    return buf.decode("latin1", errors="replace").count(PROMPT)


def self_test() -> int:
    good = "\n".join([
        "[M53_DHCP] status=BOUND ip=10.0.2.15 gw=10.0.2.2 dns=10.0.2.3",
        "[M53_NET_INFO] hw=1 dhcp=1 ip=10.0.2.15 tx=5 rx=4",
        "[M53_WINSOCK_TEST] PASS (iphlpapi=OK tcp_http=OK udp_echo=OK addrinfo=OK)",
    ])
    assert evaluate_serial_log(good, 1, 1)["passed"] is True
    assert evaluate_serial_log(good, 0, 1)["passed"] is False
    assert evaluate_serial_log(good + "\n*** STOP: 0x1", 1, 1)["passed"] is False
    print("[M53_QUAL_SELF_TEST] PASS (3/3 positive, host-hit-guard, and panic-guard checks verified)")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--iso", help="Path to Apex OS amd64 ISO")
    ap.add_argument("--disk", help="Path to FAT32 disk image")
    ap.add_argument("--http-port", type=int, default=18053)
    ap.add_argument("--udp-port", type=int, default=19053)
    ap.add_argument("--timeout", type=float, default=60.0)
    ap.add_argument("--json-out", help="Optional JSON report path")
    args = ap.parse_args()

    if args.self_test:
        return self_test()

    if not args.iso or not args.disk:
        ap.error("--iso and --disk are required")

    http_srv = M53HttpServer(args.http_port)
    udp_srv = M53UdpEchoServer(args.udp_port)
    http_srv.start()
    udp_srv.start()

    qemu_cmd = [
        "qemu-system-x86_64",
        "-M", "pc",
        "-cpu", "qemu64",
        "-m", "256M",
        "-boot", "d",
        "-cdrom", args.iso,
        "-drive", f"file={args.disk},format=raw,if=ide,index=0",
        "-serial", "stdio",
        "-display", "none",
        "-no-reboot",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
        "-netdev", "user,id=net0",
        "-device", "rtl8139,netdev=net0",
    ]

    buf = bytearray()
    proc = subprocess.Popen(
        qemu_cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )
    try:
        prompts = read_until_prompt(proc, buf, args.timeout, 0)
        for cmd in ("net-dhcp\n", "net-info\n", "run-pe \\QUAL\\M53NET.EXE\n", "ci-exit\n"):
            if proc.poll() is not None:
                break
            proc.stdin.write(cmd.encode("ascii"))
            proc.stdin.flush()
            if cmd != "ci-exit\n":
                prompts = read_until_prompt(proc, buf, 20.0, prompts)
        try:
            proc.wait(timeout=10.0)
        except subprocess.TimeoutExpired:
            proc.kill()
        rem = proc.stdout.read()
        if rem:
            buf.extend(rem)
    finally:
        if proc.poll() is None:
            proc.kill()
        http_srv.stop()
        udp_srv.stop()

    log_text = buf.decode("latin1", errors="replace")
    report = evaluate_serial_log(log_text, http_srv.hits, udp_srv.hits)
    if args.json_out:
        with open(args.json_out, "w", encoding="utf-8") as f:
            json.dump(report, f, indent=2)

    if not report["passed"]:
        print("[M53_QUAL] FAIL:", json.dumps(report, indent=2))
        print("--- SERIAL LOG TAIL ---")
        print("\n".join(log_text.splitlines()[-50:]))
        return 1

    print("[M53_QUAL] PASS:", json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
