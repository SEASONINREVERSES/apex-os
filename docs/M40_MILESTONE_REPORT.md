> *Historical archive note (2026-12-13 UTC): exFAT integration was subsequently shelved indefinitely and removed from the active tree in favor of future ext3 per owner decision. This historical milestone record is preserved verbatim.*

# Paragon OS Milestone 40 (`0.4.11`) Report — exFAT Volume Support

## 1. Summary

Milestone 40 (`0.4.11`) implements original MIT C11 **exFAT volume support** (`public/include/apex_exfat.h`, `drivers/fs/exfat.c`, `drivers/fs/m40_selftest.c`, `tools/host_m40test.c`) over M34's existing 64-bit `APEX_BLOCK_DEV` boundary without reopening or modifying M34 `ext2.c` or `fat32.c`.

Because the **M40.0 patent & licensing gate** is currently marked **`UNRESOLVED`** pending maintainer confirmation, `EXFAT_LICENSE_GATE_RESOLVED` defaults to `0U`: production mounts (`ExfatMount(..., FALSE)`) refuse read-write access (`STATUS_MEDIA_WRITE_PROTECTED`) and allow read-only mounting only. The full read-write path is qualified under the explicit test flag `EXFAT_MOUNT_RW_QUAL_TEST` and verified in CI with `mkfs.exfat` and `fsck.exfat -n` (`exfatprogs`).

## 2. Verification Matrix (`M40-T01`–`T12`)

| Test ID | Description | Offline Sandbox | CI Target (`Verify M40`) |
|---|---|---|---|
| `M40-T01` | Spec, license/patent status (`UNRESOLVED`), reference policy recorded | PASS (`host_m40test`, `verify_m31_reuse_controls.py`) | Fast Gate + Nightly |
| `M40-T02` | External `mkfs.exfat` image mounts RO & matches listing | SKIP_OFFLINE (`mkfs.exfat` absent in sandbox) | PASS (`exfatprogs` in CI) |
| `M40-T03` | Corrupt boot/upcase checksums, truncated image, `NumberOfFats=2` refused | PASS (`host_m40test`, `m40_selftest`) | Fast Gate + Nightly |
| `M40-T04` | UTF-16LE & Latin-1 case-insensitive lookup via on-disk upcase table + invalid/reserved names refused | PASS (`host_m40test`, `m40_selftest`) | Fast Gate + Nightly |
| `M40-T05` | Create, write, extend, truncate, delete, rename, mkdir, rmdir | PASS (`host_m40test`, `m40_selftest`) | PASS + `fsck.exfat -n` |
| `M40-T06` | Paragon-written image verified with independent `fsck.exfat -n` | SKIP_OFFLINE (`fsck.exfat` absent in sandbox) | PASS (`exfatprogs` in CI) |
| `M40-T07` | `NoFatChain` contiguous allocation & transition to FAT-chained | PASS (`host_m40test`, `m40_selftest`) | PASS + `fsck.exfat -n` |
| `M40-T08` | >4 GiB file (`4 GiB + 32 KiB`) write/stat/readback on sparse 5 GiB volume | PASS (`host_m40test`) | Fast Gate + Nightly |
| `M40-T09` | Fault-injected dirty volume refused RW, allowed RO | PASS (`host_m40test`, `m40_selftest`) | Fast Gate + Nightly |
| `M40-T10` | Disk-full (`STATUS_DISK_FULL`) leaves volume intact & checkable | PASS (`host_m40test`) | PASS + `fsck.exfat -n` |
| `M40-T11` | Zero regression on existing FAT32 and ext2 (`host_m34test` `56/56`) | PASS (`make host-check`) | Fast Gate + Nightly |
| `M40-T12` | Default production mount is RO while `EXFAT_LICENSE_GATE_RESOLVED == 0` | PASS (`host_m40test`, `m40_selftest`) | Fast Gate + Nightly |

## 3. Provenance & Reuse Decisions

- **exFAT driver (`public/include/apex_exfat.h`, `drivers/fs/exfat.c`, `drivers/fs/m40_selftest.c`):** **Original** (MIT), written from the published Microsoft exFAT specification. Linux `fs/exfat/` (`GPL-2.0`) was **not read** and **not imported**.
- **`third_party/UPSTREAM_MANIFEST.json`:** Added `exfat-spec-reference` (`decision: "reference"`, `license_audit_status: "UNRESOLVED"`, `imported: false`).

## 4. Known Limitations & Open Items

- **Patent / Licensing Gate (`UNRESOLVED`):** Requires explicit maintainer confirmation before flipping `EXFAT_LICENSE_GATE_RESOLVED` from `0U` to `1U` to enable default production RW mounts.
- **Format Limits:** exFAT has no journaling, no crash safety, no POSIX permissions, no ACLs, no symlinks, and no hard links.
- **UTF-16 Surrogates:** Current UTF-8 transcoder covers BMP code points (`U+0001..U+FFFF`); supplementary plane surrogate pairs (`U+10000+`) are rejected cleanly with `STATUS_OBJECT_NAME_INVALID`.
