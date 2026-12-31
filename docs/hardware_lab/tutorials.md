To combine the OS kernel, shell, and user process execution:

1. **The Kernel & Shell (`kernel.asm`)**:
   - Boots up, prints `"OS BOOTED!\n"`, and enters an infinite command loop displaying `os> `.
   - Listens for user input via `TRAP 2`. If you press `r`, it triggers `TRAP 4` (`TRAP_EXEC`).

2. **Process Execution (`TRAP 4` in `vm.c`)**:
   - The OS kernel intercepts `TRAP 4`, loads `program.bin` from disk into user space memory (starting at address `128`), saves the shell's execution context, and runs `program.bin`.
   - When `program.bin` finishes or hits `TRAP 0` (process exit), the VM terminates the user process and **restores control back to the OS shell prompt (`os> `)** without shutting down the VM.

---

### What We Have Changed & Built

1. **Virtual Disk Sectors & Blocks (`disk.img` layout)**:
   - **Sector 0 (Boot Sector / MBR)**: Stores the compiled OS Kernel (`kernel.asm`), loaded directly into memory at boot by the VM emulator.
   - **Sector 1 (File System Superblock & Directory)**: Stores file metadata (filename `PROG`, starting block `2`, and file size).
   - **Sector 2+ (Data Blocks)**: Stores the raw binary of user programs (`program.asm`).

2. **File System Driver (`fs_read_file` in `vm.c`)**:
   - The OS kernel now includes a disk block driver that reads Sector 1 to look up files by name, seeks to the correct data block on `disk.img`, loads the file into user memory, and executes it when `TRAP 4` (`TRAP_EXEC`) is called.

---

### What's Next After FS?

With the **ROM/BIOS**, **Kernel**, **File System**, and **Terminal Shell** fully operational, you have built a complete, working operating system and hardware emulator stack from scratch in C! 

Possible advanced expansions include:
1. **Multi-File Directory Management**: Extending the FS directory table to support an `ls` command to list all files on the virtual disk.
2. **Dynamic File Creation/Writing**: Adding system calls (`TRAP` for writing files) so user programs can create and modify files on `disk.img`.
3. **Multitasking / Context Switching**: Running multiple processes concurrently in time-sliced scheduling.