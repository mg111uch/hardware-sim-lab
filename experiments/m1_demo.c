/* M1 demonstration: an 8-bit ripple-carry adder built entirely from NAND
 * gates, stepped clock by clock with a deterministic signal trace. */
#include "alu.h"
#include "circuit.h"
#include "clock.h"
#include "debugger.h"

#include <stdio.h>

int main(void)
{
    Circuit *c = circuit_create();
    Adder8 *ad = adder8_build(c, "add");

    printf("OHL M1: NAND-only 8-bit ripple-carry adder\n");
    printf("components=%zu wires=%zu\n", c->n_comps, c->n_wires);

    const unsigned pairs[][2] = { { 0x5A, 0x3C }, { 0xFF, 0x01 }, { 0x7F, 0x01 } };
    for (int i = 0; i < 3; i++) {
        adder8_drive(ad, (uint8_t)pairs[i][0], (uint8_t)pairs[i][1], 0);
        if (clock_step(c, 1) != 0) return 1;
        int carry = 0, zero = 0;
        (void)adder8_read(ad, &carry, &zero);
        debugger_bus8("A", ad->a_in, stdout);
        debugger_bus8("B", ad->b_in, stdout);
        debugger_bus8("SUM", ad->sum, stdout);
        printf("C=%d Z=%d\n", carry, zero);
    }
    clock_info(c, stdout);
    circuit_destroy(c);
    adder8_destroy(ad);
    return 0;
}
