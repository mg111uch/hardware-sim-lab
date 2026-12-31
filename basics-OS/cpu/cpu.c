#include "cpu.h"

#include <stdio.h>

void vm_init(VM *vm) {
    vm->pc = 0;
    vm->zero_flag = false;
    vm->running = true;
    vm->process_running = false;
    vm->call_sp = 0;
    vm->instructions = 0;
    vm->cycles = 0;
    for(int i = 0; i < 4; i++) vm->registers[i] = 0;
    for(int i = 0; i < 256; i++) vm->memory[i] = 0;
}

void vm_run(VM *vm, const char *disk_filename) {
    while (vm->running) {
        vm->instructions++;
        vm->cycles++;
        uint16_t instruction = vm->memory[vm->pc++];
        uint8_t opcode = (instruction >> 12) & 0x0F;
        uint8_t reg1   = (instruction >> 8)  & 0x03;
        uint16_t val   = instruction & 0xFF;

        switch (opcode) {
            case OP_HALT:
                vm->running = false;
                break;
            case OP_LOAD:
                vm->registers[reg1] = val;
                break;
            case OP_PRINT:
                printf("R%d = %d\n", reg1, vm->registers[reg1]);
                break;
            case OP_ADD:
                vm->registers[reg1] += val;
                break;
            case OP_SUB:
                vm->registers[reg1] -= val;
                break;
            case OP_MUL:
                vm->registers[reg1] *= val;
                break;
            case OP_DIV:
                if (val != 0) vm->registers[reg1] /= val;
                break;
            case OP_CMP:
                vm->zero_flag = (vm->registers[reg1] == val);
                break;
            case OP_JZ:
                if (vm->zero_flag) vm->pc = val;
                break;
            case OP_JMP:
                vm->pc = val;
                break;
            case OP_TRAP:
                handle_trap(vm, (uint8_t)val, disk_filename);
                break;
            default:
                printf("Unknown opcode: %d\n", opcode);
                vm->running = false;
            }
    }
}
