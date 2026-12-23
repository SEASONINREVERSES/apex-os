# Credits & Acknowledgments

Paragon OS (`https://github.com/SEASONINREVERSES/paragon-os`) is an MIT-licensed AMD64 NT-oriented operating system project that preserves its own independent identity while acknowledging foundational open-source projects, references, and distributed third-party components.

> **Important compliance note:** Credits and acknowledgments in this document do **not** constitute license compliance. Authoritative provenance, revision pins, SHA-256 digests, and distribution obligations for all active, imported, reference-only, deferred, and shelved components live in `third_party/UPSTREAM_MANIFEST.json`, `THIRD_PARTY_LICENSES.md`, and `COPYING.GPL-3.0`.

## Planned Upstream Qt Integration (Deferred to `v0.5.0`)

**Actual upstream Qt libraries and KDE code are NOT included in `v0.4.5`.** They remain deferred to the `v0.5.0` compatibility cycle pending selection of a pinned Qt release, module list, third-party dependency closure, and dynamic-linking distribution model (see `docs/M44_CAPABILITY_MATRIX.md`). Existing internal prototype files (`lib/apex_compat/qt_widgets_m39.c`, frozen from expansion) are not upstream Qt.

In line with the project owner's architectural direction for future upstream Qt adoption (via an Paragon Qt Platform Abstraction plugin, `libqapex`):

> Paragon gratefully acknowledges Qt and its contributors, including The Qt Company, for the cross-platform framework targeted for future integration by this project, and recognizes Qt's foundational role in the KDE ecosystem. This acknowledgment does not imply endorsement or partnership.

When upstream Qt libraries are actually integrated and distributed, exact corresponding license texts (selected from the applicable options for the chosen Qt release and modules—do not assume all modules share identical terms), notices, build provenance, upstream source URLs, and relinking/corresponding-source materials will be added to `THIRD_PARTY_LICENSES.md` and the repository root. KDE code will be listed as a distributed dependency only if actually included.

## Distributed Third-Party Components & Imported Sources

- **GNU GRUB (`2.14`, `GPL-3.0-or-later`)** — Free Software Foundation and the GNU GRUB Project; provides unmodified `i386-pc` BIOS bootloader stages (`COPYING.GPL-3.0`, `THIRD_PARTY_LICENSES.md` §10).
- **ReactOS Project (pinned reference revision `9425bc517909906e8299c99653e2558c618a48bd`)** — Unmodified `drivers/base/null/null.c` (`GPL-2.0-or-later`, David Welch and Alex Ionescu) imported at `third_party/imported/ros-null-drv/null.c` as the M32 driver-foundation proof port (`THIRD_PARTY_LICENSES.md` §6). Selected other ReactOS subsystems were studied strictly as architectural references (not copied and not labeled clean-room; see `third_party/UPSTREAM_MANIFEST.json`).
- **Vim `xxd` (`v9.1.1616`, Vim License)** — Juergen Weigert and the Vim Project; fetched unmodified at build time for `XXD.EXE` (`THIRD_PARTY_LICENSES.md` §3).
- **`zlib` / `minigzip` (`v1.3.2`, zlib License)** — Jean-loup Gailly and Mark Adler; fetched unmodified at build time for `MINIGZIP.EXE` (`THIRD_PARTY_LICENSES.md` §4).
- **`md4c` / `md2html` (`v0.6.0`, MIT License)** — Martin Mitas (`mity/md4c`); fetched unmodified at build time for `MD2HTML.EXE` (`THIRD_PARTY_LICENSES.md` §5).
- **DejaVu Fonts (`Bitstream-Vera` / Arev Fonts License)** — DejaVu Fonts Project; pre-rasterized unmodified into `FONTS.PAK` (`THIRD_PARTY_LICENSES.md` §1).
- **GNOME Adwaita Icon Theme (`LGPL-3.0-only OR CC-BY-SA-3.0`)** — GNOME Project; pre-rasterized unmodified into `ICONS.PAK` (`THIRD_PARTY_LICENSES.md` §2).

## Architectural Reference Projects (Not Distributed)

- **Wine Project** — Referenced for Win32/NT loader, memory, and selective DLL contract studies (`shlwapi.dll`, `version.dll`); **no upstream Wine DLL binaries or source files are shipped in `v0.4.5`** (deferred to `v0.5.0`).
- **Ext2fsd (via ReactOS `drivers/filesystems/ext2/`)** — Matt Wu; audited during M34 and used strictly as an architectural reference (`drivers/fs/ext2.c` is an independent source-informed MIT implementation).
