#!/usr/bin/env bash
# Apex OS M44 (Task D / M44-04) — Checkpoint 1 Stage Extraction & Dual-Canary
# Byte-Ownership Verification using unmodified upstream GNU GRUB 2.14.
#
# Fails hard if grub-bios-setup modifies ANY byte outside LBA 0[0..439] and
# contiguous post-MBR gap sectors LBA 1..embed_end_lba <= 2047 (including
# MBR disk signature/reserved bytes 440..445, partition table 446..509,
# boot signature 510..511, Partition 1, or Partition 2), leaks any canary byte,
# or produces non-deterministic bytes across repeat builds.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

PREFIX="${REPO_ROOT}/third_party/grub-2.14-prefix"
OUT_DIR="${REPO_ROOT}/build/amd64"
EARLY_RESCUE_CFG="${REPO_ROOT}/tools/grub/early_rescue.cfg"
EARLY_INSTALLED_CFG="${REPO_ROOT}/tools/grub/early_installed.cfg"
SOURCE_DATE_EPOCH_VAL="1768417353"

while [ $# -gt 0 ]; do
    case "$1" in
        --prefix)
            PREFIX="$2"
            shift 2
            ;;
        --out-dir)
            OUT_DIR="$2"
            shift 2
            ;;
        --early-rescue-cfg)
            EARLY_RESCUE_CFG="$2"
            shift 2
            ;;
        --early-installed-cfg)
            EARLY_INSTALLED_CFG="$2"
            shift 2
            ;;
        *)
            echo "[M44_STAGES] ERROR: unknown argument: $1" >&2
            exit 2
            ;;
    esac
done

MKIMAGE="${PREFIX}/bin/grub-mkimage"
BIOS_SETUP="${PREFIX}/sbin/grub-bios-setup"
MOD_DIR="${PREFIX}/lib/grub/i386-pc"
VERIFY_REPORT="${PREFIX}/grub_verify_report.json"

for req in "$MKIMAGE" "$BIOS_SETUP" "${MOD_DIR}/boot.img" "${MOD_DIR}/moddep.lst" \
           "$EARLY_RESCUE_CFG" "$EARLY_INSTALLED_CFG" "$VERIFY_REPORT"; do
    if [ ! -e "$req" ]; then
        echo "[M44_STAGES] FAIL: missing required input: ${req}" >&2
        exit 1
    fi
done

mkdir -p "$OUT_DIR"
WORK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/apex_m44_stages.XXXXXX")"
MOUNTED_STAGE_DIRS=()
ATTACHED_LOOPS=()
cleanup() {
    local m l
    for m in "${MOUNTED_STAGE_DIRS[@]}"; do
        sudo -n umount "$m" 2>/dev/null || umount "$m" 2>/dev/null || true
    done
    for l in "${ATTACHED_LOOPS[@]}"; do
        sudo -n losetup -d "$l" 2>/dev/null || losetup -d "$l" 2>/dev/null || true
    done
    rm -rf "$WORK_DIR"
}
trap cleanup EXIT

# Base Design Rev 2 modules + embedded-script modules required because the
# installed ext2 disk intentionally contains no /boot/grub/i386-pc/*.mod directory
# and GRUB 2.14 -c executes in grub_rescue_parse_line() before normal mode.
MODULES=(
    biosdisk
    part_msdos
    ext2
    multiboot
    normal
    serial
    terminal
    configfile
    boot
    echo
    halt
    memdisk
    tar
    test
)

export SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH_VAL}"
export LC_ALL=C
export TZ=UTC

# Build deterministic POSIX ustar memdisk holding early_installed.cfg.
MEMDISK_TAR="${WORK_DIR}/memdisk.tar"
python3 - "$EARLY_INSTALLED_CFG" "$MEMDISK_TAR" "$SOURCE_DATE_EPOCH_VAL" << 'PYEOF'
import io, sys, tarfile
from pathlib import Path

src = Path(sys.argv[1]).read_bytes()
out = Path(sys.argv[2])
mtime = int(sys.argv[3])

with tarfile.open(out, mode="w", format=tarfile.USTAR_FORMAT) as tf:
    ti = tarfile.TarInfo(name="early_installed.cfg")
    ti.size = len(src)
    ti.mtime = mtime
    ti.mode = 0o644
    ti.uid = 0
    ti.gid = 0
    ti.uname = ""
    ti.gname = ""
    tf.addfile(ti, io.BytesIO(src))
PYEOF

