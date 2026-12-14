#!/usr/bin/env bash
# Apex OS M44 (Task D / M44-04) — Fetch, cryptographically verify, and build
# unmodified upstream GNU GRUB 2.14 (i386-pc BIOS target).
#
# Fail-closed: zero apt/system GRUB binary fallback.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

GRUB_VERSION="2.14"
TARBALL_NAME="grub-${GRUB_VERSION}.tar.xz"
SIG_NAME="${TARBALL_NAME}.sig"
TARBALL_BYTES="7725668"
TARBALL_SHA256="bc8d3c73535b8838d8c8e2654d73edc4e6ae8c8acdb45d5df5dc9a1547446d43"
SIG_BYTES="566"
SIG_SHA256="f933ac49593f3459f6b99fcdd54d2fd05d7dd0e3fe5828c0151e801b92b7404a"
KEY_FILE="${REPO_ROOT}/tools/grub/grub-release-key.asc"
KEY_SHA256="0896264ea737b1021a83e28b86c06cb9d354669fb1e42e4bde6ffdb3b0af175c"
COPYING_FILE="${REPO_ROOT}/COPYING.GPL-3.0"
COPYING_SHA256="8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903"
PRIMARY_FPR="BE5C23209ACDDACEB20DB0A28C8189F1988C2166"
SIGNING_FPR="BE5C23209ACDDACEB20DB0A28C8189F1988C2166"
SOURCE_DATE_EPOCH_VAL="1768417353"

PRIMARY_BASE_URL="https://ftp.gnu.org/gnu/grub"
MIRROR_BASE_URL="https://ftpmirror.gnu.org/gnu/grub"
USER_AGENT="Mozilla/5.0 (compatible; Google-Agent; +https://developers.google.com/crawling/docs/crawlers-fetchers/google-agent)"

PREFIX="${REPO_ROOT}/third_party/grub-2.14-prefix"
CACHE_DIR="${REPO_ROOT}/third_party/grub-2.14-dist"
VERIFY_ONLY=0
RUN_SELF_TEST=0

while [ $# -gt 0 ]; do
    case "$1" in
        --prefix)
            PREFIX="$2"
            shift 2
            ;;
        --cache-dir)
            CACHE_DIR="$2"
            shift 2
            ;;
        --verify-only)
            VERIFY_ONLY=1
            shift
            ;;
        --self-test)
            RUN_SELF_TEST=1
            shift
            ;;
        *)
            echo "[M44_GRUB] ERROR: unknown argument: $1" >&2
            exit 2
            ;;
    esac
done

check_sha256_and_size() {
    local path="$1" exp_sha="$2" exp_bytes="$3" label="$4"
    if [ ! -f "$path" ]; then
        echo "[M44_GRUB] FAIL: missing ${label}: ${path}" >&2
        return 1
    fi
    local got_bytes got_sha
    got_bytes="$(stat -c%s "$path")"
    got_sha="$(sha256sum "$path" | awk '{print $1}')"
    if [ -n "$exp_bytes" ] && [ "$got_bytes" != "$exp_bytes" ]; then
        echo "[M44_GRUB] FAIL: ${label} size mismatch (got=${got_bytes}, expected=${exp_bytes})" >&2
        return 1
    fi
    if [ "$got_sha" != "$exp_sha" ]; then
        echo "[M44_GRUB] FAIL: ${label} SHA-256 mismatch (got=${got_sha}, expected=${exp_sha})" >&2
        return 1
    fi
    return 0
}

if [ "$RUN_SELF_TEST" -eq 1 ]; then
    python3 -B "${REPO_ROOT}/tools/verify_m44_gpg.py" --self-test
    check_sha256_and_size "$KEY_FILE" "$KEY_SHA256" "4256" "grub-release-key.asc"
    check_sha256_and_size "$COPYING_FILE" "$COPYING_SHA256" "35147" "COPYING.GPL-3.0"
    TMP_ST="$(mktemp -d)"
    trap 'rm -rf "$TMP_ST"' EXIT
    printf 'tampered' > "${TMP_ST}/bad.bin"
    if check_sha256_and_size "${TMP_ST}/bad.bin" "$TARBALL_SHA256" "$TARBALL_BYTES" "tampered" 2>/dev/null; then
        echo "[M44_GRUB_SELF_TEST] FAIL: accepted tampered file" >&2
        exit 1
    fi
    echo "[M44_GRUB_SELF_TEST] PASS (key/license pins + tampered-size/hash rejection verified)"
    exit 0
