#include "apex_gop_fb.h"

#ifndef APEX_HOST_BUILD
#include "apex_hal.h"
#include "apex_io.h"
#ifdef __x86_64__
#include "arch/amd64/apex_arch64.h"
#define GOP_FB_VA_BASE 0xFFFF900000000000ULL
#endif
#endif

static BOOLEAN  g_GopRegistered = FALSE;
static uint64_t g_GopPhysBase   = 0ULL;
static ULONG    g_GopWidth      = 0U;
static ULONG    g_GopHeight     = 0U;
static ULONG    g_GopPitchBytes = 0U;
static ULONG    g_GopBpp        = 0U;

void GopFbRegisterBootFramebuffer(uint64_t phys_addr, ULONG width, ULONG height, ULONG pitch_bytes, ULONG bpp) {
    g_GopRegistered = FALSE;
    if (phys_addr == 0ULL || bpp != 32U) return;
    if (width < 320U || width > 3840U || height < 200U || height > 2160U) return;
    if (pitch_bytes < width * 4U || pitch_bytes > width * 8U) return;

    g_GopPhysBase   = phys_addr;
    g_GopWidth      = width;
    g_GopHeight     = height;
    g_GopPitchBytes = pitch_bytes;
    g_GopBpp        = bpp;
    g_GopRegistered = TRUE;
}

BOOLEAN GopFbIsAvailable(void) {
    return g_GopRegistered;
}

NTSTATUS GopFbInitialize(PVIDEO_MODE_INFO out_mode) {
    if (!g_GopRegistered || !out_mode) return STATUS_UNSUCCESSFUL;

#if defined(__x86_64__) && !defined(APEX_HOST_BUILD)
    uint64_t fb_bytes = (uint64_t)g_GopPitchBytes * (uint64_t)g_GopHeight;
    uint64_t pages    = (fb_bytes + PAGE_SIZE - 1ULL) >> PAGE_SHIFT;
    if (pages == 0ULL || pages > 8192ULL) return STATUS_INVALID_PARAMETER;

    for (uint64_t i = 0ULL; i < pages; ++i) {
        NTSTATUS st = Mm64MapPage(GOP_FB_VA_BASE + (i << PAGE_SHIFT),
                                  g_GopPhysBase + (i << PAGE_SHIFT),
                                  0x03ULL);
        if (!NT_SUCCESS(st)) return st;
    }

    out_mode->Width          = g_GopWidth;
    out_mode->Height         = g_GopHeight;
    out_mode->PitchBytes     = g_GopPitchBytes;
    out_mode->Bpp            = g_GopBpp;
    out_mode->PhysBase       = g_GopPhysBase;
    out_mode->Framebuffer    = (uint32_t *)(uintptr_t)GOP_FB_VA_BASE;
    out_mode->HardwareBacked = TRUE;
    out_mode->Backend        = VideoBackendUefiGop;

    PDRIVER_OBJECT drv = IoCreateDriver("uefi_gop.sys");
    if (drv) {
        PDEVICE_OBJECT dev = NULL;
        IoCreateDevice(drv, 0, "\\Device\\Video0", DO_DIRECT_IO, &dev);
    }
    return STATUS_SUCCESS;
#else
    out_mode->Width          = g_GopWidth;
    out_mode->Height         = g_GopHeight;
    out_mode->PitchBytes     = g_GopPitchBytes;
    out_mode->Bpp            = g_GopBpp;
    out_mode->PhysBase       = g_GopPhysBase;
    out_mode->Framebuffer    = NULL;
    out_mode->HardwareBacked = TRUE;
    out_mode->Backend        = VideoBackendUefiGop;
    return STATUS_SUCCESS;
#endif
}