GRUB_STAGE_DIR_1="${WORK_DIR}/grub_stage_1"
GRUB_STAGE_DIR_2="${WORK_DIR}/grub_stage_2"
mkdir -p "$GRUB_STAGE_DIR_1" "$GRUB_STAGE_DIR_2"
cp "${MOD_DIR}/boot.img" "${GRUB_STAGE_DIR_1}/boot.img"
cp "${MOD_DIR}/boot.img" "${GRUB_STAGE_DIR_2}/boot.img"

"$MKIMAGE" \
    -O i386-pc \
    -d "$MOD_DIR" \
    -p '(,msdos2)/boot/grub' \
    -c "$EARLY_RESCUE_CFG" \
    -m "$MEMDISK_TAR" \
    -o "${GRUB_STAGE_DIR_1}/core.img" \
    "${MODULES[@]}"

"$MKIMAGE" \
    -O i386-pc \
    -d "$MOD_DIR" \
    -p '(,msdos2)/boot/grub' \
    -c "$EARLY_RESCUE_CFG" \
    -m "$MEMDISK_TAR" \
    -o "${GRUB_STAGE_DIR_2}/core.img" \
    "${MODULES[@]}"

if ! cmp -s "${GRUB_STAGE_DIR_1}/core.img" "${GRUB_STAGE_DIR_2}/core.img"; then
    echo "[M44_STAGES] FAIL: grub-mkimage core.img is NOT byte-deterministic across repeat runs" >&2
    sha256sum "${GRUB_STAGE_DIR_1}/core.img" "${GRUB_STAGE_DIR_2}/core.img" >&2
    exit 1
fi
RAW_CORE_BYTES="$(stat -c%s "${GRUB_STAGE_DIR_1}/core.img")"
echo "[M44_STAGES] grub-mkimage deterministic raw core.img=${RAW_CORE_BYTES} bytes"

REF_A="${WORK_DIR}/ref_a.img"
REF_B="${WORK_DIR}/ref_b.img"
REF_A2="${WORK_DIR}/ref_a2.img"

# Initialize three 292 MiB (598,016 sectors = 306,184,192 bytes) Design Rev 2
# final-layout canary disk images (ref_a=0xA5, ref_b=0x5A, ref_a2=0xA5).
# MBR bytes 440..445 (disk signature + reserved) stay canary-filled!
python3 - "$REF_A" "$REF_B" "$REF_A2" << 'PYEOF'
import struct, sys

TOTAL_SECTORS = 598016  # 292 MiB exact minimum Design Rev 2 disk
SECTOR_SIZE = 512
TOTAL_BYTES = TOTAL_SECTORS * SECTOR_SIZE  # 306,184,192 bytes
CHUNK_BYTES = 4 * 1024 * 1024

def build_mbr_tail() -> bytes:
    # Entry 0: active 0x80, FAT32 LBA 0x0C, start 2048, count 532480 (260 MiB)
    p0 = struct.pack("<BBBBBBBBII", 0x80, 0x20, 0x21, 0x00, 0x0C, 0xFE, 0xFF, 0xFF, 2048, 532480)
    # Entry 1: inactive 0x00, Linux ext2 0x83, start 534528, count 63488 (31 MiB)
    p1 = struct.pack("<BBBBBBBBII", 0x00, 0xFE, 0xFF, 0xFF, 0x83, 0xFE, 0xFF, 0xFF, 534528, 63488)
    p2 = b"\x00" * 16
    p3 = b"\x00" * 16
    return p0 + p1 + p2 + p3 + b"\x55\xAA"

def write_canary_img(path: str, fill_byte: int) -> None:
    chunk = bytes([fill_byte]) * CHUNK_BYTES
    tail = build_mbr_tail()
    first = bytearray(chunk)
    first[446:512] = tail  # bytes 0..445 remain pure canary
    rem = TOTAL_BYTES
    with open(path, "wb") as f:
        n0 = min(rem, CHUNK_BYTES)
        f.write(first[:n0])
        rem -= n0
        while rem > 0:
            n = min(rem, CHUNK_BYTES)
            f.write(chunk if n == CHUNK_BYTES else chunk[:n])
            rem -= n

write_canary_img(sys.argv[1], 0xA5)
write_canary_img(sys.argv[2], 0x5A)
write_canary_img(sys.argv[3], 0xA5)
PYEOF

USED_SUDO="false"
STAGE_RO_LOOP="false"
MKE2FS_BIN="$(command -v mke2fs || echo /sbin/mke2fs)"

