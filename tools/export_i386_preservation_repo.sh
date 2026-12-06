#!/usr/bin/env bash
set -euo pipefail
unset BASH_ENV

# tools/export_i386_preservation_repo.sh
# Create a history-preserving archival Git repository for the deprecated
# standalone Apex OS i386 kernel rooted STRICTLY at annotated tag
# i386-freeze-v0.2.38c (commit 42b154ea93884e05ad7ede6e60aeb91dc2568467).
#
# Usage:
#   bash tools/export_i386_preservation_repo.sh [options]
#
# Options:
#   --out-dir <dir>     Output directory for exported Git repo
#                       (default: ../apex-os-i386)
#   --target <owner/r>  GitHub target slug (default: $APEX_I386_REPO or
#                       SEASONINREVERSES/apex-os-i386)
#   --ref <git-ref>     Source baseline tag/ref (default: i386-freeze-v0.2.38c)
#   --dry-run           Verify baseline, build local archival export in a temp
#                       dir, validate history/tag/metadata, and do NOT push.
#   --push              Push to GitHub (creating via `gh repo create` if absent).
#   --no-archive-doc    Export commit 42b154e verbatim without adding the
#                       ARCHIVAL_NOTICE.md commit on top of main.
#   --help              Show this message.
#
# Note: The frozen tag i386-freeze-v0.2.38c ALWAYS remains pointed verbatim at
# 42b154ea93884e05ad7ede6e60aeb91dc2568467 (zero commit rewriting).

EXPECTED_COMMIT="42b154ea93884e05ad7ede6e60aeb91dc2568467"
REF="i386-freeze-v0.2.38c"
TARGET="${APEX_I386_REPO:-SEASONINREVERSES/apex-os-i386}"
OUT_DIR=""
DRY_RUN=0
DO_PUSH=0
ADD_ARCHIVE_DOC=1
ALLOW_MOCK_COMMIT="${APEX_I386_ALLOW_MOCK_COMMIT:-0}"

while [ "$#" -gt 0 ]; do
    case "$1" in
        --out-dir)         OUT_DIR="$2"; shift 2 ;;
        --target)          TARGET="$2"; shift 2 ;;
        --ref)             REF="$2"; shift 2 ;;
        --dry-run)         DRY_RUN=1; shift ;;
        --push)            DO_PUSH=1; shift ;;
        --no-archive-doc)  ADD_ARCHIVE_DOC=0; shift ;;
        --help|-h)
            sed -n '4,28p' "$0"
            exit 0
            ;;
        *)
            echo "[I386_EXPORT] ERROR: unknown option '$1'" >&2
            exit 2
            ;;
    esac
done

if ! command -v git >/dev/null 2>&1; then
    echo "[I386_EXPORT] ERROR: git is required." >&2
    exit 2
fi

REPO_ROOT="$(git rev-parse --show-toplevel 2>/dev/null || true)"
if [ -z "${REPO_ROOT}" ] || [ ! -f "${REPO_ROOT}/Makefile" ]; then
    echo "[I386_EXPORT] ERROR: run inside the apex-os Git repository." >&2
    exit 2
fi

RESOLVED="$(git -C "${REPO_ROOT}" rev-parse --verify "${REF}^{commit}" 2>/dev/null || true)"
if [ -z "${RESOLVED}" ]; then
    echo "[I386_EXPORT] ERROR: git ref '${REF}' not found. Run 'git fetch --tags' first." >&2
    exit 2
fi

if [ "${ALLOW_MOCK_COMMIT}" != "1" ] && [ "${REF}" = "i386-freeze-v0.2.38c" ] && [ "${RESOLVED}" != "${EXPECTED_COMMIT}" ]; then
    echo "[I386_EXPORT] ERROR: expected ${EXPECTED_COMMIT}, got ${RESOLVED}" >&2
    exit 1
fi

TMP_CLEANUP=""
if [ "${DRY_RUN}" -eq 1 ]; then
    TMP_CLEANUP="$(mktemp -d "${TMPDIR:-/tmp}/apex_i386_export.XXXXXX")"
    OUT_DIR="${TMP_CLEANUP}/apex-os-i386"
    trap 'rm -rf "${TMP_CLEANUP}"' EXIT
else
    if [ -z "${OUT_DIR}" ]; then
        OUT_DIR="$(dirname "${REPO_ROOT}")/apex-os-i386"
    fi
    if [ -e "${OUT_DIR}" ]; then
        echo "[I386_EXPORT] ERROR: output directory already exists: ${OUT_DIR}" >&2
        echo "[I386_EXPORT] Remove it or pass --out-dir <path>." >&2
        exit 2
    fi
fi

ANCESTOR_COUNT="$(git -C "${REPO_ROOT}" rev-list --count "${RESOLVED}")"
echo "[I386_EXPORT] Source repo    : ${REPO_ROOT}"
echo "[I386_EXPORT] Frozen ref     : ${REF}"
echo "[I386_EXPORT] Frozen commit  : ${RESOLVED} (${ANCESTOR_COUNT} commits in ancestry)"
echo "[I386_EXPORT] Target slug    : ${TARGET}"
echo "[I386_EXPORT] Output dir     : ${OUT_DIR}"
echo "[I386_EXPORT] Mode           : $([ "${DRY_RUN}" -eq 1 ] && echo dry-run || echo export)"

