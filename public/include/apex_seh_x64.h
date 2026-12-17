#ifndef APEX_SEH_X64_H
#define APEX_SEH_X64_H

#include <stdint.h>
#include <stddef.h>

/* =========================================================================
 * Milestone 47-5: Guest-Usable Windows x64 .pdata & UNWIND_INFO Virtual Unwind
 * Shared between KERNEL32.DLL (base/subsys/kernel32_pe64.c) and host ASan tests.
 * ========================================================================= */

#define APEX_SEH_MAX_TABLES       64U
#define APEX_SEH_MAX_CHAIN_DEPTH  8U

#define APEX_UNW_FLAG_NHANDLER    0x00U
#define APEX_UNW_FLAG_EHANDLER    0x01U
#define APEX_UNW_FLAG_UHANDLER    0x02U
#define APEX_UNW_FLAG_CHAININFO   0x04U

#define APEX_UWOP_PUSH_NONVOL     0U
#define APEX_UWOP_ALLOC_LARGE     1U
#define APEX_UWOP_ALLOC_SMALL     2U
#define APEX_UWOP_SET_FPREG       3U
#define APEX_UWOP_SAVE_NONVOL     4U
#define APEX_UWOP_SAVE_NONVOL_FAR 5U
#define APEX_UWOP_EPILOG          6U
#define APEX_UWOP_SAVE_XMM128     8U
#define APEX_UWOP_SAVE_XMM128_FAR 9U
#define APEX_UWOP_PUSH_MACHFRAME  10U

/* Standard Windows x64 CONTEXT offsets */
#define APEX_CTX64_OFF_CONTEXT_FLAGS 0x30U
#define APEX_CTX64_OFF_EFLAGS        0x44U
#define APEX_CTX64_OFF_RAX           0x78U /* Rax..R15 are 16 contiguous uint64_t slots */
#define APEX_CTX64_OFF_RSP           0x98U
#define APEX_CTX64_OFF_RIP           0xF8U

typedef struct __attribute__((packed)) _APEX_RUNTIME_FUNCTION {
    uint32_t BeginAddress;
    uint32_t EndAddress;
    uint32_t UnwindData;
} APEX_RUNTIME_FUNCTION;

typedef struct _APEX_SEH_TABLE_ENTRY {
    uint64_t                     BaseAddress;
    const APEX_RUNTIME_FUNCTION *Table;
    uint32_t                     EntryCount;
    uint8_t                      InUse;
} APEX_SEH_TABLE_ENTRY;

typedef struct _APEX_SEH_REGISTRY {
    APEX_SEH_TABLE_ENTRY Entries[APEX_SEH_MAX_TABLES];
    uint8_t              MainExeRegistered;
} APEX_SEH_REGISTRY;

static inline int32_t ApexSehAddFunctionTable(APEX_SEH_REGISTRY *reg,
                                              const void *function_table,
                                              uint32_t entry_count,
                                              uint64_t base_address) {
    if (!reg || !function_table || entry_count == 0U || base_address == 0ULL) {
        return 0;
    }
    /* Update existing entry for same base+table if present */
    for (uint32_t i = 0U; i < APEX_SEH_MAX_TABLES; ++i) {
        if (reg->Entries[i].InUse &&
            reg->Entries[i].BaseAddress == base_address &&
            reg->Entries[i].Table == (const APEX_RUNTIME_FUNCTION *)function_table) {
            reg->Entries[i].EntryCount = entry_count;
            return 1;
        }
    }
    for (uint32_t i = 0U; i < APEX_SEH_MAX_TABLES; ++i) {
        if (!reg->Entries[i].InUse) {
            reg->Entries[i].BaseAddress = base_address;
            reg->Entries[i].Table       = (const APEX_RUNTIME_FUNCTION *)function_table;
            reg->Entries[i].EntryCount  = entry_count;
            reg->Entries[i].InUse       = 1U;
            return 1;
        }
    }
    return 0;
}

static inline void ApexSehRemoveFunctionTableByBase(APEX_SEH_REGISTRY *reg, uint64_t base_address) {
    if (!reg || base_address == 0ULL) return;
    for (uint32_t i = 0U; i < APEX_SEH_MAX_TABLES; ++i) {
        if (reg->Entries[i].InUse && reg->Entries[i].BaseAddress == base_address) {
            reg->Entries[i].InUse       = 0U;
            reg->Entries[i].BaseAddress = 0ULL;
            reg->Entries[i].Table       = NULL;
            reg->Entries[i].EntryCount  = 0U;
        }
    }
}

