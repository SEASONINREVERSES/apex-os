#!/usr/bin/env python3
"""Fail-closed OpenPGP signature and primary/subkey binding verifier for GNU GRUB 2.14.

Distinguishes GnuPG VALIDSIG field 1 (actual signing key/subkey fingerprint) from
VALIDSIG field 10 (primary key fingerprint), rejects expired/revoked/bad signatures,
and verifies cryptographic key hierarchy and 0x18 subkey binding signatures from
`gpg --batch --with-colons --fingerprint --fingerprint --check-sigs`.

Usage:
  python3 -B tools/verify_m44_gpg.py \
    --keyring tools/grub/grub-release-key.asc \
    --sig grub-2.14.tar.xz.sig \
    --file grub-2.14.tar.xz \
    --expected-primary-fpr BE5C23209ACDDACEB20DB0A28C8189F1988C2166 \
    --out-json grub_gpg_proof.json
  python3 -B tools/verify_m44_gpg.py --self-test
"""

from __future__ import annotations

import argparse
import datetime
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

BAD_STATUS_TOKENS = {
    "BADSIG",
    "ERRSIG",
    "EXPSIG",
    "EXPKEYSIG",
    "REVKEYSIG",
    "NO_PUBKEY",
    "NODATA",
    "UNEXPECTED",
    "FAILURE",
}
INVALID_KEY_VALIDITIES = {"e", "r", "d", "i", "n"}


def _epoch_to_iso(raw: str) -> str | None:
    if not raw or not raw.isdigit():
        return None
    ts = int(raw)
    if ts == 0:
        return None
    return datetime.datetime.fromtimestamp(ts, datetime.timezone.utc).strftime(
        "%Y-%m-%dT%H:%M:%SZ"
    )


def parse_colons_keyring(colons_text: str) -> dict:
    """Parse `gpg --batch --with-colons --fingerprint --fingerprint --check-sigs`."""
    primaries: list[dict] = []
    cur_pub: dict | None = None
    cur_section: str | None = None
    cur_obj: dict | None = None

    for raw_line in colons_text.splitlines():
        if not raw_line:
            continue
        fields = raw_line.split(":")
        rtype = fields[0]
        def get(i: int) -> str:
            return fields[i] if i < len(fields) else ""

        if rtype == "pub":
            cur_pub = {
                "validity": get(1),
                "bits": int(get(2)) if get(2).isdigit() else 0,
                "algo": int(get(3)) if get(3).isdigit() else 0,
                "key_id": get(4).upper(),
                "created_epoch": int(get(5)) if get(5).isdigit() else 0,
                "created_utc": _epoch_to_iso(get(5)),
                "expires_epoch": int(get(6)) if get(6).isdigit() else 0,
                "expires_utc": _epoch_to_iso(get(6)),
                "capabilities": get(11),
                "fingerprint": "",
                "uids": [],
                "subkeys": [],
                "revocations": [],
            }
            primaries.append(cur_pub)
            cur_section = "pub"
            cur_obj = cur_pub
        elif rtype == "sub" and cur_pub is not None:
            sub = {
                "validity": get(1),
                "bits": int(get(2)) if get(2).isdigit() else 0,
                "algo": int(get(3)) if get(3).isdigit() else 0,
                "key_id": get(4).upper(),
                "created_epoch": int(get(5)) if get(5).isdigit() else 0,
                "created_utc": _epoch_to_iso(get(5)),
                "expires_epoch": int(get(6)) if get(6).isdigit() else 0,
                "expires_utc": _epoch_to_iso(get(6)),
                "capabilities": get(11),
                "fingerprint": "",
                "binding_sigs": [],
                "revocations": [],
            }
            cur_pub["subkeys"].append(sub)
            cur_section = "sub"
            cur_obj = sub
        elif rtype == "uid" and cur_pub is not None:
            uid = {
                "validity": get(1),
                "created_utc": _epoch_to_iso(get(5)),
                "uid": get(9),
                "self_sigs": [],
            }
            cur_pub["uids"].append(uid)
            cur_section = "uid"
            cur_obj = uid
        elif rtype == "fpr" and cur_obj is not None and cur_section in ("pub", "sub"):
            if not cur_obj["fingerprint"]:
                cur_obj["fingerprint"] = get(9).upper()
        elif rtype == "sig" and cur_obj is not None:
            sig_rec = {
                "status": get(1),
                "algo": int(get(3)) if get(3).isdigit() else 0,
                "issuer_key_id": get(4).upper(),
                "created_epoch": int(get(5)) if get(5).isdigit() else 0,
                "created_utc": _epoch_to_iso(get(5)),
                "sig_class": get(10).lower(),
                "issuer_fpr": get(12).upper(),
                "hash_algo": int(get(15)) if get(15).isdigit() else 0,
            }
            if cur_section == "sub":
                cur_obj["binding_sigs"].append(sig_rec)
            elif cur_section == "uid":
                cur_obj["self_sigs"].append(sig_rec)
        elif rtype == "rev" and cur_obj is not None and cur_section in ("pub", "sub"):
            cur_obj["revocations"].append(
                {
                    "status": get(1),
                    "issuer_key_id": get(4).upper(),
                    "sig_class": get(10).lower(),
                    "issuer_fpr": get(12).upper(),
                }
            )

    return {"primary_keys": primaries}


