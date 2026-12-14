#ifndef APEX_M44_QUAL_H
#define APEX_M44_QUAL_H

#include "apex_types.h"

/* ============================================================================
 * Apex OS Milestone 44 (M44-08 / M44-09) — Emulated Hardware Qualification
 * MIT-licensed kernel routines invoked from the amd64 serial diagnostic shell:
 *   - M44-08: Realtek RTL8139 (0x10EC:0x8139) PCI DMA wire test via M36 stack
 *   - M44-09: Intel ICH AC'97 (0x8086:0x2415) playback-only PCI DMA test
 * ============================================================================ */

BOOLEAN M44RunNetQual(void);
BOOLEAN M44RunAudioQual(BOOLEAN muted);

#endif /* APEX_M44_QUAL_H */
