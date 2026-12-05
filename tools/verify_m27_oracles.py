#!/usr/bin/env python3
"""Independent host reference oracle verifier for Apex OS Milestone 27 (v0.3.4-m27).

Compiles the exact same pinned, unmodified upstream C source trees with native host
`gcc` (`zlib v1.3.2` minigzip, `md4c v0.6.0` md2html, `vim v9.1.1616` xxd), runs them
against the exact same fixtures (`apps/ext_compat/m27_*`), extracts the 11 guest
FAT32 artifacts produced inside QEMU AMD64 from `apex_disk64.img` via `mcopy`, and
verifies 100% byte-for-byte SHA-256 identity, RFC 1952 gzip stdlib interoperability,
default Linux OS_CODE=3 single-byte header parity, and negative error-exit parity.

Also supports `--self-test` (6/6 negative oracle mutations rejected) without requiring
downloaded upstream sources or `mcopy`.
"""

from __future__ import annotations

import argparse
import gzip
import hashlib
import shutil
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ZLIB_SRCS = [
    "test/minigzip.c",
    "adler32.c",
    "compress.c",
    "crc32.c",
    "deflate.c",
    "gzclose.c",
    "gzlib.c",
    "gzread.c",
    "gzwrite.c",
    "infback.c",
    "inffast.c",
    "inflate.c",
    "inftrees.c",
    "trees.c",
    "uncompr.c",
    "zutil.c",
]

MD4C_SRCS = [
    "src/md4c.c",
    "src/md4c-html.c",
    "src/entity.c",
    "md2html/cmdline.c",
    "md2html/md2html.c",
]

PART_OFFSET = 1048576  # 1 MiB MBR partition offset in apex_disk64.img


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def crc32_hex(data: bytes) -> str:
    return f"{zlib.crc32(data) & 0xFFFFFFFF:08X}"


def compare_exact(label: str, guest: bytes, oracle: bytes) -> None:
    if guest != oracle:
        first_diff = -1
        for i in range(min(len(guest), len(oracle))):
            if guest[i] != oracle[i]:
                first_diff = i
                break
        if first_diff < 0:
            first_diff = min(len(guest), len(oracle))
        raise AssertionError(
            f"{label}: byte mismatch (guest={len(guest)} B sha={sha256_hex(guest)[:16]}, "
            f"oracle={len(oracle)} B sha={sha256_hex(oracle)[:16]}, first_diff_off={first_diff})"
        )


def compare_gzip_os_code_diff(label: str, guest_gz: bytes, linux_os3_gz: bytes) -> None:
    """Assert guest Win32 OS_CODE=10 gzip differs from default Linux OS_CODE=3 ONLY at byte 9."""
    if len(guest_gz) < 18 or len(guest_gz) != len(linux_os3_gz):
        raise AssertionError(
            f"{label}: gzip length mismatch vs default Linux OS_CODE=3 "
            f"(guest={len(guest_gz)}, linux={len(linux_os3_gz)})"
        )
    if guest_gz[:3] != b"\x1f\x8b\x08":
        raise AssertionError(f"{label}: invalid RFC 1952 magic {guest_gz[:3].hex()}")
    if guest_gz[9] != 0x0A or linux_os3_gz[9] != 0x03:
        raise AssertionError(
            f"{label}: unexpected OS byte (guest=0x{guest_gz[9]:02x}, linux=0x{linux_os3_gz[9]:02x})"
        )
    if guest_gz[:9] != linux_os3_gz[:9] or guest_gz[10:] != linux_os3_gz[10:]:
        raise AssertionError(f"{label}: gzip differs outside RFC 1952 header byte 9")


def verify_gzip_stdlib(label: str, gz_bytes: bytes, expected_plain: bytes) -> None:
    try:
        plain = gzip.decompress(gz_bytes)
    except Exception as exc:
        raise AssertionError(f"{label}: Python gzip.decompress failed: {exc}") from exc
    if plain != expected_plain:
        raise AssertionError(
            f"{label}: Python gzip.decompress payload mismatch "
            f"(got {len(plain)} B, expected {len(expected_plain)} B)"
        )


