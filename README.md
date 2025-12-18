# Time-Sharing System Simulation in User Space and Kernel Space (C)

## Overview
This project implements a **time-sharing operating system scheduler simulation** using the C programming language on Linux (Ubuntu 64-bit).

The project is divided into two main components:
- **User Space Scheduler Simulation**
- **Kernel Space Scheduler Simulation (Linux Kernel Module)**

Both implementations model a **preemptive Round-Robin scheduling algorithm**, allowing multiple processes to share CPU time fairly using a fixed time quantum.

This project is designed for educational purposes to demonstrate how core operating system scheduling concepts can be implemented at different system layers.

---

## User Space Scheduler Simulation

### Description
The user space implementation simulates a preemptive time-sharing scheduler entirely in user space.

In this design:
- The **parent process acts as the scheduler**
- **Child processes act as scheduled tasks**
- CPU preemption is simulated using POSIX signals
- Scheduler ticks are generated using POSIX timers

The scheduler maintains its own Process Control Blocks (PCB) and manages process state transitions.

### Key Features
- Round-Robin scheduling algorithm
- Process states: NEW → READY → RUNNING → BLOCKED → TERMINATED
- CPU preemption using SIGSTOP and SIGCONT
- Periodic scheduler tick using POSIX timers
- I/O request simulation using SIGUSR1
- I/O completion using per-process timers
- CPU idle detection
- Runtime statistics and final report

---

## Kernel Space Scheduler Simulation

### Description
The kernel space implementation moves the scheduling logic into a **Linux kernel module**.

In this design:
- Scheduling decisions are executed inside the kernel
- Preemption is controlled directly by kernel logic
- Scheduler ticks are driven by high-resolution timers
- Scheduler state is exposed to user space via the `/proc` filesystem

A lightweight user-space controller is used to load, monitor, and unload the kernel module.

### Key Features
- Kernel-level Round-Robin scheduling
- Task tracking using kernel data structures
- High-resolution timer (`hrtimer`) as scheduler clock
- CPU preemption using SIGSTOP and SIGCONT from kernel space
- Runtime statistics maintained in kernel
- Scheduler monitoring via `/proc/timeshare`

---

## Technologies Used
- Language: C (C11)
- Platform: Ubuntu Linux 64-bit
- Linux Kernel Module Development
- APIs and Interfaces:
  - POSIX Signals
  - POSIX Timers
  - High-Resolution Timers (`hrtimer`)
  - `/proc` Filesystem
  - Process Management APIs

---

## Learning Objectives
This project aims to provide practical understanding of:
- Time-sharing scheduling concepts
- Preemptive scheduling mechanisms
- Differences between user space and kernel space scheduling
- Process state transitions and context switching
- Timer-driven scheduling behavior in operating systems

---

## Notes
- This project is intended for educational use only.
- The kernel module should be tested in a virtual machine environment.
- Root privileges are required to load and unload the kernel module.