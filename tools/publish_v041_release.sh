#!/usr/bin/env bash
# Apex OS v0.4.1 (AMD64 Developer Preview) — Post-Qualification Tag & Prerelease Publisher
#
# Enforces Milestone 30.1 release gates BEFORE creating tag v0.4.1 or publishing:
#   - M30-T03: Independently verifies that frozen tag i386-freeze-v0.2.38c in the
#              separate preservation repository resolves to commit
#              42b154ea93884e05ad7ede6e60aeb91dc2568467.
#   - M30-T14: Tags the exact qualified commit (never a mutated tree), publishes
#              the exact CI-qualified assets as a GitHub PRERELEASE, re-downloads
#              every asset into a fresh temp directory, and verifies byte-for-byte
#              SHA-256 parity.
#
# Never run automatically in CI. Never silently replaces an existing release asset.
unset BASH_ENV
set -euo pipefail

VERSION="0.4.1"
TAG="v${VERSION}"
EXPECTED_FREEZE_TAG="i386-freeze-v0.2.38c"
EXPECTED_FREEZE_COMMIT="42b154ea93884e05ad7ede6e60aeb91dc2568467"
ARCHIVE_URL="https://github.com/SEASONINREVERSES/apex-os-i386.git"
BUNDLE_DIR=""
QUALIFIED_COMMIT=""
NOTES_FILE="docs/RELEASE_NOTES_v0.4.1.md"
VERIFY_ARCHIVE_ONLY=0
DRY_RUN=0

usage() {
    cat << 'USAGE_EOF'
Usage: bash tools/publish_v041_release.sh [OPTIONS]

Options:
  --verify-archive-only   Run M30-T03 independent verification of apex-os-i386 and exit
  --archive-url URL       Override preservation repository URL
                          (default: https://github.com/SEASONINREVERSES/apex-os-i386.git)
  --bundle-dir DIR        Directory containing downloaded CI-qualified v0.4.1 release assets
                          (apex-os-v0.4.1-amd64.tar.gz, .zip, .iso, -disk-template.img,
                           and apex-os-v0.4.1-SHA256SUMS.txt)
  --commit SHA            Exact full or short SHA of the CI-qualified candidate commit
  --notes FILE            Release notes Markdown file (default: docs/RELEASE_NOTES_v0.4.1.md)
  --dry-run               Verify all gates & print tag/release commands without pushing
  -h, --help              Show this help message
USAGE_EOF
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --verify-archive-only) VERIFY_ARCHIVE_ONLY=1; shift ;;
        --archive-url)         ARCHIVE_URL="$2"; shift 2 ;;
        --bundle-dir)          BUNDLE_DIR="$2"; shift 2 ;;
        --commit)              QUALIFIED_COMMIT="$2"; shift 2 ;;
        --notes)               NOTES_FILE="$2"; shift 2 ;;
        --dry-run)             DRY_RUN=1; shift ;;
        -h|--help)             usage; exit 0 ;;
        *) echo "[PUBLISH ERROR] Unknown option: $1" >&2; exit 2 ;;
    esac
done

verify_i386_archive() {
    echo "[M30-T03] Independently verifying i386 preservation repository: $ARCHIVE_URL"
    local tmpdir
    tmpdir="$(mktemp -d "${TMPDIR:-/tmp}/apex_t03_verify.XXXXXX")"
    trap 'rm -rf "$tmpdir"' RETURN

    local refs
    if ! refs="$(git ls-remote --tags "$ARCHIVE_URL" "refs/tags/${EXPECTED_FREEZE_TAG}" "refs/tags/${EXPECTED_FREEZE_TAG}^{}" 2>&1)"; then
        echo "[M30-T03 FAIL] Preservation repository is inaccessible: $ARCHIVE_URL" >&2
        echo "$refs" >&2
        echo "Run tools/export_i386_preservation_repo.sh first and publish the repository." >&2
        return 1
    fi

    local deref direct resolved
    deref="$(printf '%s\n' "$refs" | awk '$2 == "refs/tags/'"${EXPECTED_FREEZE_TAG}"'^{}" {print $1; exit}')"
    direct="$(printf '%s\n' "$refs" | awk '$2 == "refs/tags/'"${EXPECTED_FREEZE_TAG}"'" {print $1; exit}')"
    resolved="${deref:-$direct}"
    if [ -z "$resolved" ]; then
        echo "[M30-T03 FAIL] Tag ${EXPECTED_FREEZE_TAG} not found in $ARCHIVE_URL" >&2
        return 1
    fi
    if [ "$resolved" != "$EXPECTED_FREEZE_COMMIT" ]; then
        echo "[M30-T03 FAIL] Tag ${EXPECTED_FREEZE_TAG} resolved to $resolved, expected $EXPECTED_FREEZE_COMMIT" >&2
        return 1
    fi

    git clone --quiet --depth 1 --branch "$EXPECTED_FREEZE_TAG" "$ARCHIVE_URL" "${tmpdir}/clone"
    local clone_head
    clone_head="$(git -C "${tmpdir}/clone" rev-parse HEAD)"
    if [ "$clone_head" != "$EXPECTED_FREEZE_COMMIT" ]; then
        echo "[M30-T03 FAIL] Cloned HEAD is $clone_head, expected $EXPECTED_FREEZE_COMMIT" >&2
        return 1
    fi
    echo "[M30-T03 PASS] ${ARCHIVE_URL} tag ${EXPECTED_FREEZE_TAG} -> ${clone_head}"
}

verify_i386_archive
if [ "$VERIFY_ARCHIVE_ONLY" -eq 1 ]; then
    exit 0