/* Parse PE32+ DataDirectory[3] (.pdata) in-memory and register it */
static inline int32_t ApexSehRegisterPeModule(APEX_SEH_REGISTRY *reg, uint64_t image_base) {
    if (!reg || image_base == 0ULL) return 0;
    const uint8_t *base = (const uint8_t *)(uintptr_t)image_base;
    uint16_t mz = (uint16_t)base[0] | ((uint16_t)base[1] << 8);
    if (mz != 0x5A4DU) return 0;
    uint32_t lfanew = (uint32_t)base[0x3C] |
                      ((uint32_t)base[0x3D] << 8) |
                      ((uint32_t)base[0x3E] << 16) |
                      ((uint32_t)base[0x3F] << 24);
    if (lfanew < 0x40U || lfanew > 0x10000U) return 0;
    const uint8_t *nt = base + lfanew;
    uint32_t sig = (uint32_t)nt[0] | ((uint32_t)nt[1] << 8) |
                   ((uint32_t)nt[2] << 16) | ((uint32_t)nt[3] << 24);
    if (sig != 0x00004550U) return 0;
    const uint8_t *opt = nt + 24U;
    uint16_t magic = (uint16_t)opt[0] | ((uint16_t)opt[1] << 8);
    if (magic != 0x020BU) return 0;
    /* DataDirectory[3] (EXCEPTION) is at opt + 112 + 3*8 = opt + 136 */
    const uint8_t *dd3 = opt + 136U;
    uint32_t pdata_rva = (uint32_t)dd3[0] | ((uint32_t)dd3[1] << 8) |
                         ((uint32_t)dd3[2] << 16) | ((uint32_t)dd3[3] << 24);
    uint32_t pdata_sz  = (uint32_t)dd3[4] | ((uint32_t)dd3[5] << 8) |
                         ((uint32_t)dd3[6] << 16) | ((uint32_t)dd3[7] << 24);
    if (pdata_rva == 0U || pdata_sz < sizeof(APEX_RUNTIME_FUNCTION)) return 0;
    uint32_t count = pdata_sz / (uint32_t)sizeof(APEX_RUNTIME_FUNCTION);
    return ApexSehAddFunctionTable(reg, base + pdata_rva, count, image_base);
}

static inline const APEX_RUNTIME_FUNCTION *ApexSehLookupFunctionEntry(
    const APEX_SEH_REGISTRY *reg,
    uint64_t control_pc,
    uint64_t *out_image_base) {
    if (!reg || !out_image_base) return NULL;
    *out_image_base = 0ULL;

    for (uint32_t t = 0U; t < APEX_SEH_MAX_TABLES; ++t) {
        const APEX_SEH_TABLE_ENTRY *te = &reg->Entries[t];
        if (!te->InUse || !te->Table || te->EntryCount == 0U) continue;
        if (control_pc < te->BaseAddress) continue;
        uint64_t rva64 = control_pc - te->BaseAddress;
        if (rva64 > 0xFFFFFFFFULL) continue;
        uint32_t rva = (uint32_t)rva64;

        /* Binary search sorted .pdata */
        uint32_t lo = 0U, hi = te->EntryCount;
        while (lo < hi) {
            uint32_t mid = lo + ((hi - lo) >> 1);
            uint32_t beg = te->Table[mid].BeginAddress;
            uint32_t end = te->Table[mid].EndAddress;
            if (rva < beg) {
                hi = mid;
            } else if (rva >= end) {
                lo = mid + 1U;
            } else {
                *out_image_base = te->BaseAddress;
                return &te->Table[mid];
            }
        }
    }
    return NULL;
}

