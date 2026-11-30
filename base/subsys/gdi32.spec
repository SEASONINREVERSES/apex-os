# Project Monolith: Apex — Phase 15C Declarative Export Spec for gdi32.dll
# Core software-raster surface required by Win32 GUI apps & Qt 5.15 qwindows.dll

1  stdcall CreateCompatibleDC(handle)
2  stdcall DeleteDC(handle)
3  stdcall CreateDIBSection(handle ptr ulong ptr handle ulong)
4  stdcall SelectObject(handle handle)
5  stdcall DeleteObject(handle)
6  stdcall BitBlt(handle long long long long handle long long ulong)
7  stdcall GetDeviceCaps(handle ulong)
8  stdcall PatBlt(handle long long long long ulong)
9  stdcall TextOutW(handle long long wstr long)

# Selective GDI32 stubs (auto-logged if invoked by Qt5 / Wine upper-layer DLLs)
@  stub StretchDIBits(handle long long long long long long long long ptr ptr ulong ulong)
@  stub CreateSolidBrush(ulong)
@  stub GetStockObject(ulong)
@  stub SetBkMode(handle ulong)
@  stub SetTextColor(handle ulong)
@  stub CreateFontIndirectW(ptr)
@  stub GetTextMetricsW(handle ptr)
