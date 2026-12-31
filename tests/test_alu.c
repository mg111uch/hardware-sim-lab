#include "test.h"
#include "circuit.h"
#include "clock.h"
#include "gates.h"
#include "alu.h"

void test_alu(void)
{
    Circuit *c = circuit_create();
    Adder8 *ad = adder8_build(c, "add");

    /* Verify the entire datapath uses only NAND gates and BUF inputs */
    for (size_t i = 0; i < c->n_comps; i++) {
        GateKind k = (GateKind)(uintptr_t)c->comps[i]->data;
        OHL_CHECK(k == G_NAND || k == G_BUF,
                  "non-NAND component in adder: %s", c->comps[i]->kind);
    }

    unsigned vectors[][3] = {
        { 0x00, 0x00, 0 }, { 0x01, 0x01, 0 }, { 0x7F, 0x01, 0 },
        { 0xFF, 0x01, 0 }, { 0xFF, 0xFF, 1 }, { 0x5A, 0x3C, 0 },
        { 0x80, 0x80, 1 }, { 0xAA, 0x55, 0 }
    };

    for (size_t v = 0; v < sizeof(vectors) / sizeof(vectors[0]); v++) {
        unsigned a = vectors[v][0], b = vectors[v][1], cin = vectors[v][2];
        unsigned total = a + b + cin;
        int want_c = (total >> 8) & 1u;
        int want_z = (total & 0xFF) == 0;

        adder8_drive(ad, (uint8_t)a, (uint8_t)b, (int)cin);
        OHL_EQ(clock_step(c, 1), 0, "adder step");
        int got_c = 0, got_z = 0;
        uint8_t got = adder8_read(ad, &got_c, &got_z);
        OHL_EQ(got, (int)(total & 0xFFu), "adder sum");
        OHL_EQ(got_c, want_c, "adder carry");
        OHL_EQ(got_z, want_z, "adder Z flag");
    }

    /* Exhaustive 8-bit addition without carry-in, 65536 vectors */
    int mismatches = 0;
    for (unsigned a = 0; a < 256; a++) {
        for (unsigned b = 0; b < 256; b++) {
            adder8_drive(ad, (uint8_t)a, (uint8_t)b, 0);
            if (circuit_step(c) != 0) { mismatches++; break; }
            int got_c = 0, got_z = 0;
            uint8_t got = adder8_read(ad, &got_c, &got_z);
            unsigned total = a + b;
            if (got != (total & 0xFFu) || got_c != (int)((total >> 8) & 1u)
                || got_z != (int)((total & 0xFFu) == 0)) mismatches++;
        }
    }
    OHL_EQ(mismatches, 0, "exhaustive 8-bit adder mismatches");
    circuit_destroy(c);
    adder8_destroy(ad);
}
