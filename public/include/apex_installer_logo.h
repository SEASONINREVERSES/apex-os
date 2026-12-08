#ifndef APEX_INSTALLER_LOGO_H
#define APEX_INSTALLER_LOGO_H

#include "apex_types.h"

/* ============================================================================
 * Official Ape X Installer Logo Asset (from 1000427698.jpg)
 * Split green (#10713B) / black (#000000) background with white chimp in
 * glasses & cigarette at desk + bold "Ape X" wordmark (128x128 2-bit RLE).
 * ============================================================================ */

#define APEX_INSTALLER_LOGO_WIDTH   128U
#define APEX_INSTALLER_LOGO_HEIGHT  128U
#define APEX_INSTALLER_LOGO_RLE_LEN 1717U
#define APEX_INSTALLER_LOGO_FNV1A   0x9C3D7EE6U

extern const uint32_t g_ApexInstallerLogoPalette[4];
extern const uint8_t  g_ApexInstallerLogoRle[APEX_INSTALLER_LOGO_RLE_LEN];

typedef void (*APEX_LOGO_PLOT_FN)(void *ctx, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t rgb);

uint32_t ApexInstallerLogoChecksum(void);
uint32_t ApexInstallerLogoRender(int32_t dst_x, int32_t dst_y, uint32_t scale,
                                 APEX_LOGO_PLOT_FN plot_fn, void *ctx);

#endif /* APEX_INSTALLER_LOGO_H */
