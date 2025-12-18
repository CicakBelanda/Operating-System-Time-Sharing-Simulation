savedcmd_timeshare_kernel.mod := printf '%s\n'   timeshare_kernel.o | awk '!x[$$0]++ { print("./"$$0) }' > timeshare_kernel.mod
