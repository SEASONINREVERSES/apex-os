#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>

#include "apex_seh_x64.h"

static void wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}
static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

/* Pack a 2-byte UNWIND_CODE slot */
static uint16_t mk_uc(uint8_t code_off, uint8_t op, uint8_t info) {
    return (uint16_t)code_off | ((uint16_t)(op & 0x0FU) << 8) | ((uint16_t)(info & 0x0FU) << 12);
}

int main(void) {
    /* Synthetic PE32+ module in host memory with .pdata (2 functions) + UNWIND_INFO */
    uint8_t *mod = (uint8_t *)calloc(1, 0x4000U);
    assert(mod != NULL);
    uint64_t mod_base = (uint64_t)(uintptr_t)mod;

    /* Minimal valid PE32+ header pointing DataDirectory[3] (.pdata) to RVA 0x2000 (24 bytes = 2 entries) */
    wr16(mod + 0, 0x5A4DU);
    wr32(mod + 0x3C, 0x80U);
    wr32(mod + 0x80U, 0x00004550U);
    wr16(mod + 0x80U + 24U, 0x020BU);
    wr32(mod + 0x80U + 24U + 136U, 0x2000U); /* pdata RVA */
    wr32(mod + 0x80U + 24U + 140U, 24U);     /* pdata Size (2 * 12) */

    /* .pdata[0]: leaf/callee function [0x1000, 0x1060), UnwindData @ 0x2100 */
    wr32(mod + 0x2000U + 0,  0x1000U);
    wr32(mod + 0x2000U + 4,  0x1060U);
    wr32(mod + 0x2000U + 8,  0x2100U);
    /* .pdata[1]: caller function [0x1100, 0x1200), UnwindData @ 0x2140 (with EHANDLER) */
    wr32(mod + 0x2000U + 12, 0x1100U);
    wr32(mod + 0x2000U + 16, 0x1200U);
    wr32(mod + 0x2000U + 20, 0x2140U);

    /* UNWIND_INFO for func0 @ 0x2100:
     * Prolog: push rbx (3); sub rsp, 0x28 (ALLOC_SMALL info=4 -> 4*8+8 = 40 = 0x28)
     * Unwind codes are listed in reverse prolog order: ALLOC_SMALL, then PUSH_NONVOL(RBX=3). */
    uint8_t *ui0 = mod + 0x2100U;
    ui0[0] = 1U;  /* Version=1, Flags=0 */
    ui0[1] = 8U;  /* SizeOfProlog */
    ui0[2] = 2U;  /* CountOfCodes */
    ui0[3] = 0U;  /* FrameRegister=0 */
    wr16(ui0 + 4U, mk_uc(8U, APEX_UWOP_ALLOC_SMALL, 4U));  /* sub rsp, 0x28 */
    wr16(ui0 + 6U, mk_uc(2U, APEX_UWOP_PUSH_NONVOL, 3U));  /* push rbx */

    /* UNWIND_INFO for func1 @ 0x2140:
     * Prolog: push rbp (5); mov rbp, rsp (SET_FPREG); sub rsp, 0x100 (ALLOC_LARGE info=0, 0x100/8=32);
     *         mov [rsp+0x20], r12 (SAVE_NONVOL r12=12, off=0x20/8=4)
     * Flags: UNW_FLAG_EHANDLER -> handler RVA 0x1800, handler data 0xCAFEBABE */
    uint8_t *ui1 = mod + 0x2140U;
    ui1[0] = (uint8_t)(1U | (APEX_UNW_FLAG_EHANDLER << 3));
    ui1[1] = 16U; /* SizeOfProlog */
    ui1[2] = 6U;  /* 2 (SAVE_NONVOL) + 2 (ALLOC_LARGE) + 1 (SET_FPREG) + 1 (PUSH_NONVOL) = 6 slots */
    ui1[3] = 5U;  /* FrameRegister=RBP (5), FrameOffset=0 */
    wr16(ui1 + 4U,  mk_uc(16U, APEX_UWOP_SAVE_NONVOL, 12U));
    wr16(ui1 + 6U,  4U);  /* offset 4*8 = 0x20 */
    wr16(ui1 + 8U,  mk_uc(12U, APEX_UWOP_ALLOC_LARGE, 0U));
    wr16(ui1 + 10U, 32U); /* 32*8 = 0x100 */
    wr16(ui1 + 12U, mk_uc(6U,  APEX_UWOP_SET_FPREG, 0U));
    wr16(ui1 + 14U, mk_uc(2U,  APEX_UWOP_PUSH_NONVOL, 5U));
    /* Aligned tail (6 is even -> offset 4 + 12 = 16): handler RVA + handler data */
    wr32(ui1 + 16U, 0x1800U);
    wr32(ui1 + 20U, 0xCAFEBABEU);

    /* Register PE module via ApexSehRegisterPeModule */
    APEX_SEH_REGISTRY reg;
    memset(&reg, 0, sizeof(reg));
    assert(ApexSehRegisterPeModule(&reg, mod_base) == 1);

    /* Construct a realistic synthetic 2-frame x64 stack:
     * Outer caller (ret_rip = 0xDEADBEEFCAFE0001ULL)
     * -> func1: pushed rbp=0x1111222233334444, rbp=rsp_after_push_rbp, sub rsp 0x100, saved r12=0x1212121212121212 at [rsp+0x20]
     * -> call func0 (ret_rip = mod_base + 0x1150)
     * -> func0: pushed rbx=0xBBBBBBBBBBBBBBBB, sub rsp 0x28 */
    uint64_t stack[128];
    memset(stack, 0, sizeof(stack));
    uint64_t *sp = &stack[120];
    *(--sp) = 0xDEADBEEFCAFE0001ULL;        /* outer return address for func1 */
    *(--sp) = 0x1111222233334444ULL;        /* func1 saved RBP */
    uint64_t func1_rbp = (uint64_t)(uintptr_t)sp;
    sp -= (0x100U / 8U);                    /* func1 sub rsp, 0x100 */
    sp[0x20U / 8U] = 0x1212121212121212ULL; /* func1 saved R12 at [rsp + 0x20] */
    *(--sp) = mod_base + 0x1150ULL;         /* return address into func1 */
    *(--sp) = 0xBBBBBBBBBBBBBBBBULL;        /* func0 saved RBX */
    sp -= (0x28U / 8U);                     /* func0 sub rsp, 0x28 */
    uint64_t func0_rsp = (uint64_t)(uintptr_t)sp;

    /* Initial CONTEXT inside func0 at mod_base + 0x1020 */
    uint8_t ctx[0x4D0];
    memset(ctx, 0, sizeof(ctx));
    uint64_t *regs = (uint64_t *)(ctx + APEX_CTX64_OFF_RAX);
    uint64_t *rip  = (uint64_t *)(ctx + APEX_CTX64_OFF_RIP);
    regs[3]  = 0x0ULL;      /* RBX clobbered in func0 */
    regs[4]  = func0_rsp;   /* RSP */
    regs[5]  = func1_rbp;   /* RBP */
    regs[12] = 0x0ULL;      /* R12 clobbered in func1 */
    *rip     = mod_base + 0x1020ULL;

    /* Step 1: Lookup and unwind func0 -> should restore RBX and land at func1 (mod_base + 0x1150) */
    uint64_t found_base = 0ULL;
    const APEX_RUNTIME_FUNCTION *rf0 = ApexSehLookupFunctionEntry(&reg, *rip, &found_base);
    assert(rf0 != NULL && found_base == mod_base && rf0->BeginAddress == 0x1000U);

    void *hdata0 = NULL;
    uint64_t est0 = 0ULL;
    void *hfn0 = ApexSehVirtualUnwind(APEX_UNW_FLAG_EHANDLER, found_base, *rip,
                                      rf0, ctx, &hdata0, &est0, NULL);
    assert(hfn0 == NULL);
    assert(est0 == func0_rsp);
    assert(regs[3] == 0xBBBBBBBBBBBBBBBBULL);
    assert(*rip == mod_base + 0x1150ULL);

    /* Step 2: Lookup and unwind func1 -> should return EHANDLER @ mod_base + 0x1800,
     * handler_data = 0xCAFEBABE, restore R12 and RBP, and land at outer return RIP! */
    const APEX_RUNTIME_FUNCTION *rf1 = ApexSehLookupFunctionEntry(&reg, *rip, &found_base);
    assert(rf1 != NULL && found_base == mod_base && rf1->BeginAddress == 0x1100U);

    void *hdata1 = NULL;
    uint64_t est1 = 0ULL;
    void *hfn1 = ApexSehVirtualUnwind(APEX_UNW_FLAG_EHANDLER, found_base, *rip,
                                      rf1, ctx, &hdata1, &est1, NULL);
    assert(hfn1 == (void *)(uintptr_t)(mod_base + 0x1800ULL));
    assert(hdata1 != NULL && *(const uint32_t *)hdata1 == 0xCAFEBABEU);
    assert(est1 == func1_rbp);
    assert(regs[12] == 0x1212121212121212ULL);
    assert(regs[5]  == 0x1111222233334444ULL);
    assert(*rip     == 0xDEADBEEFCAFE0001ULL);

    /* Step 3: Removal on FreeLibrary clears lookup cleanly */
    ApexSehRemoveFunctionTableByBase(&reg, mod_base);
    assert(ApexSehLookupFunctionEntry(&reg, mod_base + 0x1020ULL, &found_base) == NULL);

    free(mod);
    printf("[HOST M47 UNW TEST] PASS (PE .pdata registration, 2-frame x64 UNWIND_INFO unwind, RBX/R12/RBP restore, EHANDLER+HandlerData verified)\n");
    return 0;
}
