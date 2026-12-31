#include "test.h"
#include "circuit.h"
#include "cpu16.h"
#include "signal.h"

#include <stdio.h>
#include <string.h>

void test_stage3(void)
{
    /* 1. Stage 3 checkpoint: program.asm on OHL-16 CPU -> "R0 = 15" */
    Circuit *c = circuit_create();
    Component *cpu = cpu16_create("cpu0");
    circuit_add(c, cpu);
    uint16_t prog[] = { 0x1005, 0x9003, 0x2000, 0x0000 }; /* LOAD 5; MUL 3; PRINT; HALT */
    for (int i = 0; i < 4; i++)
        OHL_EQ(cpu16_write_mem(cpu, (uint16_t)i, prog[i]), 0, "write program word");
    OHL_EQ(cpu16_run(cpu, 100, NULL), 4, "program.asm instructions");
    OHL_EQ(cpu16_halted(cpu), 1, "program.asm halted");
    OHL_EQ(cpu16_get_reg(cpu, 0), 15, "program.asm R0 = 15");
    char out[256];
    OHL_CHECK(cpu16_console(cpu, out, sizeof(out)) >= 0, "console read");
    OHL_CHECK(strcmp(out, "R0 = 15\n") == 0, "program.asm console output");
    OHL_CHECK(cpu16_cycles(cpu) > cpu16_instructions(cpu) * 3, "microcycles counted");
    circuit_destroy(c);

    /* 2. Arithmetic and branching opcodes */
    c = circuit_create();
    cpu = cpu16_create("cpu1");
    circuit_add(c, cpu);
    uint16_t ops[] = {
        0x100A, /* 0: LOAD R0, 10 */
        0x3005, /* 1: ADD  R0, 5  -> 15 */
        0x4003, /* 2: SUB  R0, 3  -> 12 */
        0x9002, /* 3: MUL  R0, 2  -> 24 */
        0xA003, /* 4: DIV  R0, 3  -> 8 */
        0x5008, /* 5: CMP  R0, 8  -> Z=1 */
        0x6009, /* 6: JZ   9 */
        0x1001, /* 7: LOAD R0, 1  (skipped) */
        0x1002, /* 8: LOAD R0, 2  (skipped) */
        0x2000, /* 9: PRINT R0 -> "R0 = 8\n" */
        0x0000  /* 10: HALT */
    };
    for (size_t i = 0; i < sizeof(ops)/sizeof(ops[0]); i++)
        OHL_EQ(cpu16_write_mem(cpu, (uint16_t)i, ops[i]), 0, "write ops word");
    int ran = cpu16_run(cpu, 100, NULL);
    OHL_EQ(ran, 9, "branch skipped 2 instructions (9 including HALT)");
    OHL_EQ(cpu16_get_reg(cpu, 0), 8, " ADD/SUB/MUL/DIV result");
    OHL_EQ(cpu16_zero_flag(cpu), 1, "CMP set zero flag");
    OHL_CHECK(cpu16_console(cpu, out, sizeof(out)) >= 0, "console read ops");
    OHL_CHECK(strcmp(out, "R0 = 8\n") == 0, "ops console output");
    circuit_destroy(c);

    /* 3. TRAP vector redirect to guest handler */
    c = circuit_create();
    cpu = cpu16_create("cpu2");
    circuit_add(c, cpu);
    OHL_EQ(cpu16_write_mem(cpu, 0, 0x8001), 0, "TRAP 1 at 0");
    OHL_EQ(cpu16_write_mem(cpu, 1, 0x0000), 0, "HALT at 1");
    OHL_EQ(cpu16_set_trap_handler(cpu, 1, 0x0020), 0, "set TRAP 1 vector");
    OHL_EQ(cpu16_set_reg(cpu, 0, 'Z'), 0, "R0 = 'Z'");
    OHL_EQ(cpu16_step_instruction(cpu), 0, "execute TRAP 1");
    OHL_EQ(cpu16_get_pc(cpu), 0x0020, "PC jumped to guest trap handler");
    OHL_EQ(cpu16_out_char(cpu), 0, "built-in PRINT_CHAR bypassed");
    circuit_destroy(c);

    /* 4. Full basics-OS disk boot: byte-identical transcript to reference VM */
    c = circuit_create();
    cpu = cpu16_create("cpu3");
    circuit_add(c, cpu);
    OHL_EQ(cpu16_load_disk(cpu, "basics-OS/disk.img"), 0, "load disk.img");
    cpu16_set_stdin(cpu, "help\nls\ncat prog\nrun prog\nrun txt\nexit\n");
    OHL_CHECK(cpu16_run(cpu, 20000, NULL) > 0, "OS boot ran");
    OHL_EQ(cpu16_halted(cpu), 1, "OS halted on EXIT");
    char transcript[8192];
    OHL_CHECK(cpu16_console(cpu, transcript, sizeof(transcript)) > 0, "OS console read");
    FILE *f = fopen("tests/golden/os_session.txt", "rb");
    OHL_CHECK(f != NULL, "open golden OS transcript");
    if (f) {
        char golden[8192] = {0};
        size_t n = fread(golden, 1, sizeof(golden) - 1, f);
        fclose(f);
        golden[n] = '\0';
        OHL_CHECK(strcmp(transcript, golden) == 0, "OHL-16 OS transcript matches golden");
    }
    circuit_destroy(c);
}
