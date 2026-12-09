#!/usr/bin/env bash
set -euo pipefail

EXPECTED_M16="apps/ext_compat/m16_expected.txt"

verify_log() {
    local log="$1"
    if [ ! -f "${log}" ]; then
        echo "[VERIFY_QEMU] Missing log file: ${log}" >&2
        return 1
    fi

    local required=(
        '[BOOT64] Multiboot v1 -> 4-level PML4 Long Mode verified.'
        '[CPU64] Ring 3 SSE/SSE2 enabled'
        'Dynamically loaded PE32+ DLL \APEX\KERNEL32.DLL'
        '[RING 3 AMD64] [PASS] GS-segment TEB64/PEB64 offsets verified.'
        '[RING 3 AMD64] [PASS] >4 GiB 64-bit VA allocation (actual=0x0000000200000000).'
        '[RING 3 AMD64] [PASS] Canonical user probe blocked kernel pointer.'
        '[PS64] \APEX\NATIVE.EXE exited with NTSTATUS=0x0000000000000000'
        '[EXIT64] Native/Zero/NonZero exit-status tests PASS (NATIVE=0x00000000 ZERO=0x00000000 NONZERO=0xC0001337)'
        '[WXTRANS64] RW+NX->RX transition & effective perm tests PASS (RWX blocked, RX exec=0x1337, post-RX write #PF CR2=0x171000000)'
        '[ROLLBACK64] Partial-failure rollback & PT reclamation PASS (alloc/map/import/protect x3, 0 leaked frames, post-fail WIN32HEL OK)'
        '[PROT64] Atomic preflight Mm64ProtectUserRegion PASS'
        '[DEPS64] Loader dependency edge cases PASS (zero-RVA, self-import, 2-DLL cycle, chain, refcount/page unwind, post-fail WIN32HEL OK)'
        '[ADV64] Adversarial sweep PASS'
        '[PREEMPT64] Timer-driven Ring 3 preemption PASS'
        '[EXTM16_64] END_OUTPUT'
        '[EXTM16_64] Unmodified third-party XXD.EXE PASS (0 leaked pages)'
        '[EXTM17] Preemptive heap & coordinated DLL concurrency PASS (heap=OK, same_dll=OK, fail_interleave=OK, unload_vs_lookup=OK)'
        '[EXTM17_64] Preemptive heap & loader concurrency PASS (0 leaked pages, 0 stale modules)'
        '[EXTM18] Writable FAT32 PASS (multi_cluster=10000B, overwrite=128B, zero=0B, errors=OK, inject_fail=OK)'
        '[EXTM18_64] Writable FAT32 application file tests PASS (0 leaked pages)'
        '[EXTM19] Child processes & redirected stdout PASS (iso=dual_cr3, echo=OK, stream=12288B>2048B, exit=42, repeat=3x, missing=ERR2, leaked_pfn=0)'
        '[EXTM19_64] Child processes & dual-CR3 isolation PASS (0 leaked pages)'
        '[EXTM24] Blocking sync & console redirection PASS (sync=0, pipes=0, files=0, procs=0, leaked_pfn=0,'
        '[EXTM24_64] Blocking sync & stdin/stdout/stderr redirection PASS (0 leaked sync, 0 leaked pipes, 0 leaked pages)'
        '[EXTM25] PASS files=0 finds=0 pipes=0 procs=0 sync=0 leaked_pfn=0'
        '[EXTM25_64] FAT32 namespace & CRT file operations PASS (0 leaked finds, 0 leaked files, 0 leaked pages)'
        '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
        '[PS64] User-mode exception caught'
        '[SEC64] Security & W^X/NX tests PASS'
        '[TJF] MFT USA fixup & restore       : PASS'
        '[TJF] Torn-write corruption detect  : PASS'
        '[TJF] ARIES Redo/Undo WAL recovery  : PASS'
        '[SE] NULL DACL allows all            : PASS'
        '[SE] Empty DACL denies all           : PASS'
        '[SE] Deny-only group precedence      : PASS'
        '[SE] SACL privilege gate             : PASS'
        'apex64-krnl>'
    )

    local m
    for m in "${required[@]}"; do
        if ! grep -Fq "${m}" "${log}"; then
            echo "[VERIFY_QEMU] Missing required marker: ${m}" >&2
            return 1
        fi
    done

    # Strict byte-for-byte Milestone 16 output oracle (exact lines, order, and no extra output)
    if [ ! -f "${EXPECTED_M16}" ]; then
        echo "[VERIFY_QEMU] Missing expected fixture: ${EXPECTED_M16}" >&2
        return 1
    fi
    local start_cnt end_cnt start_ln end_ln
    start_cnt="$(grep -Fc "[PS64] Launching Ring 3 PE32+ 'XXD.EXE'" "${log}" || true)"
    end_cnt="$(grep -Fc '[EXTM16_64] END_OUTPUT' "${log}" || true)"
    if [ "${start_cnt}" -ne 1 ] || [ "${end_cnt}" -ne 1 ]; then
        echo "[VERIFY_QEMU] Milestone 16 delimiter count invalid (start=${start_cnt}, end=${end_cnt}, expected 1 each)" >&2
        return 1
    fi
    start_ln="$(grep -Fn "[PS64] Launching Ring 3 PE32+ 'XXD.EXE'" "${log}" | head -n 1 | cut -d: -f1)"
    end_ln="$(grep -Fn '[EXTM16_64] END_OUTPUT' "${log}" | head -n 1 | cut -d: -f1)"
    if [ -z "${start_ln}" ] || [ -z "${end_ln}" ] || [ "${start_ln}" -ge "${end_ln}" ]; then
        echo "[VERIFY_QEMU] Milestone 16 delimiters out of order (start_line=${start_ln}, end_line=${end_ln})" >&2
        return 1
    fi
    local m16_tmp
    m16_tmp="$(mktemp)"
    awk '
        /\[PS64\] Launching Ring 3 PE32\+ '\''XXD\.EXE'\''/ { cap=1; next }
        /\[EXTM16_64\] END_OUTPUT/ { cap=0; exit }
        cap { sub(/\r$/, ""); print }
    ' "${log}" > "${m16_tmp}"
    if ! cmp -s "${EXPECTED_M16}" "${m16_tmp}"; then
        echo "[VERIFY_QEMU] Milestone 16 XXD.EXE output mismatch against ${EXPECTED_M16}:" >&2
        diff -u "${EXPECTED_M16}" "${m16_tmp}" >&2 || true
        rm -f "${m16_tmp}"
        return 1
    fi
    rm -f "${m16_tmp}"

    local w32_cnt
    w32_cnt="$(grep -Fc '[WIN32HELLO] Dynamic IAT -> KERNEL32.DLL!WriteConsoleA OK (TEB LastError=0x1337 PASS)' "${log}" || true)"
    if [ "${w32_cnt}" -lt 2 ]; then
        echo "[VERIFY_QEMU] Expected >=2 WIN32HELLO PASS lines, got ${w32_cnt}" >&2
        return 1
    fi

    local forbidden=(
        'FAIL'
        '*** STOP:'
        'DOUBLE KERNEL EXCEPTION'
        'TRAILING_IGNORED'
    )
    local f
    for f in "${forbidden[@]}"; do
        if grep -Fq "${f}" "${log}"; then
            echo "[VERIFY_QEMU] Forbidden error pattern found: ${f}" >&2
            return 1
        fi
    done

    return 0
}

run_self_test() {
    local good_log="$1"
    if ! verify_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST] FAIL: baseline good log did not pass" >&2
        return 1
    fi

    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    # 1. Missing [SEC64] PASS marker
    grep -Fv '[SEC64] Security & W^X/NX tests PASS' "${good_log}" > "${tmpdir}/m1.log" || true
    if verify_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [SEC64] was not rejected" >&2; return 1
    fi

    # 2. Missing [EXIT64] PASS marker
    grep -Fv '[EXIT64]' "${good_log}" > "${tmpdir}/m2.log" || true
    if verify_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [EXIT64] was not rejected" >&2; return 1
    fi

    # 3. Missing >4 GiB VA marker
    grep -Fv 'actual=0x0000000200000000' "${good_log}" > "${tmpdir}/m3.log" || true
    if verify_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing >4 GiB VA marker was not rejected" >&2; return 1
    fi

    # 4. Injected FAIL marker
    cp "${good_log}" "${tmpdir}/m4.log"
    echo "[SYNTH] Deliberate FAIL marker" >> "${tmpdir}/m4.log"
    if verify_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: injected FAIL marker was not rejected" >&2; return 1
    fi

    # 5. Injected STOP exception
    cp "${good_log}" "${tmpdir}/m5.log"
    echo "*** STOP: AMD64 KERNEL EXCEPTION ***" >> "${tmpdir}/m5.log"
    if verify_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: injected STOP exception was not rejected" >&2; return 1
    fi

    # 6. Only 1 WIN32HELLO PASS instead of >=2
    awk '
        /\[WIN32HELLO\] Dynamic IAT -> KERNEL32\.DLL!WriteConsoleA OK \(TEB LastError=0x1337 PASS\)/ {
            c++; if (c > 1) next;
        }
        { print }
    ' "${good_log}" > "${tmpdir}/m6.log"
    if verify_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: single WIN32HELLO PASS was not rejected" >&2; return 1
    fi

    # 7. Missing [DEPS64] PASS marker
    grep -Fv '[DEPS64]' "${good_log}" > "${tmpdir}/m7.log" || true
    if verify_log "${tmpdir}/m7.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [DEPS64] was not rejected" >&2; return 1
    fi

    # 8. Missing [CI64] guest completion signal
    grep -Fv '[CI64] Guest completion signal: PASS' "${good_log}" > "${tmpdir}/m8.log" || true
    if verify_log "${tmpdir}/m8.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [CI64] completion signal was not rejected" >&2; return 1
    fi

    # 9. Extra output line injected inside XXD.EXE output block
    awk '
        /\[EXTM16_64\] END_OUTPUT/ { print "00000030: 0000 0000  EXTRA"; }
        { print }
    ' "${good_log}" > "${tmpdir}/m9.log"
    if verify_log "${tmpdir}/m9.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: extra XXD.EXE output line was not rejected" >&2; return 1
    fi

    # 10. Reordered lines inside XXD.EXE output block
    awk '
        /^00000000: / { saved=$0; next }
        /^00000010: / { print; if (saved != "") { print saved; saved=""; } next }
        { print }
    ' "${good_log}" > "${tmpdir}/m10.log"
    if verify_log "${tmpdir}/m10.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: reordered XXD.EXE output lines were not rejected" >&2; return 1
    fi

    # 11. Missing [PREEMPT64] PASS marker
    grep -Fv '[PREEMPT64]' "${good_log}" > "${tmpdir}/m11.log" || true
    if verify_log "${tmpdir}/m11.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [PREEMPT64] was not rejected" >&2; return 1
    fi

    # 12. Missing [EXTM16_64] PASS marker
    grep -Fv '[EXTM16_64] Unmodified third-party XXD.EXE PASS' "${good_log}" > "${tmpdir}/m12.log" || true
    if verify_log "${tmpdir}/m12.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [EXTM16_64] PASS was not rejected" >&2; return 1
    fi

    # 13. Duplicate XXD.EXE start delimiter
    awk '
        /\[PS64\] Launching Ring 3 PE32\+ '\''XXD\.EXE'\''/ { print; }
        { print }
    ' "${good_log}" > "${tmpdir}/m13.log"
    if verify_log "${tmpdir}/m13.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: duplicate XXD.EXE start delimiter was not rejected" >&2; return 1
    fi

    # 14. Duplicate [EXTM16_64] END_OUTPUT delimiter
    awk '
        /\[EXTM16_64\] END_OUTPUT/ { print; }
        { print }
    ' "${good_log}" > "${tmpdir}/m14.log"
    if verify_log "${tmpdir}/m14.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: duplicate END_OUTPUT delimiter was not rejected" >&2; return 1
    fi

    # 15. Out-of-order XXD.EXE delimiters (END_OUTPUT before start)
    awk '
        /\[PS64\] Launching Ring 3 PE32\+ '\''XXD\.EXE'\''/ { print "[EXTM16_64] END_OUTPUT"; print; next }
        /\[EXTM16_64\] END_OUTPUT/ { next }
        { print }
    ' "${good_log}" > "${tmpdir}/m15.log"
    if verify_log "${tmpdir}/m15.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: out-of-order XXD.EXE delimiters were not rejected" >&2; return 1
    fi

    # 16. Missing [EXTM17_64] concurrency PASS marker
    grep -Fv '[EXTM17_64]' "${good_log}" > "${tmpdir}/m16.log" || true
    if verify_log "${tmpdir}/m16.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [EXTM17_64] was not rejected" >&2; return 1
    fi

    # 17. Missing [EXTM18_64] PASS marker
    grep -Fv '[EXTM18_64] Writable FAT32 application file tests PASS (0 leaked pages)' "${good_log}" > "${tmpdir}/m17.log" || true
    if verify_log "${tmpdir}/m17.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [EXTM18_64] was not rejected" >&2; return 1
    fi

    # 18. Missing [EXTM19_64] PASS marker
    grep -Fv '[EXTM19_64] Child processes & dual-CR3 isolation PASS (0 leaked pages)' "${good_log}" > "${tmpdir}/m18.log" || true
    if verify_log "${tmpdir}/m18.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [EXTM19_64] was not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST] PASS (18/18 negative log mutations rejected)"
    return 0
}

verify_i386_log() {
    local log="$1"
    if [ ! -f "${log}" ]; then
        echo "[VERIFY_QEMU_I386] Missing log file: ${log}" >&2
        return 1
    fi

    local required=(
        '[MM32] i386 PAE + hardware NX protection policy PASS (CR4.PAE=1, EFER.NXE=1, RX exec OK, NX #PF Err=0x15, RO write #PF Err=0x07, RWX/overlap rejected)'
        '[PS] Disk PE returned: Launch=0x00000000, ExitStatus=0x00000000'
        '[TJF] MFT USA fixup & restore       : PASS'
        '[TJF] Torn-write corruption detect  : PASS'
        '[TJF] ARIES Redo/Undo WAL recovery  : PASS'
        '[SE] NULL DACL allows all            : PASS'
        '[SE] Empty DACL denies all           : PASS'
        '[SE] Deny-only group precedence      : PASS'
        '[SE] SACL privilege gate             : PASS'
        '[COM] CoCreateInstance & QI Identity : PASS'
        '[COM] Unknown IID -> E_NOINTERFACE   : PASS'
        '[COM] RefCount 2 -> 1 -> 0 destroy   : PASS'
        '[CI32] Guest completion signal: PASS (isa-debug-exit=33)'
        'apex-krnl>'
    )

    local m
    for m in "${required[@]}"; do
        if ! grep -Fq "${m}" "${log}"; then
            echo "[VERIFY_QEMU_I386] Missing required marker: ${m}" >&2
            return 1
        fi
    done

    local forbidden=(
        'FAIL'
        '*** STOP:'
        'DOUBLE KERNEL EXCEPTION'
    )
    local f
    for f in "${forbidden[@]}"; do
        if grep -Fq "${f}" "${log}"; then
            echo "[VERIFY_QEMU_I386] Forbidden error pattern found: ${f}" >&2
            return 1
        fi
    done

    return 0
}

verify_i386_pae_no_nx_log() {
    local log="$1"
    if [ ! -f "${log}" ]; then
        echo "[VERIFY_QEMU_I386_PAE_NO_NX] Missing log file: ${log}" >&2
        return 1
    fi
    if ! grep -Fq '[MM32] i386 PAE active without hardware NX (CPU lacks CPUID.80000001h:EDX[20]); RO/RWX/overlap enforced, NX skipped' "${log}"; then
        echo "[VERIFY_QEMU_I386_PAE_NO_NX] Missing PAE-without-NX fallback marker" >&2
        return 1
    fi
    if ! grep -Fq '[CI32] Guest completion signal: PASS (isa-debug-exit=33)' "${log}"; then
        echo "[VERIFY_QEMU_I386_PAE_NO_NX] Missing [CI32] completion signal" >&2
        return 1
    fi
    if grep -Fq 'FAIL' "${log}" || grep -Fq '*** STOP:' "${log}"; then
        echo "[VERIFY_QEMU_I386_PAE_NO_NX] Forbidden error pattern found" >&2
        return 1
    fi
    return 0
}

verify_i386_no_pae_log() {
    local log="$1"
    if [ ! -f "${log}" ]; then
        echo "[VERIFY_QEMU_I386_NO_PAE] Missing log file: ${log}" >&2
        return 1
    fi
    if ! grep -Fq '[BOOT32] FATAL: CPU lacks PAE (CPUID.01h:EDX[6]=0); halting.' "${log}"; then
        echo "[VERIFY_QEMU_I386_NO_PAE] Missing no-PAE halt diagnostic" >&2
        return 1
    fi
    if grep -Fq '[CPU32]' "${log}"; then
        echo "[VERIFY_QEMU_I386_NO_PAE] Kernel unexpectedly booted past PAE gate" >&2
        return 1
    fi
    return 0
}

run_i386_self_test() {
    local good_log="$1"
    if ! verify_i386_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_I386] FAIL: baseline good i386 log did not pass" >&2
        return 1
    fi

    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    grep -Fv '[MM32]' "${good_log}" > "${tmpdir}/i1.log" || true
    if verify_i386_log "${tmpdir}/i1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_I386] FAIL: missing [MM32] was not rejected" >&2; return 1
    fi

    grep -Fv '[CI32] Guest completion signal: PASS' "${good_log}" > "${tmpdir}/i2.log" || true
    if verify_i386_log "${tmpdir}/i2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_I386] FAIL: missing [CI32] was not rejected" >&2; return 1
    fi

    cp "${good_log}" "${tmpdir}/i3.log"
    echo "[SYNTH] Deliberate FAIL marker" >> "${tmpdir}/i3.log"
    if verify_i386_log "${tmpdir}/i3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_I386] FAIL: injected FAIL marker was not rejected" >&2; return 1
    fi

    cp "${good_log}" "${tmpdir}/i4.log"
    echo "*** STOP: I386 KERNEL EXCEPTION ***" >> "${tmpdir}/i4.log"
    if verify_i386_log "${tmpdir}/i4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_I386] FAIL: injected STOP exception was not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_I386] PASS (4/4 negative i386 log mutations rejected)"
    return 0
}

