#!/bin/bash
set -eu
set -o pipefail
cd "$(dirname "$0")/.."
root=$(pwd)
evidence="$root/../../report/evidence/member-b"
mkdir -p "$evidence"
# Original course grade, unchanged checks: may require member C's Stride symbol.
set +e
make grade GRADE_ARGS=-v 2>&1 | tee "$evidence/rr-grade.log"
grade_status=${PIPESTATUS[0]}
set -e
printf 'make grade exit status: %s\n' "$grade_status" > "$evidence/grade-status.txt"
make clean > "$evidence/rr-build.log" 2>&1
make -j2 DEFS+=-DLAB6_B_TEST >> "$evidence/rr-build.log" 2>&1
set +e
timeout 25 qemu-system-riscv64 -machine virt -nographic -bios default -kernel bin/ucore.img > "$evidence/rr-qemu.log" 2>&1
qemu_status=$?
set -e
test "$qemu_status" = 0 || test "$qemu_status" = 124
grep -F '[B RR invariants] PASS' "$evidence/rr-qemu.log"
grep -F '[B Challenge1] PASS' "$evidence/rr-qemu.log"
python3 tools/check-member-b.py | tee "$evidence/metrics-check.log"
grep -F 'init check memory pass.' "$evidence/rr-qemu.log"
for policy in FIFO SJF GROWING; do
    make clean > "$evidence/$policy-build.log" 2>&1
    make -j2 "DEFS+=-DLAB6_$policy" >> "$evidence/$policy-build.log" 2>&1
    set +e
    timeout 15 qemu-system-riscv64 -machine virt -nographic -bios default -kernel bin/ucore.img > "$evidence/$policy-qemu.log" 2>&1
    qemu_status=$?
    set -e
    test "$qemu_status" = 0 || test "$qemu_status" = 124
    grep -F 'init check memory pass.' "$evidence/$policy-qemu.log"
done
# Leave the final default build (Stride after member C integration) ready for the group.
make clean > "$evidence/default-build.log" 2>&1
make -j2 >> "$evidence/default-build.log" 2>&1
echo 'member B verification complete'
