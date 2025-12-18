#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/hrtimer.h>
#include <linux/ktime.h>
#include <linux/sched/signal.h>
#include <linux/proc_fs.h>
#include <linux/uaccess.h>
#include <linux/slab.h>

#define MAX_TASKS 16
#define PROC_NAME "timeshare"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Kevin | Defa | Kristian");
MODULE_DESCRIPTION("Kernel-Level Time Sharing Scheduler");

enum ts_state {
    TS_READY,
    TS_RUNNING,
    TS_BLOCKED
};

struct ts_task {
    int id;
    pid_t pid;
    enum ts_state state;
    unsigned long cpu_ms;
    unsigned long quanta;
};

static struct ts_task tasks[MAX_TASKS];
static int task_count = 0;
static int current_idx = -1;
static unsigned long ticks = 0;

static struct hrtimer sched_timer;
static ktime_t quantum;

static struct proc_dir_entry *proc_entry;

/* ---------- Scheduler Core ---------- */

static int pick_next_ready(int from)
{
    int i;
    for (i = 1; i <= task_count; i++) {
        int idx = (from + i) % task_count;
        if (tasks[idx].state == TS_READY)
            return idx;
    }
    return -1;
}

static void scheduler_tick(void)
{
    ticks++;

    if (current_idx >= 0) {
        tasks[current_idx].state = TS_READY;
        kill_pid(find_vpid(tasks[current_idx].pid), SIGSTOP, 1);
    }

    current_idx = pick_next_ready(current_idx);
    if (current_idx >= 0) {
        tasks[current_idx].state = TS_RUNNING;
        tasks[current_idx].quanta++;
        tasks[current_idx].cpu_ms += 100;
        kill_pid(find_vpid(tasks[current_idx].pid), SIGCONT, 1);
    }
}

/* ---------- Timer ---------- */

static enum hrtimer_restart timer_callback(struct hrtimer *t)
{
    scheduler_tick();
    hrtimer_forward_now(t, quantum);
    return HRTIMER_RESTART;
}

/* ---------- /proc Output ---------- */

static ssize_t proc_read(struct file *f, char __user *buf,
                         size_t len, loff_t *off)
{
    char *kbuf;
    int i, pos = 0;

    if (*off > 0)
        return 0;

    kbuf = kmalloc(2048, GFP_KERNEL);

    pos += sprintf(kbuf + pos,
        "=== KERNEL TIME-SHARING ===\n"
        "tick=%lu quantum=%lldms current_idx=%d\n\n",
        ticks, ktime_to_ms(quantum), current_idx);

    pos += sprintf(kbuf + pos,
        "+----+-------+--------+---------+--------+\n"
        "| ID |  PID  | STATE  | CPU(ms) | QUANTA |\n"
        "+----+-------+--------+---------+--------+\n");

    for (i = 0; i < task_count; i++) {
        const char *st =
            tasks[i].state == TS_READY   ? "READY" :
            tasks[i].state == TS_RUNNING ? "RUN"   : "BLOCK";

        pos += sprintf(kbuf + pos,
            "| %2d | %5d | %-6s | %7lu | %6lu |\n",
            tasks[i].id,
            tasks[i].pid,
            st,
            tasks[i].cpu_ms,
            tasks[i].quanta);
    }

    pos += sprintf(kbuf + pos,
        "+----+-------+--------+---------+--------+\n");

    if (copy_to_user(buf, kbuf, pos))
        return -EFAULT;
    *off = pos;
    kfree(kbuf);
    return pos;
}

static const struct proc_ops proc_fops = {
    .proc_read = proc_read,
};

/* ---------- Init / Exit ---------- */

static int __init ts_init(void)
{
    int i;

    printk(KERN_INFO "[timeshare] module loaded\n");

    task_count = 0;

    struct task_struct *p;

    for_each_process(p) {
        if (task_count >= MAX_TASKS)
            break;
        tasks[task_count].id = task_count;
        tasks[task_count].pid = p->pid;
        tasks[task_count].state = TS_READY;
        tasks[task_count].cpu_ms = 0;
        tasks[task_count].quanta = 0;
        task_count++;
    }

    quantum = ktime_set(0, 150 * 1000000);
    hrtimer_init(&sched_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
    sched_timer.function = timer_callback;
    hrtimer_start(&sched_timer, quantum, HRTIMER_MODE_REL);

    proc_entry = proc_create(PROC_NAME, 0444, NULL, &proc_fops);
    return 0;
}

static void __exit ts_exit(void)
{
    hrtimer_cancel(&sched_timer);
    proc_remove(proc_entry);
    printk(KERN_INFO "[timeshare] module unloaded\n");
}

module_init(ts_init);
module_exit(ts_exit);