run_i386_fallbacks_self_test() {
    local pae_log="$1"
    local nopae_log="$2"
    if ! verify_i386_pae_no_nx_log "${pae_log}"; then
        echo "[HARNESS_SELF_TEST_I386_FALLBACKS] FAIL: baseline pae-no-nx log did not pass" >&2; return 1
    fi
    if ! verify_i386_no_pae_log "${nopae_log}"; then
        echo "[HARNESS_SELF_TEST_I386_FALLBACKS] FAIL: baseline no-pae log did not pass" >&2; return 1
    fi
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    # 1. Missing PAE-no-NX marker
    grep -Fv 'PAE active without hardware NX' "${pae_log}" > "${tmpdir}/f1.log" || true
    if verify_i386_pae_no_nx_log "${tmpdir}/f1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_I386_FALLBACKS] FAIL: missing PAE-no-NX marker not rejected" >&2; return 1
    fi
    # 2. Missing [CI32] completion signal in PAE-no-NX log
    grep -Fv '[CI32] Guest completion signal: PASS' "${pae_log}" > "${tmpdir}/f2.log" || true
    if verify_i386_pae_no_nx_log "${tmpdir}/f2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_I386_FALLBACKS] FAIL: missing [CI32] in PAE-no-NX not rejected" >&2; return 1
    fi
    # 3. Injected FAIL in PAE-no-NX log
    cp "${pae_log}" "${tmpdir}/f3.log"
    echo "[SYNTH] FAIL" >> "${tmpdir}/f3.log"
    if verify_i386_pae_no_nx_log "${tmpdir}/f3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_I386_FALLBACKS] FAIL: FAIL in PAE-no-NX not rejected" >&2; return 1
    fi
    # 4. Missing no-PAE halt diagnostic
    grep -Fv 'FATAL: CPU lacks PAE' "${nopae_log}" > "${tmpdir}/f4.log" || true
    if verify_i386_no_pae_log "${tmpdir}/f4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_I386_FALLBACKS] FAIL: missing no-PAE diagnostic not rejected" >&2; return 1
    fi
    # 5. Kernel unexpectedly booted past PAE gate
    cp "${nopae_log}" "${tmpdir}/f5.log"
    echo "[CPU32] Ring 3 SSE/SSE2 enabled" >> "${tmpdir}/f5.log"
    if verify_i386_no_pae_log "${tmpdir}/f5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_I386_FALLBACKS] FAIL: [CPU32] after no-PAE not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_I386_FALLBACKS] PASS (5/5 negative fallback log mutations rejected)"
    return 0
}


verify_m20_log() {
    local log="$1"
    if [[ ! -f "${log}" ]]; then
        echo "[VERIFY_QEMU_M20] FAIL: log file not found: ${log}" >&2
        return 1
    fi
    local clean
    clean="$(tr -d '\r' < "${log}")"

    local req=(
        '[VIDEO64] BGA 800x600x32 linear framebuffer mapped at 0xFFFF900000000000.'
        '[LDR64] Dynamically loaded PE32+ DLL \APEX\USER32.DLL'
        '[LDR64] Dynamically loaded PE32+ DLL \APEX\GDI32.DLL'
        '[M20_PAINTED] frame=1 state=0 client=548x347'
        '[M20_INPUT_ACK] frame=2 state=1 vk=0x0D'
        '[EXTM20] External Ring 3 GUI lifecycle PASS (create=1, paint=2, vk_ret=1, wm_char=1, destroy=1, quit=0, win=0, gdi=0, dc=0)'
        '[EXTM20_64] External Ring 3 GUI PASS (0 leaked windows, 0 leaked gdi, 0 leaked pages)'
        '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
    )
    local m
    for m in "${req[@]}"; do
        if ! printf '%s\n' "${clean}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M20] FAIL: missing required marker: ${m}" >&2
            return 1
        fi
    done

    local bad=(
        '*** STOP:'
        'DOUBLE KERNEL EXCEPTION'
        '[EXTM20] FAIL:'
        '[EXTM20_64] FAIL'
        '[CI64] Guest completion signal: FAIL'
    )
    for m in "${bad[@]}"; do
        if printf '%s\n' "${clean}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M20] FAIL: forbidden error marker present: ${m}" >&2
            return 1
        fi
    done
    return 0
}

run_m20_self_test() {
    local good_log="$1"
    if ! verify_m20_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M20] FAIL: baseline M20 log did not pass" >&2
        return 1
    fi
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    # 1. Missing [M20_PAINTED]
    grep -Fv '[M20_PAINTED]' "${good_log}" > "${tmpdir}/m1.log" || true
    if verify_m20_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M20] FAIL: missing [M20_PAINTED] not rejected" >&2; return 1
    fi
    # 2. Missing [M20_INPUT_ACK]
    grep -Fv '[M20_INPUT_ACK]' "${good_log}" > "${tmpdir}/m2.log" || true
    if verify_m20_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M20] FAIL: missing [M20_INPUT_ACK] not rejected" >&2; return 1
    fi
    # 3. Missing [EXTM20_64] PASS marker
    grep -Fv '[EXTM20_64] External Ring 3 GUI PASS' "${good_log}" > "${tmpdir}/m3.log" || true
    if verify_m20_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M20] FAIL: missing [EXTM20_64] PASS not rejected" >&2; return 1
    fi
    # 4. Missing USER32.DLL dynamic load marker
    grep -Fv 'USER32.DLL' "${good_log}" > "${tmpdir}/m4.log" || true
    if verify_m20_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M20] FAIL: missing USER32.DLL load not rejected" >&2; return 1
    fi
    # 5. Injected [EXTM20_64] FAIL marker
    cp "${good_log}" "${tmpdir}/m5.log"
    echo "[EXTM20_64] FAIL (synthetic leak)" >> "${tmpdir}/m5.log"
    if verify_m20_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M20] FAIL: injected FAIL not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_M20] PASS (5/5 negative M20 log mutations rejected)"
    return 0
}

verify_m21_log() {
    local boot1="$1"
    local boot2="${2:-}"
    if [ ! -f "${boot1}" ]; then
        echo "[VERIFY_QEMU_M21] Missing Boot 1 log file: ${boot1}" >&2
        return 1
    fi
    local required_b1=(
        'BGA 800x600x32 linear framebuffer mapped'
        'Dynamically loaded PE32+ DLL \APEX\KERNEL32.DLL'
        'Dynamically loaded PE32+ DLL \APEX\MSVCRT.DLL'
        'Dynamically loaded PE32+ DLL \APEX\USER32.DLL'
        'Dynamically loaded PE32+ DLL \APEX\GDI32.DLL'
        '[M21_PAINTED] frame=1 state=0 out=204 big=4352 rep=3 client=588x387'
        '[M21_INPUT_ACK] frame=2 state=1 vk=0x0D'
        '[EXTM21] Telemetry: rep=3 '
        '[EXTM21] Integrated workflow PASS (xxd=204B+4352B, fat32=OK, thread=OK, repeat=3x, inj_child=ERR2, inj_fs=ERR29, gui=OK, leaks=0)'
        '[EXTM21_64] Integrated XXD+FAT32+GUI workflow PASS (0 leaked windows, 0 leaked gdi, 0 leaked handles, 0 leaked pages)'
        '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
    )
    local m
    local clean_b1
    clean_b1="$(tr -d '\r' < "${boot1}")"
    for m in "${required_b1[@]}"; do
        if ! printf '%s\n' "${clean_b1}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M21] Missing required Boot 1 marker: ${m}" >&2
            return 1
        fi
    done
    local telem_re='^\[EXTM21\] Telemetry: rep=3 overlap=[1-9][0-9]* work_iters=[1-9][0-9]* xcr3_delta=[1-9][0-9]* pipe_buf=2048 blk_wr=[1-9][0-9]* blk_rd=[0-9]+ pfn=([0-9]+)->\1 files=0 pipes=0 procs=0 win=0 gdi=0 dc=0$'
    if ! printf '%s\n' "${clean_b1}" | grep -Eq "${telem_re}"; then
        echo "[VERIFY_QEMU_M21] Invalid or missing hardened [EXTM21] Telemetry line (requires overlap>=1, pipe_buf=2048, blk_wr>=1, matched pfn)" >&2
        return 1
    fi
    local forbidden=(
        '[EXTM21] FAIL'
        '[EXTM21_64] FAIL'
        '*** STOP:'
        'DOUBLE KERNEL EXCEPTION'
    )
    for m in "${forbidden[@]}"; do
        if grep -Fq "${m}" "${boot1}"; then
            echo "[VERIFY_QEMU_M21] Forbidden failure marker in Boot 1: ${m}" >&2
            return 1
        fi
    done
    if [ -n "${boot2}" ]; then
        if [ ! -f "${boot2}" ]; then
            echo "[VERIFY_QEMU_M21] Missing Boot 2 log file: ${boot2}" >&2
            return 1
        fi
        local required_b2=(
            '[EXTM21_PERSIST] Fresh-boot XXD workflow persistence PASS (M21OUT=204B, M21BIG=4352B, M21IN=1024B, M21INJ=16B)'
            '[EXTM21_64] Fresh-boot XXD workflow persistence PASS (0 leaked handles, 0 leaked pages)'
            '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
        )
        for m in "${required_b2[@]}"; do
            if ! grep -Fq "${m}" "${boot2}"; then
                echo "[VERIFY_QEMU_M21] Missing required Boot 2 marker: ${m}" >&2
                return 1
            fi
        done
        for m in "${forbidden[@]}"; do
            if grep -Fq "${m}" "${boot2}"; then
                echo "[VERIFY_QEMU_M21] Forbidden failure marker in Boot 2: ${m}" >&2
                return 1
            fi
        done
    fi
    return 0
}

run_m21_self_test() {
    local good_b1="$1"
    local good_b2="$2"
    if [ ! -f "${good_b1}" ] || [ ! -f "${good_b2}" ]; then
        echo "[HARNESS_SELF_TEST_M21] Missing input log(s): ${good_b1} ${good_b2}" >&2
        return 1
    fi
    local tmpdir
    tmpdir="$(mktemp -d "${TMPDIR:-/tmp}/apex_m21_st.XXXXXX")"
    trap 'rm -rf "${tmpdir}"' RETURN

    if ! verify_m21_log "${good_b1}" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M21] FAIL: baseline M21 logs did not pass" >&2; return 1
    fi

    # 1. Missing [M21_PAINTED]
    grep -Fv '[M21_PAINTED]' "${good_b1}" > "${tmpdir}/b1_m1.log" || true
    if verify_m21_log "${tmpdir}/b1_m1.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M21] FAIL: missing [M21_PAINTED] not rejected" >&2; return 1
    fi
    # 2. Missing [M21_INPUT_ACK]
    grep -Fv '[M21_INPUT_ACK]' "${good_b1}" > "${tmpdir}/b1_m2.log" || true
    if verify_m21_log "${tmpdir}/b1_m2.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M21] FAIL: missing [M21_INPUT_ACK] not rejected" >&2; return 1
    fi
    # 3. Missing [EXTM21_64] Integrated PASS
    grep -Fv '[EXTM21_64] Integrated XXD+FAT32+GUI workflow PASS' "${good_b1}" > "${tmpdir}/b1_m3.log" || true
    if verify_m21_log "${tmpdir}/b1_m3.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M21] FAIL: missing [EXTM21_64] PASS not rejected" >&2; return 1
    fi
    # 4. Missing USER32.DLL dynamic load marker
    grep -Fv 'USER32.DLL' "${good_b1}" > "${tmpdir}/b1_m4.log" || true
    if verify_m21_log "${tmpdir}/b1_m4.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M21] FAIL: missing USER32.DLL load not rejected" >&2; return 1
    fi
    # 5. Missing Boot 2 [EXTM21_PERSIST] PASS
    grep -Fv '[EXTM21_PERSIST]' "${good_b2}" > "${tmpdir}/b2_m5.log" || true
    if verify_m21_log "${good_b1}" "${tmpdir}/b2_m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M21] FAIL: missing Boot 2 [EXTM21_PERSIST] not rejected" >&2; return 1
    fi
    # 6. Injected [EXTM21_64] FAIL marker
    cp "${good_b1}" "${tmpdir}/b1_m6.log"
    echo "[EXTM21_64] FAIL (synthetic leak)" >> "${tmpdir}/b1_m6.log"
    if verify_m21_log "${tmpdir}/b1_m6.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M21] FAIL: injected FAIL not rejected" >&2; return 1
    fi

    # 7. Zero worker/child overlap (overlap=0)
    sed -E 's/overlap=[0-9]+/overlap=0/' "${good_b1}" > "${tmpdir}/b1_m7.log"
    if verify_m21_log "${tmpdir}/b1_m7.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M21] FAIL: overlap=0 not rejected" >&2; return 1
    fi
    # 8. Zero pipe backpressure (blk_wr=0)
    sed -E 's/blk_wr=[0-9]+/blk_wr=0/' "${good_b1}" > "${tmpdir}/b1_m8.log"
    if verify_m21_log "${tmpdir}/b1_m8.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M21] FAIL: blk_wr=0 not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_M21] PASS (8/8 negative M21 log mutations rejected)"
    return 0
}

verify_m23_log() {
    local log="$1"
    if [ ! -f "${log}" ]; then
        echo "[VERIFY_QEMU_M23] Missing log file: ${log}" >&2
        return 1
    fi
    local clean
    clean="$(tr -d '\r' < "${log}")"

    local required=(
        '[M23_READY] focus=B '
        '[M23_KEY_B] target=B a_keys=0 b_keys=1 b_chars=1'
        '[M23_CLICK_OV_B] target=B cx=129 cy=118 sx=395 sy=315 a_lbtn=0 b_lbtn=1'
        '[M23_FOCUS_A] target=A cx=64 cy=11 sx=150 sy=108 focus_a=2 kill_b=1 a_lbtn=1 b_lbtn=1'
        '[M23_KEY_A] target=A a_keys=1 a_chars=1 b_keys=1'
        '[M23_CLICK_OV_A] target=A cx=309 cy=218 sx=395 sy=315 a_lbtn=2 b_lbtn=1'
        '[M23_RCLICK_A] target=A cx=129 cy=11 a_rbtn=1 b_rbtn=0'
        '[M23_CLOSED_A] focus=B a_lbtn=2 b_lbtn=1 stale_post=0 stale_destroy=0 stale_err=1400'
        '[M23_AFTER_CLOSE_B] target=B b_keys=2 b_chars=2 b_lbtn=2 cx=194 cy=23'
        '[EXTM23] Multi-window input & routing PASS (focus_switches=3, keys=a:1/b:2, lbtn=a:2/b:2, rbtn=a:1/b:0, stale_purged=1, moves='
        ', win=0, gdi=0, dc=0)'
        '[EXTM23_64] Interactive GUI input & routing PASS (0 leaked windows, 0 leaked gdi, 0 leaked pages)'
        '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
    )
    local m
    for m in "${required[@]}"; do
        if ! printf '%s\n' "${clean}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M23] Missing required marker: ${m}" >&2
            return 1
        fi
    done

    local forbidden=(
        '[EXTM23] FAIL:'
        '[EXTM23_64] FAIL'
        '*** STOP:'
    )
    for m in "${forbidden[@]}"; do
        if printf '%s\n' "${clean}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M23] Forbidden error marker found: ${m}" >&2
            return 1
        fi
    done

    # Strict ordering across the 9-step interactive routing sequence
    local seq=(
        '[M23_READY]'
        '[M23_KEY_B]'
        '[M23_CLICK_OV_B]'
        '[M23_FOCUS_A]'
        '[M23_KEY_A]'
        '[M23_CLICK_OV_A]'
        '[M23_RCLICK_A]'
        '[M23_CLOSED_A]'
        '[M23_AFTER_CLOSE_B]'
        '[EXTM23] Multi-window input & routing PASS'
        '[EXTM23_64] Interactive GUI input & routing PASS'
    )
    local prev_ln=0 cur_ln
    for m in "${seq[@]}"; do
        cur_ln="$(printf '%s\n' "${clean}" | grep -Fn "${m}" | head -n 1 | cut -d: -f1)"
        if [ -z "${cur_ln}" ] || [ "${cur_ln}" -le "${prev_ln}" ]; then
            echo "[VERIFY_QEMU_M23] Out-of-order marker: ${m} (line ${cur_ln:-none} <= ${prev_ln})" >&2
            return 1
        fi
        prev_ln="${cur_ln}"
    done
    return 0
}

run_m23_self_test() {
    local good_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m23.log"
        cat << 'M23_GOOD_EOF' > "${good_log}"
[PHASE 8 AMD64 GRAPHICAL SERVER READY]
[M23_READY] focus=B a_paint=1 b_paint=1 kill_a=1 set_b=1
[M23_KEY_B] target=B a_keys=0 b_keys=1 b_chars=1
[M23_CLICK_OV_B] target=B cx=129 cy=118 sx=395 sy=315 a_lbtn=0 b_lbtn=1
[M23_FOCUS_A] target=A cx=64 cy=11 sx=150 sy=108 focus_a=2 kill_b=1 a_lbtn=1 b_lbtn=1
[M23_KEY_A] target=A a_keys=1 a_chars=1 b_keys=1
[M23_CLICK_OV_A] target=A cx=309 cy=218 sx=395 sy=315 a_lbtn=2 b_lbtn=1
[M23_RCLICK_A] target=A cx=129 cy=11 a_rbtn=1 b_rbtn=0
[M23_CLOSED_A] focus=B a_lbtn=2 b_lbtn=1 stale_post=0 stale_destroy=0 stale_err=1400
[M23_AFTER_CLOSE_B] target=B b_keys=2 b_chars=2 b_lbtn=2 cx=194 cy=23
[EXTM23] Multi-window input & routing PASS (focus_switches=3, keys=a:1/b:2, lbtn=a:2/b:2, rbtn=a:1/b:0, stale_purged=1, moves=12, win=0, gdi=0, dc=0)
[EXTM23_64] Interactive GUI input & routing PASS (0 leaked windows, 0 leaked gdi, 0 leaked pages)
[CI64] Guest completion signal: PASS (isa-debug-exit=33)
M23_GOOD_EOF
    fi

    if ! verify_m23_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M23] FAIL: good M23 log was rejected" >&2; return 1
    fi

    # 1. Obscured click leaked to WndA (a_lbtn=1 instead of 0)
    sed 's/a_lbtn=0 b_lbtn=1/a_lbtn=1 b_lbtn=1/' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m23_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M23] FAIL: obscured WndA click leak not rejected" >&2; return 1
    fi

    # 2. Key 'a' leaked to unfocused WndB
    sed 's/a_keys=1 a_chars=1 b_keys=1/a_keys=1 a_chars=1 b_keys=2/' "${good_log}" > "${tmpdir}/m2.log"
    if verify_m23_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M23] FAIL: key leak to unfocused WndB not rejected" >&2; return 1
    fi

    # 3. Missing WM_KILLFOCUS on WndB when WndA raised
    sed 's/kill_b=1/kill_b=0/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m23_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M23] FAIL: missing kill_b=1 not rejected" >&2; return 1
    fi

    # 4. Stale PostMessageW to destroyed WndA succeeded
    sed 's/stale_post=0/stale_post=1/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m23_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M23] FAIL: stale_post=1 not rejected" >&2; return 1
    fi

    # 5. Missing post-close WndB interactivity marker
    grep -Fv '[M23_AFTER_CLOSE_B]' "${good_log}" > "${tmpdir}/m5.log" || true
    if verify_m23_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M23] FAIL: missing [M23_AFTER_CLOSE_B] not rejected" >&2; return 1
    fi

    # 6. Out-of-order focus switch vs key 'a'
    awk '
        /\[M23_FOCUS_A\]/ { hold=$0; next }
        /\[M23_KEY_A\]/   { print; if (hold != "") { print hold; hold="" }; next }
        { print }
    ' "${good_log}" > "${tmpdir}/m6.log"
    if verify_m23_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M23] FAIL: out-of-order M23_FOCUS_A/M23_KEY_A not rejected" >&2; return 1
    fi

    # 7. Kernel exception / leak failure line present
    cp "${good_log}" "${tmpdir}/m7.log"
    echo "[EXTM23] FAIL: injected failure" >> "${tmpdir}/m7.log"
    if verify_m23_log "${tmpdir}/m7.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M23] FAIL: injected [EXTM23] FAIL not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_M23] PASS (7/7 negative M23 log mutations rejected)"
    return 0
}


