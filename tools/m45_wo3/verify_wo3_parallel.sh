#!/usr/bin/env bash
set -euo pipefail

OUT_DIR="${1:-build/amd64/wo3-verify}"
WO3_COMMIT="${2:-efd9ab83dacc6d25e0983d9b02ad78cd4d4edc6d}"
V045_KRNL_SHA="68a62d4912c02fd4c3491bfe6067d87237988e3b8a403ec20a0237ea1e659d20"
NPROC="$(nproc)"

mkdir -p "${OUT_DIR}"
OUT_DIR_ABS="$(cd "${OUT_DIR}" && pwd)"

MAKE_VER="$(make --version | head -n 1)"
echo "[WO3] ${MAKE_VER} | nproc=${NPROC}"

# 1. Verify Make < 4.3 clear-error gate text matches Makefile lines 1-6
python3 - << 'PYEOF'
import subprocess, tempfile
from pathlib import Path
head = "\n".join(Path("Makefile").read_text(encoding="utf-8").splitlines()[:8])
assert "grouped-target" in head and "GNU Make 4.3+" in head, "Makefile missing Make 4.3+ guard"
# Replace $(.FEATURES) with empty variable to verify exact error path and non-zero exit
sim = head.replace("$(.FEATURES)", "$(EMPTY_FEATURES)")
with tempfile.NamedTemporaryFile("w", suffix=".mk", delete=False) as tf:
    tf.write(sim + "\nall:\n\t@true\n")
    mk_path = tf.name
p = subprocess.run(["make", "-f", mk_path, "EMPTY_FEATURES="], capture_output=True, text=True)
assert p.returncode == 2 and "GNU Make 4.3+ is required" in (p.stdout + p.stderr), (p.returncode, p.stdout, p.stderr)
print("[WO3] Make < 4.3 guard error verified:", (p.stdout + p.stderr).strip().splitlines()[0])
PYEOF

# 2. Compare base v0.4.5 commit (60093b9, serial) vs isolated WO 3 commit (efd9ab8, parallel)
BASE_COMMIT="60093b92abcf6358126a61d5dff3648be1cbae73"
BASE_COMMIT_SHA_RESULT="skipped"
WO3_COMMIT_SHA_RESULT="skipped"
if git cat-file -e "${BASE_COMMIT}^{commit}" 2>/dev/null && git cat-file -e "${WO3_COMMIT}^{commit}" 2>/dev/null; then
    WT_DIR="$(mktemp -d -t apex_wo3_wt_XXXXXX)"
    trap 'git worktree remove --force "${WT_DIR}" 2>/dev/null || rm -rf "${WT_DIR}"' EXIT
    git worktree add --detach "${WT_DIR}" "${BASE_COMMIT}" >/dev/null
    (
        cd "${WT_DIR}"
        make ARCH=amd64 build/amd64/apex_krnl64.elf >/dev/null
    )
    BASE_COMMIT_SHA_RESULT="$(sha256sum "${WT_DIR}/build/amd64/apex_krnl64.elf" | awk '{print $1}')"
    (
        cd "${WT_DIR}"
        make clean >/dev/null
        git checkout --detach --quiet "${WO3_COMMIT}"
        make -j"${NPROC}" ARCH=amd64 build/amd64/apex_krnl64.elf >/dev/null
    )
    WO3_COMMIT_SHA_RESULT="$(sha256sum "${WT_DIR}/build/amd64/apex_krnl64.elf" | awk '{print $1}')"
    git worktree remove --force "${WT_DIR}" >/dev/null
    trap - EXIT
    echo "[WO3] Commit ${BASE_COMMIT} (serial)   apex_krnl64.elf sha256=${BASE_COMMIT_SHA_RESULT}"
    echo "[WO3] Commit ${WO3_COMMIT} (parallel) apex_krnl64.elf sha256=${WO3_COMMIT_SHA_RESULT}"
    echo "[WO3] Frozen v0.4.5 (ubuntu-26.04)     apex_krnl64.elf sha256=${V045_KRNL_SHA}"
    test "${WO3_COMMIT_SHA_RESULT}" = "${BASE_COMMIT_SHA_RESULT}"
fi

# 3. Clean parallel AMD64 full build on HEAD (build 1)
make clean >/dev/null
make -j"${NPROC}" ARCH=amd64 all
HEAD_KRNL_SHA1="$(sha256sum build/amd64/apex_krnl64.elf | awk '{print $1}')"
HEAD_KRNL_BYTES1="$(stat -c %s build/amd64/apex_krnl64.elf)"
echo "[WO3] HEAD parallel build #1 apex_krnl64.elf: ${HEAD_KRNL_BYTES1} B sha256=${HEAD_KRNL_SHA1}"

# 4. Deleted-sibling regeneration across grouped multi-output rules
rm -f build/amd64/generated/apex_fonts_data.h
make -j"${NPROC}" ARCH=amd64 build/amd64/generated/apex_fonts_data.h
test -f build/amd64/generated/apex_fonts_data.h && test -f build/amd64/FONTS.PAK

rm -f build/amd64/generated/kernel32.def
make -j"${NPROC}" ARCH=amd64 build/amd64/generated/kernel32.def
test -f build/amd64/generated/kernel32.def && test -f build/amd64/generated/kernel32_stubs.c && test -f build/amd64/generated/kernel32_exports.h