static inline void *ApexSehVirtualUnwind(uint32_t handler_type,
                                         uint64_t image_base,
                                         uint64_t control_pc,
                                         const void *function_entry,
                                         void *context_record,
                                         void **handler_data,
                                         uint64_t *establisher_frame,
                                         void *context_pointers) {
    (void)context_pointers;
    if (handler_data) *handler_data = NULL;
    if (establisher_frame) *establisher_frame = 0ULL;
    if (!function_entry || !context_record || image_base == 0ULL) return NULL;

    uint8_t  *ctx      = (uint8_t *)context_record;
    uint64_t *regs     = (uint64_t *)(ctx + APEX_CTX64_OFF_RAX);
    uint64_t *rip_ptr  = (uint64_t *)(ctx + APEX_CTX64_OFF_RIP);

    const APEX_RUNTIME_FUNCTION *rf = (const APEX_RUNTIME_FUNCTION *)function_entry;
    uint32_t chain_depth = 0U;
    uint8_t  first_frame = 1U;
    uint8_t  popped_rip  = 0U;
    void    *handler_fn  = NULL;

    while (rf && chain_depth < APEX_SEH_MAX_CHAIN_DEPTH) {
        const uint8_t *ui = (const uint8_t *)(uintptr_t)(image_base + (uint64_t)rf->UnwindData);
        uint8_t flags      = (uint8_t)((ui[0] >> 3) & 0x1FU);
        uint8_t prolog_sz  = ui[1];
        uint8_t code_cnt   = ui[2];
        uint8_t frame_reg  = (uint8_t)(ui[3] & 0x0FU);
        uint8_t frame_off  = (uint8_t)((ui[3] >> 4) & 0x0FU);

        uint64_t fn_start = image_base + (uint64_t)rf->BeginAddress;
        uint64_t pc_off   = (control_pc >= fn_start) ? (control_pc - fn_start) : 0ULL;
        uint8_t  in_prolog = (first_frame && pc_off < (uint64_t)prolog_sz) ? 1U : 0U;

        if (first_frame && establisher_frame) {
            if (frame_reg != 0U && frame_reg < 16U) {
                *establisher_frame = regs[frame_reg] - (uint64_t)frame_off * 16ULL;
            } else {
                *establisher_frame = regs[4]; /* RSP */
            }
        }

        const uint16_t *codes = (const uint16_t *)(ui + 4U);
        uint32_t idx = 0U;
        while (idx < (uint32_t)code_cnt) {
            uint16_t cw = codes[idx];
            uint8_t  c_off  = (uint8_t)(cw & 0xFFU);
            uint8_t  op     = (uint8_t)((cw >> 8) & 0x0FU);
            uint8_t  info   = (uint8_t)((cw >> 12) & 0x0FU);

            uint32_t slots = 1U;
            if (op == APEX_UWOP_ALLOC_LARGE) {
                slots = (info == 0U) ? 2U : 3U;
            } else if (op == APEX_UWOP_SAVE_NONVOL || op == APEX_UWOP_SAVE_XMM128) {
                slots = 2U;
            } else if (op == APEX_UWOP_SAVE_NONVOL_FAR || op == APEX_UWOP_SAVE_XMM128_FAR) {
                slots = 3U;
            }

            if (idx + slots > (uint32_t)code_cnt) break;

            if (!in_prolog || (uint64_t)c_off <= pc_off) {
                switch (op) {
                    case APEX_UWOP_PUSH_NONVOL: {
                        uint64_t val = *(const uint64_t *)(uintptr_t)regs[4];
                        regs[info] = val;
                        regs[4] += 8ULL;
                        break;
                    }
                    case APEX_UWOP_ALLOC_LARGE: {
                        if (info == 0U) {
                            regs[4] += (uint64_t)codes[idx + 1U] * 8ULL;
                        } else {
                            uint32_t sz = (uint32_t)codes[idx + 1U] | ((uint32_t)codes[idx + 2U] << 16);
                            regs[4] += (uint64_t)sz;
                        }
                        break;
                    }
                    case APEX_UWOP_ALLOC_SMALL: {
                        regs[4] += (uint64_t)(info * 8U + 8U);
                        break;
                    }
                    case APEX_UWOP_SET_FPREG: {
                        if (frame_reg < 16U) {
                            regs[4] = regs[frame_reg] - (uint64_t)frame_off * 16ULL;
                        }
                        break;
                    }
                    case APEX_UWOP_SAVE_NONVOL: {
                        uint64_t off = (uint64_t)codes[idx + 1U] * 8ULL;
                        regs[info] = *(const uint64_t *)(uintptr_t)(regs[4] + off);
                        break;
                    }
                    case APEX_UWOP_SAVE_NONVOL_FAR: {
                        uint32_t off = (uint32_t)codes[idx + 1U] | ((uint32_t)codes[idx + 2U] << 16);
                        regs[info] = *(const uint64_t *)(uintptr_t)(regs[4] + (uint64_t)off);
                        break;
                    }
                    case APEX_UWOP_PUSH_MACHFRAME: {
                        uint64_t base_sp = regs[4] + (info ? 8ULL : 0ULL);
                        *rip_ptr = *(const uint64_t *)(uintptr_t)base_sp;
                        regs[4]  = *(const uint64_t *)(uintptr_t)(base_sp + 24ULL);
                        popped_rip = 1U;
                        break;
                    }
                    default:
                        break;
                }
            }
            idx += slots;
        }

        uint32_t aligned_codes = ((uint32_t)code_cnt + 1U) & ~1U;
        const uint8_t *tail = ui + 4U + aligned_codes * 2U;

        if ((flags & APEX_UNW_FLAG_CHAININFO) != 0U) {
            rf = (const APEX_RUNTIME_FUNCTION *)tail;
            first_frame = 0U;
            chain_depth++;
            continue;
        }

        if (first_frame && !in_prolog && (flags & handler_type) != 0U) {
            uint32_t h_rva = *(const uint32_t *)tail;
            if (h_rva != 0U) {
                handler_fn = (void *)(uintptr_t)(image_base + (uint64_t)h_rva);
                if (handler_data) *handler_data = (void *)(tail + 4U);
            }
        }
        break;
    }

    if (!popped_rip && regs[4] != 0ULL) {
        *rip_ptr = *(const uint64_t *)(uintptr_t)regs[4];
        regs[4] += 8ULL;
    }

    return handler_fn;
}

#endif /* APEX_SEH_X64_H */
