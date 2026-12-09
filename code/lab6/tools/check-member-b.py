"""Check real QEMU policy results against small hand-calculated workloads."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[3]
log = root / 'report/evidence/member-b/rr-qemu.log'
text = log.read_text(errors='replace')
expected = {
    ('mixed', 'RR_scheduler'): (3, 16, 6, 30, 7),
    ('mixed', 'FIFO_scheduler'): (3, 20, 20, 34, 3),
    ('mixed', 'SJF_scheduler'): (3, 8, 8, 22, 3),
    ('mixed', 'Growing_scheduler'): (3, 18, 6, 32, 6),
}
pattern = r'\[B metrics\] (\S+) (\S+) n=(\d+) wait_sum=(\d+) response_sum=(\d+) turnaround_sum=(\d+) dispatches=(\d+)'
rows = re.findall(pattern, text)
assert len(rows) == 12, f'Expected 12 workload/policy results, got {len(rows)}'
for workload, policy, *values in rows:
    values = tuple(map(int, values))
    if (workload, policy) in expected:
        assert values == expected[workload, policy], (workload, policy, values)
for row in re.findall(r'job=(\d+) arrival=(\d+) service=(\d+) first=(\d+) finish=(\d+) wait=(\d+) response=(\d+) turnaround=(\d+)', text):
    job, arrival, service, first, finish, wait, response, turn = map(int, row)
    assert turn == finish - arrival and wait == turn - service and response == first - arrival
    assert 0 <= response <= wait
for marker in ('[B RR invariants] PASS', '[B policy boundaries] PASS', '[B Challenge1] PASS', 'init check memory pass.'):
    assert marker in text, marker
print('PASS: 12 policy/workload results, per-job metric identities and mixed-workload hand calculations')
print('| Workload | Policy | Avg waiting | Avg response | Avg turnaround | Dispatches |')
print('| --- | --- | ---: | ---: | ---: | ---: |')
for workload, policy, n, wait, response, turn, dispatch in rows:
    n = int(n)
    print(f'| {workload} | {policy} | {int(wait)/n:.2f} | {int(response)/n:.2f} | {int(turn)/n:.2f} | {dispatch} |')
