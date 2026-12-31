/* Stage 2 demo: hierarchical ALU16 (NAND -> half/full adder -> adder8 ->
 * adder16 -> ALU16) plus 16-bit register file and program counter. */
#include "ohl_api.h"
#include "signal.h"

#include <stdio.h>

static void drive_bits(int comp, uint32_t base, uint16_t v, int n)
{
    for (int i = 0; i < n; i++)
        ohl_set_input(comp, (int)(base + (uint32_t)i),
                      (v >> i) & 1u ? SIG_1 : SIG_0);
}
static uint16_t read_bits(int comp, uint32_t base, int n)
{
    uint16_t v = 0;
    for (int i = 0; i < n; i++)
        if (ohl_component_output(comp, (int)(base + (uint32_t)i)) == SIG_1)
            v |= (uint16_t)(1u << i);
    return v;
}

int main(void)
{
    if (ohl_api_init() != OHL_OK) return 1;
    int cid = ohl_circuit_create();
    int alu = ohl_component_create(cid, OHL_K_ALU16, "alu16");
    int pc  = ohl_component_create(cid, OHL_K_PC16, "pc16");
    int rf  = ohl_component_create(cid, OHL_K_REGFILE4X16, "rf");
    if (alu < 0 || pc < 0 || rf < 0) return 1;

    printf("OHL-16 Stage 2: compound ALU / register file / PC\n");
    printf("ALU16 hierarchy: %d nested components\n", ohl_compound_count(alu));

    struct { uint16_t a, b; int op; const char *name; } ops[] = {
        { 0x1234, 0x5678, 0, "ADD" },
        { 0x0010, 0x0003, 1, "SUB" },
        { 0xF0F0, 0x0FF0, 2, "AND" },
        { 0xF0F0, 0x0FF0, 3, "OR" },
        { 0xF0F0, 0x0FF0, 4, "XOR" }
    };
    for (size_t i = 0; i < sizeof(ops)/sizeof(ops[0]); i++) {
        drive_bits(alu, 0, ops[i].a, 16);
        drive_bits(alu, 16, ops[i].b, 16);
        drive_bits(alu, 32, (uint16_t)ops[i].op, 3);
        ohl_set_input(alu, 35, SIG_0);
        ohl_circuit_step(cid, 1);
        printf("%-3s %04X, %04X -> %04X (Z=%d C=%d N=%d)\n",
               ops[i].name, ops[i].a, ops[i].b, read_bits(alu, 0, 16),
               ohl_component_output(alu, 16) == SIG_1,
               ohl_component_output(alu, 17) == SIG_1,
               ohl_component_output(alu, 18) == SIG_1);
    }

    ohl_pc16_force(pc, 0x0100);
    ohl_set_input(pc, 16, SIG_0);
    ohl_set_input(pc, 17, SIG_1);
    ohl_circuit_step(cid, 1);
    printf("PC increment: 0x0100 -> 0x%04X\n", ohl_pc16_value(pc));

    ohl_regfile4x16_force(rf, 2, 0xCAFE);
    drive_bits(rf, 19, 2, 2); /* src_a = r2 */
    ohl_set_input(rf, 23, SIG_1);
    ohl_circuit_step(cid, 1);
    printf("REGFILE r2 -> port A: 0x%04X\n", read_bits(rf, 0, 16));

    ohl_circuit_destroy(cid);
    ohl_api_shutdown();
    return 0;
}