def verify_status_and_keyring(
    status_text: str,
    colons_text: str,
    expected_primary_fpr: str,
    expected_signing_fpr: str | None = None,
) -> tuple[list[str], dict]:
    """Validate status-fd output and parsed keyring binding. Returns (errors, proof)."""
    exp_primary = expected_primary_fpr.strip().upper().replace(" ", "")
    exp_signing = (
        expected_signing_fpr.strip().upper().replace(" ", "")
        if expected_signing_fpr
        else None
    )
    errors: list[str] = []
    good_sigs: list[str] = []
    valid_sigs: list[list[str]] = []
    sig_ids: list[str] = []
    seen_bad: list[str] = []
    raw_status_lines: list[str] = []

    for line in status_text.splitlines():
        if not line.startswith("[GNUPG:] "):
            continue
        raw_status_lines.append(line)
        rest = line[len("[GNUPG:] ") :].strip()
        parts = rest.split()
        if not parts:
            continue
        tok = parts[0]
        if tok in BAD_STATUS_TOKENS:
            seen_bad.append(rest)
        elif tok == "GOODSIG":
            good_sigs.append(rest)
        elif tok == "VALIDSIG":
            valid_sigs.append(parts[1:])
        elif tok == "SIG_ID":
            sig_ids.append(rest)

    if seen_bad:
        errors.append(f"Disallowed GnuPG status line(s): {seen_bad}")
    if len(good_sigs) != 1:
        errors.append(f"Expected exactly 1 GOODSIG status line, got {len(good_sigs)}")
    if len(valid_sigs) != 1:
        errors.append(f"Expected exactly 1 VALIDSIG status line, got {len(valid_sigs)}")

    parsed = parse_colons_keyring(colons_text)
    proof: dict = {
        "expected_primary_fpr": exp_primary,
        "expected_signing_fpr": exp_signing,
        "sig_id": sig_ids[0] if len(sig_ids) == 1 else None,
        "goodsig": good_sigs[0] if len(good_sigs) == 1 else None,
        "validsig_raw": ("VALIDSIG " + " ".join(valid_sigs[0])) if len(valid_sigs) == 1 else None,
        "validsig_signing_fpr_field1": None,
        "validsig_primary_fpr_field10": None,
        "signing_mode": None,
        "binding_verified": False,
        "binding_detail": None,
        "signature_date": None,
        "signature_timestamp_epoch": None,
        "signature_timestamp_utc": None,
        "pk_algo": None,
        "hash_algo": None,
        "sig_class": None,
        "primary_key": None,
        "signing_subkey": None,
        "status_lines": raw_status_lines,
    }

    if errors:
        return errors, proof

    vs = valid_sigs[0]
    if len(vs) < 10:
        errors.append(
            f"VALIDSIG truncated: expected >= 10 fields to expose both field 1 (signing fpr) "
            f"and field 10 (primary fpr), got {len(vs)}"
        )
        return errors, proof

    signing_fpr = vs[0].upper()
    primary_fpr = vs[9].upper()
    proof["validsig_signing_fpr_field1"] = signing_fpr
    proof["validsig_primary_fpr_field10"] = primary_fpr
    proof["signature_date"] = vs[1]
    proof["signature_timestamp_epoch"] = int(vs[2]) if vs[2].isdigit() else None
    proof["signature_timestamp_utc"] = _epoch_to_iso(vs[2])
    proof["pk_algo"] = int(vs[6]) if vs[6].isdigit() else None
    proof["hash_algo"] = int(vs[7]) if vs[7].isdigit() else None
    proof["sig_class"] = vs[8]

    if len(primary_fpr) != 40 or any(c not in "0123456789ABCDEF" for c in primary_fpr):
        errors.append(f"VALIDSIG field 10 primary fingerprint is not 40-hex v4: {primary_fpr!r}")
    if len(signing_fpr) != 40 or any(c not in "0123456789ABCDEF" for c in signing_fpr):
        errors.append(f"VALIDSIG field 1 signing fingerprint is not 40-hex v4: {signing_fpr!r}")
    if primary_fpr != exp_primary:
        errors.append(
            f"VALIDSIG field 10 primary fingerprint mismatch: got {primary_fpr}, expected {exp_primary}"
        )
    if exp_signing is not None and signing_fpr != exp_signing:
        errors.append(
            f"VALIDSIG field 1 signing fingerprint mismatch: got {signing_fpr}, expected {exp_signing}"
        )

    good_parts = good_sigs[0].split()
    good_keyid = good_parts[1].upper() if len(good_parts) >= 2 else ""
    if good_keyid and not (signing_fpr.endswith(good_keyid) or signing_fpr == good_keyid):
        errors.append(
            f"GOODSIG key ID {good_keyid} does not match VALIDSIG field 1 signing fpr {signing_fpr}"
        )

    prim = next(
        (p for p in parsed["primary_keys"] if p["fingerprint"] == exp_primary),
        None,
    )
    if prim is None:
        errors.append(f"Pinned primary key {exp_primary} not found in isolated keyring")
        return errors, proof

    proof["primary_key"] = prim
    if prim["validity"] in INVALID_KEY_VALIDITIES:
        errors.append(f"Primary key {exp_primary} has disallowed validity={prim['validity']!r}")
    if "c" not in prim["capabilities"].lower():
        errors.append(
            f"Primary key {exp_primary} lacks certify capability (capabilities={prim['capabilities']!r})"
        )
    active_pub_revs = [
        r for r in prim["revocations"] if r["status"] == "!" and r["sig_class"].startswith("20")
    ]
    if active_pub_revs:
        errors.append(f"Primary key {exp_primary} has a verified revocation certificate (0x20)")

    prim_keyid = prim["key_id"] or exp_primary[-16:]
    if signing_fpr == primary_fpr:
        if "s" not in prim["capabilities"]:
            errors.append(
                f"Direct primary-key signature, but primary key lacks individual signing capability 's' "
                f"(capabilities={prim['capabilities']!r})"
            )
        else:
            proof["signing_mode"] = "direct_primary_key"
            proof["binding_verified"] = len(errors) == 0
            proof["binding_detail"] = (
                "Direct signature by pinned primary key (no separate signing subkey used; "
                "VALIDSIG field 1 signing fingerprint equals field 10 primary fingerprint)."
            )
    else:
        sub = next((s for s in prim["subkeys"] if s["fingerprint"] == signing_fpr), None)
        if sub is None:
            errors.append(
                f"VALIDSIG field 1 signing subkey {signing_fpr} is NOT present under primary key {exp_primary}"
            )
            return errors, proof
        proof["signing_subkey"] = sub
        if sub["validity"] in INVALID_KEY_VALIDITIES:
            errors.append(
                f"Signing subkey {signing_fpr} has disallowed validity={sub['validity']!r}"
            )
        if "s" not in sub["capabilities"]:
            errors.append(
                f"Subkey {signing_fpr} is NOT signing-capable (capabilities={sub['capabilities']!r})"
            )
        active_sub_revs = [
            r for r in sub["revocations"] if r["status"] == "!" and r["sig_class"].startswith("28")
        ]
        if active_sub_revs:
            errors.append(f"Signing subkey {signing_fpr} has a verified revocation signature (0x28)")

        valid_bindings = [
            b
            for b in sub["binding_sigs"]
            if b["status"] == "!"
            and b["sig_class"].startswith("18")
            and b["issuer_key_id"] == prim_keyid
            and (not b["issuer_fpr"] or b["issuer_fpr"] == exp_primary)
        ]
        if not valid_bindings:
            errors.append(
                f"Signing subkey {signing_fpr} lacks a verified 0x18 binding signature from primary key {exp_primary}"
            )
        else:
            proof["signing_mode"] = "bound_signing_subkey"
            proof["binding_verified"] = len(errors) == 0
            proof["binding_detail"] = (
                f"Signature by subkey {signing_fpr} bound to primary key {exp_primary} "
                f"via {len(valid_bindings)} verified 0x18 binding signature(s)."
            )

    return errors, proof