verify_m24_log() {
    local log="$1"
    if [ ! -f "${log}" ]; then
        echo "[VERIFY_QEMU_M24] Missing log file: ${log}" >&2
        return 1
    fi
    local clean
    clean="$(tr -d '\r' < "${log}")"

    local required=(
        '[M24_SYNC] event_bcast=2 auto_single=1 mutex_rec=OK mutex_not_owner=288 mutex_abandoned=0x80 sem_prev=1 sem_overflow=298 sem_bad=87'
        '[M24_WAIT] any_idx=1 all_partial_preserved=1 all_ok=0 dup_err=87 timeout=0x102 named_err=50 bad_handle=6'
        '[M24_BLOCK] sleep_ms=20 wait_ms=20 idle_hlt='
        ' deadlock_err=1131'
        '[M24_REDIR_NEG] unredir_stdin_eof=0 bad_in_dir=6 bad_out_dir=6 bad_err_dir=6 non_inherit=6 missing_exe=2 pipe_leak=0'
        '[M24_STREAM] cycles=2 bytes=6144 buf_sz=2048 blk_wr='
        ' stdout_xor=OK stderr_iso=OK exit=0'
        '[M24_BROKEN] direct_err=109 early_reader_exit=13 early_child_exit=7 early_child_wr_err=109'
        '[M24_XXD_STDIN] in_bytes=48 out_bytes=204 exact=OK exit=0'
        '[EXTM24] Blocking sync & console redirection PASS (sync=0, pipes=0, files=0, procs=0, leaked_pfn=0, idle_hlt='
        '[EXTM24_64] Blocking sync & stdin/stdout/stderr redirection PASS (0 leaked sync, 0 leaked pipes, 0 leaked pages)'
        '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
    )
    local m
    for m in "${required[@]}"; do
        if ! printf '%s\n' "${clean}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M24] Missing required marker: ${m}" >&2
            return 1
        fi
    done

    local forbidden=(
        '[EXTM24] FAIL:'
        '[EXTM24_64] Blocking sync & stdin/stdout/stderr redirection FAIL'
        '*** STOP:'
        'DOUBLE KERNEL EXCEPTION'
    )
    for m in "${forbidden[@]}"; do
        if printf '%s\n' "${clean}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M24] Forbidden error marker found: ${m}" >&2
            return 1
        fi
    done

    # Assert strictly positive idle_hlt, blk_wr, and blk_sw counters
    local block_line stream_line idle_val bsw_val bwr_val ssw_val
    block_line="$(printf '%s\n' "${clean}" | grep -F '[M24_BLOCK]' | head -n 1)"
    stream_line="$(printf '%s\n' "${clean}" | grep -F '[M24_STREAM]' | head -n 1)"
    idle_val="$(printf '%s\n' "${block_line}" | sed -n 's/.*idle_hlt=\([0-9][0-9]*\).*/\1/p')"
    bsw_val="$(printf '%s\n' "${block_line}" | sed -n 's/.*blk_sw=\([0-9][0-9]*\).*/\1/p')"
    bwr_val="$(printf '%s\n' "${stream_line}" | sed -n 's/.*blk_wr=\([0-9][0-9]*\).*/\1/p')"
    ssw_val="$(printf '%s\n' "${stream_line}" | sed -n 's/.*blk_sw=\([0-9][0-9]*\).*/\1/p')"
    if [ -z "${idle_val}" ] || [ "${idle_val}" -lt 1 ]; then
        echo "[VERIFY_QEMU_M24] Expected idle_hlt >= 1 in [M24_BLOCK], got '${idle_val:-none}'" >&2
        return 1
    fi
    if [ -z "${bsw_val}" ] || [ "${bsw_val}" -lt 1 ]; then
        echo "[VERIFY_QEMU_M24] Expected blk_sw >= 1 in [M24_BLOCK], got '${bsw_val:-none}'" >&2
        return 1
    fi
    if [ -z "${bwr_val}" ] || [ "${bwr_val}" -lt 1 ]; then
        echo "[VERIFY_QEMU_M24] Expected blk_wr >= 1 in [M24_STREAM], got '${bwr_val:-none}'" >&2
        return 1
    fi
    if [ -z "${ssw_val}" ] || [ "${ssw_val}" -lt 1 ]; then
        echo "[VERIFY_QEMU_M24] Expected blk_sw >= 1 in [M24_STREAM], got '${ssw_val:-none}'" >&2
        return 1
    fi

    # Strict ordering across the 9 M24 markers
    local seq=(
        '[M24_SYNC]'
        '[M24_WAIT]'
        '[M24_BLOCK]'
        '[M24_REDIR_NEG]'
        '[M24_STREAM]'
        '[M24_BROKEN]'
        '[M24_XXD_STDIN]'
        '[EXTM24] Blocking sync & console redirection PASS'
        '[EXTM24_64] Blocking sync & stdin/stdout/stderr redirection PASS'
    )
    local prev_ln=0 cur_ln
    for m in "${seq[@]}"; do
        cur_ln="$(printf '%s\n' "${clean}" | grep -Fn "${m}" | head -n 1 | cut -d: -f1)"
        if [ -z "${cur_ln}" ] || [ "${cur_ln}" -le "${prev_ln}" ]; then
            echo "[VERIFY_QEMU_M24] Out-of-order marker: ${m} (line ${cur_ln:-none} <= ${prev_ln})" >&2
            return 1
        fi
        prev_ln="${cur_ln}"
    done
    return 0
}

run_m24_self_test() {
    local good_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m24.log"
        cat << 'M24_GOOD_EOF' > "${good_log}"
[M24_SYNC] event_bcast=2 auto_single=1 mutex_rec=OK mutex_not_owner=288 mutex_abandoned=0x80 sem_prev=1 sem_overflow=298 sem_bad=87
[M24_WAIT] any_idx=1 all_partial_preserved=1 all_ok=0 dup_err=87 timeout=0x102 named_err=50 bad_handle=6
[M24_BLOCK] sleep_ms=20 wait_ms=20 idle_hlt=4 blk_sw=2 deadlock_err=1131
[M24_REDIR_NEG] unredir_stdin_eof=0 bad_in_dir=6 bad_out_dir=6 bad_err_dir=6 non_inherit=6 missing_exe=2 pipe_leak=0
[M24_STREAM] cycles=2 bytes=6144 buf_sz=2048 blk_wr=6 blk_rd=4 blk_sw=12 stdout_xor=OK stderr_iso=OK exit=0
[M24_BROKEN] direct_err=109 early_reader_exit=13 early_child_exit=7 early_child_wr_err=109
[M24_XXD_STDIN] in_bytes=48 out_bytes=204 exact=OK exit=0
[EXTM24] Blocking sync & console redirection PASS (sync=0, pipes=0, files=0, procs=0, leaked_pfn=0, idle_hlt=9, blk_wr=6, blk_sw=24)
[EXTM24_64] Blocking sync & stdin/stdout/stderr redirection PASS (0 leaked sync, 0 leaked pipes, 0 leaked pages)
[CI64] Guest completion signal: PASS (isa-debug-exit=33)
M24_GOOD_EOF
    fi

    if ! verify_m24_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M24] FAIL: good M24 log was rejected" >&2; return 1
    fi

    # 1. Abandoned mutex status regression (0x80 -> 0x00)
    sed 's/mutex_abandoned=0x80/mutex_abandoned=0x00/' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m24_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M24] FAIL: abandoned mutex regression not rejected" >&2; return 1
    fi

    # 2. Non-atomic bWaitAll partial-signal consumption
    sed 's/all_partial_preserved=1/all_partial_preserved=0/' "${good_log}" > "${tmpdir}/m2.log"
    if verify_m24_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M24] FAIL: partial bWaitAll consumption not rejected" >&2; return 1
    fi

    # 3. Busy-polling regression (idle_hlt=0 in [M24_BLOCK])
    sed '/\[M24_BLOCK\]/s/idle_hlt=[0-9][0-9]*/idle_hlt=0/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m24_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M24] FAIL: idle_hlt=0 not rejected" >&2; return 1
    fi

    # 4. Missing pipe write backpressure (blk_wr=0 in [M24_STREAM])
    sed '/\[M24_STREAM\]/s/blk_wr=[0-9][0-9]*/blk_wr=0/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m24_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M24] FAIL: blk_wr=0 not rejected" >&2; return 1
    fi

    # 5. stderr stream isolation failure
    sed 's/stderr_iso=OK/stderr_iso=MIXED/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m24_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M24] FAIL: stderr_iso=MIXED not rejected" >&2; return 1
    fi

    # 6. Missing unmodified XXD.EXE stdin pipe oracle
    grep -Fv '[M24_XXD_STDIN]' "${good_log}" > "${tmpdir}/m6.log" || true
    if verify_m24_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M24] FAIL: missing [M24_XXD_STDIN] not rejected" >&2; return 1
    fi

    # 7. Sync object leak (sync=1 instead of sync=0)
    sed 's/sync=0,/sync=1,/' "${good_log}" > "${tmpdir}/m7.log"
    if verify_m24_log "${tmpdir}/m7.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M24] FAIL: leaked sync=1 not rejected" >&2; return 1
    fi

    # 8. Injected [EXTM24] FAIL marker
    cp "${good_log}" "${tmpdir}/m8.log"
    echo "[EXTM24] FAIL: injected failure" >> "${tmpdir}/m8.log"
    if verify_m24_log "${tmpdir}/m8.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M24] FAIL: injected [EXTM24] FAIL not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_M24] PASS (8/8 negative M24 log mutations rejected)"
    return 0
}


verify_m25_log() {
    local log="$1"
    local persist_log="${2:-}"
    if [ ! -f "${log}" ]; then
        echo "[VERIFY_QEMU_M25] Missing Boot 1 log file: ${log}" >&2
        return 1
    fi
    local clean
    clean="$(tr -d '\r' < "${log}")"

    local required=(
        '[M25_DIR] work=OK dup_err=183 notempty_err=145 deldir_err=5 bad83_err=3 rmdir=OK root_err=5'
        '[M25_CWD] init=C:\APEX rel=OK full=C:\WORK\SUB2\NOTE.TXT part=NOTE.TXT busy_err=32 notdir_err=267'
        '[M25_SEEK] oa_new=0 oa_ex=183 neg_err=131 grow=5004 trunc=20 ext=32 append=36 shrink=256'
        '[M25_RENAME] share_del=32 share_mv=32 exists_err=183 same_dir=OK replace=OK xdir_file=OK xdir_dir=OK cycle_err=87'
        '[M25_ENUM] all=6 star_dot_star=6 txt=2 qmark=2 nomatch_err=2 end_err=18 dclose_err=6'
        '[M25_FAULT] mkdir_rb=29 del_rb=29 mv_rb=29 wr_rb=29 intact=OK'
        '[M25_CRT] bad_cwd_err=3 exit=0 crt_bytes=34 exact=OK'
        '[M25_XXD_SUB] cwd=C:\WORK\SUB2 out_bytes=204 exact=OK exit=0'
        '[EXTM25] PASS files=0 finds=0 pipes=0 procs=0 sync=0 leaked_pfn=0'
        '[EXTM25_64] FAT32 namespace & CRT file operations PASS (0 leaked finds, 0 leaked files, 0 leaked pages)'
        '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
    )
    local m
    for m in "${required[@]}"; do
        if ! printf '%s\n' "${clean}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M25] Missing required Boot 1 marker: ${m}" >&2
            return 1
        fi
    done

    local forbidden=(
        '[EXTM25] FAIL'
        '[EXTM25C] FAIL'
        '[EXTM25_64] FAT32 namespace & CRT file operations FAIL'
        '*** STOP:'
        'DOUBLE KERNEL EXCEPTION'
    )
    for m in "${forbidden[@]}"; do
        if printf '%s\n' "${clean}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M25] Forbidden error marker found in Boot 1 log: ${m}" >&2
            return 1
        fi
    done

    local seq=(
        '[M25_DIR]'
        '[M25_CWD]'
        '[M25_SEEK]'
        '[M25_RENAME]'
        '[M25_ENUM]'
        '[M25_FAULT]'
        '[M25_CRT]'
        '[M25_XXD_SUB]'
        '[EXTM25] PASS'
        '[EXTM25_64] FAT32 namespace & CRT file operations PASS'
    )
    local prev_ln=0 cur_ln
    for m in "${seq[@]}"; do
        cur_ln="$(printf '%s\n' "${clean}" | grep -Fn "${m}" | head -n 1 | cut -d: -f1)"
        if [ -z "${cur_ln}" ] || [ "${cur_ln}" -le "${prev_ln}" ]; then
            echo "[VERIFY_QEMU_M25] Out-of-order marker: ${m} (line ${cur_ln:-none} <= ${prev_ln})" >&2
            return 1
        fi
        prev_ln="${cur_ln}"
    done

    if [ -n "${persist_log}" ]; then
        if [ ! -f "${persist_log}" ]; then
            echo "[VERIFY_QEMU_M25] Missing Boot 2 persistence log file: ${persist_log}" >&2
            return 1
        fi
        local pclean
        pclean="$(tr -d '\r' < "${persist_log}")"
        local preq=(
            '[EXTM25_PERSIST] PASS persist=256 crt=34 xxd=204 mv1=16 inside=16 enum=7 absent=6 finds=0 files=0'
            '[EXTM25_64] Fresh-boot FAT32 namespace persistence PASS (0 leaked finds, 0 leaked files, 0 leaked pages)'
            '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
        )
        for m in "${preq[@]}"; do
            if ! printf '%s\n' "${pclean}" | grep -Fq "${m}"; then
                echo "[VERIFY_QEMU_M25] Missing required Boot 2 persistence marker: ${m}" >&2
                return 1
            fi
        done
        for m in "${forbidden[@]}"; do
            if printf '%s\n' "${pclean}" | grep -Fq "${m}"; then
                echo "[VERIFY_QEMU_M25] Forbidden error marker found in Boot 2 log: ${m}" >&2
                return 1
            fi
        done
    fi
    return 0
}

run_m25_self_test() {
    local good_log="${1:-}"
    local good_persist="${2:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m25_b1.log"
        cat << 'M25_GOOD_EOF' > "${good_log}"
[M25_DIR] work=OK dup_err=183 notempty_err=145 deldir_err=5 bad83_err=3 rmdir=OK root_err=5
[M25_CWD] init=C:\APEX rel=OK full=C:\WORK\SUB2\NOTE.TXT part=NOTE.TXT busy_err=32 notdir_err=267
[M25_SEEK] oa_new=0 oa_ex=183 neg_err=131 grow=5004 trunc=20 ext=32 append=36 shrink=256
[M25_RENAME] share_del=32 share_mv=32 exists_err=183 same_dir=OK replace=OK xdir_file=OK xdir_dir=OK cycle_err=87
[M25_ENUM] all=6 star_dot_star=6 txt=2 qmark=2 nomatch_err=2 end_err=18 dclose_err=6
[M25_FAULT] mkdir_rb=29 del_rb=29 mv_rb=29 wr_rb=29 intact=OK
[M25_CRT] bad_cwd_err=3 exit=0 crt_bytes=34 exact=OK
[M25_XXD_SUB] cwd=C:\WORK\SUB2 out_bytes=204 exact=OK exit=0
[EXTM25] PASS files=0 finds=0 pipes=0 procs=0 sync=0 leaked_pfn=0
[EXTM25_64] FAT32 namespace & CRT file operations PASS (0 leaked finds, 0 leaked files, 0 leaked pages)
[CI64] Guest completion signal: PASS (isa-debug-exit=33)
M25_GOOD_EOF
    fi

    if [ -z "${good_persist}" ] || [ ! -f "${good_persist}" ]; then
        good_persist="${tmpdir}/good_m25_b2.log"
        cat << 'M25_PERSIST_EOF' > "${good_persist}"
[EXTM25_PERSIST] PASS persist=256 crt=34 xxd=204 mv1=16 inside=16 enum=7 absent=6 finds=0 files=0
[EXTM25_64] Fresh-boot FAT32 namespace persistence PASS (0 leaked finds, 0 leaked files, 0 leaked pages)
[CI64] Guest completion signal: PASS (isa-debug-exit=33)
M25_PERSIST_EOF
    fi

    if ! verify_m25_log "${good_log}" "${good_persist}"; then
        echo "[HARNESS_SELF_TEST_M25] FAIL: good M25 Boot1+Boot2 logs were rejected" >&2; return 1
    fi

    # 1. Duplicate CreateDirectoryA error code regression (183 -> 80)
    sed 's/dup_err=183/dup_err=80/' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m25_log "${tmpdir}/m1.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M25] FAIL: dup_err regression not rejected" >&2; return 1
    fi

    # 2. Non-empty RemoveDirectoryA error code regression (145 -> 5)
    sed 's/notempty_err=145/notempty_err=5/' "${good_log}" > "${tmpdir}/m2.log"
    if verify_m25_log "${tmpdir}/m2.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M25] FAIL: notempty_err regression not rejected" >&2; return 1
    fi

    # 3. CWD sharing-violation regression (busy_err=32 -> 0)
    sed 's/busy_err=32/busy_err=0/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m25_log "${tmpdir}/m3.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M25] FAIL: CWD busy_err regression not rejected" >&2; return 1
    fi

    # 4. Append size regression (append=36 -> append=4)
    sed 's/append=36/append=4/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m25_log "${tmpdir}/m4.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M25] FAIL: append size regression not rejected" >&2; return 1
    fi

    # 5. Cross-dir subdirectory move regression
    sed 's/xdir_dir=OK/xdir_dir=FAIL/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m25_log "${tmpdir}/m5.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M25] FAIL: xdir_dir regression not rejected" >&2; return 1
    fi

    # 6. Directory enumeration terminal error regression (18 -> 0)
    sed 's/end_err=18/end_err=0/' "${good_log}" > "${tmpdir}/m6.log"
    if verify_m25_log "${tmpdir}/m6.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M25] FAIL: enum end_err regression not rejected" >&2; return 1
    fi

    # 7. Fault rollback corruption regression
    sed 's/intact=OK/intact=CORRUPT/' "${good_log}" > "${tmpdir}/m7.log"
    if verify_m25_log "${tmpdir}/m7.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M25] FAIL: fault rollback corruption not rejected" >&2; return 1
    fi

    # 8. Missing unmodified XXD.EXE subdir oracle
    grep -Fv '[M25_XXD_SUB]' "${good_log}" > "${tmpdir}/m8.log" || true
    if verify_m25_log "${tmpdir}/m8.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M25] FAIL: missing [M25_XXD_SUB] not rejected" >&2; return 1
    fi

    # 9. Leaked find handle (finds=0 -> finds=1)
    sed '/\[EXTM25\] PASS/s/finds=0/finds=1/' "${good_log}" > "${tmpdir}/m9.log"
    if verify_m25_log "${tmpdir}/m9.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M25] FAIL: leaked finds=1 not rejected" >&2; return 1
    fi

    # 10. Boot 2 fresh-boot persistence regression (persist=256 -> persist=0)
    sed 's/persist=256/persist=0/' "${good_persist}" > "${tmpdir}/m10_b2.log"
    if verify_m25_log "${good_log}" "${tmpdir}/m10_b2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M25] FAIL: Boot 2 persistence regression not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_M25] PASS (10/10 negative M25 log mutations rejected)"
    return 0
}