fi

# Always verify repository-pinned key and license text first.
check_sha256_and_size "$KEY_FILE" "$KEY_SHA256" "4256" "grub-release-key.asc"
check_sha256_and_size "$COPYING_FILE" "$COPYING_SHA256" "35147" "COPYING.GPL-3.0"

mkdir -p "$CACHE_DIR"
TARBALL_PATH="${CACHE_DIR}/${TARBALL_NAME}"
SIG_PATH="${CACHE_DIR}/${SIG_NAME}"
DOWNLOAD_SOURCE="cache"

fetch_file() {
    local rel="$1" out="$2" exp_sha="$3" exp_bytes="$4" label="$5"
    if [ -f "$out" ] && check_sha256_and_size "$out" "$exp_sha" "$exp_bytes" "$label" 2>/dev/null; then
        return 0
    fi
    local tmp="${out}.part"
    local base url
    for base in "$PRIMARY_BASE_URL" "$MIRROR_BASE_URL"; do
        url="${base}/${rel}"
        echo "[M44_GRUB] Fetching ${url} ..."
        rm -f "$tmp"
        if curl -fsSL --retry 3 --retry-delay 2 -A "$USER_AGENT" -o "$tmp" "$url"; then
            if check_sha256_and_size "$tmp" "$exp_sha" "$exp_bytes" "$label"; then
                mv -f "$tmp" "$out"
                DOWNLOAD_SOURCE="$base"
                return 0
            fi
        fi
        rm -f "$tmp"
    done
    echo "[M44_GRUB] FAIL: could not fetch verified ${label} from GNU FTP or mirror (no apt fallback)" >&2
    exit 1
}

fetch_file "$TARBALL_NAME" "$TARBALL_PATH" "$TARBALL_SHA256" "$TARBALL_BYTES" "$TARBALL_NAME"
fetch_file "$SIG_NAME" "$SIG_PATH" "$SIG_SHA256" "$SIG_BYTES" "$SIG_NAME"

# Always run fail-closed isolated-GNUPGHOME OpenPGP signature & binding verification.
GPG_PROOF_JSON="${CACHE_DIR}/grub_gpg_proof.json"
python3 -B "${REPO_ROOT}/tools/verify_m44_gpg.py" \
    --keyring "$KEY_FILE" \
    --sig "$SIG_PATH" \
    --file "$TARBALL_PATH" \
    --expected-primary-fpr "$PRIMARY_FPR" \
    --expected-signing-fpr "$SIGNING_FPR" \
    --out-json "$GPG_PROOF_JSON"

if [ "$VERIFY_ONLY" -eq 1 ]; then
    echo "[M44_GRUB] Verify-only complete (tarball=${TARBALL_PATH}, source=${DOWNLOAD_SOURCE})"
    exit 0
fi

STAMP_FILE="${PREFIX}/.m44_grub_${GRUB_VERSION}_stamp"
EXPECTED_STAMP="${GRUB_VERSION}:${TARBALL_SHA256}:i386-pc:ttext-detpath:${SOURCE_DATE_EPOCH_VAL}"
CONFIGURE_FLAGS=(
    "--target=i386"
    "--with-platform=pc"
    "--prefix=${PREFIX}"
    "--disable-efiemu"
    "--disable-grub-mount"
    "--disable-grub-themes"
    "--disable-grub-mkfont"
    "--disable-nls"
    "--disable-werror"
    # Upstream GRUB 2.14 configure check (commit 1a5417f39) selects -Wl,--image-base
    # on GNU ld 2.46, placing ELF32 headers+phdrs (52+2*32=0x74 bytes) at 0x9000 and
    # shifting i386-pc kernel.img entry to 0x9074. Force GRUB's built-in -Wl,-Ttext
    # branch via its autoconf cache variable so grub-2.14.tar.xz stays unmodified.
    "ax_cv_check_ldflags___Wl___image_base_0x400000=no"
)

