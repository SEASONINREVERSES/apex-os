# Project Monolith: Apex — Declarative Export Spec for gdi32.dll
# All Qt 5.15 software-raster GDI32 APIs backed by lib/apex_win32/win32_subsys.c

1  stdcall CreateCompatibleDC(handle)
2  stdcall DeleteDC(handle)
3  stdcall CreateDIBSection(handle ptr ulong ptr handle ulong)
4  stdcall SelectObject(handle handle)
5  stdcall DeleteObject(handle)
6  stdcall BitBlt(handle long long long long handle long long ulong)
7  stdcall GetDeviceCaps(handle ulong)
8  stdcall PatBlt(handle long long long long ulong)
9  stdcall TextOutW(handle long long wstr long)
10 stdcall StretchDIBits(handle long long long long long long long long ptr ptr ulong ulong)
11 stdcall CreateSolidBrush(ulong)
12 stdcall GetStockObject(ulong)
13 stdcall SetBkMode(handle ulong)
14 stdcall SetTextColor(handle ulong)
15 stdcall CreateFontIndirectW(ptr)
16 stdcall GetTextMetricsW(handle ptr)
