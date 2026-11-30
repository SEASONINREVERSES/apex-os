# Project Monolith: Apex — Phase 15D Declarative Export Spec for ws2_32.dll
# Bridges WinSock 2.2 APIs to Apex TCP/IP AFD socket layer

1  stdcall WSAStartup(ulong ptr)
2  stdcall WSACleanup()
3  stdcall WSAGetLastError()
4  stdcall socket(ulong ulong ulong)
5  stdcall bind(handle ptr long)
6  stdcall closesocket(handle)
7  stdcall htons(ulong)
8  stdcall htonl(ulong)

# Selective WinSock2 stubs (auto-logged if invoked by Qt5Network / VLC)
@  stub connect(handle ptr long)
@  stub listen(handle long)
@  stub accept(handle ptr ptr)
@  stub send(handle ptr long long)
@  stub recv(handle ptr long long)
@  stub select(long ptr ptr ptr ptr)
@  stub ioctlsocket(handle long ptr)
@  stub getaddrinfo(str str ptr ptr)
@  stub freeaddrinfo(ptr)