BUILD_CACHE_HIT="false"
if [ -f "$STAMP_FILE" ] \
   && [ "$(cat "$STAMP_FILE")" = "$EXPECTED_STAMP" ] \
   && [ -x "${PREFIX}/bin/grub-mkimage" ] \
   && [ -x "${PREFIX}/sbin/grub-bios-setup" ] \
   && [ -x "${PREFIX}/bin/grub-mkrescue" ] \
   && [ -f "${PREFIX}/lib/grub/i386-pc/boot.img" ] \
   && [ -f "${PREFIX}/lib/grub/i386-pc/moddep.lst" ]; then
    echo "[M44_GRUB] Using verified cached upstream GRUB ${GRUB_VERSION} prefix at ${PREFIX}"
    BUILD_CACHE_HIT="true"
else
    for tool in gcc ld bison flex gawk make tar xz; do
        if ! command -v "$tool" >/dev/null 2>&1; then
            echo "[M44_GRUB] FAIL: required build tool missing: ${tool} (no apt fallback inside fetch script)" >&2
            exit 1
        fi
    done
    WORK_DIR="${TMPDIR:-/tmp}/apex_grub214_build_deterministic"
    rm -rf "$WORK_DIR"
    mkdir -p "$WORK_DIR"
    trap 'rm -rf "$WORK_DIR"' EXIT
    echo "[M44_GRUB] Extracting unmodified ${TARBALL_NAME} ..."
    tar -xJf "$TARBALL_PATH" -C "$WORK_DIR"
    SRC_DIR="${WORK_DIR}/grub-${GRUB_VERSION}"
    check_sha256_and_size "${SRC_DIR}/COPYING" "$COPYING_SHA256" "35147" "grub-${GRUB_VERSION}/COPYING"

    mkdir -p "${WORK_DIR}/build"
    rm -rf "$PREFIX"
    mkdir -p "$PREFIX"

    export SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH_VAL}"
    export LC_ALL=C
    export TZ=UTC
    echo "[M44_GRUB] Configuring upstream GRUB ${GRUB_VERSION} (--target=i386 --with-platform=pc) ..."
    (
        cd "${WORK_DIR}/build"
        "${SRC_DIR}/configure" "${CONFIGURE_FLAGS[@]}" > "${WORK_DIR}/configure.log" 2>&1
    ) || {
        echo "[M44_GRUB] FAIL: configure failed; tail of configure.log:" >&2
        tail -n 60 "${WORK_DIR}/configure.log" >&2 || true
        exit 1
    }

    NPROC="$(nproc 2>/dev/null || echo 2)"
    echo "[M44_GRUB] Compiling upstream GRUB ${GRUB_VERSION} (-j${NPROC}) ..."
    make -C "${WORK_DIR}/build" -j"${NPROC}" > "${WORK_DIR}/build.log" 2>&1 || {
        echo "[M44_GRUB] FAIL: make failed; tail of build.log:" >&2
        tail -n 80 "${WORK_DIR}/build.log" >&2 || true
        exit 1
    }

    echo "[M44_GRUB] Installing upstream GRUB ${GRUB_VERSION} to ${PREFIX} ..."
    make -C "${WORK_DIR}/build" install > "${WORK_DIR}/install.log" 2>&1 || {
        echo "[M44_GRUB] FAIL: make install failed; tail of install.log:" >&2
        tail -n 60 "${WORK_DIR}/install.log" >&2 || true
        exit 1
    }
    printf '%s\n' "$EXPECTED_STAMP" > "$STAMP_FILE"
fi

python3 - "$PREFIX" "$GPG_PROOF_JSON" "$DOWNLOAD_SOURCE" "$BUILD_CACHE_HIT" "$SOURCE_DATE_EPOCH_VAL" \
    "$TARBALL_NAME" "$TARBALL_BYTES" "$TARBALL_SHA256" "$SIG_NAME" "$SIG_BYTES" "$SIG_SHA256" \
    "$KEY_SHA256" "$COPYING_SHA256" "${CONFIGURE_FLAGS[@]}" << 'PYEOF'
import json, subprocess, sys
from pathlib import Path