# Package each stage dir (boot.img + core.img) into an isolated read-only 4 MiB
# ext2 loopback image mapped as (hd1) so upstream grub-bios-setup's unconditional
# grub_guess_root_devices(--directory) resolves to (hd1) without touching or
# probing host container/overlay root devices (e.g. /dev/mapper/cow-root), while
# keeping the 292 MiB (hd0) canary files 100% pure 0xA5/0x5A before setup.
STAGE_DIR_1_EFF=""; STAGE_LOOP_1=""; STAGE_IMG_1=""
STAGE_DIR_2_EFF=""; STAGE_LOOP_2=""; STAGE_IMG_2=""
prepare_stage_mount_vars() {
    local stage_dir="$1" tag="$2"
    local stage_img="${WORK_DIR}/stage_${tag}.ext2"
    local stage_mnt="${WORK_DIR}/mnt_${tag}"
    mkdir -p "$stage_mnt"
    truncate -s 4M "$stage_img"
    "$MKE2FS_BIN" -q -F -t ext2 -b 1024 -d "$stage_dir" "$stage_img" 4096
    local loop_dev=""
    if command -v sudo >/dev/null 2>&1 && loop_dev="$(sudo -n losetup -f --show -r "$stage_img" 2>/dev/null)"; then
        ATTACHED_LOOPS+=("$loop_dev")
        if sudo -n mount -o ro "$loop_dev" "$stage_mnt" 2>/dev/null; then
            MOUNTED_STAGE_DIRS+=("$stage_mnt")
            STAGE_RO_LOOP="true"
            USED_SUDO="true"
            eval "STAGE_DIR_${tag}_EFF=\$stage_mnt"
            eval "STAGE_LOOP_${tag}=\$loop_dev"
            eval "STAGE_IMG_${tag}=\$stage_img"
            return 0
        fi
    fi
    eval "STAGE_DIR_${tag}_EFF=\$stage_dir"
}
prepare_stage_mount_vars "$GRUB_STAGE_DIR_1" "1"
prepare_stage_mount_vars "$GRUB_STAGE_DIR_2" "2"

run_bios_setup() {
    local img="$1" stage_dir="$2" stage_loop="$3" stage_img="$4" log_file="$5"
    local devmap="${img}.device.map"
    local img_real
    img_real="$(readlink -f "$img")"
    local holder_sha_before=""
    if [ -n "$stage_loop" ]; then
        holder_sha_before="$(sha256sum "$stage_img" | awk '{print $1}')"
        printf '(hd0)\t%s\n(hd1)\t%s\n' "$img_real" "$stage_loop" > "$devmap"
        if [ "$(wc -l < "$devmap")" -ne 2 ]; then
            echo "[M44_STAGES] FAIL: device.map must contain strictly 2 isolated lines (hd0 + ro hd1)" >&2
            exit 1
        fi
        sudo -n "$BIOS_SETUP" \
            --directory="$stage_dir" \
            --device-map="$devmap" \
            --boot-image=boot.img \
            --core-image=core.img \
            --skip-fs-probe \
            -v \
            '(hd0)' >"$log_file" 2>&1 || {
            echo "[M44_STAGES] FAIL: grub-bios-setup failed on ${img}; tail of log:" >&2
            tail -n 60 "$log_file" >&2 || true
            mkdir -p "${OUT_DIR}/m44_grub_checkpoint1"
            cp "$log_file" "${OUT_DIR}/m44_grub_checkpoint1/" 2>/dev/null || true
            exit 1
        }
        sudo -n chown "$(id -u):$(id -g)" "$img_real"
        local holder_sha_after
        holder_sha_after="$(sha256sum "$stage_img" | awk '{print $1}')"
        if [ "$holder_sha_before" != "$holder_sha_after" ]; then
            echo "[M44_STAGES] FAIL: read-only stage holder image mutated during grub-bios-setup!" >&2
            exit 1
        fi
    else
        printf '(hd0)\t%s\n' "$img_real" > "$devmap"
        if [ "$(wc -l < "$devmap")" -ne 1 ]; then
            echo "[M44_STAGES] FAIL: device.map must contain strictly 1 target line" >&2
            exit 1
        fi
        "$BIOS_SETUP" \
            --directory="$stage_dir" \
            --device-map="$devmap" \
            --boot-image=boot.img \
            --core-image=core.img \
            --skip-fs-probe \
            -v \
            '(hd0)' >"$log_file" 2>&1 || {
            echo "[M44_STAGES] FAIL: grub-bios-setup failed (no ro-loop available) on ${img}; diagnostics:" >&2
            df -T /tmp "$OUT_DIR" / >&2 || true
            ls -l /dev/loop-control >&2 || true
            tail -n 60 "$log_file" >&2 || true
            mkdir -p "${OUT_DIR}/m44_grub_checkpoint1"
            cp "$log_file" "${OUT_DIR}/m44_grub_checkpoint1/" 2>/dev/null || true
            exit 1
        }
    fi
}