def verify_files(
    keyring_path: Path,
    sig_path: Path,
    data_path: Path,
    expected_primary_fpr: str,
    expected_signing_fpr: str | None = None,
) -> tuple[list[str], dict]:
    with tempfile.TemporaryDirectory(prefix="apex_m44_gpg_") as td:
        os.chmod(td, 0o700)
        env = dict(os.environ, GNUPGHOME=td, LC_ALL="C", TZ="UTC")
        imp = subprocess.run(
            ["gpg", "--batch", "--no-tty", "--import", str(keyring_path)],
            env=env,
            capture_output=True,
            text=True,
        )
        if imp.returncode != 0:
            return [f"gpg --import failed (rc={imp.returncode}): {imp.stderr.strip()}"], {}

        chk = subprocess.run(
            [
                "gpg",
                "--batch",
                "--no-tty",
                "--with-colons",
                "--fingerprint",
                "--fingerprint",
                "--check-sigs",
                expected_primary_fpr,
            ],
            env=env,
            capture_output=True,
            text=True,
        )
        if chk.returncode != 0:
            return [f"gpg --check-sigs failed (rc={chk.returncode}): {chk.stderr.strip()}"], {}

        ver = subprocess.run(
            [
                "gpg",
                "--batch",
                "--no-tty",
                "--status-fd",
                "1",
                "--verify",
                str(sig_path),
                str(data_path),
            ],
            env=env,
            capture_output=True,
            text=True,
        )
        errs, proof = verify_status_and_keyring(
            ver.stdout,
            chk.stdout,
            expected_primary_fpr=expected_primary_fpr,
            expected_signing_fpr=expected_signing_fpr,
        )
        proof["gpg_verify_rc"] = ver.returncode
        proof["gpg_stderr"] = ver.stderr.strip()
        if ver.returncode != 0 and not errs:
            errs.append(f"gpg --verify exited nonzero (rc={ver.returncode})")
        return errs, proof


