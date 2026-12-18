/*
 * INCS102 Operating Systems - Course Project
 * CPU Scheduling and Memory Management Simulator
 *
 * Compile: gcc simulator.c -o simulator
 * Run:     ./simulator config.txt processes.txt output_log.txt
 *
 * Algorithms: FCFS, SJF, SRT, PRIORITY, PREEMPTIVE_PRIORITY, RR
 * Memory:     contiguous allocation, first fit, hole merging,
 *             swapping with a single victim.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ------------------------------------------------------------------ types */

enum { FCFS, SJF, SRT, PRIORITY, PPRIORITY, RR };

/* How a process can be brought into RAM */
enum { LOAD_FAIL, LOAD_RESIDENT, LOAD_HOLE, LOAD_VICTIM };

typedef struct {
    char pid[32];
    int arrival;
    int burst;
    int priority;
    int mem;       /* size in KB */
    int remaining; /* remaining burst time */
    int start;     /* start address in RAM, -1 if on the backing store */
    int done;      /* 1 once terminated */
} Process;

typedef struct {
    int kind;   /* LOAD_* */
    int victim; /* index of the victim process (LOAD_VICTIM only) */
    int addr;   /* address where the incoming process will be placed */
} LoadPlan;

/* ---------------------------------------------------------------- globals */

static Process *proc = NULL;
static int n_proc = 0;

static int ram_size = 0;
static int os_size = 0;
static int algorithm = FCFS;
static int quantum = 1;
static int cs_time = 0;
static int swap_rate = 1;

static FILE *out = NULL;
static int now = 0; /* current simulation time */

/* Round Robin ready queue (indices into proc) */
static int *rq = NULL;
static int rq_len = 0;
static int next_arrival = 0; /* first process not yet put in the RR queue */

/* ---------------------------------------------------------------- helpers */

static int ceil_div(int a, int b) { return (a + b - 1) / b; }

static void die(const char *msg, const char *arg) {
    fprintf(stderr, "Error: %s %s\n", msg, arg ? arg : "");
    exit(1);
}

/* malloc/calloc/realloc that stop the program if memory runs out */
static void *xmalloc(size_t size) {
    void *p = malloc(size);
    if (!p) die("out of memory", NULL);
    return p;
}

static void *xcalloc(size_t n, size_t size) {
    void *p = calloc(n, size);
    if (!p) die("out of memory", NULL);
    return p;
}

static void *xrealloc(void *old, size_t size) {
    void *p = realloc(old, size);
    if (!p) die("out of memory", NULL);
    return p;
}

/* ------------------------------------------------------------------ input */

static int parse_algorithm(const char *v) {
    char u[64];
    size_t i;
    for (i = 0; v[i] && i < sizeof(u) - 1; i++) u[i] = (char)toupper((unsigned char)v[i]);
    u[i] = '\0';
    if (strcmp(u, "FCFS") == 0) return FCFS;
    if (strcmp(u, "SJF") == 0) return SJF;
    if (strcmp(u, "SRT") == 0) return SRT;
    if (strcmp(u, "PRIORITY") == 0) return PRIORITY;
    if (strcmp(u, "PREEMPTIVE_PRIORITY") == 0) return PPRIORITY;
    if (strcmp(u, "RR") == 0) return RR;
    die("unknown algorithm", v);
    return FCFS;
}

static void read_config(const char *path) {
    FILE *f = fopen(path, "r");
    char line[512], key[128], val[128];
    if (!f) die("cannot open", path);
    while (fgets(line, sizeof(line), f)) {
        char *hash = strchr(line, '#');
        if (hash) *hash = '\0';
        if (sscanf(line, " %127[A-Za-z_] = %127s", key, val) != 2) continue;
        if (strcmp(key, "RAM_SIZE") == 0) ram_size = atoi(val);
        else if (strcmp(key, "OS_SIZE") == 0) os_size = atoi(val);
        else if (strcmp(key, "ALGORITHM") == 0) algorithm = parse_algorithm(val);
        else if (strcmp(key, "TIME_QUANTUM") == 0) quantum = atoi(val);
        else if (strcmp(key, "CONTEXT_SWITCH_TIME") == 0) cs_time = atoi(val);
        else if (strcmp(key, "SWAP_RATE") == 0) swap_rate = atoi(val);
    }
    fclose(f);
    if (quantum < 1) quantum = 1;
    if (swap_rate < 1) swap_rate = 1;
    if (cs_time < 0) cs_time = 0;
}