verify_m26_log() {
    local log="$1"
    if [ ! -f "${log}" ]; then
        echo "[VERIFY_QEMU_M26] Missing log file: ${log}" >&2
        return 1
    fi
    local clean
    clean="$(tr -d '\r' < "${log}")"

    local required=(
        '[M26_NEG] bad_dib=10 sel_del=0 dual_dc=0 win_sel=0 bad_dc=2 bad_rop=3 cycle36=OK stale_err=1400 lb_oob=OK ro_edit=OK'
        '[M26_DIB] td=OK bu=OK selfblit4=OK negclamp=OK rop=OK clip=OK textext=OK'
        '[M26_READY] td=120x80 bu=100x80 off=140x80 ctrls=7 lb=12'
        '[M26_BTN_APPLY] clicks=1 locked=0 edit=hiacz en_chg=5'
        '[M26_BTN_SPACE] add_clicks=1 lb_cnt=13 focus_id=102'
        '[M26_LIST_SCROLL] sel=12 top=7 sb_top5=1 item=hiacz sel_chg=4'
        '[M26_OCCLUDED] overlay=OK bubble_key=O main_repaint=1'
        '[EXTM26] PASS wins=0 brushes=0 dcs=0 bmps=0 rgns=0'
        '[EXTM26_64] Bitmap GUI & reusable controls PASS (0 leaked windows, 0 leaked brushes, 0 leaked dcs, 0 leaked bitmaps, 0 leaked rgns, 0 leaked pages)'
        '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
    )
    local m
    for m in "${required[@]}"; do
        if ! printf '%s\n' "${clean}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M26] Missing required marker: ${m}" >&2
            return 1
        fi
    done

    local forbidden=(
        '[EXTM26] FAIL'
        '[EXTM26_64] FAIL'
        '*** STOP:'
        'DOUBLE KERNEL EXCEPTION'
    )
    for m in "${forbidden[@]}"; do
        if printf '%s\n' "${clean}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M26] Forbidden error marker found: ${m}" >&2
            return 1
        fi
    done

    local seq=(
        '[M26_NEG]'
        '[M26_DIB]'
        '[M26_READY]'
        '[M26_BTN_APPLY]'
        '[M26_BTN_SPACE]'
        '[M26_LIST_SCROLL]'
        '[M26_OCCLUDED]'
        '[EXTM26] PASS'
        '[EXTM26_64] Bitmap GUI & reusable controls PASS'
    )
    local prev_ln=0 cur_ln
    for m in "${seq[@]}"; do
        cur_ln="$(printf '%s\n' "${clean}" | grep -Fn "${m}" | head -n 1 | cut -d: -f1)"
        if [ -z "${cur_ln}" ] || [ "${cur_ln}" -le "${prev_ln}" ]; then
            echo "[VERIFY_QEMU_M26] Out-of-order marker: ${m} (line ${cur_ln:-none} <= ${prev_ln})" >&2
            return 1
        fi
        prev_ln="${cur_ln}"
    done
    return 0
}

run_m26_self_test() {
    local good_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m26.log"
        cat << 'M26_GOOD_EOF' > "${good_log}"
[M26_NEG] bad_dib=10 sel_del=0 dual_dc=0 win_sel=0 bad_dc=2 bad_rop=3 cycle36=OK stale_err=1400 lb_oob=OK ro_edit=OK
[M26_DIB] td=OK bu=OK selfblit4=OK negclamp=OK rop=OK clip=OK textext=OK
[M26_READY] td=120x80 bu=100x80 off=140x80 ctrls=7 lb=12
[M26_BTN_APPLY] clicks=1 locked=0 edit=hiacz en_chg=5
[M26_BTN_SPACE] add_clicks=1 lb_cnt=13 focus_id=102
[M26_LIST_SCROLL] sel=12 top=7 sb_top5=1 item=hiacz sel_chg=4
[M26_OCCLUDED] overlay=OK bubble_key=O main_repaint=1
[EXTM26] PASS wins=0 brushes=0 dcs=0 bmps=0 rgns=0
[EXTM26_64] Bitmap GUI & reusable controls PASS (0 leaked windows, 0 leaked brushes, 0 leaked dcs, 0 leaked bitmaps, 0 leaked rgns, 0 leaked pages)
[CI64] Guest completion signal: PASS (isa-debug-exit=33)
M26_GOOD_EOF
    fi

    if ! verify_m26_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M26] FAIL: good M26 log was rejected" >&2; return 1
    fi

    # 1. Invalid DIB rejection count regression (bad_dib=10 -> 9)
    sed 's/bad_dib=10/bad_dib=9/' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m26_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M26] FAIL: bad_dib regression not rejected" >&2; return 1
    fi

    # 2. Selected-bitmap deletion guard regression (sel_del=0 -> 1)
    sed 's/sel_del=0/sel_del=1/' "${good_log}" > "${tmpdir}/m2.log"
    if verify_m26_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M26] FAIL: sel_del regression not rejected" >&2; return 1
    fi

    # 3. 4-direction overlapping self-blit regression
    sed 's/selfblit4=OK/selfblit4=FAIL/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m26_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M26] FAIL: selfblit4 regression not rejected" >&2; return 1
    fi

    # 4. Disabled button click swallow regression (locked=0 -> 1)
    sed 's/locked=0/locked=1/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m26_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M26] FAIL: disabled button click not rejected" >&2; return 1
    fi

    # 5. TAB+SPACE keyboard button / listbox add regression (lb_cnt=13 -> 12)
    sed 's/lb_cnt=13/lb_cnt=12/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m26_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M26] FAIL: lb_cnt regression not rejected" >&2; return 1
    fi

    # 6. Listbox scrollbar scrollback regression (sb_top5=1 -> 0)
    sed 's/sb_top5=1/sb_top5=0/' "${good_log}" > "${tmpdir}/m6.log"
    if verify_m26_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M26] FAIL: listbox scroll regression not rejected" >&2; return 1
    fi

    # 7. Missing occlusion repaint marker
    grep -Fv '[M26_OCCLUDED]' "${good_log}" > "${tmpdir}/m7.log" || true
    if verify_m26_log "${tmpdir}/m7.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M26] FAIL: missing [M26_OCCLUDED] not rejected" >&2; return 1
    fi

    # 8. Leaked bitmap handle (bmps=0 -> bmps=1)
    sed '/\[EXTM26\] PASS/s/bmps=0/bmps=1/' "${good_log}" > "${tmpdir}/m8.log"
    if verify_m26_log "${tmpdir}/m8.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M26] FAIL: leaked bmps=1 not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_M26] PASS (8/8 negative M26 log mutations rejected)"
    return 0
}


verify_m27_log() {
    local log="$1"
    local persist_log="${2:-}"
    if [ ! -f "${log}" ]; then
        echo "[VERIFY_QEMU_M27] Missing Boot 1 log file: ${log}" >&2
        return 1
    fi
    local clean
    clean="$(tr -d '\r' < "${log}")"

    local req_fixed=(
        '[EXTM27_64] Third-party utilities (md2html/minigzip/xxd) PASS (0 leaked finds, 0 leaked files, 0 leaked pipes, 0 leaked procs, 0 leaked sync, 0 leaked pages)'
        '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
    )
    local m
    for m in "${req_fixed[@]}"; do
        if ! printf '%s\n' "${clean}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M27] Missing required Boot 1 marker: ${m}" >&2
            return 1
        fi
    done

    local req_regex=(
        '^\[M27_MD4C\] ver=0\.6\.0 gfm=[1-9][0-9]*:[0-9A-F]{8} xhtml=[1-9][0-9]*:[0-9A-F]{8} sub=[1-9][0-9]*:[0-9A-F]{8}$'
        '^\[M27_ZLIB\] ver=1\.3\.2 bin_gz=[1-9][0-9]*:[0-9A-F]{8} rt=4096 os=10 file_gz=[1-9][0-9]*:[0-9A-F]{8} unlink=OK$'
        '^\[M27_CHAIN\] htm=[1-9][0-9]* gz=[1-9][0-9]*:[0-9A-F]{8} rt=OK xxd=204:[0-9A-F]{8}$'
        '^\[M27_NEG\] md_flag=[1-9][0-9]* md_miss=[1-9][0-9]* gz_miss=[1-9][0-9]* gz_bad=[1-9][0-9]* stderr_all=OK$'
        '^\[EXTM27\] PASS utils=3 artifacts=11 neg=4 manifest_crc=[0-9A-F]{8} files=0 finds=0 pipes=0 procs=0 sync=0$'
    )
    for m in "${req_regex[@]}"; do
        if ! printf '%s\n' "${clean}" | grep -Eq "${m}"; then
            echo "[VERIFY_QEMU_M27] Missing or malformed Boot 1 marker matching: ${m}" >&2
            return 1
        fi
    done

    local forbidden=(
        '[EXTM27] FAIL'
        '[EXTM27_64] Third-party utilities FAIL'
        '*** STOP:'
        'DOUBLE KERNEL EXCEPTION'
    )
    for m in "${forbidden[@]}"; do
        if printf '%s\n' "${clean}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M27] Forbidden error marker found in Boot 1 log: ${m}" >&2
            return 1
        fi
    done

    local seq=(
        '[M27_MD4C]'
        '[M27_ZLIB]'
        '[M27_CHAIN]'
        '[M27_NEG]'
        '[EXTM27] PASS'
        '[EXTM27_64] Third-party utilities (md2html/minigzip/xxd) PASS'
    )
    local prev_ln=0 cur_ln
    for m in "${seq[@]}"; do
        cur_ln="$(printf '%s\n' "${clean}" | grep -Fn "${m}" | head -n 1 | cut -d: -f1)"
        if [ -z "${cur_ln}" ] || [ "${cur_ln}" -le "${prev_ln}" ]; then
            echo "[VERIFY_QEMU_M27] Out-of-order marker: ${m} (line ${cur_ln:-none} <= ${prev_ln})" >&2
            return 1
        fi
        prev_ln="${cur_ln}"
    done

    local b1_crc
    b1_crc="$(printf '%s\n' "${clean}" | grep -E '^\[EXTM27\] PASS ' | head -n 1 | sed -n 's/.*manifest_crc=\([0-9A-F]\{8\}\).*/\1/p')"
    if [ -z "${b1_crc}" ]; then
        echo "[VERIFY_QEMU_M27] Could not extract Boot 1 manifest_crc" >&2
        return 1
    fi

    if [ -n "${persist_log}" ]; then
        if [ ! -f "${persist_log}" ]; then
            echo "[VERIFY_QEMU_M27] Missing Boot 2 persistence log file: ${persist_log}" >&2
            return 1
        fi
        local pclean
        pclean="$(tr -d '\r' < "${persist_log}")"
        local preq=(
            "[EXTM27_PERSIST] PASS files=11 unlinked_absent=OK manifest_crc=${b1_crc} leaks=0"
            '[EXTM27_64] Fresh-boot third-party utility persistence PASS (0 leaked finds, 0 leaked files, 0 leaked pages)'
            '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
        )
        for m in "${preq[@]}"; do
            if ! printf '%s\n' "${pclean}" | grep -Fq "${m}"; then
                echo "[VERIFY_QEMU_M27] Missing required Boot 2 persistence marker: ${m}" >&2
                return 1
            fi
        done
        for m in "${forbidden[@]}"; do
            if printf '%s\n' "${pclean}" | grep -Fq "${m}"; then
                echo "[VERIFY_QEMU_M27] Forbidden error marker found in Boot 2 log: ${m}" >&2
                return 1
            fi
        done
    fi
    return 0
}

run_m27_self_test() {
    local good_log="${1:-}"
    local good_persist="${2:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m27_b1.log"
        cat << 'M27_GOOD_EOF' > "${good_log}"
[M27_MD4C] ver=0.6.0 gfm=3912:1A2B3C4D xhtml=4220:5E6F7081 sub=3880:9ABCDEF0
[M27_ZLIB] ver=1.3.2 bin_gz=954:11223344 rt=4096 os=10 file_gz=1042:55667788 unlink=OK
[M27_CHAIN] htm=3912 gz=1410:AABBCCDD rt=OK xxd=204:12345678
[M27_NEG] md_flag=1 md_miss=1 gz_miss=1 gz_bad=1 stderr_all=OK
[EXTM27] PASS utils=3 artifacts=11 neg=4 manifest_crc=CAFEBABE files=0 finds=0 pipes=0 procs=0 sync=0
[EXTM27_64] Third-party utilities (md2html/minigzip/xxd) PASS (0 leaked finds, 0 leaked files, 0 leaked pipes, 0 leaked procs, 0 leaked sync, 0 leaked pages)
[CI64] Guest completion signal: PASS (isa-debug-exit=33)
M27_GOOD_EOF
    fi

    if [ -z "${good_persist}" ] || [ ! -f "${good_persist}" ]; then
        local b1_crc
        b1_crc="$(tr -d '\r' < "${good_log}" | grep -E '^\[EXTM27\] PASS ' | head -n 1 | sed -n 's/.*manifest_crc=\([0-9A-F]\{8\}\).*/\1/p')"
        good_persist="${tmpdir}/good_m27_b2.log"
        cat << M27_PERSIST_EOF > "${good_persist}"
[EXTM27_PERSIST] PASS files=11 unlinked_absent=OK manifest_crc=${b1_crc} leaks=0
[EXTM27_64] Fresh-boot third-party utility persistence PASS (0 leaked finds, 0 leaked files, 0 leaked pages)
[CI64] Guest completion signal: PASS (isa-debug-exit=33)
M27_PERSIST_EOF
    fi

    if ! verify_m27_log "${good_log}" "${good_persist}"; then
        echo "[HARNESS_SELF_TEST_M27] FAIL: good M27 Boot1+Boot2 logs were rejected" >&2; return 1
    fi

    # 1. md4c version drift (0.6.0 -> 0.5.0)
    sed 's/ver=0\.6\.0/ver=0.5.0/' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m27_log "${tmpdir}/m1.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M27] FAIL: md4c version drift not rejected" >&2; return 1
    fi

    # 2. zlib binary round-trip length regression (rt=4096 -> rt=4095)
    sed 's/rt=4096/rt=4095/' "${good_log}" > "${tmpdir}/m2.log"
    if verify_m27_log "${tmpdir}/m2.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M27] FAIL: zlib rt=4095 regression not rejected" >&2; return 1
    fi

    # 3. zlib RFC 1952 OS byte mismatch (os=10 -> os=3)
    sed 's/os=10/os=3/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m27_log "${tmpdir}/m3.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M27] FAIL: zlib os=3 regression not rejected" >&2; return 1
    fi

    # 4. In-place compress/decompress unlink failure
    sed 's/unlink=OK/unlink=FAIL/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m27_log "${tmpdir}/m4.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M27] FAIL: unlink=FAIL not rejected" >&2; return 1
    fi

    # 5. Chained xxd output byte length drift (xxd=204: -> xxd=100:)
    sed 's/xxd=204:/xxd=100:/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m27_log "${tmpdir}/m5.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M27] FAIL: xxd=100 length drift not rejected" >&2; return 1
    fi

    # 6. Negative error-exit regression (corrupt gzip returns 0)
    sed 's/gz_bad=[0-9][0-9]*/gz_bad=0/' "${good_log}" > "${tmpdir}/m6.log"
    if verify_m27_log "${tmpdir}/m6.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M27] FAIL: gz_bad=0 regression not rejected" >&2; return 1
    fi

    # 7. Missing chained pipeline marker
    grep -Fv '[M27_CHAIN]' "${good_log}" > "${tmpdir}/m7.log" || true
    if verify_m27_log "${tmpdir}/m7.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M27] FAIL: missing [M27_CHAIN] not rejected" >&2; return 1
    fi

    # 8. Leaked pipe handle (pipes=0 -> pipes=1)
    sed '/\[EXTM27\] PASS/s/pipes=0/pipes=1/' "${good_log}" > "${tmpdir}/m8.log"
    if verify_m27_log "${tmpdir}/m8.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M27] FAIL: leaked pipes=1 not rejected" >&2; return 1
    fi

    # 9. Out-of-order marker sequence ([M27_ZLIB] emitted before [M27_MD4C])
    awk '
        /^\[M27_MD4C\]/ { md=$0; next }
        /^\[M27_ZLIB\]/ { print $0; if (md != "") { print md; md="" } next }
        { print }
    ' "${good_log}" > "${tmpdir}/m9.log"
    if verify_m27_log "${tmpdir}/m9.log" "${good_persist}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M27] FAIL: out-of-order [M27_ZLIB]/[M27_MD4C] not rejected" >&2; return 1
    fi

    # 10. Boot 2 fresh-boot manifest_crc mismatch
    sed 's/manifest_crc=[0-9A-F]\{8\}/manifest_crc=00000000/' "${good_persist}" > "${tmpdir}/m10_b2.log"
    if grep -Fq 'manifest_crc=00000000' "${good_log}"; then
        sed 's/manifest_crc=[0-9A-F]\{8\}/manifest_crc=FFFFFFFF/' "${good_persist}" > "${tmpdir}/m10_b2.log"
    fi
    if verify_m27_log "${good_log}" "${tmpdir}/m10_b2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M27] FAIL: Boot 2 manifest_crc mismatch not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_M27] PASS (10/10 negative M27 log mutations rejected)"
    return 0
}

