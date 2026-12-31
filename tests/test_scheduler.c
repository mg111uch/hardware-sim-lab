#include "test.h"
#include "circuit.h"
#include "clock.h"
#include "gates.h"
#include "flipflop.h"

void test_scheduler(void)
{
    /* Chain of three inverters: order must be a -> n1 -> n2 -> n3 */
    Circuit *c = circuit_create();
    Component *a  = gate_create("a", G_BUF);
    Component *n1 = gate_create("n1", G_NOT);
    Component *n2 = gate_create("n2", G_NOT);
    Component *n3 = gate_create("n3", G_NOT);
    circuit_add(c, n3); circuit_add(c, n2); circuit_add(c, a); circuit_add(c, n1);
    circuit_connect(c, a, 0, n1, 0);
    circuit_connect(c, n1, 0, n2, 0);
    circuit_connect(c, n2, 0, n3, 0);
    OHL_EQ(circuit_schedule(c), 0, "chain schedule");
    OHL_CHECK(c->comps[c->order[0]] == n1 || c->comps[c->order[0]] == a,
              "chain order should start at a primary input");
    OHL_EQ(c->n_order, 4, "chain order length");
    for (size_t pos = 0; pos < c->n_order; pos++) {
        if (c->comps[c->order[pos]] == n1) OHL_CHECK(pos > 0, "n1 after a");
        if (c->comps[c->order[pos]] == n2) OHL_CHECK(pos > 1, "n2 after n1");
        if (c->comps[c->order[pos]] == n3) OHL_CHECK(pos > 2, "n3 after n2");
    }
    component_set_in(a, 0, SIG_1);
    OHL_EQ(clock_step(c, 1), 0, "chain step");
    OHL_EQ(component_out(n3, 0), SIG_0, "3 inversions of 1 = 0");
    circuit_destroy(c);

    /* Combinational loop must be detected */
    c = circuit_create();
    Component *g1 = gate_create("g1", G_NAND);
    Component *g2 = gate_create("g2", G_NAND);
    circuit_add(c, g1); circuit_add(c, g2);
    circuit_connect(c, g1, 0, g2, 0);
    circuit_connect(c, g2, 0, g1, 0);
    OHL_EQ(circuit_schedule(c), -1, "combinational loop rejected");
    OHL_EQ(circuit_step(c), -1, "step rejects loop");
    circuit_destroy(c);

    /* Feedback through a sequential element is allowed: toggle every clock */
    c = circuit_create();
    Component *dff = dff_create("toggle");
    Component *inv = gate_create("inv", G_NOT);
    circuit_add(c, dff); circuit_add(c, inv);
    circuit_connect(c, dff, 0, inv, 0);
    circuit_connect(c, inv, 0, dff, 0);
    dff_force(dff, SIG_0);
    OHL_EQ(circuit_schedule(c), 0, "sequential feedback schedule");
    OHL_EQ(circuit_settle(c), 0, "settle initial feedback");
    for (int i = 0; i < 6; i++) {
        OHL_EQ(clock_step(c, 1), 0, "toggle step");
        OHL_EQ(component_out(dff, 0), (i % 2) ? SIG_0 : SIG_1, "toggle state");
    }
    circuit_destroy(c);

    /* Duplicate driver on one input port is rejected */
    c = circuit_create();
    Component *x = gate_create("x", G_BUF);
    Component *y = gate_create("y", G_BUF);
    Component *z = gate_create("z", G_AND);
    circuit_add(c, x); circuit_add(c, y); circuit_add(c, z);
    OHL_EQ(circuit_connect(c, x, 0, z, 0), 0, "first driver");
    OHL_EQ(circuit_connect(c, y, 0, z, 0), -1, "second driver rejected");
    circuit_destroy(c);
}