def verify_manifest(manifest_bytes: bytes, guest_map: dict[str, bytes]) -> None:
    text = manifest_bytes.decode("ascii")
    lines = text.splitlines()
    if len(lines) != len(guest_map):
        raise AssertionError(f"MANIFEST.TXT line count mismatch ({len(lines)} != {len(guest_map)})")
    seen: set[str] = set()
    for ln in lines:
        parts = ln.split(" ")
        if len(parts) != 3:
            raise AssertionError(f"MANIFEST.TXT malformed line: {ln!r}")
        path, len_s, crc_s = parts
        if path not in guest_map:
            raise AssertionError(f"MANIFEST.TXT unknown path: {path!r}")
        raw = guest_map[path]
        if int(len_s) != len(raw) or crc_s.upper() != crc32_hex(raw):
            raise AssertionError(
                f"MANIFEST.TXT mismatch for {path}: manifest=({len_s}, {crc_s}) "
                f"vs disk=({len(raw)}, {crc32_hex(raw)})"
            )
        seen.add(path)
    if seen != set(guest_map.keys()):
        raise AssertionError("MANIFEST.TXT missing artifact entries")


def verify_artifact_bundle(
    guest_map: dict[str, bytes],
    oracle_map: dict[str, bytes],
    linux_gz_map: dict[str, bytes],
    plain_gz_map: dict[str, bytes],
    manifest_bytes: bytes,
) -> None:
    for path, oracle in oracle_map.items():
        if path not in guest_map:
            raise AssertionError(f"Missing guest artifact: {path}")
        compare_exact(path, guest_map[path], oracle)
    for path, linux_gz in linux_gz_map.items():
        compare_gzip_os_code_diff(path, guest_map[path], linux_gz)
    for path, exp_plain in plain_gz_map.items():
        verify_gzip_stdlib(path, guest_map[path], exp_plain)
    verify_manifest(manifest_bytes, guest_map)


def mcopy_extract(disk_img: Path, fat_path: str, dst: Path) -> bytes:
    spec = f"{disk_img}@@{PART_OFFSET}"
    proc = subprocess.run(
        ["mcopy", "-o", "-i", spec, f"::{fat_path}", str(dst)],
        capture_output=True,
        text=True,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"mcopy failed for ::{fat_path}: {proc.stderr.strip()}")
    return dst.read_bytes()


def mdir_exists(disk_img: Path, fat_path: str) -> bool:
    spec = f"{disk_img}@@{PART_OFFSET}"
    proc = subprocess.run(
        ["mdir", "-i", spec, f"::{fat_path}"],
        capture_output=True,
        text=True,
    )
    return proc.returncode == 0


def run_host(cmd: list[str], stdin_data: bytes | None = None, cwd: Path | None = None) -> subprocess.CompletedProcess[bytes]:
    return subprocess.run(cmd, input=stdin_data, cwd=str(cwd) if cwd else None, capture_output=True)


