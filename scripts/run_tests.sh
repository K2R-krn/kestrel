#!/usr/bin/env bash
# Boots Kestrel in QEMU, types "usertests" into the shell, waits for the
# result, then powers off. Exit code 0 = all tests passed.
# Usage: make test   (the Makefile passes QEMU and QEMUOPTS)

QEMU=${QEMU:-qemu-system-aarch64}
LOG=build/test.log
FIFO=$(mktemp -u /tmp/kestrel.XXXXXX)
mkfifo "$FIFO"
trap 'rm -f "$FIFO"; [ -n "${QPID:-}" ] && kill $QPID 2>/dev/null' EXIT

# shellcheck disable=SC2086
$QEMU $QEMUOPTS < "$FIFO" > "$LOG" 2>&1 &
QPID=$!
exec 3> "$FIFO"

wait_for() {   # wait_for REGEX SECONDS
    local i=0
    while [ $i -lt $(( $2 * 5 )) ]; do
        grep -Eq "$1" "$LOG" && return 0
        kill -0 $QPID 2>/dev/null || return 1
        sleep 0.2
        i=$((i + 1))
    done
    return 1
}

if ! wait_for 'kestrel\$' 30; then
    cat "$LOG"; echo; echo "FAIL: shell prompt never appeared"; exit 1
fi
echo usertests >&3
if ! wait_for 'usertests: (ALL [0-9]+ TESTS PASSED|[0-9]+ FAILED)|PANIC' 180; then
    cat "$LOG"; echo; echo "FAIL: tests did not finish"; exit 1
fi
echo shutdown >&3
wait_for 'power off' 10
sleep 0.5
tr -d '\r' < "$LOG"
echo
if grep -q 'TESTS PASSED' "$LOG" && ! grep -q PANIC "$LOG"; then
    echo "make test: PASS"
else
    echo "make test: FAIL"
    exit 1
fi
