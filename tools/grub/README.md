# Pinned Upstream GNU GRUB 2.14 Verification Assets (Task D / M44-04)

These files pin and verify unmodified upstream **GNU GRUB 2.14** (`GPL-3.0-or-later`; full verbatim license text in repository root `COPYING.GPL-3.0`, copied verbatim from `grub-2.14/COPYING`, `35,147` bytes, SHA-256 `8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903`).

## Upstream Release Tarball & Signature

- **Tarball:** `https://ftp.gnu.org/gnu/grub/grub-2.14.tar.xz` (fallback mirror: `https://ftpmirror.gnu.org/gnu/grub/grub-2.14.tar.xz`)
- **Exact size:** `7,725,668` bytes
- **SHA-256:** `bc8d3c73535b8838d8c8e2654d73edc4e6ae8c8acdb45d5df5dc9a1547446d43`
- **Detached signature:** `https://ftp.gnu.org/gnu/grub/grub-2.14.tar.xz.sig` (`566` bytes, SHA-256 `f933ac49593f3459f6b99fcdd54d2fd05d7dd0e3fe5828c0151e801b92b7404a`)
- **Signature metadata:** OpenPGP v4 binary document signature (`sigclass=0x00`), RSA-4096 (`pk_algo=1`), SHA-512 (`hash_algo=10`), created `2026-01-14T19:02:33Z` (`1768417353`), `SIG_ID BgQxdA4DmCi8Gm92K+lMRVKFs6o`

## Pinned Release Signing Key (`grub-release-key.asc`)

- **File:** `tools/grub/grub-release-key.asc` (`4,256` bytes, minimal ASCII-armored export, SHA-256 `0896264ea737b1021a83e28b86c06cb9d354669fb1e42e4bde6ffdb3b0af175c`)
- **Primary key:** RSA-4096, key ID `8C8189F1988C2166`, fingerprint `BE5C23209ACDDACEB20DB0A28C8189F1988C2166`, created `2017-02-05T03:43:32Z` (`1486266212`), capabilities `[SC]` (`scESC`), expiry extended via self-signature on `2024-04-25T20:27:15Z` (`1714076835`) to `2029-04-24T20:27:15Z` (`1871756835`)
- **UIDs:**
  - `Daniel Kiper <dkiper@net-space.pl>` (primary)
  - `Daniel Kiper <daniel.kiper@oracle.com>`
- **Subkeys:**
  - RSA-4096 encryption-only subkey, key ID `955D1898DC24BB87`, fingerprint `1BE37633B1B7EA3E057CC384955D1898DC24BB87`, created `2017-02-05T03:43:32Z`, capability `[E]` (`e`), expiry extended via `0x18` primary binding self-signature on `2024-04-25T20:26:58Z` (`1714076818`) to `2029-04-24T20:26:58Z` (`1871756818`)
- **Primary vs. signing key relationship:** No separate signing subkey is present or used. `grub-2.14.tar.xz.sig` was signed directly by the pinned primary key: both `VALIDSIG` field 1 (signing key fingerprint) and `VALIDSIG` field 10 (primary key fingerprint) equal `BE5C23209ACDDACEB20DB0A28C8189F1988C2166`. `tools/verify_m44_gpg.py` parses and enforces both fields separately and validates `0x18` subkey binding signatures whenever field 1 differs from field 10.

## Out-of-Band Verification Cross-Checks (Performed 2026-12-12)

1. **GNU Keyring** (`https://ftp.gnu.org/gnu/gnu-keyring.gpg`, `3,894,664` bytes, SHA-256 `4ca09b53f83528ed6b73d2e212f03f659fedc7e16da6369f0ae7b6da5c0acf82`): contains the identical 525-byte OpenPGP tag-6 RSA-4096 primary public key packet (SHA-256 `4983dabf5c4802ebcd9b6e81e8627564bb6902fba0bfe5e932a3a143948e4b56`), carrying the earlier `2023-02-27T12:16:27Z` expiry self-signature.
2. **keys.openpgp.org** (`https://keys.openpgp.org/vks/v1/by-fingerprint/BE5C23209ACDDACEB20DB0A28C8189F1988C2166`): identical 525-byte tag-6 primary public key packet (SHA-256 `4983dabf5c4802ebcd9b6e81e8627564bb6902fba0bfe5e932a3a143948e4b56`), with the `2024-04-25` self-signature extending expiry to `2029-04-24T20:27:15Z`.
3. **Ubuntu Keyserver** (`https://keyserver.ubuntu.com/pks/lookup?op=get&options=mr&search=0xBE5C23209ACDDACEB20DB0A28C8189F1988C2166`): identical 525-byte tag-6 primary public key packet (SHA-256 `4983dabf5c4802ebcd9b6e81e8627564bb6902fba0bfe5e932a3a143948e4b56`), matching expiry extension to `2029-04-24T20:27:15Z`.
4. **Arch Linux `grub` packaging `PKGBUILD`** (`https://gitlab.archlinux.org/archlinux/packaging/packages/grub/-/blob/2-2.14rc1.r54.g29f3131a-2/PKGBUILD?ref_type=tags`): pins `'BE5C23209ACDDACEB20DB0A28C8189F1988C2166'` (`Daniel Kiper <dkiper@net-space.pl>`) in `validpgpkeys`.
5. **Tarball SHA-256 / size cross-checks** (`bc8d3c73...46d43`, `7,725,668` bytes): matches Kali Linux `grub2_2.14.orig.tar.xz` (`https://pkg.kali.org/news/711171/accepted-grub2-214-3kali1-source-into-kali-dev/`) and `rhboot/shim-review` issue #579 (`https://github.com/rhboot/shim-review/issues/579`).

## Embedded Early Config Design Note

In upstream GRUB 2.14 (`grub-core/kern/main.c`), `-p '(,msdos2)/boot/grub'` resolves the BIOS boot drive (`fwdevice`) once via `grub_set_prefix_and_root()`, setting `root=<bootdisk>,msdos2` and `prefix=(<bootdisk>,msdos2)/boot/grub`. Because the `-c` embedded config executes through `grub_rescue_parse_line()` (`grub-core/kern/parser.c`), `early_rescue.cfg` hands straight off to `normal (memdisk)/early_installed.cfg`, packed in a deterministic POSIX ustar memdisk (`SOURCE_DATE_EPOCH=1768417353`). No cross-disk `search` command is used; if `($root)/boot/grub/grub.cfg` is absent, GRUB logs `[GRUB_APEX] ERR_MISSING_CFG root=$root` and executes `halt`.

### Binutils 2.46 `i386-pc` Configure Flag (Unmodified Upstream Source)

On GNU Binutils 2.46, upstream GRUB 2.14's `configure` check (introduced by upstream commit `1a5417f39`) selects `-Wl,--image-base` for `TARGET_IMG_BASE_LDOPT`, which places the 52-byte ELF32 header and two 32-byte program headers (`0x74` bytes) at `0x9000` and shifts `i386-pc/kernel.img`'s entry point to `0x9074` (causing `grub-mkimage` to reject it). `tools/fetch_m44_grub.sh` passes `ax_cv_check_ldflags___Wl___image_base_0x400000=no` to `configure` so upstream selects its own `-Wl,-Ttext` fallback while leaving `grub-2.14.tar.xz` completely unmodified (`modified_upstream_source: false`).
