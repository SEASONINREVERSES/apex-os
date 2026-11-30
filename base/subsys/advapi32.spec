# Project Monolith: Apex — Phase 15D Declarative Export Spec for advapi32.dll
# Bridges Win32 Registry & Security APIs to Apex CM and SRM

1  stdcall RegOpenKeyExW(handle wstr ulong ulong ptr)
2  stdcall RegQueryValueExW(handle wstr ptr ptr ptr ptr)
3  stdcall RegCloseKey(handle)

# Selective ADVAPI32 stubs (auto-logged if invoked by Qt5 / Wine upper-layer DLLs)
@  stub RegCreateKeyExW(handle wstr ulong wstr ulong ulong ptr ptr ptr)
@  stub RegSetValueExW(handle wstr ulong ulong ptr ulong)
@  stub RegEnumKeyExW(handle ulong ptr ptr ptr ptr ptr ptr)
@  stub GetUserNameW(ptr ptr)
@  stub OpenProcessToken(handle ulong ptr)
@  stub GetTokenInformation(handle ulong ptr ulong ptr)
@  stub CryptAcquireContextW(ptr wstr wstr ulong ulong)
@  stub CryptGenRandom(handle ulong ptr)