verify_m28_log() {
    local b1_log="${1:-}"
    local b2_log="${2:-}"
    if [ -z "${b1_log}" ] || [ ! -f "${b1_log}" ]; then
        echo "[VERIFY_QEMU_M28] FAIL: Boot 1 log not found: ${b1_log}" >&2
        return 1
    fi
    if [ -z "${b2_log}" ] || [ ! -f "${b2_log}" ]; then
        echo "[VERIFY_QEMU_M28] FAIL: Boot 2 log not found: ${b2_log}" >&2
        return 1
    fi

    local c1 c2
    c1="$(tr -d '\r' < "${b1_log}")"
    c2="$(tr -d '\r' < "${b2_log}")"

    # Reject fatal/fail markers in either boot
    for bad in '[EXTM28_FAIL]' 'BugCheck' 'KERNEL PANIC' 'clean=0' 'leaks=1'; do
        if printf '%s\n' "${c1}" | grep -Fq "${bad}"; then
            echo "[VERIFY_QEMU_M28] FAIL: forbidden marker '${bad}' in Boot 1 log" >&2
            return 1
        fi
        if printf '%s\n' "${c2}" | grep -Fq "${bad}"; then
            echo "[VERIFY_QEMU_M28] FAIL: forbidden marker '${bad}' in Boot 2 log" >&2
            return 1
        fi
    done

    # Required Boot 1 markers (desktop launch -> pipeline -> save -> neg -> restore -> missing app -> exit)
    local req_b1=(
        '[OOBE] WELCOME_READY'
        '[SHELL] LOGON_READY'
        '[SHELL] READY wnd=2'
        '[SHELL] START_MENU open=1'
        '[SHELL_LAUNCH] path=\APEX\EXTM28.EXE'
        '[EXTM28_READY] hwnd=OK controls=9 dib=2'
        '[EXTM28_PRESET] sel=1'
        '[EXTM28_EDIT] len=5 text=m28ok'
        '[EXTM28_RUN] preset=1 '
        'rt=OK '
        'tag=m28ok leaks=0'
        '[EXTM28_SAVE] dir=C:\M28 files=5 note_len=19 state_crc='
        '[EXTM28_NEG] rc=1 stderr_len='
        '[EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0'
        '[SHELL_RETURN] path=\APEX\EXTM28.EXE '
        'win=0 brush=0 dc=0 bmp=0 rgn=0 files=0 finds=0 pipes=0 procs=0 sync=0 pg_delta=0 wnd_cnt=2->2 clean=1'
        '[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1'
        '[SHELL_LAUNCH_ERR] path=\APEX\NOAPP.EXE '
        '[SHELL] DESKTOP_ERR_RECOVERED app=NOAPP.EXE leaks=0'
        '[SHELL] EXIT clean=1'
    )
    local m
    for m in "${req_b1[@]}"; do
        if ! printf '%s\n' "${c1}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M28] FAIL: Boot 1 missing required marker: ${m}" >&2
            return 1
        fi
    done

    # Verify non-zero stderr_len on negative child utility test
    local neg_len
    neg_len="$(printf '%s\n' "${c1}" | sed -n 's/.*\[EXTM28_NEG\] rc=1 stderr_len=\([0-9][0-9]*\) leaks=0.*/\1/p' | head -n 1)"
    if [ -z "${neg_len}" ] || [ "${neg_len}" -le 0 ]; then
        echo "[VERIFY_QEMU_M28] FAIL: Boot 1 [EXTM28_NEG] invalid stderr_len='${neg_len}'" >&2
        return 1
    fi

    # Required Boot 2 markers (cold boot -> desktop launch -> reopen -> close -> restore -> exit)
    local req_b2=(
        '[OOBE] WELCOME_READY'
        '[SHELL] LOGON_READY'
        '[SHELL] READY wnd=2'
        '[SHELL] START_MENU open=1'
        '[SHELL_LAUNCH] path=\APEX\EXTM28.EXE'
        '[EXTM28_READY] hwnd=OK controls=9 dib=2'
        '[EXTM28_REOPEN] files=5 preset=1 tag=m28ok '
        '[EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0'
        '[SHELL_RETURN] path=\APEX\EXTM28.EXE '
        'win=0 brush=0 dc=0 bmp=0 rgn=0 files=0 finds=0 pipes=0 procs=0 sync=0 pg_delta=0 wnd_cnt=2->2 clean=1'
        '[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1'
        '[SHELL] EXIT clean=1'
    )
    for m in "${req_b2[@]}"; do
        if ! printf '%s\n' "${c2}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M28] FAIL: Boot 2 missing required marker: ${m}" >&2
            return 1
        fi
    done

    # Cross-boot state_crc parity check
    local crc_b1 crc_b2
    crc_b1="$(printf '%s\n' "${c1}" | sed -n 's/.*\[EXTM28_SAVE\].*state_crc=\([0-9A-Fa-f]\{8\}\).*/\1/p' | head -n 1)"
    crc_b2="$(printf '%s\n' "${c2}" | sed -n 's/.*\[EXTM28_REOPEN\].*state_crc=\([0-9A-Fa-f]\{8\}\).*/\1/p' | head -n 1)"
    if [ -z "${crc_b1}" ] || [ -z "${crc_b2}" ] || [ "${crc_b1}" != "${crc_b2}" ]; then
        echo "[VERIFY_QEMU_M28] FAIL: cross-boot state_crc mismatch (b1='${crc_b1}' b2='${crc_b2}')" >&2
        return 1
    fi

    # Cross-boot htm/gz/xxd token parity check
    local h1 g1 x1 h2 g2 x2
    h1="$(printf '%s\n' "${c1}" | sed -n 's/.*\[EXTM28_RUN\].*htm=\([0-9][0-9]*:[0-9A-Fa-f]\{8\}\).*/\1/p' | head -n 1)"
    g1="$(printf '%s\n' "${c1}" | sed -n 's/.*\[EXTM28_RUN\].*gz=\([0-9][0-9]*:[0-9A-Fa-f]\{8\}\).*/\1/p' | head -n 1)"
    x1="$(printf '%s\n' "${c1}" | sed -n 's/.*\[EXTM28_RUN\].*xxd=\([0-9][0-9]*:[0-9A-Fa-f]\{8\}\).*/\1/p' | head -n 1)"
    h2="$(printf '%s\n' "${c2}" | sed -n 's/.*\[EXTM28_REOPEN\].*htm=\([0-9][0-9]*:[0-9A-Fa-f]\{8\}\).*/\1/p' | head -n 1)"
    g2="$(printf '%s\n' "${c2}" | sed -n 's/.*\[EXTM28_REOPEN\].*gz=\([0-9][0-9]*:[0-9A-Fa-f]\{8\}\).*/\1/p' | head -n 1)"
    x2="$(printf '%s\n' "${c2}" | sed -n 's/.*\[EXTM28_REOPEN\].*xxd=\([0-9][0-9]*:[0-9A-Fa-f]\{8\}\).*/\1/p' | head -n 1)"
    if [ -z "${h1}" ] || [ "${h1}" != "${h2}" ] || [ -z "${g1}" ] || [ "${g1}" != "${g2}" ] || [ -z "${x1}" ] || [ "${x1}" != "${x2}" ]; then
        echo "[VERIFY_QEMU_M28] FAIL: cross-boot payload CRC mismatch (htm=${h1}/${h2} gz=${g1}/${g2} xxd=${x1}/${x2})" >&2
        return 1
    fi
    return 0
}

run_m28_self_test() {
    local b1_in="${1:-}"
    local b2_in="${2:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    local good_b1="${tmpdir}/good_b1.log"
    local good_b2="${tmpdir}/good_b2.log"
    if [ -n "${b1_in}" ] && [ -f "${b1_in}" ] && [ -n "${b2_in}" ] && [ -f "${b2_in}" ]; then
        cp "${b1_in}" "${good_b1}"
        cp "${b2_in}" "${good_b2}"
    else
        cat > "${good_b1}" << 'SYN_B1'
[OOBE] WELCOME_READY
[SHELL] LOGON_READY
[SHELL] READY wnd=2
[SHELL] START_MENU open=1
[SHELL_LAUNCH] path=\APEX\EXTM28.EXE
[EXTM28_READY] hwnd=OK controls=9 dib=2
[EXTM28_PRESET] sel=1
[EXTM28_EDIT] len=5 text=m28ok
[EXTM28_RUN] preset=1 htm=4915:62410B5E gz=2086:8964B03E rt=OK xxd=204:35DB2013 tag=m28ok leaks=0
[EXTM28_SAVE] dir=C:\M28 files=5 note_len=19 state_crc=A1B2C3D4 leaks=0
[EXTM28_NEG] rc=1 stderr_len=31 leaks=0
[EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0
[SHELL_RETURN] path=\APEX\EXTM28.EXE exit=0x0000000000000000 win=0 brush=0 dc=0 bmp=0 rgn=0 files=0 finds=0 pipes=0 procs=0 sync=0 pg_delta=0 wnd_cnt=2->2 clean=1
[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1
[SHELL] START_MENU open=1
[SHELL_LAUNCH] path=\APEX\NOAPP.EXE
[SHELL_LAUNCH_ERR] path=\APEX\NOAPP.EXE status=0x00000000C0000034 leaks=0
[SHELL] DESKTOP_ERR_RECOVERED app=NOAPP.EXE leaks=0
[SHELL] START_MENU open=1
[SHELL] EXIT clean=1
SYN_B1
        cat > "${good_b2}" << 'SYN_B2'
[OOBE] WELCOME_READY
[SHELL] LOGON_READY
[SHELL] READY wnd=2
[SHELL] START_MENU open=1
[SHELL_LAUNCH] path=\APEX\EXTM28.EXE
[EXTM28_READY] hwnd=OK controls=9 dib=2
[EXTM28_REOPEN] files=5 preset=1 tag=m28ok htm=4915:62410B5E gz=2086:8964B03E xxd=204:35DB2013 state_crc=A1B2C3D4 leaks=0
[EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0
[SHELL_RETURN] path=\APEX\EXTM28.EXE exit=0x0000000000000000 win=0 brush=0 dc=0 bmp=0 rgn=0 files=0 finds=0 pipes=0 procs=0 sync=0 pg_delta=0 wnd_cnt=2->2 clean=1
[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1
[SHELL] START_MENU open=1
[SHELL] EXIT clean=1
SYN_B2
    fi

    if ! verify_m28_log "${good_b1}" "${good_b2}"; then
        echo "[HARNESS_SELF_TEST_M28] FAIL: baseline M28 logs rejected" >&2
        return 1
    fi

    # 1. Missing desktop Start menu launch marker
    grep -Fv '[SHELL_LAUNCH] path=\APEX\EXTM28.EXE' "${good_b1}" > "${tmpdir}/m1.log"
    if verify_m28_log "${tmpdir}/m1.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M28] FAIL: missing SHELL_LAUNCH not rejected" >&2; return 1
    fi

    # 2. Forbidden [EXTM28_FAIL] marker injected
    printf '%s\n' '[EXTM28_FAIL] where=injected' | cat "${good_b1}" - > "${tmpdir}/m2.log"
    if verify_m28_log "${tmpdir}/m2.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M28] FAIL: EXTM28_FAIL not rejected" >&2; return 1
    fi

    # 3. Non-zero page leak on SHELL_RETURN
    sed 's/pg_delta=0/pg_delta=1/' "${good_b1}" > "${tmpdir}/m3.log"
    if verify_m28_log "${tmpdir}/m3.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M28] FAIL: pg_delta=1 not rejected" >&2; return 1
    fi

    # 4. Desktop window count lost (2->1 instead of 2->2)
    sed 's/wnd_cnt=2->2/wnd_cnt=2->1/' "${good_b1}" > "${tmpdir}/m4.log"
    if verify_m28_log "${tmpdir}/m4.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M28] FAIL: wnd_cnt drift not rejected" >&2; return 1
    fi

    # 5. Leaked GDI bitmap on return
    sed 's/bmp=0/bmp=1/' "${good_b1}" > "${tmpdir}/m5.log"
    if verify_m28_log "${tmpdir}/m5.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M28] FAIL: bmp=1 leak not rejected" >&2; return 1
    fi

    # 6. Missing negative child error recovery ([EXTM28_NEG])
    grep -Fv '[EXTM28_NEG]' "${good_b1}" > "${tmpdir}/m6.log"
    if verify_m28_log "${tmpdir}/m6.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M28] FAIL: missing EXTM28_NEG not rejected" >&2; return 1
    fi

    # 7. Zero stderr_len on negative child test
    sed 's/stderr_len=[0-9][0-9]*/stderr_len=0/' "${good_b1}" > "${tmpdir}/m7.log"
    if verify_m28_log "${tmpdir}/m7.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M28] FAIL: stderr_len=0 not rejected" >&2; return 1
    fi

    # 8. Missing negative desktop shell launch recovery (NOAPP.EXE)
    grep -Fv '[SHELL] DESKTOP_ERR_RECOVERED' "${good_b1}" > "${tmpdir}/m8.log"
    if verify_m28_log "${tmpdir}/m8.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M28] FAIL: missing NOAPP recovery not rejected" >&2; return 1
    fi

    # 9. Cross-boot state_crc mismatch
    sed 's/state_crc=[0-9A-Fa-f]\{8\}/state_crc=00000000/' "${good_b2}" > "${tmpdir}/m9.log"
    if grep -Fq 'state_crc=00000000' "${good_b1}"; then
        sed 's/state_crc=[0-9A-Fa-f]\{8\}/state_crc=FFFFFFFF/' "${good_b2}" > "${tmpdir}/m9.log"
    fi
    if verify_m28_log "${good_b1}" "${tmpdir}/m9.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M28] FAIL: cross-boot state_crc mismatch not rejected" >&2; return 1
    fi

    # 10. Cross-boot gzip payload CRC mismatch on Boot 2 reopen
    sed 's/gz=\([0-9][0-9]*\):[0-9A-Fa-f]\{8\}/gz=\1:DEADBEEF/' "${good_b2}" > "${tmpdir}/m10.log"
    if verify_m28_log "${good_b1}" "${tmpdir}/m10.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M28] FAIL: cross-boot gz CRC mismatch not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_M28] PASS (10/10 negative M28 log mutations rejected)"
    return 0
}

verify_m29_log() {
    local b1_log="${1:-}"
    local b2_log="${2:-}"
    if [ -z "${b1_log}" ] || [ ! -f "${b1_log}" ]; then
        echo "[VERIFY_QEMU_M29] FAIL: Boot 1 log not found: ${b1_log}" >&2
        return 1
    fi
    if [ -z "${b2_log}" ] || [ ! -f "${b2_log}" ]; then
        echo "[VERIFY_QEMU_M29] FAIL: Boot 2 log not found: ${b2_log}" >&2
        return 1
    fi

    local c1 c2
    c1="$(tr -d '\r' < "${b1_log}")"
    c2="$(tr -d '\r' < "${b2_log}")"

    local bad
    for bad in '[M29_FAIL]' '[EXTM29_64] FAIL' 'BugCheck' 'KERNEL PANIC' 'leaks=1'; do
        if printf '%s\n' "${c1}" | grep -Fq "${bad}"; then
            echo "[VERIFY_QEMU_M29] FAIL: forbidden marker '${bad}' in Boot 1 log" >&2
            return 1
        fi
        if printf '%s\n' "${c2}" | grep -Fq "${bad}"; then
            echo "[VERIFY_QEMU_M29] FAIL: forbidden marker '${bad}' in Boot 2 log" >&2
            return 1
        fi
    done

    local req_b1=(
        '[M29_MISSING] cases=6/6 leaks=0'
        '[M29_UTILS] cases=6/6 '
        '[M29_PIPES] cases=4/4 eof=OK broken=109 leaks=0'
        '[M29_BOUNDS] checks=24 wx=OK unsup=50 leaks=0'
        '[M29_RECLAIM] leak_rc=7 fault_rc=C0000005 leaks=0'
        '[M29_CYCLES] completed=5/5 leaks=0'
        '[M29_PASS] sentinel=64:'
        ' missing=6 utils=6 pipes=4 bounds=24 leak_rc=7 fault_rc=C0000005 cycles=5/5 leaks=0'
        '[EXTM29_64] Release hardening PASS (0 leaked windows, 0 leaked brushes, 0 leaked dcs, 0 leaked bitmaps, 0 leaked rgns, 0 leaked files, 0 leaked finds, 0 leaked pipes, 0 leaked procs, 0 leaked sync, 0 leaked pages)'
        '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
    )
    local m
    for m in "${req_b1[@]}"; do
        if ! printf '%s\n' "${c1}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M29] FAIL: Boot 1 missing required marker: ${m}" >&2
            return 1
        fi
    done

    # Confirm all 6 utility negative-path exit codes are non-zero
    local uline
    uline="$(printf '%s\n' "${c1}" | grep -E '^\[M29_UTILS\] cases=6/6 md=[1-9][0-9]*/[1-9][0-9]* gz=[1-9][0-9]*/[1-9][0-9]* xxd=[1-9][0-9]*/[1-9][0-9]* leaks=0$' | head -n 1)"
    if [ -z "${uline}" ]; then
        echo "[VERIFY_QEMU_M29] FAIL: Boot 1 [M29_UTILS] missing or contains zero exit code" >&2
        return 1
    fi

    local req_b2=(
        '[M29_PERSIST] PASS sentinel=64:'
        ' temps_absent=7/7 leaks=0'
        '[EXTM29_64] Fresh-boot sentinel persistence PASS (0 leaked files, 0 leaked finds, 0 leaked pipes, 0 leaked procs, 0 leaked sync, 0 leaked pages)'
        '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
    )
    for m in "${req_b2[@]}"; do
        if ! printf '%s\n' "${c2}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M29] FAIL: Boot 2 missing required marker: ${m}" >&2
            return 1
        fi
    done

    # Cross-boot sentinel CRC-32 parity check
    local crc_b1 crc_b2
    crc_b1="$(printf '%s\n' "${c1}" | sed -n 's/.*\[M29_PASS\] sentinel=64:\([0-9A-Fa-f]\{8\}\).*/\1/p' | head -n 1)"
    crc_b2="$(printf '%s\n' "${c2}" | sed -n 's/.*\[M29_PERSIST\] PASS sentinel=64:\([0-9A-Fa-f]\{8\}\).*/\1/p' | head -n 1)"
    if [ -z "${crc_b1}" ] || [ -z "${crc_b2}" ] || [ "${crc_b1}" != "${crc_b2}" ]; then
        echo "[VERIFY_QEMU_M29] FAIL: cross-boot sentinel CRC mismatch (b1='${crc_b1}' b2='${crc_b2}')" >&2
        return 1
    fi
    return 0
}

run_m29_self_test() {
    local b1_in="${1:-}"
    local b2_in="${2:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    local good_b1="${tmpdir}/good_m29_b1.log"
    local good_b2="${tmpdir}/good_m29_b2.log"
    if [ -n "${b1_in}" ] && [ -f "${b1_in}" ] && [ -n "${b2_in}" ] && [ -f "${b2_in}" ]; then
        cp "${b1_in}" "${good_b1}"
        cp "${b2_in}" "${good_b2}"
    else
        cat > "${good_b1}" << 'SYN_M29_B1'
[M29_MISSING] cases=6/6 leaks=0
[M29_UTILS] cases=6/6 md=1/1 gz=1/1 xxd=1/1 leaks=0
[M29_PIPES] cases=4/4 eof=OK broken=109 leaks=0
[M29_BOUNDS] checks=24 wx=OK unsup=50 leaks=0
[M29_RECLAIM] leak_rc=7 fault_rc=C0000005 leaks=0
[M29_CYCLES] completed=5/5 leaks=0
[M29_PASS] sentinel=64:A1B2C3D4 missing=6 utils=6 pipes=4 bounds=24 leak_rc=7 fault_rc=C0000005 cycles=5/5 leaks=0
[EXTM29_64] Release hardening PASS (0 leaked windows, 0 leaked brushes, 0 leaked dcs, 0 leaked bitmaps, 0 leaked rgns, 0 leaked files, 0 leaked finds, 0 leaked pipes, 0 leaked procs, 0 leaked sync, 0 leaked pages)
[CI64] Guest completion signal: PASS (isa-debug-exit=33)
SYN_M29_B1
        cat > "${good_b2}" << 'SYN_M29_B2'
[M29_PERSIST] PASS sentinel=64:A1B2C3D4 temps_absent=7/7 leaks=0
[EXTM29_64] Fresh-boot sentinel persistence PASS (0 leaked files, 0 leaked finds, 0 leaked pipes, 0 leaked procs, 0 leaked sync, 0 leaked pages)
[CI64] Guest completion signal: PASS (isa-debug-exit=33)
SYN_M29_B2
    fi

    if ! verify_m29_log "${good_b1}" "${good_b2}"; then
        echo "[HARNESS_SELF_TEST_M29] FAIL: baseline M29 logs rejected" >&2
        return 1
    fi

    # 1. Missing [M29_MISSING] marker
    grep -Fv '[M29_MISSING]' "${good_b1}" > "${tmpdir}/m1.log"
    if verify_m29_log "${tmpdir}/m1.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M29] FAIL: missing [M29_MISSING] not rejected" >&2; return 1
    fi

    # 2. Missing [M29_UTILS] marker (or zero exit code)
    sed 's/gz=\([0-9][0-9]*\)\/[0-9][0-9]*/gz=\1\/0/' "${good_b1}" > "${tmpdir}/m2.log"
    if verify_m29_log "${tmpdir}/m2.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M29] FAIL: zero exit code in [M29_UTILS] not rejected" >&2; return 1
    fi

    # 3. Missing [M29_PIPES] marker
    grep -Fv '[M29_PIPES]' "${good_b1}" > "${tmpdir}/m3.log"
    if verify_m29_log "${tmpdir}/m3.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M29] FAIL: missing [M29_PIPES] not rejected" >&2; return 1
    fi

    # 4. Wrong broken-pipe Win32 error code (109 -> 87)
    sed 's/broken=109/broken=87/' "${good_b1}" > "${tmpdir}/m4.log"
    if verify_m29_log "${tmpdir}/m4.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M29] FAIL: broken=87 not rejected" >&2; return 1
    fi

    # 5. Missing/reduced [M29_BOUNDS] check count (24 -> 23)
    sed 's/checks=24/checks=23/' "${good_b1}" > "${tmpdir}/m5.log"
    if verify_m29_log "${tmpdir}/m5.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M29] FAIL: checks=23 not rejected" >&2; return 1
    fi

    # 6. Wrong leak-child exit code (leak_rc=7 -> leak_rc=0)
    sed 's/leak_rc=7/leak_rc=0/g' "${good_b1}" > "${tmpdir}/m6.log"
    if verify_m29_log "${tmpdir}/m6.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M29] FAIL: leak_rc=0 not rejected" >&2; return 1
    fi

    # 7. Wrong faulting-child exit code (C0000005 -> 00000000)
    sed 's/fault_rc=C0000005/fault_rc=00000000/g' "${good_b1}" > "${tmpdir}/m7.log"
    if verify_m29_log "${tmpdir}/m7.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M29] FAIL: fault_rc=00000000 not rejected" >&2; return 1
    fi

    # 8. Incomplete repeated lifecycle cycles (5/5 -> 4/5)
    sed 's/completed=5\/5/completed=4\/5/' "${good_b1}" > "${tmpdir}/m8.log"
    if verify_m29_log "${tmpdir}/m8.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M29] FAIL: completed=4/5 not rejected" >&2; return 1
    fi

    # 9. Forbidden [M29_FAIL] marker injected
    printf '%s\n' '[M29_FAIL] where=injected' | cat "${good_b1}" - > "${tmpdir}/m9.log"
    if verify_m29_log "${tmpdir}/m9.log" "${good_b2}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M29] FAIL: injected [M29_FAIL] not rejected" >&2; return 1
    fi

    # 10. Cross-boot sentinel CRC-32 mismatch
    sed 's/sentinel=64:[0-9A-Fa-f]\{8\}/sentinel=64:00000000/' "${good_b2}" > "${tmpdir}/m10.log"
    if grep -Fq 'sentinel=64:00000000' "${good_b1}"; then
        sed 's/sentinel=64:[0-9A-Fa-f]\{8\}/sentinel=64:FFFFFFFF/' "${good_b2}" > "${tmpdir}/m10.log"
    fi
    if verify_m29_log "${good_b1}" "${tmpdir}/m10.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M29] FAIL: cross-boot sentinel CRC mismatch not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_M29] PASS (10/10 negative M29 log mutations rejected)"
    return 0
}


verify_m30_log() {
    local b1="${1:-}"
    local b2="${2:-}"
    local b3="${3:-}"
    local b4="${4:-}"
    if [ -z "${b1}" ] || [ ! -f "${b1}" ] || [ -z "${b2}" ] || [ ! -f "${b2}" ] || \
       [ -z "${b3}" ] || [ ! -f "${b3}" ] || [ -z "${b4}" ] || [ ! -f "${b4}" ]; then
        echo "[VERIFY_QEMU_M30] FAIL: usage: --m30 <boot1_rel.log> <boot2_reopen.log> <boot3_missing.log> <boot4_diag.log>" >&2
        return 1
    fi

    local c1 c2 c3 c4
    c1="$(tr -d '\r' < "${b1}")"
    c2="$(tr -d '\r' < "${b2}")"
    c3="$(tr -d '\r' < "${b3}")"
    c4="$(tr -d '\r' < "${b4}")"

    # Boot 1: default release boot, About v0.4.1, DOC STUDIO run & save, M30.1 context menu/clock/combos, clean exit
    local req_b1=(
        '[RELEASE64] BOOT_MODE=release version=0.4.1'
        '[RELEASE64] RUNTIME_CHECK ok=10/10 missing=0'
        '[SHELL] RELEASE_DESKTOP_READY ver=0.4.1 wnd=2 missing=0'
        '[SHELL] ABOUT_OPEN ver=0.4.1'
        '[SHELL] ABOUT_CLOSED'
        '[EXTM28_READY]'
        '[EXTM28_RUN]'
        '[EXTM28_SAVE] dir=C:\M28 files=5'
        '[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1'
        '[SHELL] CTX_MENU open=1'
        '[SHELL] CLOCK_OPEN'
        '[SHELL] CLOCK_CLOSED'
        '[SHELL] ALT_TAB hwnd='
        '[SHELL] CAD_MENU_OPEN'
        '[SHELL] CAD_MENU_CLOSED action=0'
        '[SHELL] EXIT clean=1'
        'Apex OS v0.4.1 (AMD64 Developer Preview) mode=release'
        '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
    )
    local m
    for m in "${req_b1[@]}"; do
        if ! printf '%s\n' "${c1}" | grep -Fq -- "${m}"; then
            echo "[VERIFY_QEMU_M30] FAIL: boot1 missing marker: ${m}" >&2
            return 1
        fi
    done

    # Boot 2: cold reboot release boot, DOC STUDIO reopen persisted C:\M28 files
    local req_b2=(
        '[RELEASE64] BOOT_MODE=release version=0.4.1'
        '[RELEASE64] RUNTIME_CHECK ok=10/10 missing=0'
        '[SHELL] RELEASE_DESKTOP_READY ver=0.4.1 wnd=2 missing=0'
        '[EXTM28_REOPEN] files=5'
        '[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1'
        '[SHELL] EXIT clean=1'
        '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
    )
    for m in "${req_b2[@]}"; do
        if ! printf '%s\n' "${c2}" | grep -Fq -- "${m}"; then
            echo "[VERIFY_QEMU_M30] FAIL: boot2 missing marker: ${m}" >&2
            return 1
        fi
    done

    # Boot 3: missing required runtime file & headless fallback
    local req_b3=(
        '[RELEASE64] BOOT_MODE=release version=0.4.1'
        '[RELEASE64] MISSING path=\APEX\EXTM28.EXE'
        '[RELEASE64] RUNTIME_CHECK ok=9/10 missing=1'
        '[RELEASE64] VIDEO_FALLBACK=headless'
        '[RELEASE64] SERIAL_FALLBACK_READY'
        '[CI64] Guest completion signal: FAIL (isa-debug-exit=35)'
    )
    for m in "${req_b3[@]}"; do
        if ! printf '%s\n' "${c3}" | grep -Fq -- "${m}"; then
            echo "[VERIFY_QEMU_M30] FAIL: boot3 missing marker: ${m}" >&2
            return 1
        fi
    done

    # Boot 4: diagnostic serial shell via GRUB hotkey 'd' (apex_mode=diag)
    local req_b4=(
        '[RELEASE64] BOOT_MODE=diag version=0.4.1'
        '[RELEASE64] RUNTIME_CHECK ok=10/10 missing=0'
        '[RELEASE64] DIAGNOSTIC_SHELL_READY version=0.4.1'
        'Apex OS v0.4.1 (AMD64 Developer Preview) mode=diag'
        '[CLOCK] '
        '[CI64] Guest completion signal: PASS (isa-debug-exit=33)'
    )
    for m in "${req_b4[@]}"; do
        if ! printf '%s\n' "${c4}" | grep -Fq -- "${m}"; then
            echo "[VERIFY_QEMU_M30] FAIL: boot4 missing marker: ${m}" >&2
            return 1
        fi
    done

    # Forbidden prototype setup / logon / destructive regression / crash markers across ALL 4 boots
    local bad_markers=(
        '[OOBE] WELCOME_READY'
        '[SHELL] LOGON_READY'
        '[EXTM18_64]'
        '[EXTM25_64]'
        '[EXTM27_64]'
        '[EXTM29_64]'
        '[SEC64] Security'
        '[EXTM28_FAIL]'
        'BUGCHECK'
        'DOUBLE FAULT'
        'TRIPLE FAULT'
        'KERNEL PANIC'
    )
    local label content
    for label in b1 b2 b3 b4; do
        case "${label}" in
            b1) content="${c1}" ;;
            b2) content="${c2}" ;;
            b3) content="${c3}" ;;
            b4) content="${c4}" ;;
        esac
        for m in "${bad_markers[@]}"; do
            if printf '%s\n' "${content}" | grep -Fq -- "${m}"; then
                echo "[VERIFY_QEMU_M30] FAIL: ${label} contains forbidden marker: ${m}" >&2
                return 1
            fi
        done
    done
    return 0
}

