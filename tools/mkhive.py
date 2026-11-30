#!/usr/bin/env python3
"""
Host-side Registry Hive Compiler (mkhive) for Project Monolith: Apex.
Compiles declarative .inf key/value manifests into checksummed APXH binary hives.
"""

import struct
import sys
from pathlib import Path

CM_HIVE_SIGNATURE = 0x48585041  # "APXH"
CM_HIVE_VERSION = 1
REG_SZ = 1
REG_BINARY = 3
REG_DWORD = 4


def compute_checksum(data: bytes) -> int:
    total = 0
    for b in data[24:]:
        total = ((total * 33) ^ b) & 0xFFFFFFFF
    return total


def parse_manifest(text: str):
    keys = []
    cur_key = None
    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith(";") or line.startswith("#"):
            continue
        if line.startswith("[") and line.endswith("]"):
            cur_key = {"name": line[1:-1], "values": []}
            keys.append(cur_key)
        elif "=" in line and cur_key is not None:
            vname, vspec = line.split("=", 1)
            vname = vname.strip()
            vspec = vspec.strip()
            if vspec.startswith("DWORD:"):
                val = int(vspec[6:].strip(), 0)
                cur_key["values"].append((vname, REG_DWORD, struct.pack("<I", val)))
            elif vspec.startswith("SZ:"):
                s = vspec[3:].strip()
                if len(s) >= 2 and s[0] == '"' and s[-1] == '"':
                    s = s[1:-1]
                cur_key["values"].append((vname, REG_SZ, s.encode("ascii") + b"\x00"))
            elif vspec.startswith("BIN:"):
                bdata = bytes.fromhex(vspec[4:].strip())
                cur_key["values"].append((vname, REG_BINARY, bdata))
    return keys


def compile_hive(keys) -> bytes:
    header_size = 24
    key_count = len(keys)
    val_count = sum(len(k["values"]) for k in keys)

    key_table_size = key_count * 16
    val_table_size = val_count * 20
    pool_base = header_size + key_table_size + val_table_size

    pool = bytearray()
    key_records = bytearray()
    val_records = bytearray()

    def alloc_pool(raw: bytes) -> tuple[int, int]:
        off = pool_base + len(pool)
        pool.extend(raw)
        while len(pool) & 3:
            pool.append(0)
        return off, len(raw)

    cur_val_idx = 0
    for k in keys:
        k_off, k_len = alloc_pool(k["name"].encode("ascii"))
        key_records.extend(struct.pack("<IIII", k_off, k_len, cur_val_idx, len(k["values"])))
        for vname, vtype, vdata in k["values"]:
            vn_off, vn_len = alloc_pool(vname.encode("ascii"))
            vd_off, vd_len = alloc_pool(vdata)
            val_records.extend(struct.pack("<IIIII", vn_off, vn_len, vtype, vd_off, vd_len))
            cur_val_idx += 1

    total_size = pool_base + len(pool)
    body = key_records + val_records + pool
    temp = struct.pack("<IIIIII", CM_HIVE_SIGNATURE, CM_HIVE_VERSION, key_count, val_count, total_size, 0) + body
    checksum = compute_checksum(temp)
    return struct.pack("<IIIIII", CM_HIVE_SIGNATURE, CM_HIVE_VERSION, key_count, val_count, total_size, checksum) + body


def main() -> None:
    if len(sys.argv) != 3:
        print("Usage: mkhive.py <input.inf> <output.hiv>", file=sys.stderr)
        sys.exit(1)
    src = Path(sys.argv[1]).read_text()
    keys = parse_manifest(src)
    hive = compile_hive(keys)
    out = Path(sys.argv[2])
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(hive)


if __name__ == "__main__":
    main()
