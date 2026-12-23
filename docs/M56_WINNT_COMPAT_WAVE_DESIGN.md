# Milestone 56: Win NT Binary Compatibility Wave (CSPRNG, BCRYPT, CRYPT32, NTDLL, ADVAPI32)

## Scope
Milestone 56 delivers the cryptographic random-number foundation and core Win32/NT DLL surface required for browser TLS handshakes (M57) and broader Windows NT binary compatibility on Paragon OS (`v0.5.1`).

## Architecture
1. **Kernel CSPRNG Service (`public/include/apex_csprng.h`, `base/ntos/ke/amd64/csprng64.c`)**
   - ChaCha20-based CSPRNG seeded from CPU `RDRAND` (when CPUID leaf 1 ECX bit 30 is set) mixed with `RDTSC`, boot tick count, and kernel pool telemetry.
   - SSDT Table 2 syscalls:
     - `0x2024` `SYSCALL64_CSPRNG_GEN(user_buf, len)` — fills up to 4096 bytes per call.
     - `0x2025` `SYSCALL64_CSPRNG_INFO(user_info)` — returns `{ RdrandAvailable, ReseedCount, BytesGenerated }`.
   - Diagnostic shell command `csprng` prints live entropy source and generation stats.

2. **Ring 3 Compatibility DLLs (`base/subsys/`)**
   - `BCRYPT.DLL` (`bcrypt_pe64.c`): `BCryptGenRandom` (backed by `0x2024`), `BCryptOpenAlgorithmProvider`, `BCryptCloseAlgorithmProvider`, `BCryptGetProperty`, `BCryptCreateHash`, `BCryptHashData`, `BCryptFinishHash`, `BCryptDestroyHash` with FIPS 180-4 SHA-256.
   - `CRYPT32.DLL` (`crypt32_pe64.c`): In-memory certificate store (`CertOpenSystemStoreA/W`, `CertOpenStore`, `CertCloseStore`, `CertCreateCertificateContext`, `CertAddEncodedCertificateToStore`, `CertEnumCertificatesInStore`, `CertDuplicateCertificateContext`, `CertFreeCertificateContext`), Base64 (`CryptBinaryToStringA`, `CryptStringToBinaryA`), and DPAPI session envelope (`CryptProtectData`, `CryptUnprotectData`).
   - `NTDLL.DLL` (`ntdll_pe64.c`): `RtlGetVersion`, `RtlNtStatusToDosError`, `RtlGenRandom`, `RtlZeroMemory`, `RtlMoveMemory`, `RtlCopyMemory`, `RtlInitAnsiString`, `RtlInitUnicodeString`, `NtClose`, `NtQuerySystemInformation`.
   - `ADVAPI32.DLL` (`advapi32_pe64.c`): `SystemFunction036`, `CryptAcquireContextA/W`, `CryptGenRandom`, `CryptReleaseContext`, `GetUserNameA/W`, `RegOpenKeyExA/W`, `RegQueryValueExA/W`, `RegCloseKey`.

## Verification Gates
- Host unit tests (`tools/m56_compat/host_m56_test.c`): RFC 8439 ChaCha20 block test, CSPRNG uniqueness/entropy checks, reseed tracking.
- Live QEMU CI (`.github/workflows/m56-winnt-compat.yml` + `tools/m56_compat/run_m56_qual.py`): builds all 4 DLLs + `M56TEST.EXE`, audits imports with `tools/apex_deps.py`, and verifies `csprng`, `BCryptGenRandom`, FIPS 180-4 SHA-256, `CRYPT32` Base64 + cert store, `NTDLL`, and `ADVAPI32` in live QEMU with zero leaks.
