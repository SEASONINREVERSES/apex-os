# Milestone 57: Browser Bring-Up (Stepping-Stone HTTP/HTML Browser & MPL-2.0 Firefox/UXP Staging)

## Scope
Milestone 57 completes the `v0.5.1` roadmap by delivering:
1. **Tier A — Native Ring 3 Stepping-Stone Browser (`apps/browser/apex_web.c` -> `APEXWEB.EXE`)**:
   - Exercises the entire `v0.5.1` stack end-to-end in a single Ring 3 Win64 PE:
     - Live TCP HTTP/1.1 fetch via `WS2_32.DLL` (M53) over QEMU SLIRP (`net-dhcp` -> `10.0.2.2:18057`).
     - Host-tested URL parser, HTTP response splitter, and HTML/DOM extractor (`apps/browser/html_parser.h`) extracting `<title>`, `<a href="...">` links, and visible text.
     - Writable VFAT LFN browser cache & history persistence (`\APEX\BROWSER\Apex_Web_Cache.html`, M52).
     - Cryptographic cache integrity digest via `BCRYPT.DLL` FIPS 180-4 SHA-256 (M56).
     - Active URL copy/verify via `USER32.DLL` Win32 Clipboard UTF-16 synthesis (M54).
2. **Tier B — Firefox / UXP (Pale Moon / Basilisk) MPL-2.0 Staging & Readiness Audit (`tools/m57_browser/stage_uxp_browser.py`)**:
   - Reserves `\APEX\BROWSER\UXP\` on the 512 MiB release image layout, ships `COPYING.MPL-2.0`, generates `browser_manifest.json`, and runs `tools/apex_deps.py` import audits on staged browser binaries.

## Verification Gates
- Host unit tests (`tools/m57_browser/host_m57_test.c`): URL parsing, HTTP/1.1 status/body parsing, HTML `<title>`/`<a href>`/text extraction under `-Wall -Wextra -Werror`.
- Staging tool self-test (`tools/m57_browser/stage_uxp_browser.py --self-test`).
- Live QEMU SLIRP CI (`.github/workflows/m57-browser-bringup.yml` + `tools/m57_browser/run_m57_qual.py`): live DHCPv4 + live HTTP/1.1 HTML fetch + LFN cache write + `BCRYPT.DLL` SHA-256 + `USER32.DLL` Clipboard + post-run `fsck.fat -n`.
