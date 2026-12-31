// We are moving to **Feature 2: Status Flags and Conditional Branching (`CMP`, `JMP`, `JZ`)**.

// ### Why do we need this?
// Right now, our VM executes instructions in a strictly linear path (0, 1, 2, 3...) or jumps blindly (`CALL`). Real software needs to make decisions: `if` statements, `while` loops, and `for` loops. To do this, a CPU needs two things:
// 1. **Status Flags**: A way to remember the result of a comparison (e.g., *Are these two numbers equal? Is one greater than the other?*).
// 2. **Conditional Jumps**: Instructions that change the `PC` only if a specific flag is set.

// ---

// ### Core Concepts You Need to Understand

// 1. **The Zero Flag (`ZF`)**:
//    A single boolean flag (0 or 1). When you compare two numbers or subtract one from another, if the result is `0`, the CPU sets `ZF = 1`. Otherwise, `ZF = 0`.
// 2. **`CMP reg, val` (Compare)**:
//    Subtracts `val` from `reg`, but **does not store the result**. It only updates the `ZF` flag (if `reg - val == 0`, set `ZF = 1`).
// 3. **`JZ address` (Jump if Zero)**:
//    Checks the `ZF` flag. If `ZF == 1`, it changes the `PC` to `address`. If `ZF == 0`, it does nothing and execution continues to the next instruction.
// 4. **`JMP address` (Unconditional Jump)**:
//    Always changes the `PC` to `address`, regardless of flags (useful for infinite loops or skipping sections of code).

// ---

// ### Step-by-Step Code Expansion

// Let's modify our VM to include a `flags` register (specifically a Zero Flag) and the new instructions.

// Save this as `vm_branch.c`:

// ```c
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

// Define Opcodes
typedef enum {
    OP_HALT = 0,
    OP_LOAD,  // LOAD reg, val
    OP_PRINT, // PRINT reg
    OP_ADD,   // ADD reg, val
    OP_SUB,   // SUB reg, val   (Needed for loops/counting)
    OP_CALL,  // CALL address
    OP_RET,   // Return from subroutine
    OP_CMP,   // CMP reg, val   (Compare reg and val, sets Zero Flag)
    OP_JZ,    // JZ address     (Jump if Zero Flag is set)
    OP_JMP    // JMP address    (Unconditional Jump)
} Opcode;

// VM State Structure
typedef struct {
    uint16_t registers[4]; // R0, R1, R2, R3
    uint16_t pc;           // Program Counter
    uint16_t sp;           // Stack Pointer
    bool zero_flag;        // ZF: Set if last comparison resulted in zero
    uint16_t memory[256];  // RAM
    bool running;
} VM;

void vm_init(VM *vm) {
    vm->pc = 0;
    vm->sp = 255;
    vm->zero_flag = false;
    vm->running = true;
    for(int i = 0; i < 4; i++) vm->registers[i] = 0;
    for(int i = 0; i < 256; i++) vm->memory[i] = 0;
}

void vm_run(VM *vm) {
    while (vm->running) {
        // 1. FETCH
        uint16_t instruction = vm->memory[vm->pc++];
        
        // 2. DECODE
        uint8_t opcode = (instruction >> 12) & 0x0F;
        uint8_t reg1   = (instruction >> 8)  & 0x03;
        uint16_t val   = instruction & 0xFF;

        // 3. EXECUTE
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

            case OP_CALL:
                vm->memory[vm->sp] = vm->pc;
                vm->sp--;
                vm->pc = val;
                break;

            case OP_RET:
                vm->sp++;
                vm->pc = vm->memory[vm->sp];
                break;

            case OP_CMP:
                // Compare register with value. If equal, result is 0 -> set Zero Flag.
                if (vm->registers[reg1] == val) {
                    vm->zero_flag = true;
                } else {
                    vm->zero_flag = false;
                }
                break;

            case OP_JZ:
                // Jump if Zero Flag is true
                if (vm->zero_flag) {
                    vm->pc = val;
                }
                break;

            case OP_JMP:
                // Unconditional jump
                vm->pc = val;
                break;

            default:
                printf("Unknown opcode: %d\n", opcode);
                vm->running = false;
        }
    }
}

int main() {
    VM vm;
    vm_init(&vm);

    /* 
       Let's write a countdown loop!
       R0 = 3
       
       Loop start (Memory index 0):
       0: PRINT R0         (Print current count)
       1: CMP R0, 0        (Is R0 == 0?)
       2: JZ 6             (If yes, jump to index 6 to HALT)
       3: SUB R0, 1        (R0 = R0 - 1)
       4: JMP 0            (Jump back to loop start at index 0)
       
       6: HALT
    */

    // Program layout in memory
    vm.memory[0] = (1 << 12) | (0 << 8) | 3;   // [0] LOAD R0, 3
    
    // Loop Body (starts at index 1)
    vm.memory[1] = (2 << 12) | (0 << 8);       // [1] PRINT R0
    vm.memory[2] = (7 << 12) | (0 << 8) | 0;   // [2] CMP R0, 0
    vm.memory[3] = (8 << 12) | 7;              // [3] JZ 7 (Jump to HALT at index 7 if ZF is true)
    vm.memory[4] = (4 << 12) | (0 << 8) | 1;   // [4] SUB R0, 1
    vm.memory[5] = (9 << 12) | 1;              // [5] JMP 1 (Jump back to PRINT at index 1)
    
    // Exit
    vm.memory[7] = (0 << 12);                  // [7] HALT

    vm_run(&vm);
    return 0;
}
// ```

// ---

// ### Compile and Test
// ```bash
// gcc -o vm_branch vm_branch.c && ./vm_branch
// ```

// **Expected Output:**
// ```text
// R0 = 3
// R0 = 2
// R0 = 1
// ```

// ### Examine What Happened:
// 1. We loaded `3` into `R0`.
// 2. The VM printed `3`.
// 3. `CMP R0, 0` checked if `3 == 0`. It wasn't, so `zero_flag` became `false`.
// 4. `JZ 7` checked the flag. Since it was `false`, it did nothing.
// 5. `SUB R0, 1` reduced `R0` to `2`.
// 6. `JMP 1` forced the `PC` back to index `1`.
// 7. This looped until `R0` hit `0`. When `R0` hit `0`, `CMP R0, 0` set `zero_flag = true`, and `JZ 7` successfully jumped to the `HALT` instruction!