prefix = Path(sys.argv[1])
gpg_proof = json.loads(Path(sys.argv[2]).read_text(encoding="utf-8"))
dl_src = sys.argv[3]
cache_hit = (sys.argv[4] == "true")
sde = int(sys.argv[5])
tb_name, tb_bytes, tb_sha = sys.argv[6], int(sys.argv[7]), sys.argv[8]
sig_name, sig_bytes, sig_sha = sys.argv[9], int(sys.argv[10]), sys.argv[11]
key_sha, copying_sha = sys.argv[12], sys.argv[13]
cfg_flags = sys.argv[14:]

def first_line(cmd):
    try:
        out = subprocess.check_output(cmd, stderr=subprocess.STDOUT, text=True)
        return out.splitlines()[0].strip() if out.splitlines() else ""
    except Exception as exc:
        return f"unavailable ({exc})"

report = {
    "grub_version": "2.14",
    "license_spdx": "GPL-3.0-or-later",
    "modified_upstream_source": False,
    "target": "i386",
    "platform": "pc",
    "prefix": str(prefix),
    "build_cache_hit": cache_hit,
    "download_source": dl_src,
    "tarball": {
        "filename": tb_name,
        "canonical_url": f"https://ftp.gnu.org/gnu/grub/{tb_name}",
        "bytes": tb_bytes,
        "sha256": tb_sha,
    },
    "signature": {
        "filename": sig_name,
        "canonical_url": f"https://ftp.gnu.org/gnu/grub/{sig_name}",
        "bytes": sig_bytes,
        "sha256": sig_sha,
    },
    "pinned_key": {
        "repo_path": "tools/grub/grub-release-key.asc",
        "sha256": key_sha,
        "primary_pubkey_packet_tag6_bytes": 525,
        "primary_pubkey_packet_tag6_sha256": "4983dabf5c4802ebcd9b6e81e8627564bb6902fba0bfe5e932a3a143948e4b56",
        "cross_check_sources": [
            "https://ftp.gnu.org/gnu/gnu-keyring.gpg (sha256 4ca09b53f83528ed6b73d2e212f03f659fedc7e16da6369f0ae7b6da5c0acf82; older 2023-02-27 expiry self-sig, identical tag-6 RSA primary key packet)",
            "https://keys.openpgp.org/vks/v1/by-fingerprint/BE5C23209ACDDACEB20DB0A28C8189F1988C2166 (2024-04-25 self-sig extending expiry to 2029-04-24T20:27:15Z, identical tag-6 packet)",
            "https://keyserver.ubuntu.com/pks/lookup?op=get&options=mr&search=0xBE5C23209ACDDACEB20DB0A28C8189F1988C2166 (2024-04-25 self-sig extending expiry to 2029-04-24T20:27:15Z, identical tag-6 packet)",
            "https://gitlab.archlinux.org/archlinux/packaging/packages/grub/-/blob/2-2.14rc1.r54.g29f3131a-2/PKGBUILD?ref_type=tags (validpgpkeys)",
        ],
    },
    "license_file": {
        "repo_path": "COPYING.GPL-3.0",
        "bytes": 35147,
        "sha256": copying_sha,
        "matches_tarball_copying": True,
    },
    "gpg_verification": gpg_proof,
    "build_provenance": {
        "source_date_epoch": sde,
        "configure_flags": cfg_flags,
        "toolchain_versions": {
            "gcc": first_line(["gcc", "--version"]),
            "ld": first_line(["ld", "--version"]),
            "bison": first_line(["bison", "--version"]),
            "flex": first_line(["flex", "--version"]),
            "make": first_line(["make", "--version"]),
            "gpg": first_line(["gpg", "--version"]),
            "grub_mkimage": first_line([str(prefix / "bin" / "grub-mkimage"), "--version"]),
            "grub_bios_setup": first_line([str(prefix / "sbin" / "grub-bios-setup"), "--version"]),
            "grub_mkrescue": first_line([str(prefix / "bin" / "grub-mkrescue"), "--version"]),
        },
    },
}
out = prefix / "grub_verify_report.json"
out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
print(f"[M44_GRUB] Wrote {out}")
PYEOF

echo "[M44_GRUB] PASS: upstream GNU GRUB ${GRUB_VERSION} ready at ${PREFIX}"
