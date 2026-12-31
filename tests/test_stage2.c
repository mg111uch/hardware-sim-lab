#include "test.h"
#include "circuit.h"
#include "clock.h"
#include "signal.h"
#include "alu.h"
#include "compound_logic.h"
#include "reg16.h"

#include <stdint.h>

static void drive_bits(Component *c, uint32_t base, uint16_t v, int n)
{
    for (int i = 0; i < n; i++)
        component_set_in(c, base + (uint32_t)i, sig_from_bit((v >> i) & 1u));
}
static uint16_t read_bits(const Component *c, uint32_t base, int n)
{
    uint16_t v = 0;
    for (int i = 0; i < n; i++)
        if (sig_is_one(c->out[base + (uint32_t)i])) v |= (uint16_t)(1u << i);
    return v;
}

void test_stage2(void)
{
    /* Half adder exhaustive */
    Circuit *c = circuit_create();
    Component *ha = half_adder_create("ha");
    circuit_add(c, ha);
    for (uint32_t a = 0; a < 2; a++)
        for (uint32_t b = 0; b < 2; b++) {
            component_set_in(ha, 0, sig_from_bit((int)a));
            component_set_in(ha, 1, sig_from_bit((int)b));
            OHL_EQ(circuit_step(c), 0, "half adder step");
            OHL_EQ(component_out(ha, 0), sig_from_bit((int)(a ^ b)), "half adder sum");
            OHL_EQ(component_out(ha, 1), sig_from_bit((int)(a & b)), "half adder carry");
        }
    circuit_destroy(c);

    /* Full adder exhaustive (composed from two half adders) */
    c = circuit_create();
    Component *fa = full_adder_create("fa");
    circuit_add(c, fa);
    for (uint32_t a = 0; a < 2; a++)
        for (uint32_t b = 0; b < 2; b++)
            for (uint32_t ci = 0; ci < 2; ci++) {
                component_set_in(fa, 0, sig_from_bit((int)a));
                component_set_in(fa, 1, sig_from_bit((int)b));
                component_set_in(fa, 2, sig_from_bit((int)ci));
                OHL_EQ(circuit_step(c), 0, "full adder step");
                uint32_t s = a + b + ci;
                OHL_EQ(component_out(fa, 0), sig_from_bit((int)(s & 1u)), "full adder sum");
                OHL_EQ(component_out(fa, 1), sig_from_bit((int)((s >> 1) & 1u)), "full adder cout");
            }
    circuit_destroy(c);

    /* Compound adder8 vs flat NAND adder8 (differential, corners + 256 vectors) */
    c = circuit_create();
    Component *ca8 = adder8_compound_create("ca8");
    circuit_add(c, ca8);
    int mismatches = 0;
    for (unsigned k = 0; k < 256; k++) {
        unsigned a = (k * 73u + 0x1Fu) & 0xFFu;
        unsigned b = (k * 151u + 0xA5u) & 0xFFu;
        unsigned cin = k & 1u;
        unsigned total = a + b + cin;
        drive_bits(ca8, 0, (uint16_t)a, 8);
        drive_bits(ca8, 8, (uint16_t)b, 8);
        component_set_in(ca8, 16, sig_from_bit((int)cin));
        if (circuit_step(c) != 0) { mismatches++; break; }
        if (read_bits(ca8, 0, 8) != (total & 0xFFu) ||
            component_out(ca8, 8) != sig_from_bit((int)((total >> 8) & 1u)))
            mismatches++;
    }
    OHL_EQ(mismatches, 0, "compound adder8 mismatches");
    circuit_destroy(c);

    /* Adder16 */
    c = circuit_create();
    Component *add16 = adder16_create("add16");
    circuit_add(c, add16);
    uint32_t vec[][3] = {
        { 0x0000, 0x0000, 0 }, { 0xFFFF, 0x0001, 0 },
        { 0x1234, 0x5678, 0 }, { 0x8000, 0x8000, 1 },
        { 0xABCD, 0x4321, 1 }
    };
    for (size_t i = 0; i < sizeof(vec)/sizeof(vec[0]); i++) {
        uint32_t total = vec[i][0] + vec[i][1] + vec[i][2];
        drive_bits(add16, 0, (uint16_t)vec[i][0], 16);
        drive_bits(add16, 16, (uint16_t)vec[i][1], 16);
        component_set_in(add16, 32, sig_from_bit((int)vec[i][2]));
        OHL_EQ(circuit_step(c), 0, "adder16 step");
        OHL_EQ(read_bits(add16, 0, 16), (int)(total & 0xFFFFu), "adder16 sum");
        OHL_EQ(component_out(add16, 16), sig_from_bit((int)((total >> 16) & 1u)), "adder16 cout");
    }
    circuit_destroy(c);

    /* ALU16: ADD, SUB, AND, OR, XOR + Z/C/N */
    c = circuit_create();
    Component *alu = alu16_create("alu");
    circuit_add(c, alu);
    struct { uint16_t a, b; int op; uint16_t want; int z, c, n; } cases[] = {
        { 0x1234, 0x5678, 0, 0x68AC, 0, 0, 0 }, /* ADD */
        { 0x0001, 0x0001, 0, 0x0002, 0, 0, 0 },
        { 0xFFFF, 0x0001, 0, 0x0000, 1, 1, 0 }, /* ADD overflow -> Z=1,C=1 */
        { 0x0010, 0x0003, 1, 0x000D, 0, 1, 0 }, /* SUB (C=1 from two's complement) */
        { 0x0005, 0x0005, 1, 0x0000, 1, 1, 0 }, /* SUB equal -> Z=1 */
        { 0x0000, 0x0001, 1, 0xFFFF, 0, 0, 1 }, /* SUB borrow -> N=1 */
        { 0xF0F0, 0x0FF0, 2, 0x00F0, 0, 0, 0 }, /* AND */
        { 0xF0F0, 0x0FF0, 3, 0xFFF0, 0, 0, 1 }, /* OR */
        { 0xF0F0, 0x0FF0, 4, 0xFF00, 0, 0, 1 }, /* XOR */
        { 0x0000, 0x0000, 4, 0x0000, 1, 0, 0 }  /* XOR zero -> Z=1 */
    };
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); i++) {
        drive_bits(alu, 0, cases[i].a, 16);
        drive_bits(alu, 16, cases[i].b, 16);
        drive_bits(alu, 32, (uint16_t)cases[i].op, 3);
        component_set_in(alu, 35, SIG_0);
        OHL_EQ(circuit_step(c), 0, "alu16 step");
        OHL_EQ(read_bits(alu, 0, 16), cases[i].want, "alu16 result");
        OHL_EQ(component_out(alu, 16), sig_from_bit(cases[i].z), "alu16 Z");
        OHL_EQ(component_out(alu, 17), sig_from_bit(cases[i].c), "alu16 C");
        OHL_EQ(component_out(alu, 18), sig_from_bit(cases[i].n), "alu16 N");
    }
    circuit_destroy(c);

    /* reg16 / ir16 / pc16 */
    c = circuit_create();
    Component *r = reg16_create("r0");
    Component *ir = ir16_create("ir");
    Component *pc = pc16_create("pc");
    circuit_add(c, r); circuit_add(c, ir); circuit_add(c, pc);
    reg16_force(r, 0xBEEF);
    OHL_EQ(reg16_value(r), 0xBEEF, "reg16 force");
    OHL_EQ(pc16_value(pc), 0, "pc16 init");

    drive_bits(r, 0, 0x1234, 16); component_set_in(r, 16, SIG_1);
    drive_bits(ir, 0, 0xABCD, 16); component_set_in(ir, 16, SIG_1);
    drive_bits(pc, 0, 0x0100, 16); component_set_in(pc, 16, SIG_1); component_set_in(pc, 17, SIG_0);
    OHL_EQ(circuit_step(c), 0, "reg16/ir16/pc16 load");
    OHL_EQ(reg16_value(r), 0x1234, "reg16 loaded");
    OHL_EQ(read_bits(ir, 0, 16), 0xABCD, "ir16 loaded");
    OHL_EQ(pc16_value(pc), 0x0100, "pc16 loaded");

    component_set_in(r, 16, SIG_0);
    component_set_in(pc, 16, SIG_0); component_set_in(pc, 17, SIG_1);
    OHL_EQ(circuit_step(c), 0, "pc16 increment / reg16 hold");
    OHL_EQ(reg16_value(r), 0x1234, "reg16 held");
    OHL_EQ(pc16_value(pc), 0x0101, "pc16 incremented");
    circuit_destroy(c);

    /* 4x16 register file (sequential compound) */
    c = circuit_create();
    Component *rf = regfile4x16_create("rf");
    circuit_add(c, rf);
    regfile4x16_force(rf, 2, 0xCAFE);
    OHL_EQ(regfile4x16_value(rf, 2), 0xCAFE, "regfile force r2");

    /* read r2 on port A, r0 on port B */
    drive_bits(rf, 19, 2, 2);  /* src_a = 2 */
    drive_bits(rf, 21, 0, 2);  /* src_b = 0 */
    component_set_in(rf, 23, SIG_1); component_set_in(rf, 24, SIG_1);
    OHL_EQ(circuit_step(c), 0, "regfile read step");
    OHL_EQ(read_bits(rf, 0, 16), 0xCAFE, "regfile read port A = r2");
    OHL_EQ(read_bits(rf, 16, 16), 0x0000, "regfile read port B = r0");

    /* write 0x1357 into r1, disable port B output */
    drive_bits(rf, 0, 0x1357, 16);
    drive_bits(rf, 16, 1, 2);  /* dst = 1 */
    component_set_in(rf, 18, SIG_1); /* we */
    component_set_in(rf, 24, SIG_0); /* oe_b = 0 */
    OHL_EQ(circuit_step(c), 0, "regfile write step");
    OHL_EQ(regfile4x16_value(rf, 1), 0x1357, "regfile wrote r1");
    OHL_EQ(component_out(rf, 16), SIG_Z, "regfile port B Z when disabled");
    drive_bits(rf, 21, 1, 2); /* src_b = 1 */
    component_set_in(rf, 24, SIG_1);
    OHL_EQ(circuit_step(c), 0, "regfile read r1");
    OHL_EQ(read_bits(rf, 16, 16), 0x1357, "regfile port B = r1");
    circuit_destroy(c);
}
