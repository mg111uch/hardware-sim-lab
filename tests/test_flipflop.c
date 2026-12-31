#include "test.h"
#include "circuit.h"
#include "clock.h"
#include "gates.h"
#include "flipflop.h"

void test_flipflop(void)
{
    Circuit *c = circuit_create();
    Component *d = gate_create("d_in", G_BUF);
    Component *ff = dff_create("ff");
    circuit_add(c, d); circuit_add(c, ff);
    circuit_connect(c, d, 0, ff, 0);
    dff_force(ff, SIG_0);

    component_set_in(d, 0, SIG_1);
    OHL_EQ(clock_step(c, 1), 0, "dff step 1");
    OHL_EQ(component_out(ff, 0), SIG_1, "dff captured 1");
    component_set_in(d, 0, SIG_0);
    OHL_EQ(clock_step(c, 1), 0, "dff step 2");
    OHL_EQ(component_out(ff, 0), SIG_0, "dff captured 0");
    circuit_destroy(c);

    c = circuit_create();
    Component *r = reg8_create("r0");
    circuit_add(c, r);
    reg8_force(r, 0xA5);
    OHL_EQ(reg8_value(r), 0xA5, "reg8 force");
    for (int i = 0; i < 8; i++)
        component_set_in(r, (uint32_t)i, sig_from_bit((0x3C >> i) & 1u));
    OHL_EQ(clock_step(c, 1), 0, "reg8 step");
    OHL_EQ(reg8_value(r), 0x3C, "reg8 captured 0x3C");
    circuit_destroy(c);
}
