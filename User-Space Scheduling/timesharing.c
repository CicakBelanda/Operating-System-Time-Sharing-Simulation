#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/*
  Time-Sharing System Simulator (Round-Robin)
  - Scheduler runs in parent process
  - "Tasks" are child processes
  - Preemption uses SIGSTOP/SIGCONT
  - Scheduling tick uses POSIX timer (timer_create) -> SIGRTMIN
  - I/O completion uses per-task POSIX timers -> SIGRTMIN + 1 + i
  - I/O request from child -> SIGUSR1 to parent, then child self-stops
  - Parent maintains states and prints detailed simulation logs

  Build:
    gcc -O2 -Wall -Wextra -pedantic -std=c11 timeshare.c -o timeshare

  Run:
    ./timeshare 5 120 15
    args: [num_tasks] [quantum_ms] [simulation_seconds]
*/

typedef enum {
  ST_NEW = 0,
  ST_READY,
  ST_RUNNING,
  ST_BLOCKED,
  ST_TERMINATED
} state_t;

static const char *state_name(state_t s) {
  switch (s) {
    case ST_NEW: return "NEW";
    case ST_READY: return "READY";
    case ST_RUNNING: return "RUNNING";
    case ST_BLOCKED: return "BLOCKED";
    case ST_TERMINATED: return "TERMINATED";
    default: return "UNKNOWN";
  }
}

typedef struct {
  int id;
  pid_t pid;
  state_t st;

  // stats
  uint64_t quanta_used;
  uint64_t ctx_switches;
  uint64_t io_requests;
  uint64_t io_completions;

  // "cpu time" approximation (wall clock while RUNNING)
  uint64_t cpu_ms_acc;

  // bookkeeping for current running slice
  bool slice_active;
  struct timespec slice_start;

  // per-task I/O timer
  timer_t io_timer;
  bool io_timer_created;
} pcb_t;

static pcb_t *g_tasks = NULL;
static int g_n = 0;

static int g_quantum_ms = 100;
static int g_sim_seconds = 10;

static timer_t g_tick_timer;
static bool g_tick_timer_created = false;

static int g_current = -1;              // index of currently RUNNING task
static uint64_t g_ticks = 0;

static volatile sig_atomic_t g_shutdown = 0;

// ---------- utilities ----------
static void die(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vfprintf(stderr, fmt, ap);
  va_end(ap);
  fputc('\n', stderr);
  exit(EXIT_FAILURE);
}

static uint64_t now_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) die("clock_gettime failed: %s", strerror(errno));
  return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
}

static uint64_t diff_ms(const struct timespec *a, const struct timespec *b) {
  // return (b - a) in ms
  int64_t sec = (int64_t)b->tv_sec - (int64_t)a->tv_sec;
  int64_t nsec = (int64_t)b->tv_nsec - (int64_t)a->tv_nsec;
  int64_t total = sec * 1000LL + nsec / 1000000LL;
  return (total < 0) ? 0ULL : (uint64_t)total;
}

static void task_slice_start(pcb_t *t) {
  if (!t->slice_active) {
    clock_gettime(CLOCK_MONOTONIC, &t->slice_start);
    t->slice_active = true;
  }
}

static void task_slice_end(pcb_t *t) {
  if (t->slice_active) {
    struct timespec end;
    clock_gettime(CLOCK_MONOTONIC, &end);
    t->cpu_ms_acc += diff_ms(&t->slice_start, &end);
    t->slice_active = false;
  }
}

static int pick_next_ready(int from) {
  // round-robin: scan 1..n steps starting after "from"
  for (int step = 1; step <= g_n; step++) {
    int idx = (from + step) % g_n;
    if (g_tasks[idx].st == ST_READY) return idx;
  }
  return -1;
}

static int count_state(state_t st) {
  int c = 0;
  for (int i = 0; i < g_n; i++) if (g_tasks[i].st == st) c++;
  return c;
}

static bool all_terminated(void) {
  for (int i = 0; i < g_n; i++) {
    if (g_tasks[i].st != ST_TERMINATED) return false;
  }
  return true;
}

