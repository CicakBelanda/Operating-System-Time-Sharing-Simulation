#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>

static void die(const char *msg)
{
    perror(msg);
    exit(EXIT_FAILURE);
}

int main(int argc, char **argv)
{
    int quantum_ms = 150;

    if (argc >= 2)
        quantum_ms = atoi(argv[1]);

    printf("=== USER SPACE CONTROLLER ===\n");
    printf("Quantum = %d ms\n\n", quantum_ms);

    /* Load kernel module */
    printf("[user] Loading kernel module...\n");
    char cmd[128];
    snprintf(cmd, sizeof(cmd),
             "cd ../kernel sudo insmod timeshare_kernel.ko quantum_ms=%d",
             quantum_ms);

    if (system(cmd) != 0) {
        die("insmod failed");
    }

    sleep(1); // give kernel time to initialize

    /* Periodic monitoring loop */
    for (int i = 0; i < 20; i++) {
        system("clear");
        printf("=== TIME-SHARING MONITOR (t = %.1f s) ===\n",
               i * 0.5);
        printf("Quantum = %d ms\n\n", quantum_ms);

        if (system("cat /proc/timeshare") != 0) {
            die("read /proc/timeshare failed");
        }

        usleep(500 * 1000); // 500 ms
    }

    /* Unload kernel module */
    printf("\n[user] Unloading kernel module...\n");
    system("sudo rmmod timeshare_kernel");

    printf("[user] Done.\n");
    return 0;
}