run_bios_setup "$REF_A" "$STAGE_DIR_1_EFF" "$STAGE_LOOP_1" "$STAGE_IMG_1" "${WORK_DIR}/setup_ref_a.log"
run_bios_setup "$REF_B" "$STAGE_DIR_1_EFF" "$STAGE_LOOP_1" "$STAGE_IMG_1" "${WORK_DIR}/setup_ref_b.log"
run_bios_setup "$REF_A2" "$STAGE_DIR_2_EFF" "$STAGE_LOOP_2" "$STAGE_IMG_2" "${WORK_DIR}/setup_ref_a2.log"
mkdir -p "${OUT_DIR}/m44_grub_checkpoint1"
cp "${WORK_DIR}/setup_ref_a.log" "${OUT_DIR}/m44_grub_checkpoint1/setup_ref_a.log"

# Full 306,184,192-byte dual-canary byte-ownership audit + determinism check + extraction.
python3 - \
    "$REF_A" "$REF_B" "$REF_A2" \
    "$OUT_DIR" "$MOD_DIR" "$VERIFY_REPORT" \
    "$EARLY_RESCUE_CFG" "$EARLY_INSTALLED_CFG" "$MEMDISK_TAR" \
    "${GRUB_STAGE_DIR_1}/core.img" "${GRUB_STAGE_DIR_1}/boot.img" \
    "$USED_SUDO" "$STAGE_RO_LOOP" "$SOURCE_DATE_EPOCH_VAL" \
    "${MODULES[@]}" << 'PYEOF'
import hashlib, json, struct, sys
from pathlib import Path

ref_a_p = Path(sys.argv[1])
ref_b_p = Path(sys.argv[2])
ref_a2_p = Path(sys.argv[3])
out_dir = Path(sys.argv[4])
mod_dir = Path(sys.argv[5])
verify_report = json.loads(Path(sys.argv[6]).read_text(encoding="utf-8"))
early_rescue_p = Path(sys.argv[7])
early_installed_p = Path(sys.argv[8])
memdisk_p = Path(sys.argv[9])
raw_core_p = Path(sys.argv[10])
raw_boot_p = Path(sys.argv[11])
used_sudo = (sys.argv[12] == "true")
stage_ro_loop = (sys.argv[13] == "true")
sde = int(sys.argv[14])
req_modules = sys.argv[15:]

TOTAL_SECTORS = 598016
SECTOR_SIZE = 512
TOTAL_BYTES = TOTAL_SECTORS * SECTOR_SIZE  # 306,184,192
GAP_END_BYTE = 2048 * SECTOR_SIZE          # 1,048,576
PART1_END_BYTE = 534528 * SECTOR_SIZE
CHUNK = 4 * 1024 * 1024

CANARY_A = 0xA5
CANARY_B = 0x5A

def build_mbr_tail() -> bytes:
    p0 = struct.pack("<BBBBBBBBII", 0x80, 0x20, 0x21, 0x00, 0x0C, 0xFE, 0xFF, 0xFF, 2048, 532480)
    p1 = struct.pack("<BBBBBBBBII", 0x00, 0xFE, 0xFF, 0xFF, 0x83, 0xFE, 0xFF, 0xFF, 534528, 63488)
    return p0 + p1 + (b"\x00" * 32) + b"\x55\xAA"

expected_tail = build_mbr_tail()

def fnv1a_32(data: bytes) -> int:
    h = 0x811C9DC5
    for b in data:
        h ^= b
        h = (h * 0x01000193) & 0xFFFFFFFF
    return h

def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()

def to_ranges(sorted_offsets: list[int]) -> list[list[int]]:
    if not sorted_offsets:
        return []
    ranges = []
    start = prev = sorted_offsets[0]
    for off in sorted_offsets[1:]:
        if off == prev + 1:
            prev = off
        else:
            ranges.append([start, prev + 1])  # half-open [start, end)
            start = prev = off
    ranges.append([start, prev + 1])
    return ranges

