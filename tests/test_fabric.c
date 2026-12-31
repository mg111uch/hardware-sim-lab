#include "test.h"
#include "fpga_fabric.h"
#include "ohl_api.h"
#include "signal.h"

void test_fabric(void)
{
    Component *fab = fabric_create("fab0");
    OHL_EQ((int)fab->n_in, FABRIC_NIN, "FABRIC input count");
    OHL_EQ((int)fab->n_out, FABRIC_NOUT, "FABRIC output count");

    /* Default pass-through: out[o] == in[o] */
    for (int o = 0; o < FABRIC_NOUT; o++) {
        int bit = (o ^ 0x5) & 1;
        component_set_in(fab, (uint32_t)o, sig_from_bit(bit));
    }
    fab->eval(fab);
    for (int o = 0; o < FABRIC_NOUT; o++)
        OHL_EQ(fab->out[o] == sig_from_bit((o ^ 0x5) & 1), 1,
               "FABRIC default passthrough");
    OHL_EQ(fabric_set_lut(fab, 0, 0x00E8), 0, "FABRIC set LUT");
    OHL_EQ(fabric_get_lut(fab, 0), 0x00E8, "FABRIC get LUT");
    OHL_EQ(fabric_set_lut(fab, -1, 0), -1, "FABRIC rejects bad tile");
    OHL_EQ(fabric_set_lut_in(fab, 0, 0, 999), -1, "FABRIC rejects bad node");

    /* Configure same block as a 1-bit full adder:
     * tile0 LUT = 3-input parity (sum), tile1 LUT = majority (carry). */
    FabricConfig cfg;
    fabric_config_default(&cfg);
    cfg.lut[0] = 0x6996;
    const int ins[3] = { 0, 1, 2 };
    for (int k = 0; k < 3; k++) {
        cfg.lut_in[0][k] = (uint8_t)ins[k];
        cfg.lut_in[1][k] = (uint8_t)ins[k];
    }
    cfg.lut_in[0][3] = FABRIC_NODE_ZERO;
    cfg.lut_in[1][3] = FABRIC_NODE_ZERO;
    cfg.lut[1] = 0x00E8;
    for (int o = 0; o < FABRIC_NOUT; o++)
        cfg.out_sel[o] = FABRIC_NODE_ZERO;
    cfg.out_sel[0] = FABRIC_LUT_BASE + 0;
    cfg.out_sel[1] = FABRIC_LUT_BASE + 1;
    OHL_EQ(fabric_configure(fab, &cfg), 0, "FABRIC full-adder config");
    OHL_EQ(fabric_configure(fab, NULL), -1, "FABRIC rejects null config");
    FabricConfig back;
    OHL_EQ(fabric_get_config(fab, &back), 0, "FABRIC get config");
    OHL_EQ(back.lut[0], 0x6996, "FABRIC config roundtrip");

    for (int v = 0; v < 8; v++) {
        for (int i = 0; i < 3; i++)
            component_set_in(fab, (uint32_t)i, sig_from_bit((v >> i) & 1));
        component_set_in(fab, 3, SIG_0);
        fab->eval(fab);
        int ones = ((v >> 0) & 1) + ((v >> 1) & 1) + ((v >> 2) & 1);
        OHL_EQ(fab->out[0] == sig_from_bit(ones & 1), 1,
               "FABRIC full-adder sum");
        OHL_EQ(fab->out[1] == sig_from_bit(ones >= 2), 1,
               "FABRIC full-adder carry");
    }

    /* Reprogram the SAME fabric as a 2-bit synchronous counter (pin0=reset):
     * tile0 NOT Q0 with CE=1; tile1 NOT Q1 with CE=Q0; both CLR=pin0. */
    fabric_config_default(&cfg);
    cfg.lut[0] = 0x5555;
    cfg.lut[1] = 0x5555;
    cfg.lut_in[0][0] = FABRIC_FF_BASE + 0;
    cfg.lut_in[1][0] = FABRIC_FF_BASE + 1;
    cfg.ff_d[0] = FABRIC_LUT_BASE + 0;
    cfg.ff_d[1] = FABRIC_LUT_BASE + 1;
    cfg.ff_ce[0] = FABRIC_NODE_ONE;
    cfg.ff_ce[1] = FABRIC_FF_BASE + 0;
    cfg.ff_clr[0] = 0;
    cfg.ff_clr[1] = 0;
    for (int o = 0; o < FABRIC_NOUT; o++)
        cfg.out_sel[o] = FABRIC_NODE_ZERO;
    cfg.out_sel[0] = FABRIC_FF_BASE + 0;
    cfg.out_sel[1] = FABRIC_FF_BASE + 1;
    OHL_EQ(fabric_configure(fab, &cfg), 0, "FABRIC counter config");
    fabric_force_ff(fab, 0, SIG_0);
    fabric_force_ff(fab, 1, SIG_0);
    component_set_in(fab, 0, SIG_0);
    fab->eval(fab);
    OHL_EQ(fab->out[0] == SIG_0 && fab->out[1] == SIG_0, 1,
           "FABRIC counter starts 00");
    for (int step = 1; step <= 4; step++) {
        fab->clock(fab);
        int want = step & 3;
        OHL_EQ(fab->out[0] == sig_from_bit(want & 1), 1,
               "FABRIC counter q0");
        OHL_EQ(fab->out[1] == sig_from_bit((want >> 1) & 1), 1,
               "FABRIC counter q1");
    }
    component_set_in(fab, 0, SIG_1); /* synchronous clear */
    fab->eval(fab);
    fab->clock(fab);
    OHL_EQ(fab->out[0] == SIG_0 && fab->out[1] == SIG_0, 1,
           "FABRIC counter synchronous clear");
    OHL_EQ(fabric_get_ff(fab, 0) == SIG_0, 1, "FABRIC get FF");
    OHL_EQ(fabric_node_value(fab, FABRIC_FF_BASE + 1) == SIG_0, 1,
           "FABRIC node peek");
    component_destroy(fab);

    /* Handle API exposes the same programmable fabric to WASM/browser. */
    OHL_EQ(ohl_api_init(), OHL_OK, "API init for fabric");
    int cid = ohl_circuit_create();
    int hf = ohl_component_create(cid, OHL_K_FABRIC, "fabric");
    OHL_EQ(ohl_component_kind(hf), OHL_K_FABRIC, "API FABRIC kind");
    OHL_EQ(ohl_component_n_in(hf), FABRIC_NIN, "API FABRIC inputs");
    OHL_EQ(ohl_component_n_out(hf), FABRIC_NOUT, "API FABRIC outputs");
    OHL_EQ(ohl_fabric_reset(hf), OHL_OK, "API FABRIC reset");
    OHL_EQ(ohl_fabric_set_lut(hf, 0, 0x00E8), OHL_OK, "API FABRIC set LUT");
    OHL_EQ(ohl_fabric_get_lut(hf, 0), 0x00E8, "API FABRIC get LUT");
    OHL_EQ(ohl_fabric_set_lut_in(hf, 0, 0, 0), OHL_OK, "API FABRIC in0");
    OHL_EQ(ohl_fabric_set_lut_in(hf, 0, 1, 1), OHL_OK, "API FABRIC in1");
    OHL_EQ(ohl_fabric_set_lut_in(hf, 0, 2, 2), OHL_OK, "API FABRIC in2");
    OHL_EQ(ohl_fabric_set_out(hf, 0, FABRIC_LUT_BASE), OHL_OK,
           "API FABRIC out0");
    OHL_EQ(ohl_set_input(hf, 0, SIG_1), OHL_OK, "API FABRIC drive a");
    OHL_EQ(ohl_set_input(hf, 1, SIG_1), OHL_OK, "API FABRIC drive b");
    OHL_EQ(ohl_set_input(hf, 2, SIG_0), OHL_OK, "API FABRIC drive c");
    OHL_EQ(ohl_circuit_settle(cid), OHL_OK, "API FABRIC settle");
    OHL_EQ(ohl_component_output(hf, 0), SIG_1, "API FABRIC carry output");
    OHL_EQ(ohl_fabric_set_ff_d(hf, 0, FABRIC_LUT_BASE), OHL_OK,
           "API FABRIC set ff_d");
    OHL_EQ(ohl_fabric_set_ff_ce(hf, 0, FABRIC_NODE_ONE), OHL_OK,
           "API FABRIC set ff_ce");
    OHL_EQ(ohl_fabric_set_ff_clr(hf, 0, FABRIC_NODE_ZERO), OHL_OK,
           "API FABRIC set ff_clr");
    OHL_EQ(ohl_fabric_set_out(hf, 1, FABRIC_FF_BASE), OHL_OK,
           "API FABRIC out1 -> Q0");
    OHL_EQ(ohl_fabric_force_ff(hf, 0, SIG_0), OHL_OK, "API FABRIC force DFF");
    OHL_EQ(ohl_circuit_step(cid, 1), OHL_OK, "API FABRIC clock step");
    OHL_EQ(ohl_fabric_get_ff(hf, 0), SIG_1, "API FABRIC FF captured 1");
    OHL_EQ(ohl_component_output(hf, 1), SIG_1, "API FABRIC output from FF");
    OHL_EQ(ohl_fabric_node_value(hf, FABRIC_FF_BASE), SIG_1,
           "API FABRIC node value");
    OHL_EQ(ohl_circuit_destroy(cid), OHL_OK, "destroy FABRIC API circuit");

    int dcid = ohl_circuit_create();
    OHL_EQ(ohl_demo_load(dcid, "fpga_fabric"), OHL_OK,
           "load FPGA fabric demo");
    OHL_EQ(ohl_circuit_count(dcid), 4, "FPGA fabric demo components");
    int dfab = ohl_find_component(dcid, "fabric");
    OHL_CHECK(dfab > 0 && ohl_component_kind(dfab) == OHL_K_FABRIC,
              "FPGA fabric demo fabric component");
    OHL_EQ(ohl_component_output(dfab, 0), SIG_0, "demo full-adder sum");
    OHL_EQ(ohl_component_output(dfab, 1), SIG_1, "demo full-adder carry");
    OHL_EQ(ohl_circuit_destroy(dcid), OHL_OK, "destroy FPGA fabric demo");
}