// ---------- logging ----------
static void print_table(void) {
  printf("\n=== TICK %4llu | quantum=%3d ms | current=%2d ===\n",
         (unsigned long long)g_ticks, g_quantum_ms, g_current);

  printf("+----+-------+------------+---------+--------+--------+--------+--------+\n");
  printf("| ID |  PID  | STATE      | CPU(ms) | QUANTA | CTXSW  | IOreq  | IOdone |\n");
  printf("+----+-------+------------+---------+--------+--------+--------+--------+\n");

  for (int i = 0; i < g_n; i++) {
    pcb_t *t = &g_tasks[i];
    printf("| %2d | %5d | %-10s | %7llu | %6llu | %6llu | %6llu | %6llu |\n",
           t->id,
           (int)t->pid,
           state_name(t->st),
           (unsigned long long)t->cpu_ms_acc,
           (unsigned long long)t->quanta_used,
           (unsigned long long)t->ctx_switches,
           (unsigned long long)t->io_requests,
           (unsigned long long)t->io_completions);
  }

  printf("+----+-------+------------+---------+--------+--------+--------+--------+\n");
  printf("READY=%d  RUN=%d  BLOCK=%d  TERM=%d\n",
         count_state(ST_READY),
         count_state(ST_RUNNING),
         count_state(ST_BLOCKED),
         count_state(ST_TERMINATED));
}

static void log_event(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  printf("[t=%llums tick=%llu] ",
         (unsigned long long)now_ms(),
         (unsigned long long)g_ticks);
  vprintf(fmt, ap);
  printf("\n");
  va_end(ap);
}

// ---------- timers ----------
static void arm_tick_timer(int quantum_ms) {
  struct itimerspec its;
  memset(&its, 0, sizeof(its));
  its.it_value.tv_sec = quantum_ms / 1000;
  its.it_value.tv_nsec = (quantum_ms % 1000) * 1000000L;
  its.it_interval = its.it_value; // periodic

  if (timer_settime(g_tick_timer, 0, &its, NULL) != 0) {
    die("timer_settime(tick) failed: %s", strerror(errno));
  }
}

static void disarm_timer(timer_t tid) {
  struct itimerspec its;
  memset(&its, 0, sizeof(its));
  timer_settime(tid, 0, &its, NULL);
}

static void arm_io_timer(pcb_t *t, int delay_ms, int signo) {
  // one-shot timer: after delay, sends signo to parent
  struct itimerspec its;
  memset(&its, 0, sizeof(its));
  its.it_value.tv_sec = delay_ms / 1000;
  its.it_value.tv_nsec = (delay_ms % 1000) * 1000000L;

  // create once
  if (!t->io_timer_created) {
    struct sigevent sev;
    memset(&sev, 0, sizeof(sev));
    sev.sigev_notify = SIGEV_SIGNAL;
    sev.sigev_signo = signo;
    sev.sigev_value.sival_int = t->id; // embed task id

    if (timer_create(CLOCK_MONOTONIC, &sev, &t->io_timer) != 0) {
      die("timer_create(io_timer) failed: %s", strerror(errno));
    }
    t->io_timer_created = true;
  }

  if (timer_settime(t->io_timer, 0, &its, NULL) != 0) {
    die("timer_settime(io_timer) failed: %s", strerror(errno));
  }
}

// ---------- child workload ----------
static uint32_t xorshift32(uint32_t *s) {
  uint32_t x = *s;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  *s = x;
  return x;
}

static void child_sigterm_handler(int signo) {
    (void)signo;
    _exit(0);
}

