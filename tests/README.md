# Test cases

Each folder is one test: `config.txt`, `processes.txt` and `expected_log.txt`, the log the simulator must produce.

## Run them

From the repository root:

```bash
sh tests/run_tests.sh
```

The script compiles `simulator.c` with warnings on, runs every test, and prints `PASS` or `FAIL` for each. When a test fails, it keeps `actual_log.txt` in that test's folder so you can compare it with `expected_log.txt`. On Windows, run the script from Git Bash or the MSYS2 terminal.

To run one test by hand:

```bash
gcc simulator.c -o simulator
./simulator tests/02_fcfs/config.txt tests/02_fcfs/processes.txt out.txt
diff out.txt tests/02_fcfs/expected_log.txt
```

## Where the expected logs come from

- `01_sample_rr` is the official sample from the course. It is the only expected log we did not make ourselves.
- Each of the others was worked out on paper from the rules, then compared with the simulator's output line by line. If you change one of these inputs, work out the new expected log by hand too, not just by running the program.
- Cases 05, 06 and 07 follow the shape of the doctor's clarification on skipped processes.

## What each test checks

Tests 01 to 11 use RAM 128 KB, OS 48 KB (user space `[48-128]`) and swap rate 10 KB per unit. Tests 12 to 23 vary these values; see each test's `config.txt`.

| Test | Algorithm | What it checks | README cases |
|---|---|---|---|
| `01_sample_rr` | RR, q=3 | The official sample: quantum handling, swapping out a victim (the smallest one), hole merging, utilization | S7, S10, M2, M4, M7 |
| `02_fcfs` | FCFS | Runs in arrival order; each process loads into the merged free space left by the previous one | S2, C3, M2, M7 |
| `03_sjf` | SJF | Same input as 02. At T8, P3 (burst 2) goes before P2 (burst 3). | S2 |
| `04_priority` | PRIORITY | At T8, P3 (priority 1) goes before P2 (priority 2), which is a different order from FCFS | S2 |
| `05_srt_skip_new_arrival` | SRT | P1 is preempted after 1 unit, because P2 arrived during its swap. Later, P3 (60 KB) arrives with a shorter time but cannot fit, so P1's interval is not split, and `T12: P3 ... skipped` is printed after it. At T15, P2 is swapped out for P3. | S6, K4, M4 |
| `06_ppriority_two_skipped_arrivals` | PREEMPTIVE_PRIORITY | Two higher-priority arrivals (T16, T20) cannot fit while P2 runs: one unsplit interval followed by two skipped lines, in time order | K4, K5 |
| `07_srt_skip_waiting_process` | SRT | At T14, P3 terminates and P4 (60 KB) is the shortest but cannot fit (no hole and no valid victim), so it is skipped, keeps its place, and P2 runs. At T24, P4 fits by swapping out P1. | K1, K6, K7, M4 |
| `08_srt_arrival_during_swap` | SRT | P2 arrives during P1's swap-in. P1 still runs 1 unit, then is preempted. When P1 comes back, it is still in RAM, so there is no swap. | S6, M1 |
| `09_rr_arrival_at_quantum_end` | RR, q=2 | P2 arrives exactly when P1's quantum ends (T3), so it goes behind P1. P1 continues with no context switch but with a new memory map. | S9, S10, C2 |
| `10_fcfs_idle_gap_no_cs` | FCFS, CS=0 | `CPU idle, no process ready` between arrivals, and no context switch line when the switch time is 0 | C4, C6 |
| `11_srt_zero_burst` | SRT | A process with burst 0 does not make the program hang. It runs from T1 to T1 and terminates. | n/a |
| `12_fcfs_cs_after_idle` | FCFS | After an idle gap (T13 to T15), the next process still pays a context switch from the last process that ran | C4, C5 |
| `13_sjf_tie` | SJF | P2 and P4 both have burst 5, so P2 (earlier arrival) goes first | S1, S2 |
| `14_priority_cs2` | PRIORITY | CS = 2 and swap rate 20, so overhead times other than 1 are computed correctly | S2 |
| `15_priority_idle_start_cs0` | PRIORITY, CS=0 | The first process arrives at T3, so the log starts with `T0 to T3: CPU idle, no process ready` | C6, C7 |
| `16_srt_overhead_preempt_tie` | SRT | P2 and P3 arrive during P1's swap; P1 runs 1 unit, then P3 (shortest) takes over. Later P4 arrives with the same remaining time as P2, which does not preempt. P1 comes back without a swap. | S3, S4, S6, M1 |
| `17_ppriority_preempted_victim` | PREEMPTIVE_PRIORITY | RAM 100, OS 20. P1 is preempted by P2, and P1 itself is the only valid victim, so it is swapped out to make room for P2 | M4, M10, D3 |
| `18_ppriority_skip_midrun` | PREEMPTIVE_PRIORITY | RAM 100, OS 20. P3 arrives at T12 with higher priority while P2 runs, but cannot fit: no split, and `T12: P3 ... skipped` after the execution line. At T14, P3 swaps out P1. | K4, M4 |
| `19_rr_basic` | RR, q=2 | Arrivals during the overhead join the queue; a process that finishes before its quantum ends; a free hole to the left of a process in the memory map | S8, S11, M7 |
| `20_rr_quantum_end_continue` | RR, q=3, CS=2 | P2 arrives exactly when P1's quantum ends, so P1 continues (no context switch, new memory map), then P2 runs | S9, S10, C2 |
| `21_rr_skip_then_victim` | RR, q=2 | RAM 100, OS 20. P3 (70 KB) is at the front of the queue but cannot be loaded: skipped, keeps its place. After P1 terminates, P3 loads by swapping out P2. | K1, K3, K6, M4 |
| `22_victim_smallest_size` | RR, q=1, CS=0 | At T15, P4 (30 KB) and P3 (20 KB) are both valid victims, and the smaller P3 wins. P1 is placed at the start of the hole to P3's left, `[78-118]`. | M4, M5, M6 |
| `23_victim_tie_breaks` | RR, q=1, CS=0 | At T13, P1 and P2 are both 20 KB with no adjacent holes, so the lower address (P1) is swapped out. At T20, P5 and P2 are both 20 KB, but P2 has a 10 KB hole next to it, so P2 is swapped out. | M4 |

The "README cases" column refers to the case IDs in section 9 of the main README.

## Ideas for more tests

- PRIORITY and PREEMPTIVE_PRIORITY with equal priorities, where the tie goes to the earlier arrival