def add_range(ranges: list[list[int]], start: int, end: int) -> None:
    if start >= end:
        return
    if ranges and ranges[-1][1] == start:
        ranges[-1][1] = end
    else:
        ranges.append([start, end])

violations: list[str] = []
for p in (ref_a_p, ref_b_p, ref_a2_p):
    sz = p.stat().st_size
    if sz != TOTAL_BYTES:
        violations.append(f"{p.name} size mutated: got {sz}, expected {TOTAL_BYTES}")

determinism_diff_bytes = 0
first_determinism_diff = None
canary_bleed_bytes = 0
first_canary_bleed = None

region_changed = {
    "mbr_boot_code_0_440": 0,
    "mbr_disk_sig_reserved_440_446": 0,
    "mbr_partition_table_446_510": 0,
    "mbr_boot_signature_510_512": 0,
    "post_mbr_gap_lba_1_2047": 0,
    "part1_fat32_lba_2048_534527": 0,
    "part2_ext2_lba_534528_598015": 0,
}

written_ranges_gap: list[list[int]] = []
mbr_written_offsets: list[int] = []
mbr_preserved_offsets: list[int] = []
written_gap_sectors: set[int] = set()
outside_sample_offsets: list[int] = []

chunk_a_expect = bytes([CANARY_A]) * CHUNK
chunk_b_expect = bytes([CANARY_B]) * CHUNK

mbr_a = b""
mbr_b = b""
gap_a = bytearray()
gap_b = bytearray()

with open(ref_a_p, "rb") as fa, open(ref_b_p, "rb") as fb, open(ref_a2_p, "rb") as fa2:
    offset = 0
    while offset < TOTAL_BYTES:
        n = min(CHUNK, TOTAL_BYTES - offset)
        da = fa.read(n)
        db = fb.read(n)
        da2 = fa2.read(n)
        if da != da2:
            for i in range(n):
                if da[i] != da2[i]:
                    determinism_diff_bytes += 1
                    if first_determinism_diff is None:
                        first_determinism_diff = offset + i

        if offset == 0:
            mbr_a = da[:512]
            mbr_b = db[:512]
            for i in range(512):
                if i < 446:
                    ca = (da[i] != CANARY_A)
                    cb = (db[i] != CANARY_B)
                else:
                    eb = expected_tail[i - 446]
                    ca = (da[i] != eb)
                    cb = (db[i] != eb)
                touched = ca or cb
                if i < 440:
                    if touched:
                        region_changed["mbr_boot_code_0_440"] += 1
                        mbr_written_offsets.append(i)
                        if da[i] != db[i]:
                            canary_bleed_bytes += 1
                            if first_canary_bleed is None:
                                first_canary_bleed = i
                    else:
                        mbr_preserved_offsets.append(i)
                elif i < 446:
                    if touched:
                        region_changed["mbr_disk_sig_reserved_440_446"] += 1
                        if len(outside_sample_offsets) < 32:
                            outside_sample_offsets.append(i)
                elif i < 510:
                    if touched:
                        region_changed["mbr_partition_table_446_510"] += 1
                        if len(outside_sample_offsets) < 32:
                            outside_sample_offsets.append(i)
                else:
                    if touched:
                        region_changed["mbr_boot_signature_510_512"] += 1
                        if len(outside_sample_offsets) < 32:
                            outside_sample_offsets.append(i)

            # Inspect post-MBR gap LBA 1..2047 (bytes 512..1,048,576)
            gap_a = bytearray(da[SECTOR_SIZE:GAP_END_BYTE])
            gap_b = bytearray(db[SECTOR_SIZE:GAP_END_BYTE])
            run_start = None
            for lba in range(1, 2048):
                s0 = (lba - 1) * SECTOR_SIZE
                s1 = s0 + SECTOR_SIZE
                sa = gap_a[s0:s1]
                sb = gap_b[s0:s1]
                if sa == chunk_a_expect[:SECTOR_SIZE] and sb == chunk_b_expect[:SECTOR_SIZE]:
                    if run_start is not None:
                        add_range(written_ranges_gap, run_start, lba * SECTOR_SIZE)
                        run_start = None
                    continue
                written_gap_sectors.add(lba)
                for j in range(SECTOR_SIZE):
                    g_off = lba * SECTOR_SIZE + j
                    if sa[j] != CANARY_A or sb[j] != CANARY_B:
                        region_changed["post_mbr_gap_lba_1_2047"] += 1
                        if sa[j] != sb[j]:
                            canary_bleed_bytes += 1
                            if first_canary_bleed is None:
                                first_canary_bleed = g_off
                        if run_start is None:
                            run_start = g_off
                    else:
                        if run_start is not None:
                            add_range(written_ranges_gap, run_start, g_off)
                            run_start = None
            if run_start is not None:
                add_range(written_ranges_gap, run_start, GAP_END_BYTE)

            # Remaining portion of first 4 MiB chunk is inside Part 1
            rem_a = da[GAP_END_BYTE:]
            rem_b = db[GAP_END_BYTE:]
            rn = len(rem_a)
            if rem_a != chunk_a_expect[:rn] or rem_b != chunk_b_expect[:rn]:
                for j in range(rn):
                    if rem_a[j] != CANARY_A or rem_b[j] != CANARY_B:
                        region_changed["part1_fat32_lba_2048_534527"] += 1
                        if len(outside_sample_offsets) < 32:
                            outside_sample_offsets.append(GAP_END_BYTE + j)
        else:
            ea = chunk_a_expect if n == CHUNK else chunk_a_expect[:n]
            eb = chunk_b_expect if n == CHUNK else chunk_b_expect[:n]
            if da != ea or db != eb:
                for j in range(n):
                    if da[j] != CANARY_A or db[j] != CANARY_B:
                        g_off = offset + j
                        if g_off < PART1_END_BYTE:
                            region_changed["part1_fat32_lba_2048_534527"] += 1
                        else:
                            region_changed["part2_ext2_lba_534528_598015"] += 1
                        if len(outside_sample_offsets) < 32:
                            outside_sample_offsets.append(g_off)

        offset += n