static void read_processes(const char *path) {
    FILE *f = fopen(path, "r");
    char line[512], pid[32];
    int a, b, pr, m, cap = 16;
    if (!f) die("cannot open", path);
    proc = (Process *)xmalloc(sizeof(Process) * cap);
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%31s %d %d %d %d", pid, &a, &b, &pr, &m) != 5) continue; /* header */
        if (n_proc == cap) {
            cap *= 2;
            proc = (Process *)xrealloc(proc, sizeof(Process) * cap);
        }
        strcpy(proc[n_proc].pid, pid);
        proc[n_proc].arrival = a;
        proc[n_proc].burst = b < 0 ? 0 : b;
        proc[n_proc].priority = pr;
        proc[n_proc].mem = m;
        proc[n_proc].remaining = b < 0 ? 0 : b;
        proc[n_proc].start = -1;
        proc[n_proc].done = 0;
        n_proc++;
    }
    fclose(f);
    /* the file is sorted by arrival; keep a stable sort as a safeguard */
    for (int i = 1; i < n_proc; i++) {
        Process x = proc[i];
        int j = i - 1;
        while (j >= 0 && proc[j].arrival > x.arrival) {
            proc[j + 1] = proc[j];
            j--;
        }
        proc[j + 1] = x;
    }
}

/* ----------------------------------------------------------------- memory */

/* Fills idx with the processes currently in RAM, sorted by address. */
static int residents(int *idx) {
    int n = 0;
    for (int i = 0; i < n_proc; i++)
        if (!proc[i].done && proc[i].start >= 0) idx[n++] = i;
    for (int i = 1; i < n; i++) {
        int x = idx[i], j = i - 1;
        while (j >= 0 && proc[idx[j]].start > proc[x].start) {
            idx[j + 1] = idx[j];
            j--;
        }
        idx[j + 1] = x;
    }
    return n;
}

/* Decides how process p would be loaded, without changing anything. */
static LoadPlan plan_load(int p) {
    LoadPlan plan = {LOAD_FAIL, -1, -1};
    int *idx, n, cursor, best = -1;
    int best_size = 0, best_adj = 0, best_start = 0, best_addr = 0;

    if (proc[p].start >= 0) {
        plan.kind = LOAD_RESIDENT;
        return plan;
    }

    idx = (int *)xmalloc(sizeof(int) * (n_proc + 1));
    n = residents(idx);

    /* 1. first fit in an existing hole */
    cursor = os_size;
    for (int k = 0; k <= n; k++) {
        int hole_end = (k < n) ? proc[idx[k]].start : ram_size;
        if (hole_end - cursor >= proc[p].mem) {
            plan.kind = LOAD_HOLE;
            plan.addr = cursor;
            free(idx);
            return plan;
        }
        if (k < n) cursor = proc[idx[k]].start + proc[idx[k]].mem;
    }

    /* 2. a single victim whose region plus adjacent holes is large enough */
    for (int k = 0; k < n; k++) {
        int v = idx[k];
        int left_bound = (k == 0) ? os_size : proc[idx[k - 1]].start + proc[idx[k - 1]].mem;
        int right_bound = (k == n - 1) ? ram_size : proc[idx[k + 1]].start;
        int adj = (proc[v].start - left_bound) + (right_bound - (proc[v].start + proc[v].mem));
        int better;
        if (right_bound - left_bound < proc[p].mem) continue; /* not a valid victim */
        if (best < 0) better = 1;
        else if (proc[v].mem != best_size) better = proc[v].mem < best_size; /* smallest size */
        else if (adj != best_adj) better = adj > best_adj; /* most adjacent hole space */
        else better = proc[v].start < best_start;          /* lowest address */
        if (better) {
            best = v;
            best_size = proc[v].mem;
            best_adj = adj;
            best_start = proc[v].start;
            best_addr = left_bound;
        }
    }
    if (best >= 0) {
        plan.kind = LOAD_VICTIM;
        plan.victim = best;
        plan.addr = best_addr;
    }
    free(idx);
    return plan;
}

/* Carries out a load plan: prints the swap line and advances the clock. */
static void do_load(int p, LoadPlan plan) {
    int dur;
    if (plan.kind == LOAD_HOLE) {
        dur = ceil_div(proc[p].mem, swap_rate);
        fprintf(out, "T%d to T%d: CPU idle, swap in %s (%d KB) to [%d-%d]\n", now, now + dur,
                proc[p].pid, proc[p].mem, plan.addr, plan.addr + proc[p].mem);
        now += dur;
        proc[p].start = plan.addr;
    } else if (plan.kind == LOAD_VICTIM) {
        int v = plan.victim;
        dur = ceil_div(proc[v].mem + proc[p].mem, swap_rate);
        fprintf(out,
                "T%d to T%d: CPU idle, swap out %s (%d KB) from [%d-%d], swap in %s (%d KB) to "
                "[%d-%d]\n",
                now, now + dur, proc[v].pid, proc[v].mem, proc[v].start,
                proc[v].start + proc[v].mem, proc[p].pid, proc[p].mem, plan.addr,
                plan.addr + proc[p].mem);
        now += dur;
        proc[v].start = -1;
        proc[p].start = plan.addr;
    }
}