def run_live_oracle(disk_img: Path, repo_root: Path) -> int:
    zlib_dir = repo_root / "third_party" / "zlib"
    md4c_dir = repo_root / "third_party" / "md4c"
    xxd_src = repo_root / "third_party" / "xxd" / "xxd.c"
    doc_path = repo_root / "apps" / "ext_compat" / "m27_doc.md"
    data_path = repo_root / "apps" / "ext_compat" / "m27_data.bin"
    bad_gz_path = repo_root / "apps" / "ext_compat" / "m27_bad.gz"

    for req in (disk_img, zlib_dir / "test/minigzip.c", md4c_dir / "md2html/md2html.c", xxd_src, doc_path, data_path, bad_gz_path):
        if not req.is_file():
            sys.stderr.write(f"[M27_ORACLE] FAIL: required file missing: {req}\n")
            return 1
    for tool in ("gcc", "mcopy", "mdir"):
        if shutil.which(tool) is None:
            sys.stderr.write(f"[M27_ORACLE] FAIL: required host tool not in PATH: {tool}\n")
            return 1

    doc_bytes = doc_path.read_bytes()
    data_bytes = data_path.read_bytes()

    with tempfile.TemporaryDirectory(prefix="apex_m27_oracle_") as td:
        tmp = Path(td)
        minigzip_os10 = tmp / "minigzip_os10"
        minigzip_host = tmp / "minigzip_host"
        md2html_bin = tmp / "md2html_host"
        xxd_bin = tmp / "xxd_host"

        # 1. Compile unmodified upstream sources with native host gcc
        z_files = [str(zlib_dir / s) for s in ZLIB_SRCS]
        m_files = [str(md4c_dir / s) for s in MD4C_SRCS]

        for out_bin, extra in ((minigzip_os10, ["-DOS_CODE=10"]), (minigzip_host, [])):
            cp = run_host(["gcc", "-O2", "-DNDEBUG", "-DHAVE_UNISTD_H", *extra, f"-I{zlib_dir}", *z_files, "-o", str(out_bin)])
            if cp.returncode != 0:
                sys.stderr.write(f"[M27_ORACLE] FAIL compiling host minigzip:\n{cp.stderr.decode(errors='replace')}\n")
                return 1

        cp = run_host([
            "gcc", "-O2", "-DNDEBUG", "-DMD4C_USE_UTF8",
            "-DMD_VERSION_MAJOR=0", "-DMD_VERSION_MINOR=6", "-DMD_VERSION_RELEASE=0",
            f"-I{md4c_dir / 'src'}", f"-I{md4c_dir / 'md2html'}",
            *m_files, "-o", str(md2html_bin),
        ])
        if cp.returncode != 0:
            sys.stderr.write(f"[M27_ORACLE] FAIL compiling host md2html:\n{cp.stderr.decode(errors='replace')}\n")
            return 1

        cp = run_host(["gcc", "-O2", str(xxd_src), "-o", str(xxd_bin)])
        if cp.returncode != 0:
            sys.stderr.write(f"[M27_ORACLE] FAIL compiling host xxd:\n{cp.stderr.decode(errors='replace')}\n")
            return 1

        # 2. Generate exact host reference outputs
        ver_r = run_host([str(md2html_bin), "--version"])
        assert ver_r.returncode == 0 and b"0.6.0" in ver_r.stdout, f"host md2html --version failed: {ver_r.stdout!r}"

        gfm_file = tmp / "gfm.htm"
        r = run_host([str(md2html_bin), "--github", "-o", str(gfm_file), str(doc_path)])
        assert r.returncode == 0, f"host md2html --github failed: {r.stderr!r}"
        gfm_bytes = gfm_file.read_bytes()

        r = run_host([str(md2html_bin), "--full-html", "--xhtml"], stdin_data=doc_bytes)
        assert r.returncode == 0, f"host md2html --full-html --xhtml failed: {r.stderr!r}"
        xhtml_bytes = r.stdout

        sub_dir = tmp / "sub"
        sub_dir.mkdir()
        (sub_dir / "sub.md").write_bytes(doc_bytes)
        r = run_host([str(md2html_bin), "-o", "sub.htm", "sub.md"], cwd=sub_dir)
        assert r.returncode == 0, f"host md2html sub failed: {r.stderr!r}"
        sub_htm_bytes = (sub_dir / "sub.htm").read_bytes()

        r = run_host([str(minigzip_os10), "-c", "-6"], stdin_data=data_bytes)
        assert r.returncode == 0, f"host minigzip -c -6 (os10) failed: {r.stderr!r}"
        bin_gz_os10 = r.stdout

        r = run_host([str(minigzip_host), "-c", "-6"], stdin_data=data_bytes)
        assert r.returncode == 0, f"host minigzip -c -6 (linux) failed: {r.stderr!r}"
        bin_gz_linux = r.stdout

        r = run_host([str(minigzip_os10), "-d", "-c"], stdin_data=bin_gz_os10)
        assert r.returncode == 0 and r.stdout == data_bytes

        (sub_dir / "data").write_bytes(data_bytes)
        r = run_host([str(minigzip_os10), "-1", "data"], cwd=sub_dir)
        assert r.returncode == 0 and not (sub_dir / "data").exists() and (sub_dir / "data.gz").is_file()
        file_gz_os10 = (sub_dir / "data.gz").read_bytes()

        sub_lin = tmp / "sub_lin"
        sub_lin.mkdir()
        (sub_lin / "data").write_bytes(data_bytes)
        r = run_host([str(minigzip_host), "-1", "data"], cwd=sub_lin)
        assert r.returncode == 0 and (sub_lin / "data.gz").is_file()
        file_gz_linux = (sub_lin / "data.gz").read_bytes()

        r = run_host([str(minigzip_os10), "-d", "data.gz"], cwd=sub_dir)
        assert r.returncode == 0 and not (sub_dir / "data.gz").exists() and (sub_dir / "data").read_bytes() == data_bytes

        r = run_host([str(md2html_bin), "--github"], stdin_data=doc_bytes)
        assert r.returncode == 0 and r.stdout == gfm_bytes
        pipe_htm = r.stdout

        r = run_host([str(minigzip_os10), "-c", "-6"], stdin_data=pipe_htm)
        assert r.returncode == 0
        pipe_gz_os10 = r.stdout

        r = run_host([str(minigzip_host), "-c", "-6"], stdin_data=pipe_htm)
        assert r.returncode == 0
        pipe_gz_linux = r.stdout

        r = run_host([str(xxd_bin), "-l", "48"], stdin_data=pipe_gz_os10)
        assert r.returncode == 0
        gzhdr_hex = r.stdout

        # Also verify host negative parity (all 4 error cases exit non-zero with stderr)
        for label, cmd in (
            ("md_flag", [str(md2html_bin), "--no-such-flag"]),
            ("md_miss", [str(md2html_bin), str(tmp / "nofile.md")]),
            ("gz_miss", [str(minigzip_os10), str(tmp / "nofile")]),
            ("gz_bad",  [str(minigzip_os10), "-d", "-c", str(bad_gz_path)]),
        ):
            nr = run_host(cmd)
            if nr.returncode == 0 or len(nr.stderr) == 0:
                raise AssertionError(f"host negative parity failed for {label}: rc={nr.returncode}")

        oracle_map = {
            "\\M27\\GFM.HTM": gfm_bytes,
            "\\M27\\XHTML.HTM": xhtml_bytes,
            "\\M27\\SUB\\SUB.HTM": sub_htm_bytes,
            "\\M27\\BIN.GZ": bin_gz_os10,
            "\\M27\\BIN.OUT": data_bytes,
            "\\M27\\FILE.GZ": file_gz_os10,
            "\\M27\\SUB\\DATA": data_bytes,
            "\\M27\\PIPE.HTM": pipe_htm,
            "\\M27\\PIPE.GZ": pipe_gz_os10,
            "\\M27\\PIPE.OUT": pipe_htm,
            "\\M27\\GZHDR.HEX": gzhdr_hex,
        }
        linux_gz_map = {
            "\\M27\\BIN.GZ": bin_gz_linux,
            "\\M27\\FILE.GZ": file_gz_linux,
            "\\M27\\PIPE.GZ": pipe_gz_linux,
        }
        plain_gz_map = {
            "\\M27\\BIN.GZ": data_bytes,
            "\\M27\\FILE.GZ": data_bytes,
            "\\M27\\PIPE.GZ": pipe_htm,
        }

        # 3. Extract guest FAT32 outputs from apex_disk64.img via mcopy
        ext_dir = tmp / "guest"
        ext_dir.mkdir()
        guest_map: dict[str, bytes] = {}
        for idx, win_path in enumerate(oracle_map):
            fat_path = win_path.replace("\\", "/")
            guest_map[win_path] = mcopy_extract(disk_img, fat_path, ext_dir / f"art_{idx}")
        manifest_bytes = mcopy_extract(disk_img, "/M27/MANIFEST.TXT", ext_dir / "manifest.txt")

        if mdir_exists(disk_img, "/M27/SUB/DATA.GZ"):
            raise AssertionError("Guest unlinked /M27/SUB/DATA.GZ unexpectedly present on disk!")

        # 4. Assert exact byte-for-byte identity + stdlib gzip + OS_CODE=3 diff + manifest
        verify_artifact_bundle(guest_map, oracle_map, linux_gz_map, plain_gz_map, manifest_bytes)

        print(f"[M27_ORACLE] Verified disk image: {disk_img}")
        for win_path, raw in guest_map.items():
            print(f"  [EXACT] {win_path:<18} {len(raw):>6} B  crc32={crc32_hex(raw)}  sha256={sha256_hex(raw)[:16]}...")
        print("[M27_ORACLE] PASS: 11/11 guest FAT32 artifacts match native host gcc oracles byte-for-byte "
              "(+3 stdlib gzip.decompress, +3 OS_CODE=10 vs 3 single-byte checks, +4 host negative parity, DATA.GZ unlinked)")
    return 0