for forbidden_key in (
    "mbr_disk_sig_reserved_440_446",
    "mbr_partition_table_446_510",
    "mbr_boot_signature_510_512",
    "part1_fat32_lba_2048_534527",
    "part2_ext2_lba_534528_598015",
):
    if region_changed[forbidden_key] != 0:
        violations.append(
            f"Forbidden region {forbidden_key} had {region_changed[forbidden_key]} modified byte(s)"
        )

if determinism_diff_bytes != 0:
    violations.append(
        f"Non-deterministic grub-bios-setup output: {determinism_diff_bytes} differing byte(s) "
        f"(first offset={first_determinism_diff})"
    )

if canary_bleed_bytes != 0:
    violations.append(
        f"Canary bleed inside written offsets: {canary_bleed_bytes} differing byte(s) "
        f"(first offset={first_canary_bleed})"
    )

if not written_gap_sectors:
    violations.append("No sectors written in post-MBR gap LBA 1..2047")
    embed_start_lba = None
    embed_end_lba = None
    contiguous = False
else:
    embed_start_lba = min(written_gap_sectors)
    embed_end_lba = max(written_gap_sectors)
    expected_set = set(range(1, embed_end_lba + 1))
    contiguous = (written_gap_sectors == expected_set)
    if embed_start_lba != 1:
        violations.append(f"Expected embed_start_lba=1, got {embed_start_lba}")
    if embed_end_lba > 2047:
        violations.append(f"embed_end_lba={embed_end_lba} exceeds post-MBR gap limit 2047")
    if not contiguous:
        missing = sorted(expected_set - written_gap_sectors)[:16]
        violations.append(f"Post-MBR gap write is NOT contiguous (missing sample LBAs: {missing})")

mbr_written_ranges = to_ranges(mbr_written_offsets)
mbr_preserved_ranges = to_ranges(mbr_preserved_offsets)

# Extract boot.bin (440 bytes; untouched BPB window 0x03..0x5A zero-filled)
boot_bin = bytearray(440)
for i in mbr_written_offsets:
    boot_bin[i] = mbr_a[i]

# Verify upstream GRUB boot.img header fields at expected PC-BIOS offsets
kernel_sector_le64 = struct.unpack_from("<Q", boot_bin, 0x5C)[0]
boot_drive_byte = boot_bin[0x64]
drive_check_bytes = boot_bin[0x66:0x68].hex()
if kernel_sector_le64 != 1:
    violations.append(f"MBR boot.bin kernel_sector at 0x5C is {kernel_sector_le64}, expected 1")
if boot_drive_byte != 0xFF:
    violations.append(f"MBR boot.bin boot_drive at 0x64 is 0x{boot_drive_byte:02X}, expected 0xFF")