static void print_memory_map(int p) {
    int *idx = (int *)xmalloc(sizeof(int) * (n_proc + 1));
    int n = residents(idx), cursor = os_size, any = 0;

    fprintf(out, "T%d: Memory map before %s executes\n", now, proc[p].pid);
    fprintf(out, "    [0-%d] OS %d KB\n", os_size, os_size);
    for (int k = 0; k < n; k++) {
        Process *r = &proc[idx[k]];
        if (r->start > cursor)
            fprintf(out, "    [%d-%d] Hole %d KB\n", cursor, r->start, r->start - cursor);
        fprintf(out, "    [%d-%d] %s %d KB\n", r->start, r->start + r->mem, r->pid, r->mem);
        cursor = r->start + r->mem;
    }
    if (cursor < ram_size)
        fprintf(out, "    [%d-%d] Hole %d KB\n", cursor, ram_size, ram_size - cursor);

    fprintf(out, "    Backing store:");
    for (int i = 0; i < n_proc; i++) {
        if (proc[i].done || proc[i].arrival > now || proc[i].start >= 0) continue;
        fprintf(out, "%s %s %d KB", any ? "," : "", proc[i].pid, proc[i].mem);
        any = 1;
    }
    fprintf(out, "%s\n", any ? "" : " empty");
    free(idx);
}

/* Frees the region of p and prints the termination line with the merged hole. */
static void terminate(int p) {
    int s = proc[p].start, e = s + proc[p].mem;
    int lo = os_size, hi = ram_size;
    proc[p].done = 1;
    proc[p].start = -1;
    for (int i = 0; i < n_proc; i++) {
        int is, ie;
        if (proc[i].done || proc[i].start < 0) continue;
        is = proc[i].start;
        ie = is + proc[i].mem;
        if (ie <= s && ie > lo) lo = ie;
        if (is >= e && is < hi) hi = is;
    }
    fprintf(out, "T%d: %s terminated, [%d-%d] freed, hole is now [%d-%d]\n", now, proc[p].pid, s,
            e, lo, hi);
}

static void print_skip(int p, int when) {
    fprintf(out, "T%d: %s cannot be loaded, not enough memory, skipped\n", when, proc[p].pid);
}

/* ------------------------------------------------------------- scheduling */

static int sort_key(int i) {
    switch (algorithm) {
    case SJF: return proc[i].burst;
    case SRT: return proc[i].remaining;
    case PRIORITY:
    case PPRIORITY: return proc[i].priority;
    default: return proc[i].arrival;
    }
}

/* 1 if process a should be chosen before process b (ties: earlier arrival). */
static int before(int a, int b) {
    int ka = sort_key(a), kb = sort_key(b);
    if (ka != kb) return ka < kb;
    return proc[a].arrival < proc[b].arrival;
}

/* RR: append arrivals with arrival <= limit (or < limit when strict). */
static void rr_admit(int limit, int strict) {
    while (next_arrival < n_proc &&
           (strict ? proc[next_arrival].arrival < limit : proc[next_arrival].arrival <= limit))
        rq[rq_len++] = next_arrival++;
}

static void rr_remove(int pos) {
    for (int k = pos; k < rq_len - 1; k++) rq[k] = rq[k + 1];
    rq_len--;
}

/*
 * Makes one scheduling decision at time `now`. Candidates are tried in the
 * algorithm's order; any that cannot be loaded is reported as skipped and
 * keeps its place. Returns the chosen process (or -1) and its load plan.
 */
static int choose(LoadPlan *plan_out, int *rq_pos) {
    if (algorithm == RR) {
        for (int k = 0; k < rq_len; k++) {
            LoadPlan pl = plan_load(rq[k]);
            if (pl.kind == LOAD_FAIL) {
                print_skip(rq[k], now);
                continue;
            }
            *plan_out = pl;
            *rq_pos = k;
            return rq[k];
        }
        return -1;
    } else {
        char *tried = (char *)xcalloc(n_proc + 1, 1);
        int chosen = -1;
        for (;;) {
            int c = -1;
            LoadPlan pl;
            for (int i = 0; i < n_proc; i++) {
                if (proc[i].done || proc[i].arrival > now || tried[i]) continue;
                if (c < 0 || before(i, c)) c = i;
            }
            if (c < 0) break;
            tried[c] = 1;
            pl = plan_load(c);
            if (pl.kind == LOAD_FAIL) {
                print_skip(c, now);
                continue;
            }
            *plan_out = pl;
            chosen = c;
            break;
        }
        free(tried);
        return chosen;
    }
}

/* ------------------------------------------------------------------- main */

