#include "test.h"
#include "circuit.h"
#include "gates.h"
#include "signal.h"

/* Independent 4-state reference implementation */
static Signal ref_and(Signal a, Signal b)
{
    if (a == SIG_0 || b == SIG_0) return SIG_0;
    return (a == SIG_1 && b == SIG_1) ? SIG_1 : SIG_X;
}
static Signal ref_or(Signal a, Signal b)
{
    if (a == SIG_1 || b == SIG_1) return SIG_1;
    return (a == SIG_0 && b == SIG_0) ? SIG_0 : SIG_X;
}
static Signal ref_not(Signal a)
{
    return a == SIG_0 ? SIG_1 : (a == SIG_1 ? SIG_0 : SIG_X);
}
static Signal ref_xor(Signal a, Signal b)
{
    if (a != SIG_0 && a != SIG_1) return SIG_X;
    if (b != SIG_0 && b != SIG_1) return SIG_X;
    return a == b ? SIG_0 : SIG_1;
}
static Signal ref_gate(GateKind k, Signal a, Signal b)
{
    switch (k) {
    case G_NAND: return ref_not(ref_and(a, b));
    case G_NOT:  return ref_not(a);
    case G_AND:  return ref_and(a, b);
    case G_OR:   return ref_or(a, b);
    case G_XOR:  return ref_xor(a, b);
    case G_NOR:  return ref_not(ref_or(a, b));
    case G_BUF:  return a;
    default:     return SIG_X;
    }
}

void test_signals(void)
{
    OHL_EQ(sig_from_bit(0), SIG_0, "sig_from_bit(0)");
    OHL_EQ(sig_from_bit(1), SIG_1, "sig_from_bit(1)");
    OHL_EQ(sig_to_bit(sig_from_bit(1)), 1, "sig_to_bit roundtrip");
    OHL_EQ(sig_is_known(SIG_X), 0, "SIG_X unknown");
    OHL_EQ(sig_is_known(SIG_Z), 0, "SIG_Z unknown");
    OHL_EQ(sig_is_one(SIG_1), 1, "SIG_1 one");
    OHL_EQ(sig_is_one(SIG_0), 0, "SIG_0 not one");
}

void test_gates(void)
{
    static const Signal vals[4] = { SIG_Z, SIG_0, SIG_1, SIG_X };
    static const GateKind kinds[7] = {
        G_NAND, G_NOT, G_AND, G_OR, G_XOR, G_NOR, G_BUF
    };

    for (int k = 0; k < 7; k++) {
        Circuit *c = circuit_create();
        Component *g = gate_create("DUT", kinds[k]);
        circuit_add(c, g);
        OHL_EQ(circuit_schedule(c), 0, "gate schedule");

        for (int ia = 0; ia < 4; ia++) {
            for (int ib = 0; ib < 4; ib++) {
                component_set_in(g, 0, vals[ia]);
                if (g->n_in > 1) component_set_in(g, 1, vals[ib]);
                OHL_EQ(circuit_step(c), 0, "gate step");
                Signal want = ref_gate(kinds[k], vals[ia], vals[ib]);
                OHL_EQ(component_out(g, 0), want, "gate truth table");
            }
        }
        circuit_destroy(c);
    }

    /* Explicit NAND-only network implementing XOR(a,b) */
    Circuit *c = circuit_create();
    Component *a = gate_create("a", G_BUF);
    Component *b = gate_create("b", G_BUF);
    Component *n1 = gate_create("n1", G_NAND);
    Component *n2 = gate_create("n2", G_NAND);
    Component *n3 = gate_create("n3", G_NAND);
    Component *n4 = gate_create("n4", G_NAND);
    circuit_add(c, a); circuit_add(c, b);
    circuit_add(c, n1); circuit_add(c, n2);
    circuit_add(c, n3); circuit_add(c, n4);
    circuit_connect(c, a, 0, n1, 0); circuit_connect(c, b, 0, n1, 1);
    circuit_connect(c, a, 0, n2, 0); circuit_connect(c, n1, 0, n2, 1);
    circuit_connect(c, b, 0, n3, 0); circuit_connect(c, n1, 0, n3, 1);
    circuit_connect(c, n2, 0, n4, 0); circuit_connect(c, n3, 0, n4, 1);
    OHL_EQ(circuit_schedule(c), 0, "NAND XOR schedule");

    for (int ia = 0; ia < 2; ia++) {
        for (int ib = 0; ib < 2; ib++) {
            component_set_in(a, 0, sig_from_bit(ia));
            component_set_in(b, 0, sig_from_bit(ib));
            OHL_EQ(circuit_step(c), 0, "NAND XOR step");
            OHL_EQ(component_out(n4, 0), sig_from_bit(ia ^ ib), "NAND XOR result");
        }
    }
    circuit_destroy(c);
}