# Expected preserved window in LBA 0[0..439] is GRUB_BOOT_MACHINE_BPB_START..END = [3, 90)
if mbr_preserved_ranges != [[3, 90]]:
    violations.append(
        f"Unexpected preserved MBR ranges inside [0, 440): got {mbr_preserved_ranges}, expected [[3, 90]]"
    )

# Extract contiguous grub_core.img for LBA 1..embed_end_lba (zeroing any untouched tail byte)
core_padded = bytearray()
if embed_start_lba == 1 and embed_end_lba is not None:
    core_len = embed_end_lba * SECTOR_SIZE
    core_padded = bytearray(core_len)
    for i in range(core_len):
        if gap_a[i] != CANARY_A or gap_b[i] != CANARY_B:
            core_padded[i] = gap_a[i]

raw_core_bytes = raw_core_p.read_bytes()
raw_boot_bytes = raw_boot_p.read_bytes()

# Resolve transitive module closure from moddep.lst
moddeps: dict[str, list[str]] = {}
for line in (mod_dir / "moddep.lst").read_text(encoding="utf-8").splitlines():
    line = line.strip()
    if not line or ":" not in line:
        continue
    m, deps = line.split(":", 1)
    moddeps[m.strip()] = [d.strip() for d in deps.split() if d.strip()]

resolved: list[str] = []
visited: set[str] = set()
def visit(mod: str) -> None:
    if mod in visited:
        return
    visited.add(mod)
    for dep in moddeps.get(mod, []):
        visit(dep)
    resolved.append(mod)

for rm in req_modules:
    if rm not in moddeps and not (mod_dir / f"{rm}.mod").is_file():
        violations.append(f"Requested GRUB module missing from prefix: {rm}")
    visit(rm)

ownership = {
    "status": "PASS" if not violations else "FAIL",
    "disk_layout_sectors": TOTAL_SECTORS,
    "disk_layout_bytes": TOTAL_BYTES,
    "sector_size": SECTOR_SIZE,
    "canary_a_hex": f"0x{CANARY_A:02X}",
    "canary_b_hex": f"0x{CANARY_B:02X}",
    "invoked_with_sudo_on_isolated_device_map": used_sudo,
    "stage_holder_isolated_ro_loop": stage_ro_loop,
    "determinism_repeat_core_and_disk_match": (determinism_diff_bytes == 0),
    "determinism_diff_bytes": determinism_diff_bytes,
    "first_determinism_diff_offset": first_determinism_diff,
    "canary_bleed_bytes": canary_bleed_bytes,
    "first_canary_bleed_offset": first_canary_bleed,
    "region_modified_byte_counts": region_changed,
    "outside_allowed_sample_offsets": outside_sample_offsets,
    "mbr_written_byte_ranges_half_open": mbr_written_ranges,
    "mbr_preserved_byte_ranges_half_open": mbr_preserved_ranges,
    "mbr_boot_fields": {
        "kernel_sector_offset_0x5c": kernel_sector_le64,
        "boot_drive_offset_0x64_hex": f"0x{boot_drive_byte:02X}",
        "drive_check_offset_0x66_hex": drive_check_bytes,
    },
    "post_mbr_gap_written_byte_ranges_half_open": written_ranges_gap,
    "embed_start_lba": embed_start_lba,
    "embed_end_lba": embed_end_lba,
    "embed_sector_count": len(written_gap_sectors),
    "embed_contiguous_from_lba1": contiguous,
    "gap_capacity_sectors": 2047,
    "gap_headroom_sectors": (2047 - embed_end_lba) if embed_end_lba is not None else None,
    "raw_grub_mkimage_core_bytes": len(raw_core_bytes),
    "embedded_core_padded_bytes": len(core_padded),
    "reed_solomon_and_pad_overhead_bytes": (len(core_padded) - len(raw_core_bytes)) if core_padded else None,
    "fits_256kib_fat32_single_read": (0 < len(core_padded) <= 262144),
    "violations": violations,
}

own_path = out_dir / "grub_byte_ownership.json"
own_path.write_text(json.dumps(ownership, indent=2) + "\n", encoding="utf-8")

if violations:
    for v in violations:
        sys.stderr.write(f"[M44_STAGES] FAIL: {v}\n")
    sys.exit(1)

boot_out = out_dir / "grub_boot.bin"
core_out = out_dir / "grub_core.img"
boot_out.write_bytes(bytes(boot_bin))
core_out.write_bytes(bytes(core_padded))

