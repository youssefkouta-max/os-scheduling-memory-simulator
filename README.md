# CPU Scheduling and Memory Management Simulator

INCS102 Operating Systems, Winter 2026, course project.

This program simulates one CPU and its main memory. It reads a system configuration and a list of processes, runs them with one of six scheduling algorithms, and writes a log of everything that happens: execution, context switches, swapping, terminations, skipped processes and a memory map before every execution.

Everything is in **one C file: `simulator.c`**. That file is the only thing we submit.

---

## Contents

1. [Quick start](#1-quick-start)
2. [Input files](#2-input-files)
3. [The rules in plain words](#3-the-rules-in-plain-words)
4. [How the code is organised](#4-how-the-code-is-organised)
5. [The main loop step by step](#5-the-main-loop-step-by-step)
6. [Walking through the sample log](#6-walking-through-the-sample-log)
7. [Skipped processes (the doctor's clarification)](#7-skipped-processes-the-doctors-clarification)
8. [Testing](#8-testing)
9. [Cases we handle](#9-cases-we-handle)
10. [Decisions we made where the spec is not explicit](#10-decisions-we-made-where-the-spec-is-not-explicit)
11. [Submission checklist](#11-submission-checklist)

---

## 1. Quick start

You need `gcc`. Check with `gcc --version`.

- **Linux or the lab VM:** `sudo apt install gcc`
- **Mac:** `xcode-select --install`
- **Windows:** install MSYS2 (msys2.org), then run `pacman -S mingw-w64-ucrt-x86_64-gcc` in the MSYS2 terminal and add `C:\msys64\ucrt64\bin` to PATH. The Linux VM from the labs also works.

Compile:

```bash
gcc simulator.c -o simulator
```

Run (the three file names are always given on the command line, never hardcoded):

```bash
./simulator config.txt processes.txt output_log.txt
```

On Windows the program is `simulator.exe`. The program prints nothing on screen; the whole result is in the output file.

Check against the sample provided by the course (in `os/project new/`):

```bash
cd "os/project new"
gcc ../../simulator.c -o simulator
./simulator config.txt processes.txt my_log.txt
diff my_log.txt output_log.txt
```

No output from `diff` means the logs are identical. On Windows `cmd`, use `fc my_log.txt output_log.txt`.

---

## 2. Input files

### `config.txt`

```
RAM_SIZE = 128
OS_SIZE = 48
ALGORITHM = RR
TIME_QUANTUM = 3
CONTEXT_SWITCH_TIME = 1
SWAP_RATE = 10
```

| Key | Meaning |
|---|---|
| `RAM_SIZE` | Total memory in KB |
| `OS_SIZE` | The OS always sits at `[0-OS_SIZE]`; user space is the rest |
| `ALGORITHM` | `FCFS`, `SJF`, `SRT`, `PRIORITY`, `PREEMPTIVE_PRIORITY` or `RR` |
| `TIME_QUANTUM` | Only used by RR |
| `CONTEXT_SWITCH_TIME` | Time units the CPU is idle when switching processes |
| `SWAP_RATE` | KB moved between disk and RAM per time unit |

The reader ignores extra spaces and anything after a `#`, so it also accepts the commented version shown in the project document.

### `processes.txt`

```
PID ARRIVAL BURST PRIORITY MEMORY_KB
P1 0 5 2 40
P2 1 4 1 20
P3 2 3 3 30
```

The first line is a header and is skipped. Each other line is: name, arrival time, burst time, priority (a **lower number means higher priority**), memory size in KB.

The course guarantees that arrivals are in increasing order, that no two processes arrive at the same time, and that every process fits in user space.

---

## 3. The rules in plain words

### 3.1 Choosing a process

| Algorithm | Preemptive? | Picks |
|---|---|---|
| FCFS | No | Earliest arrival |
| SJF | No | Shortest burst |
| PRIORITY | No | Smallest priority number |
| SRT | Yes | Shortest remaining time |
| PREEMPTIVE_PRIORITY | Yes | Smallest priority number |
| RR | Yes (quantum) | Front of the ready queue |

**Ties** go to the process that arrived first.

**Non-preemptive** means that once a process starts, it runs until it finishes.

**SRT and Preemptive Priority:** when a better process arrives, the running one is stopped and the new one is dispatched. A process that has the same remaining time or priority does not preempt, because the tie goes to the earlier arrival.

**Round Robin:**
- A process runs for at most `TIME_QUANTUM` units of real execution. The overhead does not use up the quantum.
- New arrivals go to the back of the queue, even if they arrive during a context switch or a swap.
- When a quantum ends, the process goes to the back of the queue. Anything that arrived *during* the quantum is already ahead of it. Anything arriving *exactly* when the quantum ends goes *behind* it.
- If nobody else is waiting, the same process continues with no context switch. It still gets a new execution line and a new memory map.

### 3.2 Overhead: context switch and swapping

Every time the CPU moves to a **different** process, the order is always:

1. **Context switch** (CPU idle for `CONTEXT_SWITCH_TIME`)
2. **Swap**, if the process is not in RAM (CPU idle)
3. **Memory map** printed
4. **Execution**

There is **no** context switch at the very first dispatch, or when the same process simply continues. After the CPU was idle with nothing to run, the next dispatch still pays a context switch if the process is different from the last one that ran.

Overhead can't be interrupted. If a better process arrives during it, or exactly when it ends, the chosen process still runs **at least 1 time unit** before it can be preempted.

### 3.3 Memory

- Each process needs one contiguous block, written `[start-end]`, where `end = start + size`.
- Processes start on disk (the **backing store**). A process is loaded into RAM only when the scheduler picks it.
- Loading **always** costs time, even into empty memory: `ceil(size / SWAP_RATE)`.
- A process already in RAM is not loaded again (no cost).
- **First fit:** use the first hole from the lowest address that is big enough, and place the process at the start of that hole.
- **If no hole is big enough, swap out one victim.** A resident process is a valid victim if its block, plus the free holes directly next to it, is big enough. Among valid victims, choose:
  1. the **smallest** victim (it moves the least data);
  2. if two are the same size, the one with the **most free space next to it**;
  3. if still tied, the one at the **lowest address**.

  The cost is `ceil((victim size + new size) / SWAP_RATE)`. The new process goes at the lowest address of the merged free block.
- When a process terminates or is swapped out, neighbouring holes merge into one.
- **If no hole fits and there is no valid victim, the process is skipped.** See section 7.

### 3.4 CPU utilization

```
CPU utilization = total execution time / time of the last termination
```

It is printed with 2 decimals. Context switches, swaps and idle time are **not** execution.

---

## 4. How the code is organised

`simulator.c` is split into sections, from top to bottom:

| Section | Functions | What they do |
|---|---|---|
| Types | `Process`, `LoadPlan` | `Process` holds a process's input fields and its state: `remaining`, `start` (its address, or -1 if on disk) and `done`. `LoadPlan` describes *how* a process would be loaded. |
| Globals | | Config values, the process array, the current time `now`, the RR queue `rq`. |
| Input | `read_config`, `parse_algorithm`, `read_processes` | Read the two input files. Lines that don't parse (such as the header) are skipped. |
| Memory | `residents` | Lists the processes in RAM, sorted by address. Memory is never stored as a separate table: holes are simply the gaps between residents, so merging happens on its own. |
| | `plan_load` | **The key memory function.** It decides how a process *would* be loaded, without changing anything. The result is `LOAD_RESIDENT` (already in RAM), `LOAD_HOLE` (first fit), `LOAD_VICTIM` (swap one out) or `LOAD_FAIL` (cannot be loaded, so skip it). |
| | `do_load` | Carries out a plan: prints the swap line, moves the clock forward and updates addresses. |
| | `print_memory_map` | Prints the OS, processes and holes in address order, then the backing store. |
| | `terminate` | Frees the block and prints the merged hole it now belongs to. |
| Scheduling | `sort_key`, `before` | `before(a, b)` returns true if `a` should be picked over `b` for the current algorithm, with ties going to the earlier arrival. All the non-RR algorithms share this one comparison. |
| | `rr_admit`, `rr_remove` | Add arrivals to the RR queue, and take the chosen process out. |
| | `choose` | **One scheduling decision.** Tries candidates in algorithm order. If one gets `LOAD_FAIL`, it prints the skipped line and tries the next. Returns the chosen process and its load plan. |
| Main | `main` | The simulation loop (next section) and the utilization line. |

The idea that keeps the code simple is that **planning is separate from doing**. `plan_load` only answers "could this process be loaded, and how?" The same function is used to pick a process, to decide whether an arrival can preempt, and to decide whether to print a skipped line.

---

## 5. The main loop step by step

The loop in `main` repeats until every process has terminated. Each pass is one dispatch:

```
1. (RR only) add every process that has arrived by now to the queue
2. choose()                      -> pick a process; print skipped lines for any that cannot be loaded
   nobody chosen?                -> print "CPU idle, no process ready" until the next arrival; restart
3. context switch                -> if a different process ran last
4. do_load()                     -> swap in, or swap out a victim and swap in
5. print_memory_map()
6. run the process:
     FCFS / SJF / PRIORITY  -> run until it finishes
     RR                     -> run min(quantum, remaining)
     SRT / PREEMPTIVE_PRI   -> run 1 unit at a time; after each unit look at new arrivals:
                                 better and loadable   -> preempt (stop here)
                                 better but not loadable -> remember a "skipped" line
7. print the execution line, then any remembered skipped lines
8. finished?  -> terminate() prints the freed block
   RR and not finished? -> add arrivals that came during the quantum, then put this process at the back
```

When several things happen at the same time, the log order is: termination, then skipped lines, then context switch, then swap, then memory map and execution. The loop produces this order naturally: termination is printed at the end of one pass, and the next pass starts with `choose()`.

---

## 6. Walking through the sample log

The sample config uses RR with q = 3, a context switch time of 1 and a swap rate of 10. The processes are P1 (40 KB, burst 5), P2 (20 KB, burst 4) and P3 (30 KB, burst 3). User space is `[48-128]`, which is 80 KB.

| Log line | Why |
|---|---|
| `T0 to T4: CPU idle, swap in P1 (40 KB) to [48-88]` | First dispatch, so no context switch. Loading 40 KB at 10 KB per unit takes 4 units. |
| `T4 to T7: P1 executing in [48-88]` | One quantum. P2 and P3 arrived meanwhile and are in the queue. |
| `T7 to T8: ... context switch from P1 to P2` | P1 goes to the back, and P2 is at the front. |
| `T8 to T10: ... swap in P2 (20 KB) to [88-108]` | First fit: the hole `[88-128]` fits P2. |
| `T13 to T14` then `T14 to T19: ... swap out P2 ... swap in P3` | P3 needs 30 KB, and the only hole is 20 KB. Both P1 (40) and P2 (20, with the 20 KB hole beside it) are valid victims. P2 is smaller, so it is chosen. The cost is (20+30)/10 = 5 units. |
| `T22: P3 terminated, [88-118] freed, hole is now [88-128]` | The freed block merges with the hole `[118-128]`. |
| `T22 to T23: ... context switch from P3 to P1` | P1 is still in RAM, so there is no swap. |
| `T28 to T29: P2 executing` and `CPU utilization = 12/29 = 41.38%` | Total burst is 5+4+3 = 12, and the last termination is at T29. |

---

## 7. Skipped processes (the doctor's clarification)

If the chosen process cannot be loaded (no hole fits and no single valid victim), it is **skipped**:

- It is **not** removed from the ready queue and keeps its place.
- The scheduler moves on to the next candidate in the same algorithm's order.
- It is considered again at every later scheduling decision.
- A line is printed: `Tt: Pi cannot be loaded, not enough memory, skipped`.

**Which time `Tt`?**

1. **A process already waiting**, skipped at a normal scheduling decision: `t` is the time of that decision. Example: P1 terminates at T18, P2 is chosen but does not fit, so the log shows the termination line and then `T18: P2 cannot be loaded...`.
2. **A newly arriving process that would preempt** (SRT or Preemptive Priority), but does not fit: `t` is its **arrival time**, except when it arrived during the context switch or swap. Then `t` is **1 unit after execution starts**, because it could not preempt before that (see D2 in section 10). The running process keeps going, its execution line is **not split**, and the skipped line is printed **after** that execution line. One exception: if it arrived **during** a context switch or swap, or exactly when one ended, `t` is **1 unit after execution started**, because rule 4.3 means it could not have taken over any earlier (see decision D2 in section 10). Example:
   ```
   T4 to T12: P1 executing in [48-88]
   T7: P3 cannot be loaded, not enough memory, skipped
   ```

In the code, case 1 is handled inside `choose()`. Case 2 is handled in the SRT/Preemptive Priority loop in `main`: such arrivals are stored in `skip_pid` and `skip_time` and printed right after the execution line.

---

## 8. Testing

The course gives only one Round Robin sample, and **each team must test all six algorithms itself**.

**Ready-made tests:** the `tests/` folder has 11 test cases covering all six algorithms, the doctor's skipped-process examples and several edge cases. Run them all with:

```bash
sh tests/run_tests.sh
```

`tests/README.md` explains what each test checks. Ways to write more tests:

1. **Sample check:** run the sample and `diff` it with the expected log (section 1). It must match exactly.
2. **Change the algorithm:** edit `ALGORITHM` in `config.txt` and run again. Then check the log by hand, using the rules in section 3.
3. **Force swapping:** use large processes, for example RAM 128, OS 48 and processes of 40–70 KB, so that they don't all fit at once.
4. **Force skipping:** make a later process so big that no hole fits and no single victim (plus its neighbouring holes) is large enough.
5. **Edge cases to try:** an idle gap between arrivals; an arrival exactly when a quantum ends; an arrival during a context switch in SRT; a context switch time of 0; a process that fits exactly in a hole.

Line-by-line format rules the grader checks: ASCII only; single spaces; no trailing spaces; no blank lines; every line, including the last, ends with a newline; memory map lines are indented exactly 4 spaces.

---

## 9. Cases we handle

Each row is a situation the simulator handles, what it does, and where to find it in `simulator.c`. You can use this list as a test plan too.

### 9.1 Scheduling

| # | Case | What happens | Where in the code |
|---|---|---|---|
| S1 | Two processes have the same burst, remaining time or priority | The one that arrived first is picked | `before()` |
| S2 | Non-preemptive algorithms (FCFS, SJF, PRIORITY) | The process runs to completion in one execution line. Arrivals meanwhile wait. | `main`, step 6 |
| S3 | SRT or Preemptive Priority: a better process arrives while one is running | The running process stops at that moment and the new one is dispatched (context switch, swap, map, run) | `main`, SRT/PP loop |
| S4 | SRT or Preemptive Priority: a process arrives with the **same** remaining time or priority as the running one | No preemption, because the tie goes to the earlier arrival, which is the running one | `before()` |
| S5 | SRT or Preemptive Priority: a process arrives that is **not** better than the running one | No split: the execution line stays one interval | SRT/PP loop |
| S6 | SRT or Preemptive Priority: a better process arrives **during** a context switch or swap, or exactly when it ends | The chosen process still runs **1 unit**, then is preempted | SRT/PP loop (it checks only after the first unit) |
| S7 | RR: a process arrives during the quantum | It joins the back of the queue, ahead of the process whose quantum is running | `rr_admit(now, 1)` after the quantum |
| S8 | RR: a process arrives during a context switch or swap | It joins the back of the queue as usual | `rr_admit(now, 1)` |
| S9 | RR: a process arrives **exactly** when a quantum ends | The preempted process goes back in the queue first, and the new arrival goes behind it | `rr_admit(now, 1)` is strict (`<`), and the arrival is added at the next loop start |
| S10 | RR: the quantum ends and nobody else is waiting | The same process continues: no context switch, but a **new memory map and a new execution line** | The process is put back in the queue and picked again; `last_run == sel` means no switch |
| S11 | RR: the process finishes before its quantum ends | It runs only its remaining time, then terminates | `min(quantum, remaining)` |
| S12 | RR: overhead time | It does not use up the quantum | The quantum is counted only in the execution step |

### 9.2 Context switching and idle time

| # | Case | What happens | Where |
|---|---|---|---|
| C1 | First dispatch of the whole run | No context switch | `last_run` starts at -1 |
| C2 | Same process continues (RR alone, or SRT/PP picks the same process again) | No context switch | `last_run != sel` check |
| C3 | Previous process **terminated**, and a different one is dispatched | Context switch "from" the terminated process. In the sample: `context switch from P3 to P1` | `last_run` keeps the last process that executed |
| C4 | Nothing is ready (gap between arrivals) | `Ta to Tb: CPU idle, no process ready` until the next arrival | `main`, when `sel < 0` |
| C5 | After an idle gap, a **different** process than the last one runs | A context switch is still charged | `last_run` is not reset by idle time |
| C6 | `CONTEXT_SWITCH_TIME = 0` | No context switch line is printed | `cs_time > 0` check |
| C7 | The first process does not arrive at T0 | The log starts with `T0 to Tx: CPU idle, no process ready` | Same as C4 |

### 9.3 Memory

| # | Case | What happens | Where |
|---|---|---|---|
| M1 | Process already in RAM | No swap and no swap time | `plan_load()` returns `LOAD_RESIDENT` |
| M2 | Empty memory, or a hole that fits | First fit: the lowest hole that fits, with the process at its start. It still costs `ceil(size / rate)`. | `plan_load()` step 1, `do_load()` |
| M3 | Process fits a hole **exactly** | It is loaded and no hole is left there | `>=` comparison in first fit |
| M4 | No hole fits, but some resident plus its neighbouring holes is big enough | One victim is swapped out: the smallest, then the most adjacent hole space, then the lowest address. Cost is `ceil((victim + new) / rate)`. | `plan_load()` step 2 |
| M5 | Victim with a hole on its left | The new process is placed at the start of the merged block, which is the left hole's start (lowest address) | `best_addr = left_bound` |
| M6 | A victim that is not the smallest has more free space next to it | Still not chosen. Size wins first, as the spec says. | Comparison order in `plan_load()` |
| M7 | Process terminates next to holes | The holes merge, and the termination line shows the full merged hole | `terminate()` |
| M8 | Holes in general | Never stored. They are computed from the gaps between processes, so they are always merged. | `residents()`, `print_memory_map()` |
| M9 | Backing store line | Lists processes that have arrived, are not finished and are not in RAM, in arrival order, or `empty` | `print_memory_map()` |
| M10 | A swapped-out victim | Goes to the backing store and must be swapped in again (and pay for it) when picked later | `do_load()` sets `start = -1` |

### 9.4 Skipped processes

| # | Case | What happens | Where |
|---|---|---|---|
| K1 | The chosen process cannot be loaded at a scheduling decision | `Tt: ... skipped` at the decision time. It keeps its place, and the next candidate is tried. | `choose()` |
| K2 | Several candidates cannot be loaded at the same decision | Each one gets a skipped line, in the algorithm's order | `choose()` loop |
| K3 | RR: the process at the front cannot be loaded | Skipped. The next one in the queue is tried, and the skipped one stays at the front. | `choose()`, RR branch |
| K4 | SRT or Preemptive Priority: a better process **arrives** but cannot be loaded | No preemption and no split. The skipped line is stamped with its arrival time (or 1 unit after execution started, if it arrived during the overhead; see D2) and printed **after** the execution line. | SRT/PP loop, using `skip_pid` and `skip_time` |
| K5 | Two such arrivals during one execution | Two skipped lines, in time order, after the execution line (as in the doctor's second example) | Same |
| K6 | A skipped process at a later decision | Considered again. If it still cannot be loaded, a new skipped line is printed with the new decision time. | `choose()` |
| K7 | Order at the same time T | Termination, then skipped, then context switch, then swap, then map and execution | Natural order of the loop |

### 9.5 Input and output

| # | Case | What happens |
|---|---|---|
| I1 | Header line in `processes.txt` | Skipped, because it doesn't parse as 5 fields |
| I2 | Extra spaces, Windows line endings, or `#` comments in `config.txt` | Accepted |
| I3 | Algorithm written in lowercase, such as `srt` | Accepted |
| I4 | Unknown algorithm name, or a missing input file | An error message on screen, and the program exits |
| I5 | Wrong number of command-line arguments | A usage message, and the program exits |
| I6 | Output format | ASCII only, single spaces, no trailing spaces or blank lines, and a newline after every line, including the last |

---

## 10. Decisions we made where the spec is not explicit

The spec and the doctor's clarification don't spell these out, so we chose the behaviour we think is most reasonable. **Confirm them with the TAs if possible.**

| # | Situation | Our choice | Why | The other possible reading |
|---|---|---|---|---|
| D1 | Utilization lands exactly halfway, such as 21/160 = 13.125% | Prints `13.12`, using C's `printf("%.2f")` | The official expected logs were most likely made with `printf`, and Python's `round()` gives the same result | Rounding half up would give `13.13` |
| D2 | A better process arrives **during** the context switch or swap and cannot be loaded | Its skipped line is stamped 1 unit after execution starts | The doctor says the stamp is "the time the process would have started executing", and it cannot preempt before the first unit (rule 4.3) | Stamp it with its arrival time |
| D3 | The process being preempted could be the only valid victim | It **can** be swapped out to make room for the process that preempted it | Once preempted, it is just a ready process in RAM like any other | Protect the running or preempted process from being a victim |
| D4 | A process that was skipped earlier and is still waiting, while another process runs | It **cannot** preempt mid-run. Only processes that newly arrive are checked for preemption. It is considered again at the next scheduling decision. | The doctor's clarification talks only about "a newly arriving process that would preempt". Memory does not change while a process runs, and a waiting process never becomes "better" mid-run (priorities are fixed, and the running process's remaining time only shrinks). | Re-check every waiting process every time unit |
| D5 | Several better processes arrive during the overhead, and only some can be loaded | Preempt after 1 unit. The ones that cannot be loaded get their skipped lines at the new scheduling decision, not after the execution line. | The scheduling decision already reports them; this avoids printing them twice | Print them after the execution line too |
| D6 | `CONTEXT_SWITCH_TIME = 0` | No context switch line | A line such as `T5 to T5` would be a zero-length interval | Print the zero-length line |
| D7 | Every ready process is skipped and nothing else will arrive | The loop stops safely instead of running forever | This can't actually happen: a process already in RAM is always loadable, and if RAM is empty every process fits | n/a |
| D8 | `TIME_QUANTUM` or `SWAP_RATE` is 0 or missing | Treated as 1 | Avoids dividing by zero or running forever on bad input | n/a, since valid input never has this |

---

## 11. Submission checklist

- [ ] Only `simulator.c` in the zip, with the name spelled exactly (lowercase, `.c`)
- [ ] It compiles with `gcc simulator.c -o simulator` with no errors
- [ ] The sample log matches exactly
- [ ] Zip name: `Project_ID1#ID2#ID3#...zip`, with **every** member's correct student ID and no spaces
- [ ] Submitted before **Thursday, December 17, 2026, 11:59 PM**
- [ ] Every member can explain any part of the code (sections 4–10 above)