static void child_work(int id) {
  // seed based on pid+time
  uint32_t seed = (uint32_t)getpid() ^ (uint32_t)time(NULL) ^ (uint32_t)(id * 2654435761u);

  // Make output line-buffered for nicer console
  setvbuf(stdout, NULL, _IOLBF, 0);

  // child uses SIGTERM to exit gracefully
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = child_sigterm_handler;
  sigemptyset(&sa.sa_mask);
  sigaction(SIGTERM, &sa, NULL);

  // Start in STOP state; parent will SIGCONT when scheduled first time
  raise(SIGSTOP);

  uint64_t iter = 0;
  for (;;) {
    // "CPU work"
    volatile uint64_t acc = 0;
    for (int k = 0; k < 50000; k++) {
      acc += (uint64_t)k ^ (uint64_t)(acc << 1);
    }

    // periodically print
    if ((iter % 50) == 0) {
      printf("  (task %d pid=%d) running... iter=%llu acc=%llu\n",
             id, (int)getpid(),
             (unsigned long long)iter,
             (unsigned long long)acc);
    }

    // with some probability request I/O
    // roughly 1-3% chance per loop segment depending on seed
    uint32_t r = xorshift32(&seed) % 1000;
    if (r < (uint32_t)(10 + (id * 3))) {
      // request I/O: notify parent then self-stop (simulate blocking)
      kill(getppid(), SIGUSR1);
      // self block
      raise(SIGSTOP);
    }

    iter++;
  }
}

// ---------- scheduler core ----------
static void stop_task(int idx, const char *why) {
  pcb_t *t = &g_tasks[idx];
  if (t->st != ST_RUNNING) return;

  task_slice_end(t);

  // preempt
  if (kill(t->pid, SIGSTOP) != 0) {
    // might already have exited
  }
  t->st = ST_READY;
  log_event("PREEMPT task=%d pid=%d (%s)", t->id, (int)t->pid, why);
}

static void continue_task(int idx, const char *why) {
  pcb_t *t = &g_tasks[idx];
  if (t->st != ST_READY) return;

  if (kill(t->pid, SIGCONT) != 0) {
    // might have exited
    return;
  }
  t->st = ST_RUNNING;
  t->ctx_switches++;
  t->quanta_used++;
  task_slice_start(t);
  log_event("DISPATCH task=%d pid=%d (%s)", t->id, (int)t->pid, why);
}

static void scheduler_tick(void) {
  g_ticks++;

  // if current is running, stop it due to quantum expiry
  if (g_current >= 0 && g_tasks[g_current].st == ST_RUNNING) {
    stop_task(g_current, "quantum expired");
  }

  // pick next READY
  int next = pick_next_ready((g_current < 0) ? 0 : g_current);
  if (next >= 0) {
    g_current = next;
    continue_task(g_current, "round-robin");
  } else {
    g_current = -1;
    log_event("CPU IDLE (no READY tasks)");
  }

  // show snapshot every few ticks (to avoid too spammy output)
  if ((g_ticks % 5) == 0) {
    print_table();
  }
}

static void handle_io_request(void) {
  // Who requested I/O? We can discover by checking which RUNNING got stopped soon,
  // but we use a simpler policy: if current is RUNNING, mark it BLOCKED,
  // otherwise mark the first RUNNING found (rare race).
  int idx = -1;
  if (g_current >= 0 && g_tasks[g_current].st == ST_RUNNING) idx = g_current;
  if (idx < 0) {
    for (int i = 0; i < g_n; i++) if (g_tasks[i].st == ST_RUNNING) { idx = i; break; }
  }
  if (idx < 0) {
    log_event("IO_REQUEST received but no RUNNING task found (race)");
    return;
  }

  pcb_t *t = &g_tasks[idx];
  t->io_requests++;

  // end current slice accounting (task will block early)
  task_slice_end(t);

  // mark blocked, ensure task stopped
  t->st = ST_BLOCKED;
  kill(t->pid, SIGSTOP);

  // schedule I/O completion in random delay (e.g. 200..1200ms)
  int base = 200;
  int span = 1000;
  int delay = base + (rand() % span);

  int io_signo = SIGRTMIN + 1 + t->id; // dedicated RT signal per task
  arm_io_timer(t, delay, io_signo);

  log_event("IO_REQUEST task=%d pid=%d -> BLOCKED (io_complete in %dms)",
            t->id, (int)t->pid, delay);

  // if it was current, remove current and immediately schedule another
  if (g_current == idx) {
    g_current = -1;
    int next = pick_next_ready(idx);
    if (next >= 0) {
      g_current = next;
      continue_task(g_current, "after I/O block");
    } else {
      log_event("CPU IDLE after I/O block (no READY)");
    }
  }
}