stages = {
    "schema_version": "1.0.0",
    "status": "PASS",
    "grub_version": verify_report["grub_version"],
    "license_spdx": verify_report["license_spdx"],
    "modified_upstream_source": False,
    "target": "i386-pc",
    "source_date_epoch": sde,
    "embedded_prefix": "(,msdos2)/boot/grub",
    "requested_modules": req_modules,
    "design_rev2_base_modules": [
        "biosdisk", "part_msdos", "ext2", "multiboot",
        "normal", "serial", "terminal", "configfile",
    ],
    "added_embedded_script_modules": ["boot", "echo", "halt", "memdisk", "tar", "test"],
    "added_modules_rationale": (
        "Installed ext2 partition carries no /boot/grub/i386-pc/*.mod directory, and "
        "GRUB 2.14 executes -c via grub_rescue_parse_line(), so early_rescue.cfg hands off "
        "to normal (memdisk)/early_installed.cfg."
    ),
    "resolved_transitive_modules": resolved,
    "resolved_transitive_module_count": len(resolved),
    "early_rescue_cfg": {
        "repo_path": "tools/grub/early_rescue.cfg",
        "bytes": len(early_rescue_p.read_bytes()),
        "sha256": sha256_hex(early_rescue_p.read_bytes()),
    },
    "early_installed_cfg": {
        "repo_path": "tools/grub/early_installed.cfg",
        "bytes": len(early_installed_p.read_bytes()),
        "sha256": sha256_hex(early_installed_p.read_bytes()),
    },
    "memdisk_tar": {
        "bytes": len(memdisk_p.read_bytes()),
        "sha256": sha256_hex(memdisk_p.read_bytes()),
    },
    "inputs": {
        "upstream_boot_img_bytes": len(raw_boot_bytes),
        "upstream_boot_img_sha256": sha256_hex(raw_boot_bytes),
        "mkimage_core_img_bytes": len(raw_core_bytes),
        "mkimage_core_img_sha256": sha256_hex(raw_core_bytes),
    },
    "artifacts": {
        "grub_boot_bin": {
            "filename": "grub_boot.bin",
            "install_target": "LBA 0 bytes 0..439",
            "bytes": len(boot_bin),
            "sha256": sha256_hex(bytes(boot_bin)),
            "fnv1a_32_hex": f"0x{fnv1a_32(bytes(boot_bin)):08X}",
        },
        "grub_core_img": {
            "filename": "grub_core.img",
            "install_target": f"LBA 1..{embed_end_lba} (tail LBA {embed_end_lba + 1}..2047 zeroed)",
            "embed_start_lba": embed_start_lba,
            "embed_end_lba": embed_end_lba,
            "sectors": embed_end_lba,
            "bytes": len(core_padded),
            "sha256": sha256_hex(bytes(core_padded)),
            "fnv1a_32_hex": f"0x{fnv1a_32(bytes(core_padded)):08X}",
        },
    },
    "byte_ownership": ownership,
    "tarball_and_gpg": {
        "tarball": verify_report["tarball"],
        "signature": verify_report["signature"],
        "pinned_key": verify_report["pinned_key"],
        "signing_mode": verify_report["gpg_verification"]["signing_mode"],
        "validsig_signing_fpr_field1": verify_report["gpg_verification"]["validsig_signing_fpr_field1"],
        "validsig_primary_fpr_field10": verify_report["gpg_verification"]["validsig_primary_fpr_field10"],
        "sig_id": verify_report["gpg_verification"]["sig_id"],
        "goodsig": verify_report["gpg_verification"]["goodsig"],
        "validsig_raw": verify_report["gpg_verification"]["validsig_raw"],
    },
    "build_provenance": verify_report["build_provenance"],
}

stages_path = out_dir / "grub_stages.json"
stages_path.write_text(json.dumps(stages, indent=2) + "\n", encoding="utf-8")

print(
    f"[M44_STAGES] PASS boot_bin=440B (sha256={stages['artifacts']['grub_boot_bin']['sha256'][:16]}...) "
    f"core_img={len(core_padded)}B ({embed_end_lba} sectors, LBA 1..{embed_end_lba}, "
    f"raw={len(raw_core_bytes)}B, headroom={2047 - embed_end_lba} sectors, "
    f"sha256={stages['artifacts']['grub_core_img']['sha256'][:16]}...) "
    f"modules={len(req_modules)} req / {len(resolved)} total det=OK"
)
PYEOF