# Use a clean git bundle containing ONLY the frozen commit's ancestry + tag
# so zero post-freeze commits from main leak into the archival repository.
BUNDLE_DIR="$(mktemp -d "${TMPDIR:-/tmp}/apex_i386_bundle.XXXXXX")"
cleanup_bundle() {
    rm -rf "${BUNDLE_DIR}"
    if [ -n "${TMP_CLEANUP}" ]; then
        rm -rf "${TMP_CLEANUP}"
    fi
}
trap cleanup_bundle EXIT

BUNDLE_FILE="${BUNDLE_DIR}/i386_freeze.bundle"
if git -C "${REPO_ROOT}" show-ref --tags --verify "refs/tags/${REF}" >/dev/null 2>&1; then
    git -C "${REPO_ROOT}" bundle create "${BUNDLE_FILE}" "refs/tags/${REF}" >/dev/null
    TAG_IN_BUNDLE=1
else
    git -C "${REPO_ROOT}" bundle create "${BUNDLE_FILE}" "${RESOLVED}" >/dev/null
    TAG_IN_BUNDLE=0
fi

mkdir -p "${OUT_DIR}"
git -C "${OUT_DIR}" init -b main >/dev/null 2>&1 || {
    git -C "${OUT_DIR}" init >/dev/null
    git -C "${OUT_DIR}" symbolic-ref HEAD refs/heads/main
}

if [ "${TAG_IN_BUNDLE}" -eq 1 ]; then
    git -C "${OUT_DIR}" fetch "${BUNDLE_FILE}" "refs/tags/${REF}:refs/tags/${REF}" >/dev/null
    git -C "${OUT_DIR}" branch -f i386-frozen "${RESOLVED}" >/dev/null
    git -C "${OUT_DIR}" reset --hard "${RESOLVED}" >/dev/null
else
    git -C "${OUT_DIR}" fetch "${BUNDLE_FILE}" "${RESOLVED}:refs/heads/i386-frozen" >/dev/null
    git -C "${OUT_DIR}" tag -a "${REF}" "${RESOLVED}" -m "Frozen i386 baseline snapshot (${RESOLVED})"
    git -C "${OUT_DIR}" reset --hard "${RESOLVED}" >/dev/null
fi

# Verify exported tag points verbatim to frozen commit with intact history
EXPORT_TAG_SHA="$(git -C "${OUT_DIR}" rev-parse --verify "refs/tags/${REF}^{commit}")"
EXPORT_COUNT="$(git -C "${OUT_DIR}" rev-list --count "refs/tags/${REF}^{commit}")"
if [ "${EXPORT_TAG_SHA}" != "${RESOLVED}" ] || [ "${EXPORT_COUNT}" != "${ANCESTOR_COUNT}" ]; then
    echo "[I386_EXPORT] ERROR: exported tag/history mismatch (${EXPORT_TAG_SHA}, ${EXPORT_COUNT})" >&2
    exit 1
fi

if [ "${ADD_ARCHIVE_DOC}" -eq 1 ]; then
    cat > "${OUT_DIR}/ARCHIVAL_NOTICE.md" << EOF
# Apex OS — Standalone i386 Kernel Preservation Archive