static void handle_io_complete(int task_id) {
  if (task_id < 0 || task_id >= g_n) return;
  pcb_t *t = &g_tasks[task_id];
  if (t->st != ST_BLOCKED) {
    // could happen if task terminated
    return;
  }
  t->io_completions++;
  t->st = ST_READY;
  log_event("IO_COMPLETE task=%d pid=%d -> READY", t->id, (int)t->pid);

  // optional: if CPU idle, dispatch immediately
  if (g_current < 0) {
    g_current = task_id;
    continue_task(g_current, "wakeup while idle");
  }
}

static void reap_children(void) {
  // collect all status changes
  for (;;) {
    int status = 0;
    pid_t pid = waitpid(-1, &status, WNOHANG);
    if (pid == 0) break;
    if (pid < 0) {
      if (errno == ECHILD) break;
      die("waitpid failed: %s", strerror(errno));
    }

    // find task
    int idx = -1;
    for (int i = 0; i < g_n; i++) {
      if (g_tasks[i].pid == pid) { idx = i; break; }
    }
    if (idx < 0) continue;

    pcb_t *t = &g_tasks[idx];
    task_slice_end(t);
    t->st = ST_TERMINATED;
    disarm_timer(t->io_timer);

    log_event("TASK_EXIT task=%d pid=%d exit=%d",
              t->id, (int)t->pid,
              WIFEXITED(status) ? WEXITSTATUS(status) : -1);

    if (g_current == idx) g_current = -1;
  }
}

static void cleanup_and_kill_all(void) {
  for (int i = 0; i < g_n; i++) {
    if (g_tasks[i].st != ST_TERMINATED) {
      kill(g_tasks[i].pid, SIGTERM);
    }
  }

  // give them a moment, then SIGKILL if necessary
  usleep(150 * 1000);
  for (int i = 0; i < g_n; i++) {
    if (g_tasks[i].st != ST_TERMINATED) {
      kill(g_tasks[i].pid, SIGKILL);
    }
  }

  // reap
  for (;;) {
    int status;
    pid_t pid = waitpid(-1, &status, WNOHANG);
    if (pid <= 0) break;
  }
}

static void print_final_report(void) {
  printf("\n==================== FINAL REPORT ====================\n");
  printf("Ticks: %llu | Quantum: %d ms | Simulation Time: %d s\n\n",
         (unsigned long long)g_ticks,
         g_quantum_ms,
         g_sim_seconds);

  printf("+----+-------+---------+--------+--------+--------+--------+------------+\n");
  printf("| ID |  PID  | CPU(ms) | QUANTA | CTXSW  | IOreq  | IOdone | STATE      |\n");
  printf("+----+-------+---------+--------+--------+--------+--------+------------+\n");

  for (int i = 0; i < g_n; i++) {
    pcb_t *t = &g_tasks[i];
    printf("| %2d | %5d | %7llu | %6llu | %6llu | %6llu | %6llu | %-10s |\n",
           t->id,
           (int)t->pid,
           (unsigned long long)t->cpu_ms_acc,
           (unsigned long long)t->quanta_used,
           (unsigned long long)t->ctx_switches,
           (unsigned long long)t->io_requests,
           (unsigned long long)t->io_completions,
           state_name(t->st));
  }

  printf("+----+-------+---------+--------+--------+--------+--------+------------+\n");
  printf("======================================================\n");
}

static void install_signal_mask(sigset_t *set) {
  sigemptyset(set);
  sigaddset(set, SIGRTMIN);         // scheduler tick
  sigaddset(set, SIGUSR1);          // io request
  sigaddset(set, SIGCHLD);          // child exit
  sigaddset(set, SIGINT);           // ctrl+c
  sigaddset(set, SIGTERM);

  // also block all possible io signals: SIGRTMIN+1..SIGRTMIN+1+N-1
  for (int i = 0; i < g_n; i++) {
    sigaddset(set, SIGRTMIN + 1 + i);
  }

  if (sigprocmask(SIG_BLOCK, set, NULL) != 0) {
    die("sigprocmask failed: %s", strerror(errno));
  }
}

