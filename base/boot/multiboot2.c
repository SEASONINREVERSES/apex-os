#include "apex_multiboot2.h"

static uint32_t mb2_rd32(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint64_t mb2_rd64(const uint8_t *p) {
    return (uint64_t)mb2_rd32(p) | ((uint64_t)mb2_rd32(p + 4) << 32);
}

static void mb2_zero(void *dst, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    for (size_t i = 0; i < n; ++i) d[i] = 0U;
}

BOOLEAN Mb2ParseInfo(const void *mbi_va, size_t max_bytes, PAPEX_MB2_INFO out_info) {
    if (!mbi_va || !out_info || max_bytes < 16U) return FALSE;
    mb2_zero(out_info, sizeof(*out_info));

    const uint8_t *base = (const uint8_t *)mbi_va;
    uint32_t total_size = mb2_rd32(base);
    if (total_size < 16U || (size_t)total_size > max_bytes) {
        return FALSE;
    }

    out_info->TotalSize = total_size;
    size_t off = 8U; /* Skip total_size (4B) + reserved (4B) */
    uint32_t tag_count = 0U;
    BOOLEAN found_end = FALSE;

    while (off + 8U <= (size_t)total_size) {
        uint32_t ttype = mb2_rd32(base + off);
        uint32_t tsize = mb2_rd32(base + off + 4U);
        if (tsize < 8U || off + (size_t)tsize > (size_t)total_size) {
            return FALSE;
        }
        tag_count++;

        if (ttype == MB2_TAG_TYPE_END) {
            found_end = TRUE;
            break;
        } else if (ttype == MB2_TAG_TYPE_CMDLINE && tsize > 8U) {
            size_t avail = (size_t)(tsize - 8U);
            size_t n = 0U;
            const uint8_t *src = base + off + 8U;
            while (n < avail && n + 1U < sizeof(out_info->Cmdline)) {
                char c = (char)src[n];
                if (c == '\0') break;
                out_info->Cmdline[n++] = c;
            }
            out_info->Cmdline[n] = '\0';
            out_info->HasCmdline = TRUE;
        } else if (ttype == MB2_TAG_TYPE_FRAMEBUFFER && tsize >= 31U) {
            /* Offset 8: addr(u64), 16: pitch(u32), 20: width(u32), 24: height(u32), 28: bpp(u8), 29: type(u8) */
            out_info->FbAddr   = mb2_rd64(base + off + 8U);
            out_info->FbPitch  = mb2_rd32(base + off + 16U);
            out_info->FbWidth  = mb2_rd32(base + off + 20U);
            out_info->FbHeight = mb2_rd32(base + off + 24U);
            out_info->FbBpp    = base[off + 28U];
            out_info->FbType   = base[off + 29U];
            out_info->HasFramebuffer = TRUE;
        } else if (ttype == MB2_TAG_TYPE_EFI64 && tsize >= 16U) {
            out_info->Efi64SystemTable = mb2_rd64(base + off + 8U);
            out_info->HasEfi64 = TRUE;
        } else if (ttype == MB2_TAG_TYPE_ACPI_OLD && tsize >= 28U) {
            /* ACPI 1.0 RSDP (20 bytes) starts at off + 8: Sig(8), Checksum(1), OEMID(6), Rev(1), RsdtAddr(4) */
            const uint8_t *rsdp = base + off + 8U;
            if (!out_info->HasAcpiRsdp) {
                out_info->HasAcpiRsdp = TRUE;
                out_info->AcpiRevision = 1U;
                for (size_t i = 0; i < 6U; ++i) out_info->AcpiOemId[i] = (char)rsdp[9U + i];
                out_info->AcpiOemId[6] = '\0';
                out_info->AcpiRsdtOrXsdtAddr = (uint64_t)mb2_rd32(rsdp + 16U);
            }
        } else if (ttype == MB2_TAG_TYPE_ACPI_NEW && tsize >= 40U) {
            /* ACPI 2.0+ RSDP (36 bytes) starts at off + 8: XsdtAddr(8) at rsdp + 24 */
            const uint8_t *rsdp = base + off + 8U;
            out_info->HasAcpiRsdp = TRUE;
            out_info->AcpiRevision = 2U;
            for (size_t i = 0; i < 6U; ++i) out_info->AcpiOemId[i] = (char)rsdp[9U + i];
            out_info->AcpiOemId[6] = '\0';
            out_info->AcpiRsdtOrXsdtAddr = mb2_rd64(rsdp + 24U);
        }

        size_t adv = ((size_t)tsize + 7U) & ~((size_t)7U);
        if (adv == 0U || off + adv > (size_t)total_size) break;
        off += adv;
    }

    if (!found_end) return FALSE;
    out_info->TagCount = tag_count;
    out_info->Valid = TRUE;
    return TRUE;
}