def run_self_test() -> int:
    plain_a = b"Apex OS Milestone 27 synthetic oracle payload!\n" * 16
    plain_b = b"<html><body><h1>Test</h1></body></html>\n"
    gz_lin = bytearray(gzip.compress(plain_a, compresslevel=6, mtime=0))
    gz_lin[9] = 0x03
    gz_win = bytearray(gz_lin)
    gz_win[9] = 0x0A
    gz_lin_b = bytes(gz_lin)
    gz_win_b = bytes(gz_win)

    base_oracle = {"\\M27\\GFM.HTM": plain_b, "\\M27\\BIN.GZ": gz_win_b}
    base_linux = {"\\M27\\BIN.GZ": gz_lin_b}
    base_plain = {"\\M27\\BIN.GZ": plain_a}

    def mk_manifest(m: dict[str, bytes]) -> bytes:
        return "".join(f"{k} {len(v)} {crc32_hex(v)}\n" for k, v in m.items()).encode("ascii")

    # Sanity: clean bundle must pass
    verify_artifact_bundle(dict(base_oracle), base_oracle, base_linux, base_plain, mk_manifest(base_oracle))

    mutations: list[tuple[str, dict[str, bytes], bytes | None]] = [
        ("missing_artifact", {"\\M27\\GFM.HTM": plain_b}, None),
        ("flipped_html_byte", {"\\M27\\GFM.HTM": plain_b.replace(b"Test", b"Tesz"), "\\M27\\BIN.GZ": gz_win_b}, None),
        ("truncated_html", {"\\M27\\GFM.HTM": plain_b[:-1], "\\M27\\BIN.GZ": gz_win_b}, None),
        ("wrong_gzip_os_byte", {"\\M27\\GFM.HTM": plain_b, "\\M27\\BIN.GZ": gz_lin_b}, None),
        ("corrupted_gzip_payload", {"\\M27\\GFM.HTM": plain_b, "\\M27\\BIN.GZ": gz_win_b[:-4] + b"\x00\x00\x00\x00"}, None),
        ("tampered_manifest_crc", dict(base_oracle), mk_manifest(base_oracle).replace(crc32_hex(plain_b).encode(), b"DEADBEEF")),
    ]

    rejected = 0
    for name, gmap, man in mutations:
        man_b = man if man is not None else mk_manifest(base_oracle)
        try:
            verify_artifact_bundle(gmap, base_oracle, base_linux, base_plain, man_b)
        except AssertionError:
            rejected += 1
        else:
            sys.stderr.write(f"[M27_ORACLE_SELF_TEST] FAIL: mutation '{name}' was NOT rejected!\n")
            return 1

    print(f"[M27_ORACLE_SELF_TEST] PASS ({rejected}/{len(mutations)} negative oracle mutations rejected)")
    return 0


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description="Verify Milestone 27 guest FAT32 outputs against host gcc oracles.")
    ap.add_argument("--self-test", action="store_true", help="Run negative oracle mutation self-tests (6/6)")
    ap.add_argument("--disk", type=Path, help="Path to mutated apex_disk64.img after QEMU Boot 1/2")
    ap.add_argument("--repo-root", type=Path, default=Path("."), help="Repository root containing third_party/ and apps/")
    args = ap.parse_args(argv)

    if args.self_test:
        return run_self_test()
    if not args.disk:
        ap.error("--disk is required unless --self-test is passed")
    return run_live_oracle(args.disk, args.repo_root.resolve())


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