static void create_tick_timer(void) {
  struct sigevent sev;
  memset(&sev, 0, sizeof(sev));
  sev.sigev_notify = SIGEV_SIGNAL;
  sev.sigev_signo = SIGRTMIN;
  sev.sigev_value.sival_int = 0;

  if (timer_create(CLOCK_MONOTONIC, &sev, &g_tick_timer) != 0) {
    die("timer_create(tick) failed: %s", strerror(errno));
  }
  g_tick_timer_created = true;
}

int main(int argc, char **argv) {
  if (argc >= 2) g_n = atoi(argv[1]);
  else g_n = 5;
  if (argc >= 3) g_quantum_ms = atoi(argv[2]);
  if (argc >= 4) g_sim_seconds = atoi(argv[3]);

  if (g_n < 2 || g_n > 20) die("num_tasks should be 2..20");
  if (g_quantum_ms < 20 || g_quantum_ms > 2000) die("quantum_ms should be 20..2000");
  if (g_sim_seconds < 3 || g_sim_seconds > 120) die("simulation_seconds should be 3..120");

  srand((unsigned)time(NULL) ^ (unsigned)getpid());

  g_tasks = calloc((size_t)g_n, sizeof(pcb_t));
  if (!g_tasks) die("calloc failed");

  for (int i = 0; i < g_n; i++) {
    g_tasks[i].id = i;
    g_tasks[i].pid = -1;
    g_tasks[i].st = ST_NEW;
  }

  // Block signals and handle them synchronously using sigwaitinfo (clean + advanced)
  sigset_t sigset;
  install_signal_mask(&sigset);

  // Create children
  for (int i = 0; i < g_n; i++) {
    pid_t pid = fork();
    if (pid < 0) die("fork failed: %s", strerror(errno));
    if (pid == 0) {
      child_work(i);
      _exit(0);
    }
    g_tasks[i].pid = pid;
    g_tasks[i].st = ST_READY;
  }

  log_event("Spawned %d tasks. Starting scheduler...", g_n);

  // Create tick timer and start it
  create_tick_timer();
  arm_tick_timer(g_quantum_ms);

  // dispatch first task
  g_current = pick_next_ready(0);
  if (g_current >= 0) continue_task(g_current, "initial dispatch");

  uint64_t start = now_ms();
  uint64_t end_at = start + (uint64_t)g_sim_seconds * 1000ULL;

  print_table();

  while (!g_shutdown) {
    // stop condition
    if (now_ms() >= end_at) {
      log_event("Simulation time reached. Shutting down...");
      break;
    }
    if (all_terminated()) {
      log_event("All tasks terminated. Shutting down...");
      break;
    }

    siginfo_t si;
    int signo = sigwaitinfo(&sigset, &si);
    if (signo < 0) {
      if (errno == EINTR) continue;
      die("sigwaitinfo failed: %s", strerror(errno));
    }

    if (signo == SIGRTMIN) {
      scheduler_tick();
    } else if (signo == SIGUSR1) {
      handle_io_request();
    } else if (signo == SIGCHLD) {
      reap_children();
    } else if (signo == SIGINT || signo == SIGTERM) {
      log_event("Received shutdown signal (%d).", signo);
      g_shutdown = 1;
    } else {
      // likely I/O completion signal
      // find which task: we encoded task id in sival_int for timers
      int task_id = si.si_value.sival_int;

      // if not available (some kernels), infer from signo mapping
      if (task_id < 0 || task_id >= g_n) {
        int base = SIGRTMIN + 1;
        if (signo >= base && signo < base + g_n) task_id = signo - base;
      }
      handle_io_complete(task_id);
    }
  }

  // Stop timers
  if (g_tick_timer_created) disarm_timer(g_tick_timer);
  for (int i = 0; i < g_n; i++) {
    if (g_tasks[i].io_timer_created) disarm_timer(g_tasks[i].io_timer);
  }

  // terminate all tasks
  cleanup_and_kill_all();

  // final stats
  print_final_report();

  free(g_tasks);
  return 0;
}