int main(int argc, char **argv) {
    int finished = 0, last_run = -1, exec_total = 0, last_term = 0;
    int *skip_pid, *skip_time, n_skip;

    if (argc != 4) {
        fprintf(stderr, "Usage: %s config.txt processes.txt output_log.txt\n", argv[0]);
        return 1;
    }
    read_config(argv[1]);
    read_processes(argv[2]);
    out = fopen(argv[3], "wb"); /* binary: "\n" stays LF on every OS */
    if (!out) die("cannot open", argv[3]);

    rq = (int *)xmalloc(sizeof(int) * (n_proc + 1));
    skip_pid = (int *)xmalloc(sizeof(int) * (n_proc + 1));
    skip_time = (int *)xmalloc(sizeof(int) * (n_proc + 1));

    while (finished < n_proc) {
        LoadPlan plan = {LOAD_FAIL, -1, -1};
        int rq_pos = -1, sel, decision_time, t0;

        if (algorithm == RR) rr_admit(now, 0);

        decision_time = now;
        sel = choose(&plan, &rq_pos);

        if (sel < 0) {
            /* nothing can run: stay idle until the next arrival */
            int next = -1;
            for (int i = 0; i < n_proc; i++)
                if (!proc[i].done && proc[i].arrival > now) {
                    next = proc[i].arrival;
                    break;
                }
            if (next < 0) break; /* cannot make progress (should not happen) */
            fprintf(out, "T%d to T%d: CPU idle, no process ready\n", now, next);
            now = next;
            continue;
        }

        /* 1. context switch (none at the first dispatch or for the same process) */
        if (last_run >= 0 && last_run != sel && cs_time > 0) {
            fprintf(out, "T%d to T%d: CPU idle, context switch from %s to %s\n", now,
                    now + cs_time, proc[last_run].pid, proc[sel].pid);
            now += cs_time;
        }
        last_run = sel;

        /* 2. swapping, if the process is not in RAM */
        do_load(sel, plan);

        if (algorithm == RR) rr_remove(rq_pos);

        /* 3. memory map */
        print_memory_map(sel);

        /* 4. execution */
        t0 = now;
        n_skip = 0;
        if (algorithm == FCFS || algorithm == SJF || algorithm == PRIORITY) {
            now += proc[sel].remaining;
            proc[sel].remaining = 0;
        } else if (algorithm == RR) {
            int run = proc[sel].remaining < quantum ? proc[sel].remaining : quantum;
            now += run;
            proc[sel].remaining -= run;
        } else {
            /*
             * SRT / Preemptive Priority: run one unit at a time. Each newly
             * arrived process that beats the running one either preempts it
             * (if it can be loaded) or is reported as skipped at the time it
             * would have started, without splitting the interval. Arrivals
             * during the overhead are only checked after the first unit.
             */
            int checked = decision_time; /* arrivals <= this were already considered */
            while (proc[sel].remaining > 0) { /* a burst of 0 runs no units */
                int preempt = 0, first_skip = n_skip;
                now++;
                proc[sel].remaining--;
                if (proc[sel].remaining == 0) break;
                for (int i = 0; i < n_proc; i++) {
                    if (proc[i].done || proc[i].arrival <= checked || proc[i].arrival > now)
                        continue;
                    if (!before(i, sel)) continue;
                    if (plan_load(i).kind != LOAD_FAIL) {
                        preempt = 1;
                    } else {
                        skip_pid[n_skip] = i;
                        skip_time[n_skip] = now;
                        n_skip++;
                    }
                }
                checked = now;
                if (preempt) {
                    /* the new scheduling decision at `now` reports these itself */
                    n_skip = first_skip;
                    break;
                }
            }
        }
        exec_total += now - t0;
        fprintf(out, "T%d to T%d: %s executing in [%d-%d]\n", t0, now, proc[sel].pid,
                proc[sel].start, proc[sel].start + proc[sel].mem);
        for (int k = 0; k < n_skip; k++) print_skip(skip_pid[k], skip_time[k]);

        if (proc[sel].remaining == 0) {
            terminate(sel);
            finished++;
            last_term = now;
        } else if (algorithm == RR) {
            /* arrivals before the quantum end are ahead of the preempted process;
               an arrival exactly at the quantum end goes behind it */
            rr_admit(now, 1);
            rq[rq_len++] = sel;
        }
    }

    /* CPU utilization = execution time / time of the last termination */
    if (last_term > 0) {
        fprintf(out, "CPU utilization = %d/%d = %.2f%%\n", exec_total, last_term,
                100.0 * exec_total / last_term);
    } else {
        fprintf(out, "CPU utilization = 0/0 = 0.00%%\n");
    }

    fclose(out);
    free(proc);
    free(rq);
    free(skip_pid);
    free(skip_time);
    return 0;
}
