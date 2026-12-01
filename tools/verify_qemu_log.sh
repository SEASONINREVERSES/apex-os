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
        '[PROT64] Atomic preflight Mm64ProtectUserRegion PASS (mapped-hole-mapped unchanged in Ring3+PTE, 3-page RX exec=0x2468, invalid bounds rejected)'
        '[ROLLBACK64] Partial-failure rollback & PT reclamation PASS (alloc/map/import/protect x3, 0 leaked frames, post-fail WIN32HEL OK)'
        '[DEPS64] Loader dependency edge cases PASS (zero-RVA, self-import, 2-DLL cycle, chain, refcount/page unwind, post-fail WIN32HEL OK)'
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

    grep -Fv '[SEC64] Security & W^X/NX tests PASS' "${good_log}" > "${tmpdir}/m1.log" || true
    if verify_log "${tmpdir}/m1.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [SEC64] was not rejected" >&2
        return 1
    fi

    grep -Fv '[WXTRANS64]' "${good_log}" > "${tmpdir}/m2.log" || true
    if verify_log "${tmpdir}/m2.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing [WXTRANS64] was not rejected" >&2
        return 1
    fi

    grep -Fv 'actual=0x0000000200000000' "${good_log}" > "${tmpdir}/m3.log" || true
    if verify_log "${tmpdir}/m3.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing >4 GiB actual VA was not rejected" >&2
        return 1
    fi

    cp "${good_log}" "${tmpdir}/m4.log"
    echo "[SYNTH] Deliberate FAIL marker" >> "${tmpdir}/m4.log"
    if verify_log "${tmpdir}/m4.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: injected FAIL marker was not rejected" >&2
        return 1
    fi

    cp "${good_log}" "${tmpdir}/m5.log"
    echo "*** STOP: AMD64 KERNEL EXCEPTION (Code=0x7E) ***" >> "${tmpdir}/m5.log"
    if verify_log "${tmpdir}/m5.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: injected STOP exception was not rejected" >&2
        return 1
    fi

    grep -Fv 'apex64-krnl>' "${good_log}" > "${tmpdir}/m6.log" || true
    if verify_log "${tmpdir}/m6.log" 2>/dev/null; then
        echo "[HARNESS_SELF_TEST] FAIL: missing prompt (timeout) was not rejected" >&2
        return 1
    fi

    echo "[HARNESS_SELF_TEST] PASS (6/6 negative log mutations rejected)"
    return 0
}

if [ "$#" -eq 2 ] && [ "$1" = "--self-test" ]; then
    run_self_test "$2"
elif [ "$#" -eq 1 ]; then
    verify_log "$1"
    echo "[VERIFY_QEMU] PASS: all required runtime & security markers verified"
else
    echo "Usage: $0 [--self-test] <qemu_serial.log>" >&2
    exit 2
fi
