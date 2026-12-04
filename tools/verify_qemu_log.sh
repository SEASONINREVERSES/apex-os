#!/usr/bin/env bash
set -euo pipefail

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
        '00000000: 4175 6265 726f 6e2d 4f53 204d 3136 210a  Auberon-OS M16!.'
        '00000010: 556e 6d6f 6469 6669 6564 2078 7864 200a  Unmodified xxd .'
        '00000020: 5269 6e67 3320 4352 5420 7465 7374 2e0a  Ring3 CRT test..'
        '[EXTM16_64] Unmodified third-party XXD.EXE PASS (0 leaked pages)'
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

    # 1. Skipped [SEC64] suite
    grep -Fv '[SEC64] Security & W^X/NX tests PASS' "${good_log}" > "${tmpdir}/m1.log" || true
    if verify_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [SEC64] was not rejected" >&2
        return 1
    fi

    # 2. Skipped [WXTRANS64] suite
    grep -Fv '[WXTRANS64]' "${good_log}" > "${tmpdir}/m2.log" || true
    if verify_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [WXTRANS64] was not rejected" >&2
        return 1
    fi

    # 3. Missing >4 GiB actual address proof
    grep -Fv 'actual=0x0000000200000000' "${good_log}" > "${tmpdir}/m3.log" || true
    if verify_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing >4 GiB actual VA was not rejected" >&2
        return 1
    fi

    # 4. Injected explicit FAIL line
    cp "${good_log}" "${tmpdir}/m4.log"
    echo "[SYNTH] Deliberate FAIL marker" >> "${tmpdir}/m4.log"
    if verify_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: injected FAIL marker was not rejected" >&2
        return 1
    fi

    # 5. Injected unexpected kernel STOP exception
    cp "${good_log}" "${tmpdir}/m5.log"
    echo "*** STOP: AMD64 KERNEL EXCEPTION (Code=0x7E) ***" >> "${tmpdir}/m5.log"
    if verify_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: injected STOP exception was not rejected" >&2
        return 1
    fi

    # 6. Simulated hang / timeout before kernel prompt
    grep -Fv 'apex64-krnl>' "${good_log}" > "${tmpdir}/m6.log" || true
    if verify_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing prompt (timeout) was not rejected" >&2
        return 1
    fi

    # 7. Skipped [ADV64] adversarial sweep
    grep -Fv '[ADV64]' "${good_log}" > "${tmpdir}/m7.log" || true
    if verify_log "${tmpdir}/m7.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [ADV64] was not rejected" >&2
        return 1
    fi

    # 8. Missing [CI64] guest completion signal
    grep -Fv '[CI64] Guest completion signal: PASS' "${good_log}" > "${tmpdir}/m8.log" || true
    if verify_log "${tmpdir}/m8.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [CI64] completion signal was not rejected" >&2
        return 1
    fi

    echo "[HARNESS_SELF_TEST] PASS (8/8 negative log mutations rejected)"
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

run_i386_self_test() {
    local good_log="$1"
    if ! verify_i386_log "${good_log}"; then
        echo "[HARNESS_SELF_TEST_I386] FAIL: baseline good i386 log did not pass" >&2
        return 1
    fi

    local tmpdir
    tmpdir="$(mktemp -d)"
    trap 'rm -rf "${tmpdir}"' RETURN

    # 1. Missing [MM32] policy marker
    grep -Fv '[MM32]' "${good_log}" > "${tmpdir}/i1.log" || true
    if verify_i386_log "${tmpdir}/i1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_I386] FAIL: missing [MM32] was not rejected" >&2
        return 1
    fi

    # 2. Missing [CI32] guest completion signal
    grep -Fv '[CI32] Guest completion signal: PASS' "${good_log}" > "${tmpdir}/i2.log" || true
    if verify_i386_log "${tmpdir}/i2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_I386] FAIL: missing [CI32] was not rejected" >&2
        return 1
    fi

    # 3. Injected FAIL marker
    cp "${good_log}" "${tmpdir}/i3.log"
    echo "[SYNTH] Deliberate FAIL marker" >> "${tmpdir}/i3.log"
    if verify_i386_log "${tmpdir}/i3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_I386] FAIL: injected FAIL marker was not rejected" >&2
        return 1
    fi

    # 4. Injected STOP exception
    cp "${good_log}" "${tmpdir}/i4.log"
    echo "*** STOP: I386 KERNEL EXCEPTION ***" >> "${tmpdir}/i4.log"
    if verify_i386_log "${tmpdir}/i4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST_I386] FAIL: injected STOP exception was not rejected" >&2
        return 1
    fi

    echo "[HARNESS_SELF_TEST_I386] PASS (4/4 negative i386 log mutations rejected)"
    return 0
}

if [ "$#" -eq 2 ] && [ "$1" = "--self-test" ]; then
    run_self_test "$2"
elif [ "$#" -eq 2 ] && [ "$1" = "--i386" ]; then
    verify_i386_log "$2"
    echo "[VERIFY_QEMU_I386] PASS: all required i386 runtime & policy markers verified"
elif [ "$#" -eq 2 ] && [ "$1" = "--i386-self-test" ]; then
    run_i386_self_test "$2"
elif [ "$#" -eq 1 ]; then
    verify_log "$1"
    echo "[VERIFY_QEMU] PASS: all required runtime & security markers verified"
else
    echo "Usage: $0 [--self-test|--i386|--i386-self-test] <qemu_serial.log>" >&2
    exit 2
fi