- **Maintenance Status:** **Archival** (frozen reference repository; no new features, no active development).
- **Upstream Active Project (AMD64):** https://github.com/SEASONINREVERSES/apex-os
- **Preserved Frozen Baseline Tag:** \`${REF}\`
- **Preserved Frozen Commit SHA:** \`${RESOLVED}\`
- **Authoritative CI Evidence:** https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952 (Run #69, 17/17 steps succeeded in 2m 57s)
- **License:** Clean-room code is licensed under the MIT License; see \`THIRD_PARTY_LICENSES.md\` at \`${REF}\` for third-party font, icon, and utility attribution.

## Relationship to Later Changes on \`SEASONINREVERSES/apex-os\` (\`main\`)

This preservation repository is rooted **strictly** at the verified frozen snapshot \`${REF}\` (\`${RESOLVED}\`). It intentionally does **not** include later i386-related or shared-code commits made on the main repository's \`main\` branch during Milestones 22–29 (such as banner updates, Option 2 CI gating, or AMD64-only compatibility work). The tag \`${REF}\` inside this repository is bit-for-bit identical to the tag retained in \`SEASONINREVERSES/apex-os\`.

To inspect or build the exact unmodified frozen baseline:

    git checkout ${REF}

## Accepted Changes (Archival Policy)

The \`${REF}\` tag is immutable and will never be rewritten. Because this repository is **archival**, pull requests adding features or chasing AMD64 parity are out of scope. If a future maintainer ever takes over maintenance, only verified security fixes, Ubuntu LTS toolchain reproduction fixes, or factual documentation corrections belong on a new branch/point tag (e.g., \`i386-freeze-v0.2.38c.1\`).

## Reproducible Build & QEMU Boot (Ubuntu x86_64)

Install dependencies:

    sudo apt-get install -y gcc-multilib nasm mtools grub-pc-bin xorriso \\
      qemu-system-x86 python3 python3-pil fonts-dejavu-core

Build the frozen i386 kernel, \`NATIVE.EXE\`, registry hive, and FAT32/TJF images:

    git checkout ${REF}
    make host-tools
    make ARCH=i386 TOOLCHAIN=gcc all

Boot under QEMU (headless PAE+NX profile, matching CI Run #69):

    TOOLCHAIN=gcc bash tools/build_and_boot.sh

Or verify all three CPU profiles (PAE+NX \`pentium3,+nx\`, PAE-no-NX \`pentium3\`, and no-PAE halt \`pentium\`) using \`tools/verify_i386_freeze.sh\` from the main repository.

## Known Non-Blocking Cosmetic Notes at \`42b154e\`

- \`base/ntos/init/main.c:42\` prints the historical \`Auberon-OS v0.2.33\` banner verbatim (preserved untouched for commit integrity).
- \`tools/mkiconpack.py:38\` may emit a Pillow deprecation warning on newer Pillow releases.
EOF
    git -C "${OUT_DIR}" add ARCHIVAL_NOTICE.md
    GIT_AUTHOR_NAME="${GIT_AUTHOR_NAME:-Apex OS Release Automation}" \
    GIT_AUTHOR_EMAIL="${GIT_AUTHOR_EMAIL:-noreply@users.noreply.github.com}" \
    GIT_COMMITTER_NAME="${GIT_COMMITTER_NAME:-Apex OS Release Automation}" \
    GIT_COMMITTER_EMAIL="${GIT_COMMITTER_EMAIL:-noreply@users.noreply.github.com}" \
    git -C "${OUT_DIR}" commit -m "Add ARCHIVAL_NOTICE.md for deprecated i386 preservation repository" >/dev/null
fi

# Double-check frozen tag still resolves verbatim to RESOLVED after optional notice commit
FINAL_TAG_SHA="$(git -C "${OUT_DIR}" rev-parse --verify "refs/tags/${REF}^{commit}")"
if [ "${FINAL_TAG_SHA}" != "${RESOLVED}" ]; then
    echo "[I386_EXPORT] ERROR: tag ${REF} shifted unexpectedly!" >&2
    exit 1
fi

echo "[I386_EXPORT] Verified tag ${REF} -> ${FINAL_TAG_SHA} (${EXPORT_COUNT} ancestry commits, exact match)"
echo "[I386_EXPORT] Verified branch i386-frozen -> $(git -C "${OUT_DIR}" rev-parse i386-frozen)"
echo "[I386_EXPORT] Verified branch main -> $(git -C "${OUT_DIR}" rev-parse main)"

if [ "${DRY_RUN}" -eq 1 ]; then
    echo "[I386_EXPORT] DRY-RUN PASS (no remote modified, temp directory will be cleaned up)."
    exit 0
fi

if [ "${DO_PUSH}" -eq 1 ]; then
    if ! command -v gh >/dev/null 2>&1; then
        echo "[I386_EXPORT] ERROR: GitHub CLI (gh) is required for --push." >&2
        echo "[I386_EXPORT] Manual push commands:" >&2
        echo "  cd ${OUT_DIR}" >&2
        echo "  git remote add origin https://github.com/${TARGET}.git" >&2
        echo "  git push -u origin main i386-frozen refs/tags/${REF}" >&2
        exit 3
    fi
    if ! gh repo view "${TARGET}" >/dev/null 2>&1; then
        echo "[I386_EXPORT] Creating public archival GitHub repository ${TARGET}..."
        gh repo create "${TARGET}" --public \
            --description "Archival preservation of the deprecated standalone Apex OS i386 kernel rooted at i386-freeze-v0.2.38c (42b154e)."
    fi
    git -C "${OUT_DIR}" remote remove origin >/dev/null 2>&1 || true
    git -C "${OUT_DIR}" remote add origin "https://github.com/${TARGET}.git"
    git -C "${OUT_DIR}" push -u origin main i386-frozen "refs/tags/${REF}"
    echo "[I386_EXPORT] PUSH COMPLETE: https://github.com/${TARGET}"
    echo "[I386_EXPORT] Optional: mark read-only on GitHub with:"
    echo "  gh repo archive ${TARGET} --yes"
else
    echo "[I386_EXPORT] LOCAL EXPORT READY at ${OUT_DIR}"
    echo "[I386_EXPORT] To publish to GitHub:"
    echo "  gh repo create ${TARGET} --public --description \"Archival preservation of the deprecated standalone Apex OS i386 kernel rooted at i386-freeze-v0.2.38c (42b154e).\""
    echo "  git -C \"${OUT_DIR}\" remote add origin https://github.com/${TARGET}.git"
    echo "  git -C \"${OUT_DIR}\" push -u origin main i386-frozen refs/tags/${REF}"
    echo "  gh repo archive ${TARGET} --yes"
fi