run_m30_self_test() {
    local b1_in="${1:-}"
    local b2_in="${2:-}"
    local b3_in="${3:-}"
    local b4_in="${4:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    local g1="${tmpdir}/g1.log"
    local g2="${tmpdir}/g2.log"
    local g3="${tmpdir}/g3.log"
    local g4="${tmpdir}/g4.log"
    if [ -n "${b1_in}" ] && [ -f "${b1_in}" ] && [ -n "${b2_in}" ] && [ -f "${b2_in}" ] && \
       [ -n "${b3_in}" ] && [ -f "${b3_in}" ] && [ -n "${b4_in}" ] && [ -f "${b4_in}" ]; then
        cp "${b1_in}" "${g1}"
        cp "${b2_in}" "${g2}"
        cp "${b3_in}" "${g3}"
        cp "${b4_in}" "${g4}"
    else
        cat > "${g1}" << 'SYN_M30_B1'
[RELEASE64] BOOT_MODE=release version=0.4.1
[RELEASE64] RUNTIME_CHECK ok=10/10 missing=0
[SHELL] RELEASE_DESKTOP_READY ver=0.4.1 wnd=2 missing=0
[SHELL] ABOUT_OPEN ver=0.4.1
[SHELL] ABOUT_CLOSED
[EXTM28_READY] hwnd=OK controls=9 dib=2
[EXTM28_RUN] preset=1
[EXTM28_SAVE] dir=C:\M28 files=5 note_len=8
[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1
[SHELL] CTX_MENU open=1 x=400 y=340
[SHELL] CTX_MENU item=1
[SHELL] CLOCK_OPEN
[SHELL] CLOCK_CLOSED
[SHELL] ALT_TAB hwnd=1
[SHELL] CAD_MENU_OPEN
[SHELL] CAD_MENU_CLOSED action=0
[SHELL] EXIT clean=1
Apex OS v0.4.1 (AMD64 Developer Preview) mode=release
[CI64] Guest completion signal: PASS (isa-debug-exit=33)
SYN_M30_B1
        cat > "${g2}" << 'SYN_M30_B2'
[RELEASE64] BOOT_MODE=release version=0.4.1
[RELEASE64] RUNTIME_CHECK ok=10/10 missing=0
[SHELL] RELEASE_DESKTOP_READY ver=0.4.1 wnd=2 missing=0
[EXTM28_REOPEN] files=5 preset=1
[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1
[SHELL] EXIT clean=1
[CI64] Guest completion signal: PASS (isa-debug-exit=33)
SYN_M30_B2
        cat > "${g3}" << 'SYN_M30_B3'
[RELEASE64] BOOT_MODE=release version=0.4.1
[RELEASE64] MISSING path=\APEX\EXTM28.EXE
[RELEASE64] RUNTIME_CHECK ok=9/10 missing=1
[RELEASE64] VIDEO_FALLBACK=headless
[RELEASE64] SERIAL_FALLBACK_READY
[CI64] Guest completion signal: FAIL (isa-debug-exit=35)
SYN_M30_B3
        cat > "${g4}" << 'SYN_M30_B4'
[RELEASE64] BOOT_MODE=diag version=0.4.1
[RELEASE64] RUNTIME_CHECK ok=10/10 missing=0
[RELEASE64] DIAGNOSTIC_SHELL_READY version=0.4.1
Apex OS v0.4.1 (AMD64 Developer Preview) mode=diag
[CLOCK] 2026-12-06 12:00:00 UTC (Sun)
[CI64] Guest completion signal: PASS (isa-debug-exit=33)
SYN_M30_B4
    fi

    if ! verify_m30_log "${g1}" "${g2}" "${g3}" "${g4}"; then
        echo "[HARNESS_SELF_TEST_M30] FAIL: baseline M30 logs rejected" >&2
        return 1
    fi

    # 1. Missing BOOT_MODE=release
    grep -Fv 'BOOT_MODE=release' "${g1}" > "${tmpdir}/t1.log"
    if verify_m30_log "${tmpdir}/t1.log" "${g2}" "${g3}" "${g4}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M30] FAIL: m1 not rejected" >&2; return 1
    fi

    # 2. OOBE leaked into release boot 1
    printf '%s\n' '[OOBE] WELCOME_READY' | cat "${g1}" - > "${tmpdir}/t2.log"
    if verify_m30_log "${tmpdir}/t2.log" "${g2}" "${g3}" "${g4}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M30] FAIL: m2 not rejected" >&2; return 1
    fi

    # 3. Winlogon leaked into release boot 1
    printf '%s\n' '[SHELL] LOGON_READY' | cat "${g1}" - > "${tmpdir}/t3.log"
    if verify_m30_log "${tmpdir}/t3.log" "${g2}" "${g3}" "${g4}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M30] FAIL: m3 not rejected" >&2; return 1
    fi

    # 4. Destructive M25 test leaked into release boot 1
    printf '%s\n' '[EXTM25_64] PASS' | cat "${g1}" - > "${tmpdir}/t4.log"
    if verify_m30_log "${tmpdir}/t4.log" "${g2}" "${g3}" "${g4}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M30] FAIL: m4 not rejected" >&2; return 1
    fi

    # 5. Missing About v0.4.1 version surface
    grep -Fv 'ABOUT_OPEN' "${g1}" > "${tmpdir}/t5.log"
    if verify_m30_log "${tmpdir}/t5.log" "${g2}" "${g3}" "${g4}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M30] FAIL: m5 not rejected" >&2; return 1
    fi

    # 6. Dirty desktop restore (clean=0)
    sed 's/clean=1/clean=0/' "${g1}" > "${tmpdir}/t6.log"
    if verify_m30_log "${tmpdir}/t6.log" "${g2}" "${g3}" "${g4}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M30] FAIL: m6 not rejected" >&2; return 1
    fi

    # 7. Boot 2 missing [EXTM28_REOPEN]
    grep -Fv '[EXTM28_REOPEN]' "${g2}" > "${tmpdir}/t7.log"
    if verify_m30_log "${g1}" "${tmpdir}/t7.log" "${g3}" "${g4}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M30] FAIL: m7 not rejected" >&2; return 1
    fi

    # 8. Boot 3 failed to report missing EXTM28.EXE
    grep -Fv 'MISSING path=' "${g3}" > "${tmpdir}/t8.log"
    if verify_m30_log "${g1}" "${g2}" "${tmpdir}/t8.log" "${g4}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M30] FAIL: m8 not rejected" >&2; return 1
    fi

    # 9. Boot 3 missing headless fallback marker
    grep -Fv 'VIDEO_FALLBACK=headless' "${g3}" > "${tmpdir}/t9.log"
    if verify_m30_log "${g1}" "${g2}" "${tmpdir}/t9.log" "${g4}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M30] FAIL: m9 not rejected" >&2; return 1
    fi

    # 10. Boot 4 missing diag mode marker
    grep -Fv 'BOOT_MODE=diag' "${g4}" > "${tmpdir}/t10.log"
    if verify_m30_log "${g1}" "${g2}" "${g3}" "${tmpdir}/t10.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M30] FAIL: m10 not rejected" >&2; return 1
    fi

    # 11. Boot 1 missing M30.1 Clock app marker
    grep -Fv '[SHELL] CLOCK_OPEN' "${g1}" > "${tmpdir}/t11.log"
    if verify_m30_log "${tmpdir}/t11.log" "${g2}" "${g3}" "${g4}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M30] FAIL: m11 not rejected" >&2; return 1
    fi

    # 12. Boot 1 missing M30.1 Ctrl+Alt+Del dialog marker
    grep -Fv '[SHELL] CAD_MENU_OPEN' "${g1}" > "${tmpdir}/t12.log"
    if verify_m30_log "${tmpdir}/t12.log" "${g2}" "${g3}" "${g4}" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M30] FAIL: m12 not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_M30] PASS (12/12 negative M30/M30.1 release log mutations rejected)"
    return 0
}