def run_self_test() -> int:
    prim_fpr = "BE5C23209ACDDACEB20DB0A28C8189F1988C2166"
    prim_kid = "8C8189F1988C2166"
    sub_s_fpr = "111122223333444455556666777788889999AAAA"
    sub_s_kid = "777788889999AAAA"
    sub_e_fpr = "1BE37633B1B7EA3E057CC384955D1898DC24BB87"
    sub_e_kid = "955D1898DC24BB87"
    evil_fpr = "DEADBEEFDEADBEEFDEADBEEFDEADBEEFDEADBEEF"
    evil_kid = "DEADBEEFDEADBEEF"

    base_colons = "\n".join(
        [
            f"pub:-:4096:1:{prim_kid}:1486266212:1871756835::-:::scESC::::::23::0:",
            f"fpr:::::::::{prim_fpr}:",
            "uid:-::::1714076835::HASH1::Daniel Kiper <dkiper@net-space.pl>::::::::::0:",
            f"sig:!::1:{prim_kid}:1714076835::::Daniel Kiper <dkiper@net-space.pl>:13x::{prim_fpr}:::10:",
            f"sub:-:4096:1:{sub_e_kid}:1486266212:1871756818:::::e::::::23:",
            f"fpr:::::::::{sub_e_fpr}:",
            f"sig:!::1:{prim_kid}:1714076818::::Daniel Kiper <dkiper@net-space.pl>:18x::{prim_fpr}:::10:",
            f"sub:-:4096:1:{sub_s_kid}:1700000000:1871756818:::::s::::::23:",
            f"fpr:::::::::{sub_s_fpr}:",
            f"sig:!::1:{prim_kid}:1700000000::::Daniel Kiper <dkiper@net-space.pl>:18x::{prim_fpr}:::10:",
        ]
    )

    def mk_status(sfpr: str, skid: str, pfpr: str, extra: str = "") -> str:
        lines = [
            "[GNUPG:] SIG_ID TestSigId 2026-01-14 1768417353",
            f"[GNUPG:] GOODSIG {skid} Daniel Kiper <dkiper@net-space.pl>",
            f"[GNUPG:] VALIDSIG {sfpr} 2026-01-14 1768417353 0 4 0 1 10 00 {pfpr}",
        ]
        if extra:
            lines.append(extra)
        return "\n".join(lines)

    cases: list[tuple[str, bool, str, str, str | None]] = [
        ("p1_direct_primary_valid", True, mk_status(prim_fpr, prim_kid, prim_fpr), base_colons, "direct_primary_key"),
        ("p2_bound_subkey_valid", True, mk_status(sub_s_fpr, sub_s_kid, prim_fpr), base_colons, "bound_signing_subkey"),
        ("n1_wrong_primary_field10", False, mk_status(prim_fpr, prim_kid, evil_fpr), base_colons, None),
        ("n2_foreign_unbound_subkey_field1", False, mk_status(evil_fpr, evil_kid, prim_fpr), base_colons, None),
        ("n3_encrypt_only_subkey", False, mk_status(sub_e_fpr, sub_e_kid, prim_fpr), base_colons, None),
        (
            "n4_unverified_binding_sig",
            False,
            mk_status(sub_s_fpr, sub_s_kid, prim_fpr),
            base_colons.replace(f"sig:!::1:{prim_kid}:1700000000:", f"sig:?::1:{prim_kid}:1700000000:"),
            None,
        ),
        (
            "n5_revoked_signing_subkey",
            False,
            mk_status(sub_s_fpr, sub_s_kid, prim_fpr),
            base_colons.replace(f"sub:-:4096:1:{sub_s_kid}:", f"sub:r:4096:1:{sub_s_kid}:"),
            None,
        ),
        (
            "n6_expired_key_status",
            False,
            f"[GNUPG:] EXPKEYSIG {prim_kid} Daniel Kiper\n[GNUPG:] VALIDSIG {prim_fpr} 2026-01-14 1768417353 0 4 0 1 10 00 {prim_fpr}",
            base_colons,
            None,
        ),
        (
            "n7_truncated_validsig_missing_field10",
            False,
            f"[GNUPG:] GOODSIG {prim_kid} Daniel Kiper\n[GNUPG:] VALIDSIG {prim_fpr} 2026-01-14 1768417353",
            base_colons,
            None,
        ),
    ]

    passed = 0
    for name, want_ok, st_txt, col_txt, want_mode in cases:
        errs, proof = verify_status_and_keyring(st_txt, col_txt, prim_fpr)
        ok = (len(errs) == 0)
        if ok != want_ok or (want_mode is not None and proof.get("signing_mode") != want_mode):
            sys.stderr.write(
                f"[M44_GPG_SELF_TEST] FAIL {name}: want_ok={want_ok} got_ok={ok} "
                f"want_mode={want_mode} got_mode={proof.get('signing_mode')} errs={errs}\n"
            )
            return 1
        passed += 1

    print(f"[M44_GPG_SELF_TEST] PASS ({passed}/{len(cases)} primary/subkey verification tests passed)")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Verify detached OpenPGP signature & key binding.")
    ap.add_argument("--keyring", type=Path)
    ap.add_argument("--sig", type=Path)
    ap.add_argument("--file", type=Path)
    ap.add_argument("--expected-primary-fpr", default="")
    ap.add_argument("--expected-signing-fpr", default="")
    ap.add_argument("--out-json", type=Path)
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()

    if not (args.keyring and args.sig and args.file and args.expected_primary_fpr):
        sys.stderr.write("[M44_GPG] ERROR: --keyring, --sig, --file, and --expected-primary-fpr are required\n")
        return 2

    errs, proof = verify_files(
        args.keyring,
        args.sig,
        args.file,
        expected_primary_fpr=args.expected_primary_fpr,
        expected_signing_fpr=(args.expected_signing_fpr or None),
    )
    proof["status"] = "PASS" if not errs else "FAIL"
    proof["errors"] = errs
    if args.out_json:
        args.out_json.parent.mkdir(parents=True, exist_ok=True)
        args.out_json.write_text(json.dumps(proof, indent=2) + "\n", encoding="utf-8")

    if errs:
        for e in errs:
            sys.stderr.write(f"[M44_GPG] FAIL: {e}\n")
        return 1

    print(
        f"[M44_GPG] PASS mode={proof['signing_mode']} "
        f"signing_fpr={proof['validsig_signing_fpr_field1']} "
        f"primary_fpr={proof['validsig_primary_fpr_field10']} "
        f"sig_utc={proof['signature_timestamp_utc']}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