rm -f build/amd64/generated/native_pe64_image.h
make -j"${NPROC}" ARCH=amd64 build/amd64/generated/native_pe64_image.h
test -f build/amd64/generated/native_pe64_image.h && test -f build/amd64/native_hello64.exe
echo "[WO3] Deleted-sibling regeneration PASS (apex_fonts_data.h, kernel32.def, native_pe64_image.h)"

# Re-sync kernel objects after deleted-sibling regeneration before measuring depfile rebuilds
make -j"${NPROC}" ARCH=amd64 build/amd64/apex_krnl64.elf >/dev/null

# 5. Shared-header-triggered consumer rebuild via -MMD -MP depfiles
LDR_OBJ="build/amd64/lib/apex_ldr/ldr.o"
UNREL_OBJ="build/amd64/windows/core/font.o"
test -f "build/amd64/lib/apex_ldr/ldr.d"
LDR_MT0="$(stat -c %Y "${LDR_OBJ}")"
UNREL_MT0="$(stat -c %Y "${UNREL_OBJ}")"
HDR_REF="$(mktemp)"
touch -r public/include/apex_ldr.h "${HDR_REF}"
sleep 1.2
touch public/include/apex_ldr.h
make -j"${NPROC}" ARCH=amd64 build/amd64/apex_krnl64.elf >/dev/null
LDR_MT1="$(stat -c %Y "${LDR_OBJ}")"
UNREL_MT1="$(stat -c %Y "${UNREL_OBJ}")"
touch -r "${HDR_REF}" public/include/apex_ldr.h
rm -f "${HDR_REF}"
echo "[WO3] Header rebuild check: ldr.o ${LDR_MT0}->${LDR_MT1}, font.o ${UNREL_MT0}->${UNREL_MT1}"
test "${LDR_MT1}" -gt "${LDR_MT0}"
test "${UNREL_MT1}" -eq "${UNREL_MT0}"

# 6. Archival i386 kernel smoke build (untouched mkpe32 rule)
make ARCH=i386 build/apex_krnl.elf >/dev/null
I386_SHA="$(sha256sum build/apex_krnl.elf | awk '{print $1}')"
echo "[WO3] Archival i386 build/apex_krnl.elf sha256=${I386_SHA}"

# 7. Clean parallel double-build reproducibility check for HEAD apex_krnl64.elf (build 2)
make clean >/dev/null
make -j"${NPROC}" ARCH=amd64 all >/dev/null
HEAD_KRNL_SHA2="$(sha256sum build/amd64/apex_krnl64.elf | awk '{print $1}')"
echo "[WO3] HEAD parallel build #2 apex_krnl64.elf sha256=${HEAD_KRNL_SHA2}"
test "${HEAD_KRNL_SHA1}" = "${HEAD_KRNL_SHA2}"

DEP_COUNT="$(find build/amd64 -name '*.d' | wc -l)"

mkdir -p "${OUT_DIR_ABS}"
python3 - "${OUT_DIR_ABS}/wo3_report.json" "${MAKE_VER}" "${NPROC}" "${WO3_COMMIT}" "${WO3_COMMIT_SHA_RESULT}" "${BASE_COMMIT_SHA_RESULT}" "${V045_KRNL_SHA}" "$(git rev-parse HEAD)" "${HEAD_KRNL_BYTES1}" "${HEAD_KRNL_SHA1}" "${HEAD_KRNL_SHA2}" "${I386_SHA}" "${DEP_COUNT}" "${LDR_MT0}" "${LDR_MT1}" "${UNREL_MT0}" "${UNREL_MT1}" << 'PYEOF'
import json, sys
out, make_ver, nproc, wo3_c, wo3_sha, base_sha, v045_sha, head_c, kbytes, k1, k2, i386_sha, dcnt, l0, l1, u0, u1 = sys.argv[1:]
doc = {
    "schema": "apex-m45-wo3-report-v1",
    "make_version": make_ver,
    "nproc": int(nproc),
    "make_floor_guard_verified": True,
    "wo3_commit": wo3_c,
    "base_60093b9_serial_kernel_sha256": base_sha,
    "wo3_commit_kernel_sha256": wo3_sha,
    "wo3_matches_base_60093b9_same_runner": (wo3_sha == base_sha),
    "v045_baseline_kernel_sha256": v045_sha,
    "wo3_commit_matches_v045_baseline": (wo3_sha == v045_sha),
    "head_commit": head_c,
    "head_kernel_bytes": int(kbytes),
    "head_kernel_build1_sha256": k1,
    "head_kernel_build2_sha256": k2,
    "head_kernel_reproducible": (k1 == k2),
    "depfile_count": int(dcnt),
    "deleted_sibling_regen": ["apex_fonts_data.h", "kernel32.def", "native_pe64_image.h"],
    "header_touch_rebuild": {
        "touched_header": "public/include/apex_ldr.h",
        "ldr_o_mtime": [int(l0), int(l1)],
        "font_o_mtime": [int(u0), int(u1)],
        "consumer_rebuilt": int(l1) > int(l0),
        "unrelated_untouched": int(u1) == int(u0),
    },
    "i386_kernel_sha256": i386_sha,
    "overall_pass": True,
}
open(out, "w", encoding="utf-8").write(json.dumps(doc, indent=2) + "\n")
print(f"[WO3] PASS -> {out} (depfiles={dcnt})")
PYEOF