verify_m32_log() {
    local log_file="${1:-}"
    if [ -z "${log_file}" ] || [ ! -f "${log_file}" ]; then
        echo "[VERIFY_QEMU_M32] FAIL: log file not found: ${log_file}" >&2
        return 1
    fi

    local c
    c="$(tr -d '\r' < "${log_file}")"

    for bad in '[M32] FAIL:' 'BugCheck' 'KERNEL PANIC' 'leaks=1' 'pci=0 '; do
        if printf '%s\n' "${c}" | grep -Fq "${bad}"; then
            echo "[VERIFY_QEMU_M32] FAIL: forbidden marker '${bad}' in log" >&2
            return 1
        fi
    done

    local req=(
        '[M32] Running shared NT-oriented driver foundation & ReactOS proof-port self-test...'
        '[M32] PCI enumerated='
        '[M32_DRV_PASS] '
        'ros_null=OK mmio=OK dma_sgl=OK irq_dpc_wi=OK locks=OK leaks=0'
    )
    for m in "${req[@]}"; do
        if ! printf '%s\n' "${c}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M32] FAIL: missing required marker: ${m}" >&2
            return 1
        fi
    done

    if ! printf '%s\n' "${c}" | grep -Eq '^\[M32_DRV_PASS\] pci=[1-9][0-9]* ros_null=OK mmio=OK dma_sgl=OK irq_dpc_wi=OK locks=OK leaks=0$'; then
        echo "[VERIFY_QEMU_M32] FAIL: malformed [M32_DRV_PASS] line or pci=0" >&2
        return 1
    fi
    return 0
}

run_m32_self_test() {
    local good_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m32.log"
        cat > "${good_log}" << 'M32_EOF'
[M32] Running shared NT-oriented driver foundation & ReactOS proof-port self-test...
[M32] PCI enumerated=5 (VGA found)
[M32_DRV_PASS] pci=5 ros_null=OK mmio=OK dma_sgl=OK irq_dpc_wi=OK locks=OK leaks=0
M32_EOF
    fi

    if ! verify_m32_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M32] FAIL: valid baseline M32 log rejected" >&2
        return 1
    fi

    # 1. Missing [M32_DRV_PASS] line
    grep -Fv '[M32_DRV_PASS]' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m32_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M32] FAIL: missing [M32_DRV_PASS] not rejected" >&2; return 1
    fi

    # 2. Zero PCI devices (pci=0)
    sed 's/pci=[0-9][0-9]*/pci=0/' "${good_log}" > "${tmpdir}/m2.log"
    if verify_m32_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M32] FAIL: pci=0 not rejected" >&2; return 1
    fi

    # 3. Missing ros_null=OK
    sed 's/ros_null=OK/ros_null=FAIL/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m32_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M32] FAIL: ros_null=FAIL not rejected" >&2; return 1
    fi

    # 4. Leaked resource (leaks=0 -> leaks=1)
    sed 's/leaks=0/leaks=1/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m32_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M32] FAIL: leaks=1 not rejected" >&2; return 1
    fi

    # 5. Forbidden [M32] FAIL: marker present
    { cat "${good_log}"; echo "[M32] FAIL: injected driver failure"; } > "${tmpdir}/m5.log"
    if verify_m32_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M32] FAIL: [M32] FAIL: not rejected" >&2; return 1
    fi

    # 6. Missing PCI enumerated marker
    grep -Fv '[M32] PCI enumerated=' "${good_log}" > "${tmpdir}/m6.log"
    if verify_m32_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M32] FAIL: missing PCI enumerated marker not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_M32] PASS (6/6 negative M32 log mutations rejected)"
    return 0
}


verify_m33_log() {
    local log_file="${1:-}"
    if [ -z "${log_file}" ] || [ ! -f "${log_file}" ]; then
        echo "[VERIFY_QEMU_M33] FAIL: log file not found: ${log_file}" >&2
        return 1
    fi
    local c
    c="$(tr -d '\r' < "${log_file}")"
    for bad in '[M33] FAIL:' 'BugCheck' 'KERNEL PANIC' 'leaks=1'; do
        if printf '%s\n' "${c}" | grep -Fq "${bad}"; then
            echo "[VERIFY_QEMU_M33] FAIL: forbidden marker '${bad}' in log" >&2
            return 1
        fi
    done
    local req=(
        '[M33] Running GDI/USER & software display foundation self-test...'
        '[M33_GFX_PASS] surf=OK rop3=OK overlap=OK rgn=OK user_wm=OK dirty=OK leaks=0'
    )
    for m in "${req[@]}"; do
        if ! printf '%s\n' "${c}" | grep -Fq "${m}"; then
            echo "[VERIFY_QEMU_M33] FAIL: missing required marker: ${m}" >&2
            return 1
        fi
    done
    return 0
}

run_m33_self_test() {
    local good_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m33.log"
        cat > "${good_log}" << 'M33_EOF'
[M33] Running GDI/USER & software display foundation self-test...
[M33_GFX_PASS] surf=OK rop3=OK overlap=OK rgn=OK user_wm=OK dirty=OK leaks=0
M33_EOF
    fi

    if ! verify_m33_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M33] FAIL: valid baseline M33 log rejected" >&2
        return 1
    fi

    grep -Fv '[M33_GFX_PASS]' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m33_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M33] FAIL: missing [M33_GFX_PASS] not rejected" >&2; return 1
    fi

    sed 's/rop3=OK/rop3=FAIL/' "${good_log}" > "${tmpdir}/m2.log"
    if verify_m33_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M33] FAIL: rop3=FAIL not rejected" >&2; return 1
    fi

    sed 's/overlap=OK/overlap=FAIL/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m33_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M33] FAIL: overlap=FAIL not rejected" >&2; return 1
    fi

    sed 's/user_wm=OK/user_wm=FAIL/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m33_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M33] FAIL: user_wm=FAIL not rejected" >&2; return 1
    fi

    sed 's/leaks=0/leaks=1/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m33_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M33] FAIL: leaks=1 not rejected" >&2; return 1
    fi

    { cat "${good_log}"; echo "[M33] FAIL: injected graphics failure"; } > "${tmpdir}/m6.log"
    if verify_m33_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M33] FAIL: [M33] FAIL: not rejected" >&2; return 1
    fi

    echo "[HARNESS_SELF_TEST_M33] PASS (6/6 negative M33 log mutations rejected)"
    return 0
}

verify_m34_log() {
    local log_file="$1"
    if [ ! -f "${log_file}" ]; then
        echo "[VERIFY_QEMU_M34] FAIL: log file not found: ${log_file}" >&2
        return 1
    fi
    local bad
    for bad in '[M34_EXT2_FAIL]' 'BugCheck' 'KERNEL PANIC' 'leaks=1'; do
        if grep -Fq "${bad}" "${log_file}"; then
            echo "[VERIFY_QEMU_M34] FAIL: forbidden marker '${bad}' in log" >&2
            return 1
        fi
    done
    local m
    for m in \
        '[M34] Running storage & writable ext2 (>4GiB) self-test...' \
        '[M34_EXT2_PASS] fmt=OK mount=OK dir=OK rw=OK large4g=OK trunc=OK persist=OK fault=OK leaks=0'
    do
        if ! grep -Fq "${m}" "${log_file}"; then
            echo "[VERIFY_QEMU_M34] FAIL: missing required marker: ${m}" >&2
            return 1
        fi
    done
    return 0
}

run_m34_self_test() {
    local base_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN
    local good_log="${base_log}"
    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m34.log"
        cat > "${good_log}" << 'M34_EOF'
[M34] Running storage & writable ext2 (>4GiB) self-test...
[M34_EXT2_PASS] fmt=OK mount=OK dir=OK rw=OK large4g=OK trunc=OK persist=OK fault=OK leaks=0
M34_EOF
    fi
    if ! verify_m34_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M34] FAIL: valid baseline M34 log rejected" >&2
        return 1
    fi
    grep -Fv '[M34_EXT2_PASS]' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m34_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M34] FAIL: missing [M34_EXT2_PASS] not rejected" >&2; return 1
    fi
    sed 's/large4g=OK/large4g=FAIL/' "${good_log}" > "${tmpdir}/m2.log"
    if verify_m34_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M34] FAIL: large4g=FAIL not rejected" >&2; return 1
    fi
    sed 's/persist=OK/persist=FAIL/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m34_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M34] FAIL: persist=FAIL not rejected" >&2; return 1
    fi
    sed 's/fault=OK/fault=FAIL/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m34_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M34] FAIL: fault=FAIL not rejected" >&2; return 1
    fi
    sed 's/leaks=0/leaks=1/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m34_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M34] FAIL: leaks=1 not rejected" >&2; return 1
    fi
    { cat "${good_log}"; echo "[M34_EXT2_FAIL] injected ext2 failure"; } > "${tmpdir}/m6.log"
    if verify_m34_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M34] FAIL: [M34_EXT2_FAIL] not rejected" >&2; return 1
    fi
    echo "[HARNESS_SELF_TEST_M34] PASS (6/6 negative M34 log mutations rejected)"
    return 0
}

verify_m35_log() {
    local log_file="${1:-}"
    if [ ! -f "${log_file}" ]; then
        echo "[VERIFY_QEMU_M35] FAIL: log file not found: ${log_file}" >&2
        return 1
    fi
    local bad
    for bad in '[M35_RTCFG_FAIL]' 'BugCheck' 'KERNEL PANIC' 'leaks=1'; do
        if grep -Fq "${bad}" "${log_file}"; then
            echo "[VERIFY_QEMU_M35] FAIL: forbidden marker '${bad}' in log" >&2
            return 1
        fi
    done
    local m
    for m in \
        '[M35] Running runtime, loader & config contracts self-test...' \
        '[M35_RTCFG_PASS] env=OK tls=OK path=OK search=OK dag=OK sxs=OK reg=OK tx=OK hive=OK leaks=0'
    do
        if ! grep -Fq "${m}" "${log_file}"; then
            echo "[VERIFY_QEMU_M35] FAIL: missing required marker: ${m}" >&2
            return 1
        fi
    done
    return 0
}

run_m35_self_test() {
    local input_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN
    local good_log="${input_log}"
    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m35.log"
        cat > "${good_log}" << 'M35_EOF'
[M35] Running runtime, loader & config contracts self-test...
[M35_RTCFG_PASS] env=OK tls=OK path=OK search=OK dag=OK sxs=OK reg=OK tx=OK hive=OK leaks=0
M35_EOF
    fi
    if ! verify_m35_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M35] FAIL: valid baseline M35 log rejected" >&2
        return 1
    fi
    grep -Fv '[M35_RTCFG_PASS]' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m35_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M35] FAIL: missing [M35_RTCFG_PASS] not rejected" >&2; return 1
    fi
    sed 's/search=OK/search=FAIL/' "${good_log}" > "${tmpdir}/m2.log"
    if verify_m35_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M35] FAIL: search=FAIL not rejected" >&2; return 1
    fi
    sed 's/dag=OK/dag=FAIL/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m35_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M35] FAIL: dag=FAIL not rejected" >&2; return 1
    fi
    sed 's/hive=OK/hive=FAIL/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m35_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M35] FAIL: hive=FAIL not rejected" >&2; return 1
    fi
    sed 's/leaks=0/leaks=1/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m35_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M35] FAIL: leaks=1 not rejected" >&2; return 1
    fi
    { cat "${good_log}"; echo "[M35_RTCFG_FAIL] injected rtcfg failure"; } > "${tmpdir}/m6.log"
    if verify_m35_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M35] FAIL: [M35_RTCFG_FAIL] not rejected" >&2; return 1
    fi
    echo "[HARNESS_SELF_TEST_M35] PASS (6/6 negative M35 log mutations rejected)"
    return 0
}

verify_m36_log() {
    local log_file="${1:-}"
    if [ ! -f "${log_file}" ]; then
        echo "[VERIFY_QEMU_M36] FAIL: log file not found: ${log_file}" >&2
        return 1
    fi
    local bad
    for bad in '[M36_NET_FAIL]' 'BugCheck' 'KERNEL PANIC' 'leaks=1'; do
        if grep -Fq "${bad}" "${log_file}"; then
            echo "[VERIFY_QEMU_M36] FAIL: forbidden marker '${bad}' in log" >&2
            return 1
        fi
    done
    local m
    for m in \
        '[M36] Running network driver path & application sockets self-test...' \
        '[M36_NET_PASS] nic=OK arp=OK icmp=OK dhcp=OK dns=OK udp=OK tcp=OK poll=OK fault=OK leaks=0'
    do
        if ! grep -Fq "${m}" "${log_file}"; then
            echo "[VERIFY_QEMU_M36] FAIL: missing required marker: ${m}" >&2
            return 1
        fi
    done
    return 0
}

run_m36_self_test() {
    local input_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN
    local good_log="${input_log}"
    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m36.log"
        cat > "${good_log}" << 'M36_EOF'
[M36] Running network driver path & application sockets self-test...
[M36_NET_PASS] nic=OK arp=OK icmp=OK dhcp=OK dns=OK udp=OK tcp=OK poll=OK fault=OK leaks=0
M36_EOF
    fi
    if ! verify_m36_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M36] FAIL: valid baseline M36 log rejected" >&2
        return 1
    fi
    grep -Fv '[M36_NET_PASS]' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m36_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M36] FAIL: missing [M36_NET_PASS] not rejected" >&2; return 1
    fi
    sed 's/dhcp=OK/dhcp=FAIL/' "${good_log}" > "${tmpdir}/m2.log"
    if verify_m36_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M36] FAIL: dhcp=FAIL not rejected" >&2; return 1
    fi
    sed 's/tcp=OK/tcp=FAIL/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m36_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M36] FAIL: tcp=FAIL not rejected" >&2; return 1
    fi
    sed 's/fault=OK/fault=FAIL/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m36_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M36] FAIL: fault=FAIL not rejected" >&2; return 1
    fi
    sed 's/leaks=0/leaks=1/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m36_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M36] FAIL: leaks=1 not rejected" >&2; return 1
    fi
    { cat "${good_log}"; echo "[M36_NET_FAIL] injected net failure"; } > "${tmpdir}/m6.log"
    if verify_m36_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M36] FAIL: [M36_NET_FAIL] not rejected" >&2; return 1
    fi
    echo "[HARNESS_SELF_TEST_M36] PASS (6/6 negative M36 log mutations rejected)"
    return 0
}

verify_m37_log() {
    local log_file="${1:-}"
    if [ ! -f "${log_file}" ]; then
        echo "[VERIFY_QEMU_M37] FAIL: log file not found: ${log_file}" >&2
        return 1
    fi
    local bad
    for bad in '[M37_AUDIO_FAIL]' 'BugCheck' 'KERNEL PANIC' 'leaks=1'; do
        if grep -Fq "${bad}" "${log_file}"; then
            echo "[VERIFY_QEMU_M37] FAIL: forbidden marker '${bad}' in log" >&2
            return 1
        fi
    done
    local m
    for m in \
        "[M37] Running AC'97 full-duplex audio & PCM mixer self-test..." \
        '[M37_AUDIO_PASS] ac97=OK fmt=OK mix=OK out=OK in=OK duplex=OK vol=OK xrun=OK reset=OK leaks=0'
    do
        if ! grep -Fq "${m}" "${log_file}"; then
            echo "[VERIFY_QEMU_M37] FAIL: missing required marker: ${m}" >&2
            return 1
        fi
    done
    return 0
}

run_m37_self_test() {
    local input_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN
    local good_log="${input_log}"
    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m37.log"
        cat > "${good_log}" << 'M37_EOF'
[M37] Running AC'97 full-duplex audio & PCM mixer self-test...
[M37_AUDIO_PASS] ac97=OK fmt=OK mix=OK out=OK in=OK duplex=OK vol=OK xrun=OK reset=OK leaks=0
M37_EOF
    fi
    if ! verify_m37_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M37] FAIL: valid baseline M37 log rejected" >&2
        return 1
    fi
    grep -Fv '[M37_AUDIO_PASS]' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m37_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M37] FAIL: missing [M37_AUDIO_PASS] not rejected" >&2; return 1
    fi
    sed 's/duplex=OK/duplex=FAIL/' "${good_log}" > "${tmpdir}/m2.log"
    if verify_m37_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M37] FAIL: duplex=FAIL not rejected" >&2; return 1
    fi
    sed 's/mix=OK/mix=FAIL/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m37_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M37] FAIL: mix=FAIL not rejected" >&2; return 1
    fi
    sed 's/xrun=OK/xrun=FAIL/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m37_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M37] FAIL: xrun=FAIL not rejected" >&2; return 1
    fi
    sed 's/leaks=0/leaks=1/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m37_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M37] FAIL: leaks=1 not rejected" >&2; return 1
    fi
    { cat "${good_log}"; echo "[M37_AUDIO_FAIL] injected audio failure"; } > "${tmpdir}/m6.log"
    if verify_m37_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M37] FAIL: [M37_AUDIO_FAIL] not rejected" >&2; return 1
    fi
    echo "[HARNESS_SELF_TEST_M37] PASS (6/6 negative M37 log mutations rejected)"
    return 0
}

verify_m38_log() {
    local log_file="${1:-}"
    if [ ! -f "${log_file}" ]; then
        echo "[VERIFY_QEMU_M38] FAIL: log file not found: ${log_file}" >&2
        return 1
    fi
    local bad
    for bad in '[M38_WINE_FAIL]' 'BugCheck' 'KERNEL PANIC' 'leaks=1'; do
        if grep -Fq "${bad}" "${log_file}"; then
            echo "[VERIFY_QEMU_M38] FAIL: forbidden marker '${bad}' in log" >&2
            return 1
        fi
    done
    local m
    for m in \
        '[M38] Running Wine DLL integration & qualification self-test...' \
        '[M38_WINE_PASS] shlwapi=OK version=OK pe_abi=OK deps=OK manifest=OK native=OK leaks=0'
    do
        if ! grep -Fq "${m}" "${log_file}"; then
            echo "[VERIFY_QEMU_M38] FAIL: missing required marker: ${m}" >&2
            return 1
        fi
    done
    return 0
}

