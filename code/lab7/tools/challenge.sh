#!/bin/sh

set -u

make_cmd=make
if gmake --version >/dev/null 2>&1; then
    make_cmd=gmake
fi

output=.challenge.out
score=0

echo "Building Lab7 challenge tests..."
if ! "$make_cmd" --quiet --no-print-directory clean; then
    echo "  - build: FAIL (clean)"
    echo "Total Challenge Score: 0/2"
    exit 1
fi

if ! "$make_cmd" --quiet --no-print-directory "DEFS+=-DLAB7_CHALLENGE"; then
    echo "  - build: FAIL"
    echo "Total Challenge Score: 0/2"
    exit 1
fi

echo "Running Lab7 challenge tests..."
rm -f "$output"
timeout 60s qemu-system-riscv64 \
    -machine virt -nographic -bios default \
    -device loader,file=bin/ucore.img,addr=0x80200000 \
    -serial file:"$output" -monitor none -no-reboot >/dev/null 2>&1 || true

if grep -F "[Challenge 1] Deadlock/Reentrancy Probe: PASS" "$output" >/dev/null 2>&1; then
    echo "  - Challenge 1 deadlock/reentrancy probe: PASS (1/2)"
    score=$((score + 1))
else
    echo "  - Challenge 1 deadlock/reentrancy probe: FAIL (0/2)"
fi

if grep -F "[Challenge 2] Simplified RCU: PASS" "$output" >/dev/null 2>&1; then
    echo "  - Challenge 2 simplified RCU: PASS (1/2)"
    score=$((score + 1))
else
    echo "  - Challenge 2 simplified RCU: FAIL (0/2)"
fi

echo "Total Challenge Score: $score/2"
[ "$score" -eq 2 ]
