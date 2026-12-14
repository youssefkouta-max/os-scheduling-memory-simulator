# CPU Scheduling and Memory Management Simulator

INCS102 Operating Systems course project, written in C as a single file: `simulator.c`.

## Build and run

```bash
gcc simulator.c -o simulator
./simulator config.txt processes.txt output_log.txt
```

Sample input and its expected log are in `os/project new/`.

## What it covers

- Scheduling: FCFS, SJF, SRT, PRIORITY, PREEMPTIVE_PRIORITY, RR
- Context switch and swapping overhead (non-preemptive)
- Contiguous memory: first fit, hole merging, swapping out a single victim
  (smallest size, then most adjacent hole space, then lowest address)
- Processes that cannot be loaded are skipped, keep their place in the ready queue,
  and are logged as described in the course clarification on skipped processes and preemption
- CPU utilization on the last line