fi

if [ -z "$BUNDLE_DIR" ] || [ -z "$QUALIFIED_COMMIT" ]; then
    echo "[PUBLISH ERROR] --bundle-dir and --commit are required for release publication." >&2
    exit 2
fi

if [ ! -d "$BUNDLE_DIR" ]; then
    echo "[PUBLISH ERROR] Bundle directory not found: $BUNDLE_DIR" >&2
    exit 1
fi
if [ ! -f "$NOTES_FILE" ]; then
    echo "[PUBLISH ERROR] Release notes file not found: $NOTES_FILE" >&2
    exit 1
fi

# Verify clean working tree & exact qualified commit
if [ -n "$(git status --porcelain)" ]; then
    echo "[PUBLISH ERROR] Git working tree is not clean. Commit or stash changes first." >&2
    exit 1
fi

HEAD_FULL="$(git rev-parse HEAD)"
WANT_FULL="$(git rev-parse "${QUALIFIED_COMMIT}^{commit}")"
if [ "$HEAD_FULL" != "$WANT_FULL" ]; then
    echo "[PUBLISH ERROR] HEAD (${HEAD_FULL}) does not match --commit (${WANT_FULL})." >&2
    exit 1
fi

VER_FILE="$(tr -d ' \t\r\n' < VERSION)"
if [ "$VER_FILE" != "$VERSION" ]; then
    echo "[PUBLISH ERROR] VERSION is '${VER_FILE}', expected '${VERSION}'." >&2
    exit 1
fi

# Verify all required assets & checksums before tagging
SUMS_FILE="${BUNDLE_DIR}/apex-os-v${VERSION}-SHA256SUMS.txt"
ASSETS=(
    "apex-os-v${VERSION}-amd64.tar.gz"
    "apex-os-v${VERSION}-amd64.zip"
    "apex-os-v${VERSION}-amd64.iso"
    "apex-os-v${VERSION}-disk-template.img"
    "apex-os-v${VERSION}-SHA256SUMS.txt"
)
for a in "${ASSETS[@]}"; do
    if [ ! -f "${BUNDLE_DIR}/${a}" ]; then
        echo "[PUBLISH ERROR] Missing required qualified asset: ${BUNDLE_DIR}/${a}" >&2
        exit 1
    fi
done

echo "[PUBLISH] Verifying local SHA-256 checksums..."
(cd -- "$BUNDLE_DIR" && sha256sum -c "apex-os-v${VERSION}-SHA256SUMS.txt")

# Refuse to overwrite an existing tag or release
if git rev-parse -q --verify "refs/tags/${TAG}" >/dev/null 2>&1; then
    echo "[PUBLISH ERROR] Tag ${TAG} already exists locally. Never silently replace a published tag." >&2
    exit 1
fi
if git ls-remote --tags origin "refs/tags/${TAG}" | grep -q .; then
    echo "[PUBLISH ERROR] Tag ${TAG} already exists on origin. Never silently replace a published tag." >&2
    exit 1
fi

if ! command -v gh >/dev/null 2>&1; then
    echo "[PUBLISH ERROR] GitHub CLI ('gh') is required to publish and verify prerelease assets." >&2
    exit 1
fi

ASSET_PATHS=()
for a in "${ASSETS[@]}"; do
    ASSET_PATHS+=("${BUNDLE_DIR}/${a}")
done

if [ "$DRY_RUN" -eq 1 ]; then
    echo "[PUBLISH DRY-RUN] All gates passed."
    echo "  Would run: git tag -a ${TAG} -m 'Apex OS v${VERSION} (AMD64 Developer Preview)' ${HEAD_FULL}"
    echo "  Would run: git push origin refs/tags/${TAG}"
    echo "  Would run: gh release create ${TAG} --prerelease --title 'Apex OS v${VERSION} (AMD64 Developer Preview)' --notes-file '${NOTES_FILE}' ${ASSET_PATHS[*]}"
    echo "  Would re-download all ${#ASSETS[@]} assets and verify sha256sum -c parity."
    exit 0
fi

git tag -a "$TAG" -m "Apex OS v${VERSION} (AMD64 Developer Preview)" "$HEAD_FULL"
git push origin "refs/tags/${TAG}"

gh release create "$TAG" \
    --prerelease \
    --title "Apex OS v${VERSION} (AMD64 Developer Preview)" \
    --notes-file "$NOTES_FILE" \
    "${ASSET_PATHS[@]}"

# M30-T14: Re-download published assets and verify byte-for-byte SHA-256 parity
DL_DIR="$(mktemp -d "${TMPDIR:-/tmp}/apex_t14_redownload.XXXXXX")"
trap 'rm -rf "$DL_DIR"' EXIT
echo "[M30-T14] Re-downloading published assets from GitHub release ${TAG}..."
gh release download "$TAG" --dir "$DL_DIR"
(cd -- "$DL_DIR" && sha256sum -c "apex-os-v${VERSION}-SHA256SUMS.txt")

for a in "${ASSETS[@]}"; do
    local_sum="$(sha256sum "${BUNDLE_DIR}/${a}" | awk '{print $1}')"
    remote_sum="$(sha256sum "${DL_DIR}/${a}" | awk '{print $1}')"
    if [ "$local_sum" != "$remote_sum" ]; then
        echo "[M30-T14 FAIL] Parity mismatch on ${a}: local=${local_sum} remote=${remote_sum}" >&2
        exit 1
    fi
done

echo "[M30-T14 PASS] Prerelease ${TAG} published at ${HEAD_FULL} with verified SHA-256 parity across ${#ASSETS[@]} assets."
