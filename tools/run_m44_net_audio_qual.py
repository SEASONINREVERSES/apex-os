#!/usr/bin/env python3
"""
Apex OS — Milestone 44-08 (Emulated Network) & 44-09 (Playback-Only Audio)
Qualification Harness.

Runs five isolated headless QEMU/QMP cold boots of the AMD64 release ISO
(default apex_mode=release with -vga none -> [RELEASE64] SERIAL_FALLBACK_READY)
against a disposable scratch copy of the runtime disk image:

  1. net_positive (M44-08):
       Realtek RTL8139 (0x10EC:0x8139) wired via isolated local TCP L2 socket
       (-netdev socket,id=n0,connect=127.0.0.1:<port>) to an in-process
       controlled endpoint (10.0.2.2 / 52:54:00:ab:cd:ef). Verifies both
       guest-side serial proof AND host endpoint-side raw frame logs for:
       ARP resolution, ICMP Echo Request/Reply, UDP request/ack (40044->9044),
       TCP 3-way handshake + payload request/ack + FIN (40045->8044),
       negative TCP closed-port RST (40046->8045), negative unreachable host
       (10.0.2.99 silently dropped, bounded guest timeout), and post-timeout
       recovery ICMP Echo seq=2.
  2. net_missing_nic (M44-08 negative):
       Booted with -nic none; verifies QMP PCI absence of 0x10EC:0x8139 and
       guest [M44_NET_QUAL_DONE] status=NO_DEVICE hw_present=0 leaks=0.
  3. audio_positive (M44-09 playback-only):
       Intel ICH AC'97 (0x8086:0x2415) wired to QEMU WAV capture backend
       (-audiodev wav,out.frequency=48000,out.channels=2,out.format=s16).
       Waits for clean guest completion & QEMU exit, then analyzes host WAV
       quantitatively via Hann-windowed Goertzel DFT: confirms 48 kHz / 2ch /
       S16_LE, non-silent duration, RMS/peak bounds, L=440 Hz and R=880 Hz
       dominant tones, >=25 dB L/R channel isolation, and >=0.85 in-band purity.
  4. audio_muted (M44-09 negative):
       Same AC'97 + WAV capture configuration invoked with "m44-audio-qual mute";
       confirms identical deterministic input stream FNV-1a, active DMA drain,
       and host WAV silence (max_abs == 0).
  5. audio_missing_device (M44-09 negative):
       No AC'97 device attached; verifies QMP PCI absence of 0x8086:0x2415 and
       guest [M44_AUDIO_QUAL_DONE] status=NO_DEVICE hw_present=0 leaks=0.

Outputs saved to --out-dir:
  summary.json, launch_commands.json, pci_devices.json, net_endpoint_log.json,
  m44_audio_tone.wav, m44_audio_muted.wav, and per-VM serial logs.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import random
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import wave
from pathlib import Path

GUEST_MAC = bytes.fromhex("525400123456")
PEER_MAC = bytes.fromhex("525400abcdef")
GUEST_IP = "10.0.2.15"
PEER_IP = "10.0.2.2"
UNREACH_IP = "10.0.2.99"

UDP_PORT = 9044
UDP_WRAP_PORT = 9045
UDP_WRAP_LEN = 500
UDP_WRAP_FRAMES = 18
TCP_ECHO_PORT = 8044
TCP_RST_PORT = 8045

EXPECTED_PING_REQ = b"APEX_M44_PING_OK"
EXPECTED_UNREACH_REQ = b"APEX_M44_UNREACH"
EXPECTED_RECOVER_REQ = b"APEX_M44_RECOVER"
EXPECTED_UDP_REQ = b"APEX_M44_UDP_REQ_01"
UDP_ACK_PAYLOAD = b"APEX_M44_UDP_ACK_01"
EXPECTED_TCP_REQ = b"APEX_M44_TCP_REQ_01"
TCP_ACK_PAYLOAD = b"APEX_M44_TCP_ACK_01"

ETH_TYPE_IPV4 = 0x0800
ETH_TYPE_ARP = 0x0806
IP_PROTO_ICMP = 1
IP_PROTO_TCP = 6
IP_PROTO_UDP = 17

TCP_FIN = 0x01
TCP_SYN = 0x02
TCP_RST = 0x04
TCP_PSH = 0x08
TCP_ACK = 0x10


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        while True:
            blk = fh.read(1024 * 1024)
            if not blk:
                break
            h.update(blk)
    return h.hexdigest()


def ip_to_bytes(ip_str: str) -> bytes:
    return socket.inet_aton(ip_str)


def bytes_to_ip(raw: bytes) -> str:
    return socket.inet_ntoa(raw)


def mac_to_str(raw: bytes) -> str:
    return ":".join(f"{b:02x}" for b in raw)


def inet_checksum(data: bytes) -> int:
    if len(data) & 1:
        data = data + b"\x00"
    total = 0
    for i in range(0, len(data), 2):
        total += (data[i] << 8) | data[i + 1]
    while total >> 16:
        total = (total & 0xFFFF) + (total >> 16)
    return (~total) & 0xFFFF


def pseudo_checksum(src_ip: bytes, dst_ip: bytes, proto: int, payload: bytes) -> int:
    hdr = src_ip + dst_ip + struct.pack("!BBH", 0, proto, len(payload))
    return inet_checksum(hdr + payload)


def pad_eth(frame: bytes) -> bytes:
    if len(frame) < 60:
        return frame + (b"\x00" * (60 - len(frame)))
    return frame


def recv_exact(conn: socket.socket, n: int) -> bytes | None:
    chunks = bytearray()
    while len(chunks) < n:
        try:
            blk = conn.recv(n - len(chunks))
        except socket.timeout:
            return None
        except OSError:
            return None
        if not blk:
            return None
        chunks.extend(blk)
    return bytes(chunks)


class IsolatedL2Endpoint:
    """Controlled loopback QEMU `-netdev socket` Ethernet peer (10.0.2.2)."""

    def __init__(self) -> None:
        self._srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self._srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._srv.bind(("127.0.0.1", 0))
        self._srv.listen(2)
        self._srv.settimeout(0.25)
        self.port = self._srv.getsockname()[1]
        self._stop = threading.Event()
        self._lock = threading.Lock()
        self._thread = threading.Thread(target=self._run, name="m44-l2-endpoint", daemon=True)
        self._ip_id = 1
        self._tcp_sessions: dict[tuple[str, int, int], dict[str, int | bool]] = {}
        self.frames: list[dict] = []
        self.counters: dict[str, int] = {
            "rx_total": 0,
            "tx_total": 0,
            "connected_clients": 0,
            "arp_req_peer": 0,
            "arp_rep_peer": 0,
            "arp_req_unreach_dropped": 0,
            "icmp_req_peer_seq1": 0,
            "icmp_req_peer_seq2_recovery": 0,
            "icmp_rep_peer": 0,
            "icmp_req_unreach_dropped": 0,
            "udp_req_matched": 0,
            "udp_ack_sent": 0,
            "udp_wrap_req_matched": 0,
            "udp_wrap_rep_sent": 0,
            "tcp_syn_echo": 0,
            "tcp_synack_echo": 0,
            "tcp_data_matched": 0,
            "tcp_ack_payload_sent": 0,
            "tcp_fin_received": 0,
            "tcp_finack_sent": 0,
            "tcp_syn_closed": 0,
            "tcp_rst_sent": 0,
        }

    def start(self) -> None:
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        try:
            self._srv.close()
        except OSError:
            pass
        self._thread.join(timeout=5.0)

    def snapshot(self) -> dict:
        with self._lock:
            return {
                "endpoint_ip": PEER_IP,
                "endpoint_mac": mac_to_str(PEER_MAC),
                "expected_guest_ip": GUEST_IP,
                "unreachable_blackhole_ip": UNREACH_IP,
                "listen_addr": f"127.0.0.1:{self.port}",
                "counters": dict(self.counters),
                "frames": list(self.frames),
            }

    def _record(self, direction: str, kind: str, raw: bytes, **meta: object) -> None:
        entry: dict[str, object] = {
            "seq": len(self.frames) + 1,
            "t_rel_ms": round((time.monotonic() - self._t_start) * 1000.0, 2),
            "dir": direction,
            "kind": kind,
            "len": len(raw),
            "sha256": sha256_bytes(raw),
        }
        entry.update(meta)
        self.frames.append(entry)

    def _send_frame(self, conn: socket.socket, frame: bytes, kind: str, **meta: object) -> None:
        padded = pad_eth(frame)
        conn.sendall(struct.pack("!I", len(padded)) + padded)
        with self._lock:
            self.counters["tx_total"] += 1
            self._record("tx_to_guest", kind, padded, **meta)

    def _build_ipv4_frame(self, dst_mac: bytes, dst_ip: bytes, proto: int, payload: bytes) -> bytes:
        tot = 20 + len(payload)
        ip_id = self._ip_id & 0xFFFF
        self._ip_id += 1
        src_ip = ip_to_bytes(PEER_IP)
        ip_hdr_no_csum = struct.pack(
            "!BBHHHBBH4s4s",
            0x45, 0, tot, ip_id, 0x4000, 64, proto, 0, src_ip, dst_ip,
        )
        csum = inet_checksum(ip_hdr_no_csum)
        ip_hdr = struct.pack(
            "!BBHHHBBH4s4s",
            0x45, 0, tot, ip_id, 0x4000, 64, proto, csum, src_ip, dst_ip,
        )
        eth = dst_mac + PEER_MAC + struct.pack("!H", ETH_TYPE_IPV4)
        return eth + ip_hdr + payload

    def _build_tcp_seg(
        self,
        sport: int,
        dport: int,
        seq: int,
        ack: int,
        flags: int,
        dst_ip: bytes,
        payload: bytes = b"",
    ) -> bytes:
        src_ip = ip_to_bytes(PEER_IP)
        seg_no_csum = struct.pack(
            "!HHIIBBHHH",
            sport, dport, seq & 0xFFFFFFFF, ack & 0xFFFFFFFF,
            0x50, flags, 4096, 0, 0,
        ) + payload
        csum = pseudo_checksum(src_ip, dst_ip, IP_PROTO_TCP, seg_no_csum)
        return struct.pack(
            "!HHIIBBHHH",
            sport, dport, seq & 0xFFFFFFFF, ack & 0xFFFFFFFF,
            0x50, flags, 4096, csum, 0,
        ) + payload

    def _run(self) -> None:
        self._t_start = time.monotonic()
        while not self._stop.is_set():
            try:
                conn, _addr = self._srv.accept()
            except socket.timeout:
                continue
            except OSError:
                break
            with self._lock:
                self.counters["connected_clients"] += 1
            conn.settimeout(0.25)
            try:
                while not self._stop.is_set():
                    hdr = None
                    try:
                        hdr = conn.recv(4, socket.MSG_WAITALL)
                    except socket.timeout:
                        continue
                    except OSError:
                        break
                    if not hdr or len(hdr) < 4:
                        break
                    (flen,) = struct.unpack("!I", hdr)
                    if flen == 0 or flen > 4096:
                        break
                    frame = recv_exact(conn, flen)
                    if frame is None:
                        break
                    self._handle_frame(conn, frame)
            finally:
                try:
                    conn.close()
                except OSError:
                    pass

    def _handle_frame(self, conn: socket.socket, frame: bytes) -> None:
        with self._lock:
            self.counters["rx_total"] += 1
        if len(frame) < 14:
            with self._lock:
                self._record("rx_from_guest", "short_frame", frame)
            return
        dst_mac = frame[0:6]
        src_mac = frame[6:12]
        (etype,) = struct.unpack("!H", frame[12:14])
        body = frame[14:]

        if etype == ETH_TYPE_ARP and len(body) >= 28:
            htype, ptype, hlen, plen, op = struct.unpack("!HHBBH", body[0:8])
            smac = body[8:14]
            sip = bytes_to_ip(body[14:18])
            tip = bytes_to_ip(body[24:28])
            if htype == 1 and ptype == 0x0800 and hlen == 6 and plen == 4 and op == 1:
                if tip == PEER_IP:
                    with self._lock:
                        self.counters["arp_req_peer"] += 1
                        self._record("rx_from_guest", "arp_request", frame, src_mac=mac_to_str(smac), sip=sip, tip=tip)
                    rep_arp = struct.pack(
                        "!HHBBH6s4s6s4s",
                        1, 0x0800, 6, 4, 2,
                        PEER_MAC, ip_to_bytes(PEER_IP),
                        smac, body[14:18],
                    )
                    rep = smac + PEER_MAC + struct.pack("!H", ETH_TYPE_ARP) + rep_arp
                    self._send_frame(conn, rep, "arp_reply", dst_mac=mac_to_str(smac), sip=PEER_IP, tip=sip)
                    with self._lock:
                        self.counters["arp_rep_peer"] += 1
                    return
                if tip == UNREACH_IP:
                    with self._lock:
                        self.counters["arp_req_unreach_dropped"] += 1
                        self._record("rx_from_guest", "arp_request_dropped", frame, src_mac=mac_to_str(smac), sip=sip, tip=tip)
                    return
            with self._lock:
                self._record("rx_from_guest", "arp_other", frame, op=op, sip=sip, tip=tip)
            return

        if etype == ETH_TYPE_IPV4 and len(body) >= 20:
            ihl = (body[0] & 0x0F) * 4
            (tot,) = struct.unpack("!H", body[2:4])
            if ihl < 20 or tot < ihl or tot > len(body):
                return
            proto = body[9]
            src_ip_b = body[12:16]
            dst_ip_b = body[16:20]
            sip = bytes_to_ip(src_ip_b)
            dip = bytes_to_ip(dst_ip_b)
            pay = body[ihl:tot]

            if dip == UNREACH_IP:
                with self._lock:
                    if proto == IP_PROTO_ICMP:
                        self.counters["icmp_req_unreach_dropped"] += 1
                    self._record(
                        "rx_from_guest",
                        "ipv4_unreach_dropped",
                        frame,
                        proto=proto,
                        src_ip=sip,
                        dst_ip=dip,
                        payload_ascii=pay[8:].decode("ascii", errors="replace") if proto == IP_PROTO_ICMP and len(pay) >= 8 else "",
                    )
                return

            if dip != PEER_IP:
                return

            if proto == IP_PROTO_ICMP and len(pay) >= 8:
                itype, icode, _icsum, iid, iseq = struct.unpack("!BBHHH", pay[:8])
                pdata = pay[8:]
                if itype == 8 and icode == 0:
                    with self._lock:
                        if iseq == 1 and pdata == EXPECTED_PING_REQ:
                            self.counters["icmp_req_peer_seq1"] += 1
                        elif iseq == 2 and pdata == EXPECTED_RECOVER_REQ:
                            self.counters["icmp_req_peer_seq2_recovery"] += 1
                        self._record(
                            "rx_from_guest",
                            "icmp_echo_request",
                            frame,
                            src_ip=sip,
                            dst_ip=dip,
                            id=f"0x{iid:04x}",
                            icmp_seq=iseq,
                            payload_ascii=pdata.decode("ascii", errors="replace"),
                        )
                    rep_no = struct.pack("!BBHHH", 0, 0, 0, iid, iseq) + pdata
                    rcsum = inet_checksum(rep_no)
                    rep_icmp = struct.pack("!BBHHH", 0, 0, rcsum, iid, iseq) + pdata
                    rep = self._build_ipv4_frame(src_mac, src_ip_b, IP_PROTO_ICMP, rep_icmp)
                    self._send_frame(conn, rep, "icmp_echo_reply", dst_ip=sip, id=f"0x{iid:04x}", icmp_seq=iseq)
                    with self._lock:
                        self.counters["icmp_rep_peer"] += 1
                    return

            if proto == IP_PROTO_UDP and len(pay) >= 8:
                sport, dport, ulen, _ucsum = struct.unpack("!HHHH", pay[:8])
                udata = pay[8:ulen]
                if dport == UDP_WRAP_PORT and len(udata) == UDP_WRAP_LEN and udata[:4] == b"M44W":
                    wrap_seq = udata[4]
                    reply_pay = b"M44R" + udata[4:6] + bytes(b ^ 0x3C for b in udata[6:])
                    with self._lock:
                        self.counters["udp_wrap_req_matched"] += 1
                        self._record(
                            "rx_from_guest",
                            "udp_wrap_datagram",
                            frame,
                            src_ip=sip,
                            src_port=sport,
                            dst_ip=dip,
                            dst_port=dport,
                            wrap_seq=wrap_seq,
                            udp_len=len(udata),
                            payload_sha256=sha256_bytes(udata),
                            matched=True,
                        )
                    out_len = 8 + len(reply_pay)
                    u_no = struct.pack("!HHHH", dport, sport, out_len, 0) + reply_pay
                    ucsum = pseudo_checksum(dst_ip_b, src_ip_b, IP_PROTO_UDP, u_no) or 0xFFFF
                    u_pkt = struct.pack("!HHHH", dport, sport, out_len, ucsum) + reply_pay
                    rep = self._build_ipv4_frame(src_mac, src_ip_b, IP_PROTO_UDP, u_pkt)
                    self._send_frame(
                        conn,
                        rep,
                        "udp_wrap_reply",
                        dst_ip=sip,
                        src_port=dport,
                        dst_port=sport,
                        wrap_seq=wrap_seq,
                        udp_len=len(reply_pay),
                        payload_sha256=sha256_bytes(reply_pay),
                    )
                    with self._lock:
                        self.counters["udp_wrap_rep_sent"] += 1
                    return
                matched = (dport == UDP_PORT and udata == EXPECTED_UDP_REQ)
                with self._lock:
                    if matched:
                        self.counters["udp_req_matched"] += 1
                    self._record(
                        "rx_from_guest",
                        "udp_datagram",
                        frame,
                        src_ip=sip,
                        src_port=sport,
                        dst_ip=dip,
                        dst_port=dport,
                        payload_ascii=udata.decode("ascii", errors="replace"),
                        matched=matched,
                    )
                if matched:
                    out_len = 8 + len(UDP_ACK_PAYLOAD)
                    u_no = struct.pack("!HHHH", dport, sport, out_len, 0) + UDP_ACK_PAYLOAD
                    ucsum = pseudo_checksum(dst_ip_b, src_ip_b, IP_PROTO_UDP, u_no) or 0xFFFF
                    u_pkt = struct.pack("!HHHH", dport, sport, out_len, ucsum) + UDP_ACK_PAYLOAD
                    rep = self._build_ipv4_frame(src_mac, src_ip_b, IP_PROTO_UDP, u_pkt)
                    self._send_frame(
                        conn,
                        rep,
                        "udp_reply",
                        dst_ip=sip,
                        src_port=dport,
                        dst_port=sport,
                        payload_ascii=UDP_ACK_PAYLOAD.decode("ascii"),
                    )
                    with self._lock:
                        self.counters["udp_ack_sent"] += 1
                return

            if proto == IP_PROTO_TCP and len(pay) >= 20:
                sport, dport, seq, ack, off_r, flags = struct.unpack("!HHIIBB", pay[:14])
                doff = (off_r >> 4) * 4
                tdata = pay[doff:]
                with self._lock:
                    self._record(
                        "rx_from_guest",
                        "tcp_segment",
                        frame,
                        src_ip=sip,
                        src_port=sport,
                        dst_ip=dip,
                        dst_port=dport,
                        tcp_seq=seq,
                        tcp_ack=ack,
                        flags=f"0x{flags:02x}",
                        payload_ascii=tdata.decode("ascii", errors="replace"),
                    )

                if dport == TCP_RST_PORT and (flags & TCP_SYN):
                    with self._lock:
                        self.counters["tcp_syn_closed"] += 1
                    rst = self._build_tcp_seg(dport, sport, 0, seq + 1, TCP_RST | TCP_ACK, src_ip_b)
                    rep = self._build_ipv4_frame(src_mac, src_ip_b, IP_PROTO_TCP, rst)
                    self._send_frame(conn, rep, "tcp_rst", dst_ip=sip, src_port=dport, dst_port=sport)
                    with self._lock:
                        self.counters["tcp_rst_sent"] += 1
                    return

                if dport == TCP_ECHO_PORT:
                    key = (sip, sport, dport)
                    if (flags & TCP_SYN) and not (flags & TCP_ACK):
                        srv_isn = 0x44080000
                        self._tcp_sessions[key] = {"snd_nxt": srv_isn + 1, "rcv_nxt": seq + 1, "replied": False}
                        with self._lock:
                            self.counters["tcp_syn_echo"] += 1
                        sa = self._build_tcp_seg(dport, sport, srv_isn, seq + 1, TCP_SYN | TCP_ACK, src_ip_b)
                        rep = self._build_ipv4_frame(src_mac, src_ip_b, IP_PROTO_TCP, sa)
                        self._send_frame(conn, rep, "tcp_syn_ack", dst_ip=sip, src_port=dport, dst_port=sport)
                        with self._lock:
                            self.counters["tcp_synack_echo"] += 1
                        return
                    sess = self._tcp_sessions.get(key)
                    if sess is None:
                        return
                    if tdata:
                        sess["rcv_nxt"] = int(sess["rcv_nxt"]) + len(tdata)
                        if tdata == EXPECTED_TCP_REQ and not sess["replied"]:
                            sess["replied"] = True
                            with self._lock:
                                self.counters["tcp_data_matched"] += 1
                            seg = self._build_tcp_seg(
                                dport, sport, int(sess["snd_nxt"]), int(sess["rcv_nxt"]),
                                TCP_PSH | TCP_ACK, src_ip_b, TCP_ACK_PAYLOAD,
                            )
                            sess["snd_nxt"] = int(sess["snd_nxt"]) + len(TCP_ACK_PAYLOAD)
                            rep = self._build_ipv4_frame(src_mac, src_ip_b, IP_PROTO_TCP, seg)
                            self._send_frame(
                                conn, rep, "tcp_payload_reply",
                                dst_ip=sip, src_port=dport, dst_port=sport,
                                payload_ascii=TCP_ACK_PAYLOAD.decode("ascii"),
                            )
                            with self._lock:
                                self.counters["tcp_ack_payload_sent"] += 1
                    if flags & TCP_FIN:
                        sess["rcv_nxt"] = int(sess["rcv_nxt"]) + 1
                        with self._lock:
                            self.counters["tcp_fin_received"] += 1
                        fa = self._build_tcp_seg(
                            dport, sport, int(sess["snd_nxt"]), int(sess["rcv_nxt"]),
                            TCP_FIN | TCP_ACK, src_ip_b,
                        )
                        sess["snd_nxt"] = int(sess["snd_nxt"]) + 1
                        rep = self._build_ipv4_frame(src_mac, src_ip_b, IP_PROTO_TCP, fa)
                        self._send_frame(conn, rep, "tcp_fin_ack", dst_ip=sip, src_port=dport, dst_port=sport)
                        with self._lock:
                            self.counters["tcp_finack_sent"] += 1
                    return

        with self._lock:
            self._record("rx_from_guest", "eth_other", frame, dst_mac=mac_to_str(dst_mac), ethertype=f"0x{etype:04x}")


def validate_endpoint_snapshot(snap: dict) -> None:
    c = snap["counters"]
    required = {
        "connected_clients": 1,
        "arp_req_peer": 1,
        "arp_rep_peer": 1,
        "arp_req_unreach_dropped": 2,
        "icmp_req_peer_seq1": 1,
        "icmp_req_peer_seq2_recovery": 1,
        "icmp_rep_peer": 2,
        "icmp_req_unreach_dropped": 1,
        "udp_req_matched": 1,
        "udp_ack_sent": 1,
        "udp_wrap_req_matched": UDP_WRAP_FRAMES,
        "udp_wrap_rep_sent": UDP_WRAP_FRAMES,
        "tcp_syn_echo": 1,
        "tcp_synack_echo": 1,
        "tcp_data_matched": 1,
        "tcp_ack_payload_sent": 1,
        "tcp_fin_received": 1,
        "tcp_finack_sent": 1,
        "tcp_syn_closed": 1,
        "tcp_rst_sent": 1,
    }
    for key, minimum in required.items():
        actual = int(c.get(key, 0))
        if actual < minimum:
            raise AssertionError(f"Endpoint counter {key}={actual} < required {minimum}")


def parse_kv_line(line: str, prefix: str) -> dict[str, str]:
    if not line.startswith(prefix):
        raise AssertionError(f"Expected line starting with {prefix!r}, got {line!r}")
    out: dict[str, str] = {}
    for tok in line[len(prefix):].strip().split():
        if "=" not in tok:
            raise AssertionError(f"Malformed token {tok!r} in {line!r}")
        k, v = tok.split("=", 1)
        out[k] = v
    return out


def validate_rxwrap_line(line: str) -> dict[str, object]:
    kv = parse_kv_line(line, "[M44_NET_QUAL_RXWRAP]")
    req_keys = (
        "rcr", "ring", "frames", "payload_bytes", "stride", "ptr_ok",
        "wraps", "wrap_idx", "start_off", "end_off", "capr_after",
        "cbr_after", "post_wrap_ok", "ticks", "status",
    )
    for k in req_keys:
        if k not in kv:
            raise AssertionError(f"Missing rxwrap field {k!r}: {line}")
    rcr = int(kv["rcr"], 16)
    ring = int(kv["ring"], 10)
    payload_bytes = int(kv["payload_bytes"], 10)
    stride = int(kv["stride"], 10)
    ptr_ok = int(kv["ptr_ok"], 10)
    wraps = int(kv["wraps"], 10)
    wrap_idx = int(kv["wrap_idx"], 10)
    start_off = int(kv["start_off"], 10)
    end_off = int(kv["end_off"], 10)
    capr_after = int(kv["capr_after"], 16)
    cbr_after = int(kv["cbr_after"], 10)
    post_wrap_ok = int(kv["post_wrap_ok"], 10)
    if rcr != 0x0000000F or (rcr & 0x80) != 0:
        raise AssertionError(f"Unexpected RTL8139 RCR=0x{rcr:08X} (expected 0x0000000F, WRAP=0)")
    if ring != 8192 or payload_bytes != UDP_WRAP_LEN or stride != 552:
        raise AssertionError(f"Unexpected ring geometry: ring={ring} payload={payload_bytes} stride={stride}")
    if kv["frames"] != f"{UDP_WRAP_FRAMES}/{UDP_WRAP_FRAMES}":
        raise AssertionError(f"Incomplete rxwrap frames: {kv['frames']}")
    if ptr_ok != 1 or wraps < 1 or post_wrap_ok < 1 or kv["status"] != "OK":
        raise AssertionError(f"rxwrap check failed: {line}")
    if not (0 <= start_off < ring and 0 <= end_off < start_off):
        raise AssertionError(f"rxwrap offsets do not wrap: start_off={start_off} end_off={end_off}")
    if start_off + 4 + (14 + 20 + 8 + UDP_WRAP_LEN + 4) <= ring:
        raise AssertionError(f"rxwrap frame did not straddle 8192 boundary: start_off={start_off}")
    if end_off != (start_off + stride) % ring:
        raise AssertionError(f"rxwrap end_off mismatch: got {end_off}, expected {(start_off + stride) % ring}")
    if ((capr_after + 16) & 0xFFFF) != end_off or cbr_after != end_off:
        raise AssertionError(f"rxwrap CAPR/CBR mismatch: capr=0x{capr_after:04X} cbr={cbr_after} end_off={end_off}")
    return {
        "rcr": f"0x{rcr:08X}",
        "ring": ring,
        "frames": kv["frames"],
        "payload_bytes": payload_bytes,
        "stride": stride,
        "wraps": wraps,
        "wrap_idx": wrap_idx,
        "start_off": start_off,
        "end_off": end_off,
        "capr_after": f"0x{capr_after:04X}",
        "cbr_after": cbr_after,
        "post_wrap_ok": post_wrap_ok,
        "ticks": int(kv["ticks"], 10),
    }


def validate_stats_parity(stats_line: str, ep_snap: dict) -> dict[str, int]:
    kv = {k: int(v, 10) for k, v in parse_kv_line(stats_line, "[M44_NET_QUAL_STATS]").items()}
    c = ep_snap["counters"]
    ep_rx = int(c["rx_total"])
    ep_tx = int(c["tx_total"])
    if not (kv["ndis_tx"] == kv["wire_tx"] == kv["stack_tx"] == ep_rx):
        raise AssertionError(f"TX frame count parity mismatch: stats={kv} ep_rx={ep_rx}")
    if not (kv["ndis_rx"] == kv["wire_rx"] == kv["stack_rx"] == ep_tx):
        raise AssertionError(f"RX frame count parity mismatch: stats={kv} ep_tx={ep_tx}")
    for err_k in ("bad_csum", "bad_frame", "tx_err", "rx_drop"):
        if kv[err_k] != 0:
            raise AssertionError(f"Non-zero network error counter {err_k}={kv[err_k]}")
    return kv


def goertzel_power(windowed: list[float], sample_rate: int, freq_hz: float) -> float:
    n = len(windowed)
    omega = 2.0 * math.pi * freq_hz / float(sample_rate)
    coeff = 2.0 * math.cos(omega)
    s0 = 0.0
    s1 = 0.0
    s2 = 0.0
    for x in windowed:
        s0 = x + coeff * s1 - s2
        s2 = s1
        s1 = s0
    return max(0.0, s1 * s1 + s2 * s2 - coeff * s1 * s2)


def analyze_channel(samples: list[int], sample_rate: int, target_hz: float, cross_hz: float) -> dict:
    n_all = len(samples)
    if n_all < 4096:
        raise AssertionError(f"Active audio slice too short: {n_all} samples")
    peak_abs = max(abs(x) for x in samples)
    rms = math.sqrt(sum(float(x) * float(x) for x in samples) / float(n_all))
    clipped = sum(1 for x in samples if abs(x) >= 32767)
    clipped_ratio = clipped / float(n_all)

    # Cap FFT/Goertzel block to 16,384 steady-state samples (~341 ms, ~2.9 Hz bin width)
    block = samples[:16384] if n_all > 16384 else samples
    n = len(block)
    win = [0.5 * (1.0 - math.cos(2.0 * math.pi * i / float(n - 1))) for i in range(n)]
    windowed = [float(block[i]) * win[i] for i in range(n)]
    total_time_energy = sum(w * w for w in windowed)

    # Coarse sweep 100..2400 Hz (step 20 Hz), then fine sweep ±25 Hz (step 1 Hz)
    best_hz = 100.0
    best_pow = -1.0
    for hz in range(100, 2401, 20):
        p = goertzel_power(windowed, sample_rate, float(hz))
        if p > best_pow:
            best_pow = p
            best_hz = float(hz)
    lo = max(20, int(best_hz) - 25)
    hi = int(best_hz) + 25
    for hz in range(lo, hi + 1):
        p = goertzel_power(windowed, sample_rate, float(hz))
        if p > best_pow:
            best_pow = p
            best_hz = float(hz)

    target_pow = goertzel_power(windowed, sample_rate, target_hz)
    cross_pow = goertzel_power(windowed, sample_rate, cross_hz)
    isolation_db = 10.0 * math.log10(max(target_pow, 1e-12) / max(cross_pow, 1e-12))

    # Parseval check using DFT bin spacing df = sample_rate / n within ±20 Hz of target_hz
    df = float(sample_rate) / float(n)
    k_center = int(round(target_hz / df))
    k_span = max(3, int(math.ceil(20.0 / df)))
    inband_energy = 0.0
    for k in range(max(1, k_center - k_span), k_center + k_span + 1):
        fk = float(k) * df
        inband_energy += (2.0 / float(n)) * goertzel_power(windowed, sample_rate, fk)
    inband_ratio = inband_energy / max(total_time_energy, 1e-12)

    return {
        "analyzed_samples": n,
        "peak_abs": int(peak_abs),
        "rms": round(rms, 2),
        "clipped_samples": int(clipped),
        "clipped_ratio": round(clipped_ratio, 6),
        "dominant_hz": round(best_hz, 2),
        "target_hz": target_hz,
        "cross_hz": cross_hz,
        "channel_isolation_db": round(isolation_db, 2),
        "inband_power_ratio": round(inband_ratio, 4),
    }


def analyze_tone_wav(path: Path) -> dict:
    if not path.is_file():
        raise AssertionError(f"Tone WAV missing: {path}")
    file_bytes = path.stat().st_size
    with wave.open(str(path), "rb") as wf:
        ch = wf.getnchannels()
        sw = wf.getsampwidth()
        sr = wf.getframerate()
        nframes = wf.getnframes()
        raw = wf.readframes(nframes)
    if (ch, sw, sr) != (2, 2, 48000):
        raise AssertionError(f"Unexpected WAV format: ch={ch} sw={sw} sr={sr} (expected 2, 2, 48000)")
    if len(raw) != nframes * 4:
        raise AssertionError(f"Truncated WAV payload: got {len(raw)} bytes for {nframes} frames")

    total_samples = struct.unpack(f"<{nframes * 2}h", raw) if nframes > 0 else ()
    left = list(total_samples[0::2])
    right = list(total_samples[1::2])

    active_idx = [i for i in range(nframes) if abs(left[i]) >= 500 or abs(right[i]) >= 500]
    if not active_idx:
        raise AssertionError("Captured tone WAV contains no active non-silent audio (all samples < 500)")
    first_active = active_idx[0]
    last_active = active_idx[-1]
    active_frames = last_active - first_active + 1
    active_dur_s = active_frames / float(sr)
    if active_dur_s < 0.45 or active_dur_s > 1.20:
        raise AssertionError(f"Active tone duration out of bounds: {active_dur_s:.4f} s (expected 0.45..1.20 s)")

    trim = 512
    if active_frames <= trim * 2 + 4096:
        raise AssertionError(f"Active segment too brief after edge trim: {active_frames} frames")
    l_slice = left[first_active + trim : last_active - trim]
    r_slice = right[first_active + trim : last_active - trim]

    l_stats = analyze_channel(l_slice, sr, 440.0, 880.0)
    r_stats = analyze_channel(r_slice, sr, 880.0, 440.0)

    for label, st in (("left", l_stats), ("right", r_stats)):
        if st["rms"] < 2000.0:
            raise AssertionError(f"{label} channel RMS too low: {st['rms']}")
        if st["peak_abs"] < 3000:
            raise AssertionError(f"{label} channel peak_abs too low: {st['peak_abs']}")
        if st["clipped_ratio"] > 0.01:
            raise AssertionError(f"{label} channel clipping ratio too high: {st['clipped_ratio']}")
        if abs(st["dominant_hz"] - st["target_hz"]) > 12.0:
            raise AssertionError(
                f"{label} dominant_hz={st['dominant_hz']} deviates from expected {st['target_hz']} Hz"
            )
        if st["channel_isolation_db"] < 25.0:
            raise AssertionError(
                f"{label} channel_isolation_db={st['channel_isolation_db']} < 25.0 dB"
            )
        if st["inband_power_ratio"] < 0.85:
            raise AssertionError(
                f"{label} inband_power_ratio={st['inband_power_ratio']} < 0.85"
            )

    return {
        "file": path.name,
        "size_bytes": file_bytes,
        "sha256": sha256_file(path),
        "channels": ch,
        "sample_width_bytes": sw,
        "sample_rate_hz": sr,
        "total_frames": nframes,
        "first_active_frame": first_active,
        "last_active_frame": last_active,
        "active_frames": active_frames,
        "active_duration_sec": round(active_dur_s, 4),
        "left": l_stats,
        "right": r_stats,
    }


def analyze_muted_wav(path: Path) -> dict:
    if not path.is_file():
        raise AssertionError(f"Muted WAV missing: {path}")
    file_bytes = path.stat().st_size
    with wave.open(str(path), "rb") as wf:
        ch = wf.getnchannels()
        sw = wf.getsampwidth()
        sr = wf.getframerate()
        nframes = wf.getnframes()
        raw = wf.readframes(nframes)
    if (ch, sw, sr) != (2, 2, 48000):
        raise AssertionError(f"Unexpected muted WAV format: ch={ch} sw={sw} sr={sr}")
    if len(raw) != nframes * 4:
        raise AssertionError(f"Truncated muted WAV payload: got {len(raw)} bytes for {nframes} frames")
    samples = struct.unpack(f"<{nframes * 2}h", raw) if nframes > 0 else ()
    max_abs = max((abs(x) for x in samples), default=0)
    rms = math.sqrt(sum(float(x) * float(x) for x in samples) / float(len(samples))) if samples else 0.0
    if max_abs != 0:
        raise AssertionError(f"Muted WAV is not silent: max_abs={max_abs} rms={rms:.2f}")
    return {
        "file": path.name,
        "size_bytes": file_bytes,
        "sha256": sha256_file(path),
        "channels": ch,
        "sample_width_bytes": sw,
        "sample_rate_hz": sr,
        "total_frames": nframes,
        "max_abs": int(max_abs),
        "rms": round(rms, 4),
    }


class QmpClient:
    def __init__(self, sock_path: Path, timeout: float = 25.0) -> None:
        deadline = time.monotonic() + timeout
        sock: socket.socket | None = None
        while time.monotonic() < deadline:
            try:
                s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                s.settimeout(timeout)
                s.connect(str(sock_path))
                sock = s
                break
            except OSError:
                time.sleep(0.05)
        if sock is None:
            raise TimeoutError(f"Timed out connecting to QMP socket {sock_path}")
        self._sock = sock
        self._buf = b""
        _greeting = self._recv_msg()
        self.cmd("qmp_capabilities")

    def _recv_msg(self) -> dict:
        while b"\n" not in self._buf:
            chunk = self._sock.recv(4096)
            if not chunk:
                raise EOFError("QMP socket closed unexpectedly")
            self._buf += chunk
        line, self._buf = self._buf.split(b"\n", 1)
        return json.loads(line.decode("utf-8"))

    def cmd(self, execute: str, arguments: dict | None = None) -> object:
        payload: dict[str, object] = {"execute": execute}
        if arguments is not None:
            payload["arguments"] = arguments
        self._sock.sendall((json.dumps(payload) + "\r\n").encode("utf-8"))
        while True:
            msg = self._recv_msg()
            if "event" in msg:
                continue
            if "error" in msg:
                raise RuntimeError(f"QMP error for {execute}: {msg['error']}")
            return msg.get("return")

    def close(self) -> None:
        try:
            self._sock.close()
        except OSError:
            pass


def flatten_pci_devices(query_pci: object) -> list[dict]:
    found: list[dict] = []
    if not isinstance(query_pci, list):
        return found
    for bus_obj in query_pci:
        for dev in bus_obj.get("devices", []):
            ident = dev.get("id", {})
            found.append({
                "bus": dev.get("bus"),
                "slot": dev.get("slot"),
                "function": dev.get("function"),
                "vendor_id": f"0x{int(ident.get('vendor', 0)):04x}",
                "device_id": f"0x{int(ident.get('device', 0)):04x}",
                "qdev_id": dev.get("qdev_id", ""),
                "class_desc": dev.get("class_info", {}).get("desc", ""),
                "irq": dev.get("irq"),
            })
            bridge = dev.get("pci_bridge")
            if isinstance(bridge, dict) and "devices" in bridge:
                found.extend(flatten_pci_devices([bridge]))
    return found


def has_pci_id(pci_list: list[dict], vendor_hex: str, device_hex: str) -> bool:
    v = vendor_hex.lower()
    d = device_hex.lower()
    return any(p["vendor_id"].lower() == v and p["device_id"].lower() == d for p in pci_list)


def run_serial_vm(
    label: str,
    qemu_bin: str,
    iso_path: Path,
    disk_path: Path,
    extra_args: list[str],
    command: str,
    wait_marker: str,
    log_path: Path,
    timeout: float,
) -> tuple[int, str, list[str], list[dict]]:
    with tempfile.TemporaryDirectory(prefix=f"m44_{label}_") as tdir:
        tdp = Path(tdir)
        qmp_sock = tdp / "qmp.sock"
        scratch_disk = tdp / "work_disk.img"
        shutil.copy2(disk_path, scratch_disk)
        esc_disk = str(scratch_disk).replace(",", ",,")
        esc_iso = str(iso_path).replace(",", ",,")
        argv = [
            qemu_bin,
            "-machine", "pc",
            "-cpu", "qemu64",
            "-m", "512M",
            "-no-reboot",
            "-boot", "d",
            "-vga", "none",
            "-display", "none",
            "-drive", f"file={esc_disk},format=raw,if=ide,index=0,media=disk,cache=writethrough",
            "-drive", f"file={esc_iso},media=cdrom,if=ide,index=2,readonly=on",
            "-serial", "stdio",
            "-qmp", f"unix:{qmp_sock},server=on,wait=off",
            "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
            *extra_args,
        ]
        proc = subprocess.Popen(
            argv,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
        )
        buf_chunks: list[bytes] = []
        buf_lock = threading.Lock()

        def reader() -> None:
            assert proc.stdout is not None
            while True:
                blk = proc.stdout.read(512)
                if not blk:
                    break
                with buf_lock:
                    buf_chunks.append(blk)

        rt = threading.Thread(target=reader, daemon=True)
        rt.start()

        def current_text() -> str:
            with buf_lock:
                return b"".join(buf_chunks).decode("utf-8", errors="replace")

        def wait_for(substr: str, limit_s: float) -> None:
            end_t = time.monotonic() + limit_s
            while time.monotonic() < end_t:
                if substr in current_text():
                    return
                if proc.poll() is not None:
                    raise RuntimeError(
                        f"[{label}] QEMU exited early (rc={proc.returncode}) while waiting for {substr!r}"
                    )
                time.sleep(0.05)
            raise TimeoutError(f"[{label}] Timed out after {limit_s:.1f}s waiting for {substr!r}")

        pci_list: list[dict] = []
        try:
            qmp = QmpClient(qmp_sock, timeout=25.0)
            try:
                raw_pci = qmp.cmd("query-pci")
                pci_list = flatten_pci_devices(raw_pci)
            finally:
                qmp.close()

            wait_for("[RELEASE64] SERIAL_FALLBACK_READY", timeout)
            assert proc.stdin is not None
            proc.stdin.write((command + "\n").encode("ascii"))
            proc.stdin.flush()

            wait_for(wait_marker, timeout)
            proc.stdin.write(b"ci-exit\n")
            proc.stdin.flush()
            rc = proc.wait(timeout=20.0)
        except Exception:
            proc.kill()
            proc.wait(timeout=10.0)
            rt.join(timeout=5.0)
            log_path.write_text(current_text(), encoding="utf-8")
            raise
        rt.join(timeout=5.0)
        text = current_text()
        log_path.write_text(text, encoding="utf-8")
        return rc, text, argv, pci_list


def extract_line(text: str, prefix: str) -> str:
    for line in text.splitlines():
        if prefix in line:
            return line.strip()
    raise AssertionError(f"Missing expected serial line prefix: {prefix!r}")


def write_test_wav(path: Path, left: list[int], right: list[int], sr: int = 48000) -> None:
    interleaved: list[int] = []
    for l_val, r_val in zip(left, right):
        interleaved.append(max(-32767, min(32767, int(l_val))))
        interleaved.append(max(-32767, min(32767, int(r_val))))
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(2)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(struct.pack(f"<{len(interleaved)}h", *interleaved))


def run_self_test() -> int:
    rejected = 0

    def expect_fail(fn, label: str) -> None:
        nonlocal rejected
        try:
            fn()
        except AssertionError:
            rejected += 1
            return
        raise RuntimeError(f"Self-test mutation NOT rejected: {label}")

    sr = 48000
    n = 32768
    pad = [0] * 1024
    good_l = pad + [int(16384.0 * math.sin(2.0 * math.pi * 440.0 * i / sr)) for i in range(n)] + pad
    good_r = pad + [int(16384.0 * math.sin(2.0 * math.pi * 880.0 * i / sr)) for i in range(n)] + pad
    zeros = [0] * 4096

    with tempfile.TemporaryDirectory(prefix="m44_na_st_") as tdir:
        tdp = Path(tdir)
        p_good = tdp / "good.wav"
        write_test_wav(p_good, good_l, good_r)
        info = analyze_tone_wav(p_good)
        assert abs(info["left"]["dominant_hz"] - 440.0) <= 2.0
        assert abs(info["right"]["dominant_hz"] - 880.0) <= 2.0
        assert info["left"]["channel_isolation_db"] > 40.0
        assert info["right"]["inband_power_ratio"] > 0.95

        p_mute = tdp / "mute.wav"
        write_test_wav(p_mute, zeros, zeros)
        minfo = analyze_muted_wav(p_mute)
        assert minfo["max_abs"] == 0

        # Mutation 1: swapped L/R channels
        p_swap = tdp / "swap.wav"
        write_test_wav(p_swap, good_r, good_l)
        expect_fail(lambda: analyze_tone_wav(p_swap), "swapped_lr")

        # Mutation 2: wrong tone frequency (600 Hz)
        bad_l = pad + [int(16384.0 * math.sin(2.0 * math.pi * 600.0 * i / sr)) for i in range(n)] + pad
        p_freq = tdp / "freq.wav"
        write_test_wav(p_freq, bad_l, good_r)
        expect_fail(lambda: analyze_tone_wav(p_freq), "wrong_freq")

        # Mutation 3: broadband noise
        rng = random.Random(44)
        noise_l = pad + [rng.randint(-16000, 16000) for _ in range(n)] + pad
        p_noise = tdp / "noise.wav"
        write_test_wav(p_noise, noise_l, good_r)
        expect_fail(lambda: analyze_tone_wav(p_noise), "noise")

        # Mutation 4: silence passed as tone
        expect_fail(lambda: analyze_tone_wav(p_mute), "silent_tone")

        # Mutation 5: single non-zero sample in muted WAV
        glitch = list(zeros)
        glitch[100] = 1
        p_glitch = tdp / "glitch.wav"
        write_test_wav(p_glitch, glitch, zeros)
        expect_fail(lambda: analyze_muted_wav(p_glitch), "mute_glitch")

        # Mutation 6: too short duration (0.2 s)
        short_n = 9600
        p_short = tdp / "short.wav"
        write_test_wav(p_short, good_l[1024 : 1024 + short_n], good_r[1024 : 1024 + short_n])
        expect_fail(lambda: analyze_tone_wav(p_short), "short_duration")

        # Mutation 7 & 8: endpoint snapshot missing counters
        good_snap = {
            "counters": {
                "connected_clients": 1,
                "arp_req_peer": 1,
                "arp_rep_peer": 1,
                "arp_req_unreach_dropped": 2,
                "icmp_req_peer_seq1": 1,
                "icmp_req_peer_seq2_recovery": 1,
                "icmp_rep_peer": 2,
                "icmp_req_unreach_dropped": 1,
                "udp_req_matched": 1,
                "udp_ack_sent": 1,
                "udp_wrap_req_matched": UDP_WRAP_FRAMES,
                "udp_wrap_rep_sent": UDP_WRAP_FRAMES,
                "tcp_syn_echo": 1,
                "tcp_synack_echo": 1,
                "tcp_data_matched": 1,
                "tcp_ack_payload_sent": 1,
                "tcp_fin_received": 1,
                "tcp_finack_sent": 1,
                "tcp_syn_closed": 1,
                "tcp_rst_sent": 1,
            }
        }
        validate_endpoint_snapshot(good_snap)
        bad_snap1 = {"counters": dict(good_snap["counters"], tcp_rst_sent=0)}
        expect_fail(lambda: validate_endpoint_snapshot(bad_snap1), "missing_tcp_rst")
        bad_snap2 = {"counters": dict(good_snap["counters"], arp_req_unreach_dropped=1)}
        expect_fail(lambda: validate_endpoint_snapshot(bad_snap2), "missing_unreach_probe")

        # Mutation 9 & 10: RTL8139 RX ring-wrap validator (WRAP=1 RCR and zero wraps / zero post-wrap)
        good_rxwrap = (
            "[M44_NET_QUAL_RXWRAP] rcr=0x0000000F ring=8192 frames=18/18 payload_bytes=500 "
            "stride=552 ptr_ok=1 wraps=1 wrap_idx=13 start_off=7740 end_off=100 "
            "capr_after=0x0054 cbr_after=100 post_wrap_ok=4 ticks=5 status=OK"
        )
        parsed_rw = validate_rxwrap_line(good_rxwrap)
        assert parsed_rw["wrap_idx"] == 13 and parsed_rw["post_wrap_ok"] == 4
        expect_fail(
            lambda: validate_rxwrap_line(good_rxwrap.replace("rcr=0x0000000F", "rcr=0x0000008F")),
            "rtl8139_rcr_wrap_bit_set",
        )
        expect_fail(
            lambda: validate_rxwrap_line(good_rxwrap.replace("wraps=1", "wraps=0")),
            "rtl8139_no_ring_wrap",
        )

    print(f"[M44_NET_AUDIO_SELFTEST] PASS ({rejected}/10 mutations rejected)", flush=True)
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Apex OS M44-08/09 network & playback-only audio qualification")
    ap.add_argument("--self-test", action="store_true", help="Run offline analyzer & validator negative self-test")
    ap.add_argument("--qemu", default="qemu-system-x86_64", help="QEMU system binary")
    ap.add_argument("--iso", type=Path, help="Release boot ISO defaulting to apex_mode=release")
    ap.add_argument("--disk", type=Path, help="Runtime FAT32 disk image (copied to scratch per VM)")
    ap.add_argument("--out-dir", type=Path, default=Path("build/amd64/m44_net_audio_qual"), help="Output directory")
    ap.add_argument("--timeout", type=float, default=60.0, help="Per-marker timeout seconds")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()

    if not args.iso or not args.disk:
        ap.error("--iso and --disk are required unless --self-test is given")
    if not args.iso.is_file():
        raise FileNotFoundError(f"ISO not found: {args.iso}")
    if not args.disk.is_file():
        raise FileNotFoundError(f"Disk not found: {args.disk}")

    out_dir: Path = args.out_dir
    out_dir.mkdir(parents=True, exist_ok=True)
    qver = subprocess.run([args.qemu, "--version"], capture_output=True, text=True, check=True).stdout.splitlines()[0]

    disk_sha_before = sha256_file(args.disk)
    iso_sha = sha256_file(args.iso)
    launch_commands: dict[str, list[str]] = {}
    pci_devices: dict[str, list[dict]] = {}

    # 1. M44-08 Positive + RST + Unreachable + Recovery over isolated loopback socket L2 peer
    endpoint = IsolatedL2Endpoint()
    endpoint.start()
    try:
        rc_net, log_net, argv_net, pci_net = run_serial_vm(
            label="net_positive",
            qemu_bin=args.qemu,
            iso_path=args.iso,
            disk_path=args.disk,
            extra_args=[
                "-netdev", f"socket,id=n0,connect=127.0.0.1:{endpoint.port}",
                "-device", "rtl8139,netdev=n0,mac=52:54:00:12:34:56",
            ],
            command="m44-net-qual",
            wait_marker="[M44_NET_QUAL_DONE]",
            log_path=out_dir / "vm1_net_positive_serial.log",
            timeout=args.timeout,
        )
    finally:
        endpoint.stop()

    launch_commands["net_positive"] = argv_net
    pci_devices["net_positive"] = pci_net
    ep_snap = endpoint.snapshot()
    (out_dir / "net_endpoint_log.json").write_text(json.dumps(ep_snap, indent=2) + "\n", encoding="utf-8")

    if rc_net != 33:
        raise AssertionError(f"net_positive expected isa-debug-exit 33, got {rc_net}")
    if not has_pci_id(pci_net, "0x10ec", "0x8139"):
        raise AssertionError("net_positive QMP query-pci missing RTL8139 (0x10ec:0x8139)")
    net_done = extract_line(log_net, "[M44_NET_QUAL_DONE]")
    expected_net_done = (
        "[M44_NET_QUAL_DONE] status=PASS hw_present=1 arp=OK icmp=OK udp=OK "
        "tcp=OK tcp_rst=OK unreach=OK recovery=OK rxwrap=OK leaks=0"
    )
    if net_done != expected_net_done:
        raise AssertionError(f"net_positive mismatch:\n  got:  {net_done}\n  want: {expected_net_done}")
    net_rxwrap = extract_line(log_net, "[M44_NET_QUAL_RXWRAP]")
    rxwrap_parsed = validate_rxwrap_line(net_rxwrap)
    net_stats = extract_line(log_net, "[M44_NET_QUAL_STATS]")
    validate_stats_parity(net_stats, ep_snap)
    validate_endpoint_snapshot(ep_snap)
    print(f"[M44-08 NET_POS] PASS ({net_done})", flush=True)
    print(f"[M44-08 NET_RXWRAP] PASS ({net_rxwrap})", flush=True)

    # 2. M44-08 Negative control: missing NIC (-nic none)
    rc_nonic, log_nonic, argv_nonic, pci_nonic = run_serial_vm(
        label="net_missing_nic",
        qemu_bin=args.qemu,
        iso_path=args.iso,
        disk_path=args.disk,
        extra_args=["-nic", "none"],
        command="m44-net-qual",
        wait_marker="[M44_NET_QUAL_DONE]",
        log_path=out_dir / "vm2_net_missing_nic_serial.log",
        timeout=args.timeout,
    )
    launch_commands["net_missing_nic"] = argv_nonic
    pci_devices["net_missing_nic"] = pci_nonic
    if rc_nonic != 33:
        raise AssertionError(f"net_missing_nic expected isa-debug-exit 33, got {rc_nonic}")
    if has_pci_id(pci_nonic, "0x10ec", "0x8139"):
        raise AssertionError("net_missing_nic unexpectedly exposed RTL8139 in QMP query-pci")
    nonic_done = extract_line(log_nonic, "[M44_NET_QUAL_DONE]")
    if nonic_done != "[M44_NET_QUAL_DONE] status=NO_DEVICE hw_present=0 driver=rtl8139 leaks=0":
        raise AssertionError(f"net_missing_nic mismatch: {nonic_done}")
    print(f"[M44-08 NET_NEG_NO_NIC] PASS ({nonic_done})", flush=True)

    # 3. M44-09 Positive playback-only AC'97 + host WAV capture
    tone_wav = out_dir / "m44_audio_tone.wav"
    if tone_wav.exists():
        tone_wav.unlink()
    esc_tone = str(tone_wav).replace(",", ",,")
    rc_aud, log_aud, argv_aud, pci_aud = run_serial_vm(
        label="audio_positive",
        qemu_bin=args.qemu,
        iso_path=args.iso,
        disk_path=args.disk,
        extra_args=[
            "-nic", "none",
            "-audiodev", f"wav,id=snd0,path={esc_tone},out.frequency=48000,out.channels=2,out.format=s16",
            "-device", "AC97,audiodev=snd0",
        ],
        command="m44-audio-qual",
        wait_marker="[M44_AUDIO_QUAL_DONE]",
        log_path=out_dir / "vm3_audio_positive_serial.log",
        timeout=args.timeout,
    )
    launch_commands["audio_positive"] = argv_aud
    pci_devices["audio_positive"] = pci_aud
    if rc_aud != 33:
        raise AssertionError(f"audio_positive expected isa-debug-exit 33, got {rc_aud}")
    if not has_pci_id(pci_aud, "0x8086", "0x2415"):
        raise AssertionError("audio_positive QMP query-pci missing AC97 (0x8086:0x2415)")
    aud_done = extract_line(log_aud, "[M44_AUDIO_QUAL_DONE]")
    if aud_done != "[M44_AUDIO_QUAL_DONE] status=PASS hw_present=1 scope=playback_only muted=0 leaks=0":
        raise AssertionError(f"audio_positive mismatch: {aud_done}")
    aud_mix = extract_line(log_aud, "[M44_AUDIO_QUAL_MIX]")
    tone_analysis = analyze_tone_wav(tone_wav)
    print(
        f"[M44-09 AUDIO_POS] PASS (dur={tone_analysis['active_duration_sec']}s "
        f"L={tone_analysis['left']['dominant_hz']}Hz rms={tone_analysis['left']['rms']} "
        f"iso={tone_analysis['left']['channel_isolation_db']}dB "
        f"R={tone_analysis['right']['dominant_hz']}Hz rms={tone_analysis['right']['rms']} "
        f"iso={tone_analysis['right']['channel_isolation_db']}dB)",
        flush=True,
    )

    # 4. M44-09 Negative control: muted playback + host WAV silence check
    muted_wav = out_dir / "m44_audio_muted.wav"
    if muted_wav.exists():
        muted_wav.unlink()
    esc_muted = str(muted_wav).replace(",", ",,")
    rc_mute, log_mute, argv_mute, pci_mute = run_serial_vm(
        label="audio_muted",
        qemu_bin=args.qemu,
        iso_path=args.iso,
        disk_path=args.disk,
        extra_args=[
            "-nic", "none",
            "-audiodev", f"wav,id=snd0,path={esc_muted},out.frequency=48000,out.channels=2,out.format=s16",
            "-device", "AC97,audiodev=snd0",
        ],
        command="m44-audio-qual mute",
        wait_marker="[M44_AUDIO_QUAL_DONE]",
        log_path=out_dir / "vm4_audio_muted_serial.log",
        timeout=args.timeout,
    )
    launch_commands["audio_muted"] = argv_mute
    pci_devices["audio_muted"] = pci_mute
    if rc_mute != 33:
        raise AssertionError(f"audio_muted expected isa-debug-exit 33, got {rc_mute}")
    if not has_pci_id(pci_mute, "0x8086", "0x2415"):
        raise AssertionError("audio_muted QMP query-pci missing AC97 (0x8086:0x2415)")
    mute_done = extract_line(log_mute, "[M44_AUDIO_QUAL_DONE]")
    if mute_done != "[M44_AUDIO_QUAL_DONE] status=PASS hw_present=1 scope=playback_only muted=1 leaks=0":
        raise AssertionError(f"audio_muted mismatch: {mute_done}")
    mute_mix = extract_line(log_mute, "[M44_AUDIO_QUAL_MIX]")
    # Verify identical input waveform was fed to the mixer in both tone and muted runs
    m_in_pos = re.search(r"input_fnv1a=(0x[0-9A-Fa-f]+)", aud_mix)
    m_in_mute = re.search(r"input_fnv1a=(0x[0-9A-Fa-f]+)", mute_mix)
    m_mix_pos = re.search(r"mixed_fnv1a=(0x[0-9A-Fa-f]+)", aud_mix)
    m_mix_mute = re.search(r"mixed_fnv1a=(0x[0-9A-Fa-f]+)", mute_mix)
    if not (m_in_pos and m_in_mute and m_mix_pos and m_mix_mute):
        raise AssertionError("Missing input_fnv1a / mixed_fnv1a telemetry")
    if m_in_pos.group(1) != m_in_mute.group(1):
        raise AssertionError(f"Input FNV-1a differed between tone ({m_in_pos.group(1)}) and muted ({m_in_mute.group(1)})")
    if m_mix_pos.group(1) == m_mix_mute.group(1):
        raise AssertionError(f"Mixed FNV-1a unexpectedly identical when muted ({m_mix_pos.group(1)})")
    muted_analysis = analyze_muted_wav(muted_wav)
    print(f"[M44-09 AUDIO_NEG_MUTED] PASS (max_abs=0 frames={muted_analysis['total_frames']})", flush=True)

    # 5. M44-09 Negative control: missing audio controller
    rc_noaud, log_noaud, argv_noaud, pci_noaud = run_serial_vm(
        label="audio_missing_device",
        qemu_bin=args.qemu,
        iso_path=args.iso,
        disk_path=args.disk,
        extra_args=["-nic", "none"],
        command="m44-audio-qual",
        wait_marker="[M44_AUDIO_QUAL_DONE]",
        log_path=out_dir / "vm5_audio_missing_device_serial.log",
        timeout=args.timeout,
    )
    launch_commands["audio_missing_device"] = argv_noaud
    pci_devices["audio_missing_device"] = pci_noaud
    if rc_noaud != 33:
        raise AssertionError(f"audio_missing_device expected isa-debug-exit 33, got {rc_noaud}")
    if has_pci_id(pci_noaud, "0x8086", "0x2415"):
        raise AssertionError("audio_missing_device unexpectedly exposed AC97 in QMP query-pci")
    noaud_done = extract_line(log_noaud, "[M44_AUDIO_QUAL_DONE]")
    if noaud_done != "[M44_AUDIO_QUAL_DONE] status=NO_DEVICE hw_present=0 scope=playback_only muted=0 leaks=0":
        raise AssertionError(f"audio_missing_device mismatch: {noaud_done}")
    print(f"[M44-09 AUDIO_NEG_NO_DEV] PASS ({noaud_done})", flush=True)

    disk_sha_after = sha256_file(args.disk)
    if disk_sha_before != disk_sha_after:
        raise AssertionError("Source runtime disk SHA-256 unexpectedly changed")

    summary = {
        "status": "PASS",
        "qemu_version": qver,
        "iso": {"path": str(args.iso), "sha256": iso_sha},
        "source_disk": {
            "path": str(args.disk),
            "sha256_before": disk_sha_before,
            "sha256_after": disk_sha_after,
            "unchanged": True,
        },
        "m44_08_network": {
            "qualified_hardware_adapter": "Realtek RTL8139 (PCI 0x10EC:0x8139) via net/ndis/ndis.c + net/tcpip/net_stack_m36.c",
            "unqualified_or_synthetic_scope": (
                "APEX_E1000_NIC (82540EM) in net/tcpip/net_stack_m36.c remains an in-memory software "
                "ring abstraction with no PCI/MMIO hardware driver; DHCPv4 and DNS were not exercised "
                "on the isolated wire (covered in memory by M36 self-test / host_m36test); "
                "no general Internet access was tested or claimed."
            ),
            "dev_line": extract_line(log_net, "[M44_NET_QUAL_DEV]"),
            "arp_line": extract_line(log_net, "[M44_NET_QUAL_ARP]"),
            "icmp_line": extract_line(log_net, "[M44_NET_QUAL_ICMP]"),
            "udp_line": extract_line(log_net, "[M44_NET_QUAL_UDP]"),
            "tcp_line": extract_line(log_net, "[M44_NET_QUAL_TCP]"),
            "tcp_rst_line": extract_line(log_net, "[M44_NET_QUAL_TCP_RST]"),
            "unreach_line": extract_line(log_net, "[M44_NET_QUAL_UNREACH]"),
            "rxwrap_line": net_rxwrap,
            "rxwrap_parsed": rxwrap_parsed,
            "stats_line": net_stats,
            "done_line": net_done,
            "endpoint_counters": ep_snap["counters"],
            "missing_nic_done_line": nonic_done,
            "exit_codes": {"positive": rc_net, "missing_nic": rc_nonic},
        },
        "m44_09_audio": {
            "scope": "playback_only",
            "qualified_hardware_device": "Intel 82801AA ICH AC'97 (PCI 0x8086:0x2415) via drivers/audio/ac97_hw_m44.c + drivers/audio/ac97_audio.c",
            "unqualified_or_synthetic_scope": (
                "Playback-only qualification (48,000 Hz stereo S16_LE). No microphone/ADC hardware "
                "capture or full-duplex emulated hardware audio path is implemented or verified "
                "(capture/duplex mixing remains in-memory software loopback in M37 self-test / host_m37test)."
            ),
            "dev_line": extract_line(log_aud, "[M44_AUDIO_QUAL_DEV]"),
            "tone_mix_line": aud_mix,
            "tone_dma_line": extract_line(log_aud, "[M44_AUDIO_QUAL_DMA]"),
            "tone_done_line": aud_done,
            "tone_wav": tone_analysis,
            "muted_mix_line": mute_mix,
            "muted_dma_line": extract_line(log_mute, "[M44_AUDIO_QUAL_DMA]"),
            "muted_done_line": mute_done,
            "muted_wav": muted_analysis,
            "missing_device_done_line": noaud_done,
            "exit_codes": {"positive": rc_aud, "muted": rc_mute, "missing_device": rc_noaud},
        },
    }

    (out_dir / "launch_commands.json").write_text(json.dumps(launch_commands, indent=2) + "\n", encoding="utf-8")
    (out_dir / "pci_devices.json").write_text(json.dumps(pci_devices, indent=2) + "\n", encoding="utf-8")
    (out_dir / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print("[M44_NET_AUDIO_QUAL] ALL 5 QEMU QUALIFICATION RUNS PASSED", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
