/*
 * Apex OS Milestone 39 (0.4.10): Standalone PE32+ QWINDOWS.DLL Platform Plugin
 * Original MIT implementation (scoped Apex-native Windows QPA platform plugin
 * ABI v1; zero Linux/POSIX runtime dependencies).
 */
#include <stdint.h>

#define APEX_QT_PLUGIN_ABI_V1 0x00050F01U

static const char g_PluginMeta[] =
    "QTMETADATA!iid=org.qt-project.Qt.QPA.QPlatformIntegrationFactoryInterface.5.3;key=windows;apex=m39";

__declspec(dllexport)
const char *__attribute__((ms_abi)) QtPluginQueryMetadata(void) {
    return g_PluginMeta;
}

__declspec(dllexport)
uint32_t __attribute__((ms_abi)) QWindowsGetAbiVersion(void) {
    return APEX_QT_PLUGIN_ABI_V1;
}

__declspec(dllexport)
uint64_t __attribute__((ms_abi)) QWindowsCreateIntegration(uint32_t requested_abi) {
    if (requested_abi != APEX_QT_PLUGIN_ABI_V1) {
        return 0ULL;
    }
    return 0x5157494E00000001ULL; /* 'QWIN' handle */
}

__declspec(dllexport)
int32_t __attribute__((ms_abi)) QWindowsDestroyIntegration(uint64_t handle) {
    return (handle == 0x5157494E00000001ULL) ? 1 : 0;
}

int32_t __attribute__((ms_abi)) DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst;
    (void)reason;
    (void)reserved;
    return 1;
}
