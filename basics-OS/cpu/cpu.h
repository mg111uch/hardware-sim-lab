#ifndef BASICS_OS_CPU_H
#define BASICS_OS_CPU_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    OP_HALT = 0,
    OP_LOAD,
    OP_PRINT,
    OP_ADD,
    OP_SUB,
    OP_CMP,
    OP_JZ,
    OP_JMP,
    OP_TRAP,
    OP_MUL,
    OP_DIV
} Opcode;

typedef struct {
    uint16_t registers[4];
    uint16_t pc;
    bool zero_flag;
    uint16_t memory[256];
    bool running;
    bool process_running;
    uint16_t call_stack[32];
    int call_sp;
    uint64_t instructions;
    uint64_t cycles;
} VM;

void vm_init(VM *vm);
void vm_run(VM *vm, const char *disk_filename);

/* OS services invoked by CPU traps and the shell. */
void handle_trap(VM *vm, uint8_t trap_code, const char *disk_filename);
void shell_loop(VM *vm, const char *disk_filename);

#endif
