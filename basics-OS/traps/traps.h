#ifndef BASICS_OS_TRAPS_H
#define BASICS_OS_TRAPS_H

#include "../cpu/cpu.h"
#include <stdint.h>

typedef enum {
    TRAP_EXIT = 0,
    TRAP_PRINT_CHAR = 1,
    TRAP_READ_CHAR = 2,
    TRAP_EXEC = 4,          // Run file (R1: 0=PROG, 1=TXT)
    TRAP_LIST_FILES = 5,    // List files (ls)
    TRAP_CREATE_FILE = 6,    // Create file
    TRAP_SHELL = 7
} TrapCode;

#endif
