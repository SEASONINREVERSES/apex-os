> *Historical archive note (2026-12-13 UTC): exFAT integration was subsequently shelved indefinitely and removed from the active tree in favor of future ext3 per owner decision. This historical milestone record is preserved verbatim.*

# Paragon OS Milestone 40 (`0.4.11`): exFAT Volume Support Design

## 1. M40.0 Pre-Code Gates

1. **Licensing & Patent Check (`M40-T01`):**
   - **Specification Source:** Microsoft exFAT File System Specification (`https://learn.microsoft.com/en-us/windows/win32/fileio/exfat-specification`, published August 2019).
   - **Status:** **`UNRESOLVED`** until the project maintainer personally confirms the patent and distribution posture.
   - **Enforcement:** `EXFAT_LICENSE_GATE_RESOLVED` is set to `0U` in `public/include/apex_exfat.h`. Default production mounts (`ExfatMount(..., FALSE)`) refuse read-write access (`STATUS_MEDIA_WRITE_PROTECTED`) and mount read-only only. CI qualification tests (`M40-T05`–`M40-T10`) explicitly opt into read-write testing via `ExfatMountEx(..., EXFAT_MOUNT_RW_QUAL_TEST)`.
2. **Reference Policy:**
   - Implemented originally in MIT C11 (`public/include/apex_exfat.h`, `drivers/fs/exfat.c`) from the published Microsoft specification.
   - Linux's `fs/exfat/` driver (`GPL-2.0`) was **not read** and **not imported**.
   - Recorded in `third_party/UPSTREAM_MANIFEST.json` (`id: exfat-spec-reference`, `decision: reference`, `license_audit_status: UNRESOLVED`, `imported: false`) and `THIRD_PARTY_LICENSES.md` Section 9.
3. **Storage & VFS Inventory (Zero Forking):**
   - Reuses M34's 64-bit `APEX_BLOCK_DEV` (`public/include/apex_ext2.h`) directly without reopening or modifying `drivers/fs/ext2.c` or `drivers/fs/fat32.c`.
   - Pool-allocates sector/cluster/upcase working buffers (`EXFAT_POOL_TAG = 'AEXF'`) to stay strictly below the 4 KiB kernel stack frame limit (`-Wstack-usage=4096 -Werror`).
4. **Supported Feature Profile (Refuse Unknown/Unsupported):**
   - Supported: `FileSystemName == "EXFAT   "`, `MustBeZero` all zero, `BytesPerSectorShift` in `9..12`, `NumberOfFats == 1`, valid Main Boot Region checksum (`sectors 0..10` vs `sector 11`), valid Allocation Bitmap (`0x81`), valid Up-case Table (`0x82`) with verified 32-bit `TableChecksum`, `NoFatChain` (`0x02`) contiguous files and FAT-chained files, 64-bit `ValidDataLength`/`DataLength` (`> 4 GiB`).
   - Refused: corrupt boot/upcase/entry-set checksums (`STATUS_DATA_ERROR`), truncated volumes (`VolumeLength > BlockDev->SectorCount`), `NumberOfFats != 1` or `TexFAT` (`STATUS_NOT_SUPPORTED`), `VolumeDirty` (`0x0002`) refused for read-write (`STATUS_MEDIA_WRITE_PROTECTED`, allowed read-only).

## 2. On-Disk Operations & Write Safety

- **Read-Only Mount (`M40.1`):** Validates Main Boot Region + checksum, parses root directory metadata entries (`0x81` Allocation Bitmap, `0x82` Up-case Table), loads and checksums the on-disk Up-case Table into a 65536-entry UTF-16LE lookup array, validates directory entry sets (`0x85`/`0xC0`/`0xC1`) with 16-bit `SetChecksum` and `NameHash`, honors `NoFatChain`, and performs UTF-16LE case-insensitive lookups via the on-disk upcase table.
- **Write Path (`M40.2`):** Supports `ExfatFormat`, `ExfatCreateFile`, `ExfatMkdir`, `ExfatWrite` (including extend), `ExfatTruncate`, `ExfatUnlink`, `ExfatRmdir`, and `ExfatRename`.
  - Sets `VolumeDirty` (`0x0002`) in both Main (`0..11`) and Backup (`12..23`) boot regions before the first mutation and clears it only on clean `ExfatSync` / `ExfatUnmount`.
  - Allocates contiguous runs with `NoFatChain` set and automatically materializes FAT chain links and clears `NoFatChain` when an extension becomes non-contiguous.
  - Propagates `STATUS_DISK_FULL` on free-space exhaustion without corrupting existing files or metadata.
- **Documented Limits (`M40.3`):** Updated in `docs/FILESYSTEM_NAMESPACE_POLICY.md` Section 8. exFAT provides **no journaling, no crash safety, no POSIX permissions, no ACLs, no symlinks, and no hard links**.

## 3. Verification Matrix (`M40-T01`–`T12`)

- **Host Suite (`tools/host_m40test.c`):** Exercises `M40-T01`–`T12` with byte-exact pool leak tracking, a sparse 5 GiB virtual block device for `M40-T08` (`> 4 GiB` file at `0x100008000`), and live `mkfs.exfat` + `fsck.exfat -n` cross-verification in CI (`exfatprogs`).
- **Kernel Self-Test (`drivers/fs/m40_selftest.c`):** Runs during `APEX_BOOT_TEST` and via `m40-test`, verifying default RO gate, RW qual mount, UTF-16LE upcase lookup, CRUD, `NoFatChain` -> FAT-chained transition, fault-injected dirty-flag rejection, negative checksum rejection, and zero pool/page leaks.
- **Verifier (`tools/verify_qemu_log.sh`):** Adds `--m40` and `--m40-self-test` (`6/6`), bringing total verifier self-tests to `244/244` (`235/235` auto).