run_m38_self_test() {
    local input_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN
    local good_log="${input_log}"
    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m38.log"
        cat > "${good_log}" << 'M38_EOF'
[M38] Running Wine DLL integration & qualification self-test...
[M38_WINE_PASS] shlwapi=OK version=OK pe_abi=OK deps=OK manifest=OK native=OK leaks=0
M38_EOF
    fi
    if ! verify_m38_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M38] FAIL: valid baseline M38 log rejected" >&2
        return 1
    fi
    grep -Fv '[M38_WINE_PASS]' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m38_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M38] FAIL: missing [M38_WINE_PASS] not rejected" >&2; return 1
    fi
    sed 's/shlwapi=OK/shlwapi=FAIL/' "${good_log}" > "${tmpdir}/m2.log"
    if verify_m38_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M38] FAIL: shlwapi=FAIL not rejected" >&2; return 1
    fi
    sed 's/version=OK/version=FAIL/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m38_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M38] FAIL: version=FAIL not rejected" >&2; return 1
    fi
    sed 's/deps=OK/deps=FAIL/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m38_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M38] FAIL: deps=FAIL not rejected" >&2; return 1
    fi
    sed 's/leaks=0/leaks=1/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m38_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M38] FAIL: leaks=1 not rejected" >&2; return 1
    fi
    { cat "${good_log}"; echo "[M38_WINE_FAIL] injected wine failure"; } > "${tmpdir}/m6.log"
    if verify_m38_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M38] FAIL: [M38_WINE_FAIL] not rejected" >&2; return 1
    fi
    echo "[HARNESS_SELF_TEST_M38] PASS (6/6 negative M38 log mutations rejected)"
    return 0
}

verify_m39_log() {
    local log_file="${1:-}"
    if [ ! -f "${log_file}" ]; then
        echo "[VERIFY_QEMU_M39] FAIL: log file not found: ${log_file}" >&2
        return 1
    fi
    local bad
    for bad in '[M39_QT_FAIL]' 'BugCheck' 'KERNEL PANIC' 'leaks=1'; do
        if grep -Fq "${bad}" "${log_file}"; then
            echo "[VERIFY_QEMU_M39] FAIL: forbidden marker '${bad}' in log" >&2
            return 1
        fi
    done
    local m
    for m in \
        '[M39] Running Qt Widgets & qwindows platform plugin self-test...' \
        '[M39_QT_PASS] plugin=OK widgets=OK paint=OK ext2=OK concur=OK diag=OK leaks=0'
    do
        if ! grep -Fq "${m}" "${log_file}"; then
            echo "[VERIFY_QEMU_M39] FAIL: missing required marker: ${m}" >&2
            return 1
        fi
    done
    return 0
}

run_m39_self_test() {
    local input_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN
    local good_log="${input_log}"
    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m39.log"
        cat > "${good_log}" << 'M39_EOF'
[M39] Running Qt Widgets & qwindows platform plugin self-test...
[M39_QT_PASS] plugin=OK widgets=OK paint=OK ext2=OK concur=OK diag=OK leaks=0
M39_EOF
    fi
    if ! verify_m39_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M39] FAIL: valid baseline M39 log rejected" >&2
        return 1
    fi
    grep -Fv '[M39_QT_PASS]' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m39_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M39] FAIL: missing [M39_QT_PASS] not rejected" >&2; return 1
    fi
    sed 's/plugin=OK/plugin=FAIL/' "${good_log}" > "${tmpdir}/m2.log"
    if verify_m39_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M39] FAIL: plugin=FAIL not rejected" >&2; return 1
    fi
    sed 's/ext2=OK/ext2=FAIL/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m39_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M39] FAIL: ext2=FAIL not rejected" >&2; return 1
    fi
    sed 's/concur=OK/concur=FAIL/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m39_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M39] FAIL: concur=FAIL not rejected" >&2; return 1
    fi
    sed 's/leaks=0/leaks=1/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m39_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M39] FAIL: leaks=1 not rejected" >&2; return 1
    fi
    { cat "${good_log}"; echo "[M39_QT_FAIL] injected qt failure"; } > "${tmpdir}/m6.log"
    if verify_m39_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M39] FAIL: [M39_QT_FAIL] not rejected" >&2; return 1
    fi
    echo "[HARNESS_SELF_TEST_M39] PASS (6/6 negative M39 log mutations rejected)"
    return 0
}


verify_m40_log() {
    local log_file="${1:-}"
    if [ ! -f "${log_file}" ]; then
        echo "[VERIFY_QEMU_M40] FAIL: log file not found: ${log_file}" >&2
        return 1
    fi
    local bad
    for bad in '[M40_EXFAT_FAIL]' 'BugCheck' 'KERNEL PANIC' 'leaks=1'; do
        if grep -Fq "${bad}" "${log_file}"; then
            echo "[VERIFY_QEMU_M40] FAIL: forbidden marker '${bad}' in log" >&2
            return 1
        fi
    done
    local m
    for m in \
        '[M40] Running exFAT volume & safety gate self-test...' \
        '[M40_EXFAT_PASS] mount=OK upcase=OK rw=OK nofatchain=OK dirty=OK neg=OK gate=RO leaks=0'
    do
        if ! grep -Fq "${m}" "${log_file}"; then
            echo "[VERIFY_QEMU_M40] FAIL: missing required marker: ${m}" >&2
            return 1
        fi
    done
    return 0
}

run_m40_self_test() {
    local input_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN
    local good_log="${input_log}"
    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m40.log"
        cat > "${good_log}" << 'M40_EOF'
[M40] Running exFAT volume & safety gate self-test...
[M40_EXFAT_PASS] mount=OK upcase=OK rw=OK nofatchain=OK dirty=OK neg=OK gate=RO leaks=0
M40_EOF
    fi
    if ! verify_m40_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M40] FAIL: valid baseline M40 log rejected" >&2
        return 1
    fi
    grep -Fv '[M40_EXFAT_PASS]' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m40_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M40] FAIL: missing [M40_EXFAT_PASS] not rejected" >&2; return 1
    fi
    cp "${good_log}" "${tmpdir}/m2.log"
    echo "[M40_EXFAT_FAIL] injected" >> "${tmpdir}/m2.log"
    if verify_m40_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M40] FAIL: [M40_EXFAT_FAIL] not rejected" >&2; return 1
    fi
    sed 's/leaks=0/leaks=1/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m40_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M40] FAIL: leaks=1 not rejected" >&2; return 1
    fi
    sed 's/gate=RO/gate=RW/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m40_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M40] FAIL: gate=RW not rejected" >&2; return 1
    fi
    sed 's/dirty=OK/dirty=FAIL/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m40_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M40] FAIL: dirty=FAIL not rejected" >&2; return 1
    fi
    echo "[HARNESS_SELF_TEST_M40] PASS (6/6 Milestone 40 exFAT verification checks passed)"
    return 0
}


verify_m41_log() {
    local log_file="${1:-}"
    if [ ! -f "${log_file}" ]; then
        echo "[VERIFY_QEMU_M41] FAIL: log file not found: ${log_file}" >&2
        return 1
    fi
    local bad
    for bad in '[M41_INSTALL_FAIL]' 'BugCheck' 'KERNEL PANIC' 'leaks=1'; do
        if grep -Fq "${bad}" "${log_file}"; then
            echo "[VERIFY_QEMU_M41] FAIL: forbidden marker '${bad}' in log" >&2
            return 1
        fi
    done
    local m
    for m in \
        '[M41] Running installation engine & independent installed boot self-test...' \
        '[M41_INSTALL_PASS] probe=OK mbr=OK bootcfg=OK ext2=OK exfat_opt=OK boot_indep=OK fault=OK reinstall=OK logo=OK leaks=0'
    do
        if ! grep -Fq "${m}" "${log_file}"; then
            echo "[VERIFY_QEMU_M41] FAIL: missing required marker: ${m}" >&2
            return 1
        fi
    done
    return 0
}

run_m41_self_test() {
    local input_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN
    local good_log="${input_log}"
    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m41.log"
        cat > "${good_log}" << 'M41_EOF'
[M41] Running installation engine & independent installed boot self-test...
[M41_INSTALL_PASS] probe=OK mbr=OK bootcfg=OK ext2=OK exfat_opt=OK boot_indep=OK fault=OK reinstall=OK logo=OK leaks=0
M41_EOF
    fi
    if ! verify_m41_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M41] FAIL: valid baseline M41 log rejected" >&2
        return 1
    fi
    grep -Fv '[M41_INSTALL_PASS]' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m41_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M41] FAIL: missing [M41_INSTALL_PASS] not rejected" >&2; return 1
    fi
    cp "${good_log}" "${tmpdir}/m2.log"
    echo "[M41_INSTALL_FAIL] injected" >> "${tmpdir}/m2.log"
    if verify_m41_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M41] FAIL: [M41_INSTALL_FAIL] not rejected" >&2; return 1
    fi
    sed 's/leaks=0/leaks=1/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m41_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M41] FAIL: leaks=1 not rejected" >&2; return 1
    fi
    sed 's/logo=OK/logo=FAIL/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m41_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M41] FAIL: logo=FAIL not rejected" >&2; return 1
    fi
    sed 's/boot_indep=OK/boot_indep=FAIL/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m41_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M41] FAIL: boot_indep=FAIL not rejected" >&2; return 1
    fi
    echo "[HARNESS_SELF_TEST_M41] PASS (6/6 Milestone 41 installation engine verification checks passed)"
    return 0
}


verify_m42_log() {
    local log_file="${1:-}"
    if [ ! -f "${log_file}" ]; then
        echo "[VERIFY_QEMU_M42] FAIL: log file not found: ${log_file}" >&2
        return 1
    fi
    local bad
    for bad in '[M42_GUI_INST_FAIL]' 'BugCheck' 'KERNEL PANIC' 'leaks=1'; do
        if grep -Fq "${bad}" "${log_file}"; then
            echo "[VERIFY_QEMU_M42] FAIL: forbidden marker '${bad}' in log" >&2
            return 1
        fi
    done
    local m
    for m in \
        '[M42] Running graphical installer & integrated acceptance self-test...' \
        '[M42_GUI_INST_PASS] ui=OK logo_fb=OK nav=OK gate=OK install=OK fault=OK teardown=OK leaks=0'
    do
        if ! grep -Fq "${m}" "${log_file}"; then
            echo "[VERIFY_QEMU_M42] FAIL: missing required marker: ${m}" >&2
            return 1
        fi
    done
    return 0
}

run_m42_self_test() {
    local input_log="${1:-}"
    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN
    local good_log="${input_log}"
    if [ -z "${good_log}" ] || [ ! -f "${good_log}" ]; then
        good_log="${tmpdir}/good_m42.log"
        cat > "${good_log}" << 'M42_EOF'
[M42] Running graphical installer & integrated acceptance self-test...
[M42_GUI_INST_PASS] ui=OK logo_fb=OK nav=OK gate=OK install=OK fault=OK teardown=OK leaks=0
M42_EOF
    fi
    if ! verify_m42_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_M42] FAIL: valid baseline M42 log rejected" >&2
        return 1
    fi
    grep -Fv '[M42_GUI_INST_PASS]' "${good_log}" > "${tmpdir}/m1.log"
    if verify_m42_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M42] FAIL: missing [M42_GUI_INST_PASS] not rejected" >&2; return 1
    fi
    cp "${good_log}" "${tmpdir}/m2.log"
    echo "[M42_GUI_INST_FAIL] injected" >> "${tmpdir}/m2.log"
    if verify_m42_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M42] FAIL: [M42_GUI_INST_FAIL] not rejected" >&2; return 1
    fi
    sed 's/leaks=0/leaks=1/' "${good_log}" > "${tmpdir}/m3.log"
    if verify_m42_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M42] FAIL: leaks=1 not rejected" >&2; return 1
    fi
    sed 's/logo_fb=OK/logo_fb=FAIL/' "${good_log}" > "${tmpdir}/m4.log"
    if verify_m42_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M42] FAIL: logo_fb=FAIL not rejected" >&2; return 1
    fi
    sed 's/gate=OK/gate=FAIL/' "${good_log}" > "${tmpdir}/m5.log"
    if verify_m42_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_M42] FAIL: gate=FAIL not rejected" >&2; return 1
    fi
    echo "[HARNESS_SELF_TEST_M42] PASS (6/6 Milestone 42 graphical installer verification checks passed)"
    return 0
}

case "${1:-}" in
    --self-test)
        run_self_test "${2:-}"
        ;;
    --i386)
        verify_i386_log "${2:-}"
        echo "[VERIFY_QEMU_I386] PASS: all required i386 runtime & policy markers verified"
        ;;
    --i386-self-test)
        run_i386_self_test "${2:-}"
        ;;
    --i386-pae-no-nx)
        verify_i386_pae_no_nx_log "${2:-}"
        echo "[VERIFY_QEMU_I386_PAE_NO_NX] PASS: i386 PAE-without-NX fallback verified"
        ;;
    --i386-no-pae)
        verify_i386_no_pae_log "${2:-}"
        echo "[VERIFY_QEMU_I386_NO_PAE] PASS: i386 no-PAE clean halt verified"
        ;;
    --i386-fallbacks-self-test)
        run_i386_fallbacks_self_test "${2:-}" "${3:-}"
        ;;
    --m20)
        verify_m20_log "${2:-}"
        echo "[VERIFY_QEMU_M20] PASS: all required Milestone 20 GUI markers verified"
        ;;
    --m20-self-test)
        run_m20_self_test "${2:-}"
        ;;
    --m21)
        verify_m21_log "${2:-}" "${3:-}"
        echo "[VERIFY_QEMU_M21] PASS: all required Milestone 21 integrated workflow markers verified"
        ;;
    --m21-self-test)
        run_m21_self_test "${2:-}" "${3:-}"
        ;;
    --m23)
        verify_m23_log "${2:-}"
        echo "[VERIFY_QEMU_M23] PASS: all required Milestone 23 GUI routing markers verified"
        ;;
    --m23-self-test)
        run_m23_self_test "${2:-}"
        ;;
    --m24)
        verify_m24_log "${2:-}"
        echo "[VERIFY_QEMU_M24] PASS: all required Milestone 24 sync & console redirection markers verified"
        ;;
    --m24-self-test)
        run_m24_self_test "${2:-}"
        ;;
    --m25)
        verify_m25_log "${2:-}" "${3:-}"
        echo "[VERIFY_QEMU_M25] PASS: all required Milestone 25 filesystem namespace markers verified"
        ;;
    --m25-self-test)
        run_m25_self_test "${2:-}" "${3:-}"
        ;;
    --m26)
        verify_m26_log "${2:-}"
        echo "[VERIFY_QEMU_M26] PASS: all required Milestone 26 bitmap GUI & controls markers verified"
        ;;
    --m26-self-test)
        run_m26_self_test "${2:-}"
        ;;
    --m27)
        verify_m27_log "${2:-}" "${3:-}"
        echo "[VERIFY_QEMU_M27] PASS: all required Milestone 27 third-party utility markers verified"
        ;;
    --m27-self-test)
        run_m27_self_test "${2:-}" "${3:-}"
        ;;
    --m28)
        verify_m28_log "${2:-}" "${3:-}"
        echo "[VERIFY_QEMU_M28] PASS: all required Milestone 28 desktop workflow markers verified"
        ;;
    --m28-self-test)
        run_m28_self_test "${2:-}" "${3:-}"
        ;;
    --m29)
        verify_m29_log "${2:-}" "${3:-}"
        echo "[VERIFY_QEMU_M29] PASS: all required Milestone 29 release hardening markers verified"
        ;;
    --m29-self-test)
        run_m29_self_test "${2:-}" "${3:-}"
        ;;
    --m30)
        verify_m30_log "${2:-}" "${3:-}" "${4:-}" "${5:-}"
        echo "[VERIFY_QEMU_M30] PASS: all required Milestone 30 release qualification markers verified"
        ;;
    --m30-self-test)
        run_m30_self_test "${2:-}" "${3:-}" "${4:-}" "${5:-}"
        ;;
    --m32)
        verify_m32_log "${2:-}"
        echo "[VERIFY_QEMU_M32] PASS: all required Milestone 32 driver foundation markers verified"
        ;;
    --m32-self-test)
        run_m32_self_test "${2:-}"
        ;;
    --m33)
        verify_m33_log "${2:-}"
        echo "[VERIFY_QEMU_M33] PASS: all required Milestone 33 GDI/USER markers verified"
        ;;
    --m33-self-test)
        run_m33_self_test "${2:-}"
        ;;
    --m34)
        verify_m34_log "${2:-}"
        echo "[VERIFY_QEMU_M34] PASS: all required Milestone 34 ext2 markers verified"
        ;;
    --m34-self-test)
        run_m34_self_test "${2:-}"
        ;;
    --m35)
        verify_m35_log "${2:-}"
        echo "[VERIFY_QEMU_M35] PASS: all required Milestone 35 rtcfg markers verified"
        ;;
    --m35-self-test)
        run_m35_self_test "${2:-}"
        ;;
    --m36)
        verify_m36_log "${2:-}"
        echo "[VERIFY_QEMU_M36] PASS: all required Milestone 36 network markers verified"
        ;;
    --m36-self-test)
        run_m36_self_test "${2:-}"
        ;;
    --m37)
        verify_m37_log "${2:-}"
        echo "[VERIFY_QEMU_M37] PASS: all required Milestone 37 audio markers verified"
        ;;
    --m37-self-test)
        run_m37_self_test "${2:-}"
        ;;
    --m38)
        verify_m38_log "${2:-}"
        echo "[VERIFY_QEMU_M38] PASS: all required Milestone 38 Wine DLL markers verified"
        ;;
    --m38-self-test)
        run_m38_self_test "${2:-}"
        ;;
    --m39)
        verify_m39_log "${2:-}"
        echo "[VERIFY_QEMU_M39] PASS: all required Milestone 39 Qt Widgets markers verified"
        ;;
    --m39-self-test)
        run_m39_self_test "${2:-}"
        ;;
    --m40)
        verify_m40_log "${2:-}"
        echo "[VERIFY_QEMU_M40] PASS: all required Milestone 40 exFAT markers verified"
        ;;
    --m40-self-test)
        run_m40_self_test "${2:-}"
        ;;
    --m41)
        verify_m41_log "${2:-}"
        echo "[VERIFY_QEMU_M41] PASS: all required Milestone 41 installation engine markers verified"
        ;;
    --m41-self-test)
        run_m41_self_test "${2:-}"
        ;;
    --m42)
        verify_m42_log "${2:-}"
        echo "[VERIFY_QEMU_M42] PASS: all required Milestone 42 graphical installer markers verified"
        ;;
    --m42-self-test)
        run_m42_self_test "${2:-}"
        ;;
    "")
        echo "Usage: $0 [--self-test|--i386|--i386-self-test|--i386-pae-no-nx|--i386-no-pae|--m20|--m20-self-test|--m21|--m21-self-test|--m23|--m23-self-test|--m24|--m24-self-test|--m25|--m25-self-test|--m26|--m26-self-test|--m27|--m27-self-test|--m28|--m28-self-test|--m29|--m29-self-test|--m30|--m30-self-test|--m32|--m32-self-test|--m33|--m33-self-test|--m34|--m34-self-test|--m35|--m35-self-test|--m36|--m36-self-test|--m37|--m37-self-test|--m38|--m38-self-test|--m39|--m39-self-test|--m40|--m40-self-test|--m41|--m41-self-test|--m42|--m42-self-test] <qemu_serial.log>" >&2
        exit 2
        ;;
    *)
        verify_log "$1"
        echo "[VERIFY_QEMU] PASS: all required runtime & security markers verified"
        ;;
esac
