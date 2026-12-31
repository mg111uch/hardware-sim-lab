#include "test.h"
#include "circuit.h"
#include "clock.h"
#include "compound.h"
#include "fpga_block.h"
#include "fpga_prims.h"
#include "ohl_api.h"
#include "signal.h"

#include <string.h>

static void drive_lut(Component *lut, int a, int b, int c, int d)
{
    component_set_in(lut, 0, sig_from_bit(a));
    component_set_in(lut, 1, sig_from_bit(b));
    component_set_in(lut, 2, sig_from_bit(c));
    component_set_in(lut, 3, sig_from_bit(d));
}

static uint32_t out_bits(const Component *c, uint32_t n)
{
    uint32_t v = 0;
    for (uint32_t i = 0; i < n; i++)
        if (c->out[i] == SIG_1) v |= (1u << i);
    return v;
}

static void drive_bram(Component *b, uint32_t addr_bits, uint32_t width,
                       uint32_t addr, uint32_t din, int we, int ce)
{
    for (uint32_t i = 0; i < addr_bits; i++)
        component_set_in(b, i, sig_from_bit((int)((addr >> i) & 1u)));
    for (uint32_t i = 0; i < width; i++)
        component_set_in(b, addr_bits + i, sig_from_bit((int)((din >> i) & 1u)));
    component_set_in(b, addr_bits + width, we ? SIG_1 : SIG_0);
    component_set_in(b, addr_bits + width + 1, ce ? SIG_1 : SIG_0);
}

void test_fpga(void)
{
    /* LUT4: 4-state truth table (0x6996 = 4-input XOR parity) */
    Circuit *c = circuit_create();
    Component *lut = lut4_create("lut", 0x6996u);
    OHL_EQ(circuit_add(c, lut) != NULL, 1, "LUT4 added to circuit");
    OHL_EQ(lut4_get_table(lut), 0x6996, "LUT4 default table");
    drive_lut(lut, 0, 0, 0, 0);
    OHL_EQ(clock_step(c, 1), 0, "LUT4 settle");
    OHL_EQ(component_out(lut, 0), SIG_0, "LUT4 parity 0000 = 0");
    drive_lut(lut, 1, 0, 0, 0);
    OHL_EQ(clock_step(c, 1), 0, "LUT4 settle 1");
    OHL_EQ(component_out(lut, 0), SIG_1, "LUT4 parity 0001 = 1");
    drive_lut(lut, 1, 1, 0, 0);
    OHL_EQ(clock_step(c, 1), 0, "LUT4 settle 2");
    OHL_EQ(component_out(lut, 0), SIG_0, "LUT4 parity 0011 = 0");

    /* LUT4 unknown propagation: AND2 table (0x8888) */
    OHL_EQ(lut4_set_table(lut, 0x8888u), 0, "LUT4 set table");
    OHL_EQ(lut4_get_table(lut), 0x8888, "LUT4 get table");
    component_set_in(lut, 0, SIG_0);
    component_set_in(lut, 1, SIG_X);
    component_set_in(lut, 2, SIG_0);
    component_set_in(lut, 3, SIG_0);
    OHL_EQ(clock_step(c, 1), 0, "LUT4 unknown settle 1");
    OHL_EQ(component_out(lut, 0), SIG_0, "LUT4 0 AND X = 0");
    component_set_in(lut, 0, SIG_1);
    OHL_EQ(clock_step(c, 1), 0, "LUT4 unknown settle 2");
    OHL_EQ(component_out(lut, 0), SIG_X, "LUT4 1 AND X = X");
    circuit_destroy(c);

    /* FDCE: clock enable + synchronous clear + force */
    c = circuit_create();
    Component *ff = fdce_create("ff");
    OHL_EQ(circuit_add(c, ff) != NULL, 1, "FDCE added");
    OHL_EQ(fdce_value(ff), SIG_X, "FDCE initial Q = X");
    component_set_in(ff, 0, SIG_1); /* D */
    component_set_in(ff, 1, SIG_1); /* CE */
    component_set_in(ff, 2, SIG_1); /* CLR */
    OHL_EQ(clock_step(c, 1), 0, "FDCE clear step");
    OHL_EQ(component_out(ff, 0), SIG_0, "FDCE sync clear wins over CE");
    component_set_in(ff, 2, SIG_0);
    OHL_EQ(clock_step(c, 1), 0, "FDCE capture step");
    OHL_EQ(component_out(ff, 0), SIG_1, "FDCE captures D=1");
    component_set_in(ff, 0, SIG_0);
    component_set_in(ff, 1, SIG_0);
    OHL_EQ(clock_step(c, 1), 0, "FDCE hold step");
    OHL_EQ(component_out(ff, 0), SIG_1, "FDCE holds when CE=0");
    component_set_in(ff, 1, SIG_1);
    OHL_EQ(clock_step(c, 1), 0, "FDCE capture 0");
    OHL_EQ(component_out(ff, 0), SIG_0, "FDCE captures D=0");
    fdce_force(ff, SIG_1);
    OHL_EQ(fdce_value(ff), SIG_1, "FDCE force Q=1");
    OHL_EQ(component_out(ff, 0), SIG_1, "FDCE force updates output");
    circuit_destroy(c);

    /* BRAM16: 256x16 synchronous single-port, read-first */
    c = circuit_create();
    Component *b = bram16_create("bram");
    OHL_EQ(circuit_add(c, b) != NULL, 1, "BRAM16 added");
    OHL_EQ(bram_width(b), 16, "BRAM16 width");
    OHL_EQ(bram_words(b), 256, "BRAM16 words");
    OHL_EQ(bram_write_word(b, 5, 0xBEEFu), 0, "BRAM16 helper write");
    uint32_t got = 0;
    OHL_EQ(bram_read_word(b, 5, &got), 0, "BRAM16 helper read");
    OHL_EQ(got, 0xBEEFu, "BRAM16 helper value");
    OHL_EQ(bram_read_word(b, 256, &got), -1, "BRAM16 out-of-range rejected");

    drive_bram(b, 8, 16, 7, 0x1234u, 1, 1);
    OHL_EQ(clock_step(c, 1), 0, "BRAM16 write clock");
    OHL_EQ(bram_read_word(b, 7, &got), 0, "BRAM16 read after write");
    OHL_EQ(got, 0x1234u, "BRAM16 stored 0x1234");
    OHL_EQ(out_bits(b, 16), 0, "BRAM16 read-first old value 0");
    drive_bram(b, 8, 16, 7, 0x5678u, 1, 1);
    OHL_EQ(clock_step(c, 1), 0, "BRAM16 overwrite clock");
    OHL_EQ(out_bits(b, 16), 0x1234u, "BRAM16 dout = old value on write");
    drive_bram(b, 8, 16, 7, 0x5678u, 0, 1);
    OHL_EQ(clock_step(c, 1), 0, "BRAM16 read clock");
    OHL_EQ(out_bits(b, 16), 0x5678u, "BRAM16 dout = new value");
    drive_bram(b, 8, 16, 9, 0xFFFFu, 0, 0);
    OHL_EQ(clock_step(c, 1), 0, "BRAM16 ce=0 clock");
    OHL_EQ(out_bits(b, 16), 0x5678u, "BRAM16 holds dout when ce=0");
    circuit_destroy(c);

    /* Generic BRAM: 16 x 8-bit (VSE sram bank width is configurable) */
    c = circuit_create();
    Component *g = bram_create("gbram", 4, 8);
    OHL_CHECK(g != NULL, "generic BRAM created");
    OHL_EQ(circuit_add(c, g) != NULL, 1, "generic BRAM added");
    OHL_EQ(bram_width(g), 8, "generic BRAM width");
    OHL_EQ(bram_words(g), 16, "generic BRAM words");
    drive_bram(g, 4, 8, 15, 0xA5u, 1, 1);
    OHL_EQ(clock_step(c, 1), 0, "generic BRAM write");
    drive_bram(g, 4, 8, 15, 0x00u, 0, 1);
    OHL_EQ(clock_step(c, 1), 0, "generic BRAM read");
    OHL_EQ(out_bits(g, 8), 0xA5u, "generic BRAM read matches");
    circuit_destroy(c);

    /* Compound FPGA block: LUT4/BRAM/FF subcircuit + bus operations */
    Component *fb = fpga_block_create("fp");
    OHL_EQ((int)fb->n_in, 20, "FPGA block inputs");
    OHL_EQ((int)fb->n_out, 17, "FPGA block outputs");
    OHL_CHECK(fb->is_compound && compound_data(fb) != NULL, "FPGA is compound");
    OHL_EQ(fpga_block_table(fb), 0x6996, "FPGA default LUT table");
    fpga_block_load_w(fb, 0x8888u); /* output 1 iff nibble low2 == 3 */
    fpga_block_clear(fb);
    fpga_block_load_a(fb, 0x0003u);
    fpga_block_load_a(fb, 0x0300u);
    OHL_EQ(fpga_block_wr_ptr(fb), 2, "FPGA load_a auto-increments pointer");
    uint16_t fw = 0;
    OHL_EQ(fpga_block_read_word(fb, 0, &fw), 0, "FPGA read BRAM word");
    OHL_EQ(fw, 0x0003u, "FPGA BRAM word stored");
    OHL_EQ(fpga_block_read_word(fb, 1, &fw), 0, "FPGA read second word");
    OHL_EQ(fw, 0x0300u, "FPGA second word stored");
    fpga_block_exec(fb, 0);
    OHL_EQ(fpga_block_result(fb), 0x1u, "FPGA exec LUT result nibble");
    OHL_EQ(fpga_block_done(fb), 1, "FPGA done after exec");
    fpga_block_write_word(fb, 2, 0x1234u);
    fpga_block_read_word(fb, 2, &fw);
    OHL_EQ(fw, 0x1234u, "FPGA direct BRAM write/read");
    fpga_block_read(fb, 0);
    OHL_EQ(fpga_block_result(fb), 0x0003u, "FPGA read drives BRAM word to out");
    component_destroy(fb);

    /* CPU-attached FPGA is a programmable LUT4/FDCE fabric + BRAM/REG/2 pointers */
    Component *pf = fpga_block_create("progfp");
    FpgaBlockConfig pcfg;
    fpga_block_config_default(&pcfg);
    pcfg.lut[0] = 0x6996;
    pcfg.lut[1] = 0x00E8;
    for (int t = 0; t < 2; t++) {
        for (int k = 0; k < 3; k++) pcfg.lut_in[t][k] = (uint8_t)k;
        pcfg.lut_in[t][3] = FPGA_NODE_ZERO;
    }
    for (int k = 0; k < 4; k++) pcfg.out_sel[k] = FPGA_NODE_ZERO;
    pcfg.out_sel[0] = FPGA_NODE_LUT0;
    pcfg.out_sel[1] = FPGA_NODE_LUT0 + 1;
    OHL_EQ(fpga_block_configure(pf, &pcfg), 0, "FPGA programmable full-adder config");
    FpgaBlockConfig pback;
    OHL_EQ(fpga_block_get_config(pf, &pback), 0, "FPGA get config");
    OHL_EQ(pback.lut[0], 0x6996, "FPGA config roundtrip");
    for (int v = 0; v < 8; v++) {
        for (int i = 0; i < 3; i++)
            component_set_in(pf, (uint32_t)i, sig_from_bit((v >> i) & 1));
        uint16_t res = fpga_block_eval_result(pf);
        int ones = ((v >> 0) & 1) + ((v >> 1) & 1) + ((v >> 2) & 1);
        OHL_EQ(res & 1, ones & 1, "FPGA programmable full-adder sum");
        OHL_EQ((res >> 1) & 1, ones >= 2 ? 1 : 0,
               "FPGA programmable full-adder carry");
    }
    OHL_EQ(fpga_block_set_lut(pf, 2, 0x1234), 0, "FPGA fabric set LUT");
    OHL_EQ(fpga_block_get_lut(pf, 2), 0x1234, "FPGA fabric get LUT");
    OHL_EQ(fpga_block_set_lut_in(pf, 2, 0, 999), -1, "FPGA rejects bad node");
    OHL_EQ(fpga_block_set_out(pf, 0, FPGA_NODE_DATA0), 0, "FPGA fabric set out");
    OHL_EQ(fpga_block_set_lut(pf, 0, 0x6996), 0, "FPGA restore LUT0");

    /* Reprogram same block as 2-bit counter (in0 = synchronous clear) */
    fpga_block_config_default(&pcfg);
    for (int t = 0; t < FPGA_TILES; t++) {
        pcfg.lut[t] = 0x5555; /* NOT in0 */
        for (int k = 0; k < 4; k++) pcfg.lut_in[t][k] = FPGA_NODE_ZERO;
        pcfg.out_sel[t] = FPGA_NODE_ZERO;
    }
    pcfg.lut_in[0][0] = FPGA_NODE_FF0;
    pcfg.lut_in[1][0] = FPGA_NODE_FF0 + 1;
    pcfg.ff_d[0] = FPGA_NODE_LUT0;
    pcfg.ff_d[1] = FPGA_NODE_LUT0 + 1;
    pcfg.ff_ce[0] = FPGA_NODE_ONE;
    pcfg.ff_ce[1] = FPGA_NODE_FF0;
    pcfg.ff_clr[0] = FPGA_NODE_DATA0;
    pcfg.ff_clr[1] = FPGA_NODE_DATA0;
    pcfg.out_sel[0] = FPGA_NODE_FF0;
    pcfg.out_sel[1] = FPGA_NODE_FF0 + 1;
    OHL_EQ(fpga_block_configure(pf, &pcfg), 0, "FPGA fabric counter config");
    component_set_in(pf, 0, SIG_0);
    fpga_block_force_ff(pf, 0, SIG_0);
    fpga_block_force_ff(pf, 1, SIG_0);
    for (int step = 1; step <= 4; step++) {
        fpga_block_tick(pf);
        uint16_t res = fpga_block_eval_result(pf);
        int want = step & 3;
        OHL_EQ(res & 1, want & 1, "FPGA fabric counter out0");
        OHL_EQ((res >> 1) & 1, (want >> 1) & 1, "FPGA fabric counter out1");
    }
    component_set_in(pf, 0, SIG_1);
    fpga_block_tick(pf);
    OHL_EQ(fpga_block_eval_result(pf) & 3, 0, "FPGA fabric counter clear");
    component_set_in(pf, 0, SIG_0);

    /* Integrated BRAM, REG16 and two pointers (wr/rd) */
    fpga_block_clear(pf);
    fpga_block_set_wr_ptr(pf, 5);
    fpga_block_load_a(pf, 0xBEEFu);
    OHL_EQ(fpga_block_wr_ptr(pf), 6, "FPGA wr pointer increments");
    fpga_block_set_rd_ptr(pf, 5);
    OHL_EQ(fpga_block_rd_ptr(pf), 5, "FPGA rd pointer separate");
    OHL_EQ(fpga_block_node_value(pf, FPGA_NODE_RDP0), SIG_1,
           "FPGA rd pointer node bit0");
    fpga_block_set_reg(pf, 0x1234);
    OHL_EQ(fpga_block_get_reg(pf), 0x1234, "FPGA REG16 resource");
    component_destroy(pf);

    /* Handle API exposes the primitives to WASM/browser */
    OHL_EQ(ohl_api_init(), OHL_OK, "api init for FPGA primitives");
    int dcid = ohl_circuit_create();
    OHL_EQ(ohl_demo_load(dcid, "fpga_lut4"), OHL_OK, "load FPGA LUT4 demo");
    OHL_EQ(ohl_circuit_count(dcid), 5, "FPGA LUT4 demo components");
    int dlut = ohl_find_component(dcid, "lut");
    OHL_CHECK(dlut > 0, "FPGA LUT4 demo has lut");
    OHL_EQ(ohl_lut4_get_table(dlut), 0x6666, "FPGA LUT4 demo table");
    OHL_EQ(ohl_circuit_destroy(dcid), OHL_OK, "destroy FPGA LUT4 demo");

    dcid = ohl_circuit_create();
    OHL_EQ(ohl_demo_load(dcid, "fpga_fdce"), OHL_OK, "load FPGA FDCE demo");
    OHL_EQ(ohl_circuit_count(dcid), 4, "FPGA FDCE demo components");
    OHL_EQ(ohl_circuit_destroy(dcid), OHL_OK, "destroy FPGA FDCE demo");

    dcid = ohl_circuit_create();
    OHL_EQ(ohl_demo_load(dcid, "fpga_toggle"), OHL_OK, "load FPGA toggle demo");
    OHL_EQ(ohl_circuit_count(dcid), 5, "FPGA toggle demo components");
    OHL_EQ(ohl_circuit_destroy(dcid), OHL_OK, "destroy FPGA toggle demo");

    dcid = ohl_circuit_create();
    OHL_EQ(ohl_demo_load(dcid, "fpga_counter2"), OHL_OK,
           "load FPGA 2-bit counter demo");
    OHL_EQ(ohl_circuit_count(dcid), 6, "FPGA 2-bit counter components");
    int q0 = ohl_find_component(dcid, "q0");
    int q1 = ohl_find_component(dcid, "q1");
    OHL_CHECK(q0 > 0 && q1 > 0, "FPGA counter q0/q1 found");
    int b0 = ohl_component_output(q0, 0) == SIG_1;
    int b1 = ohl_component_output(q1, 0) == SIG_1;
    OHL_EQ(b1 * 2 + b0, 0, "counter starts 00");
    for (int want = 1; want <= 4; want++) {
        OHL_EQ(ohl_circuit_step(dcid, 1), OHL_OK, "counter clock step");
        b0 = ohl_component_output(q0, 0) == SIG_1;
        b1 = ohl_component_output(q1, 0) == SIG_1;
        OHL_EQ(b1 * 2 + b0, want & 3, "counter increments mod 4");
    }
    OHL_EQ(ohl_circuit_destroy(dcid), OHL_OK,
           "destroy FPGA 2-bit counter demo");

    int cid = ohl_circuit_create();
    int hl = ohl_component_create(cid, OHL_K_LUT4, "lut");
    OHL_EQ(ohl_component_kind(hl), OHL_K_LUT4, "API LUT4 kind");
    OHL_EQ(ohl_lut4_get_table(hl), 0x6996, "API LUT4 default table");
    OHL_EQ(ohl_lut4_set_table(hl, 0x8888), OHL_OK, "API LUT4 set table");
    int hf = ohl_component_create(cid, OHL_K_FDCE, "ff");
    OHL_EQ(ohl_component_kind(hf), OHL_K_FDCE, "API FDCE kind");
    OHL_EQ(ohl_component_n_in(hf), 3, "API FDCE inputs");
    int hb = ohl_component_create(cid, OHL_K_BRAM, "mem");
    OHL_EQ(ohl_component_kind(hb), OHL_K_BRAM, "API BRAM kind");
    OHL_EQ(ohl_component_n_in(hb), 26, "API BRAM16 inputs");
    OHL_EQ(ohl_component_n_out(hb), 16, "API BRAM16 outputs");
    OHL_EQ(ohl_bram_write(hb, 3, 0x1AB), OHL_OK, "API BRAM write");
    OHL_EQ(ohl_bram_read(hb, 3), 0x1AB, "API BRAM read");
    int hbig = ohl_bram_create(cid, "b32", 4, 32);
    OHL_CHECK(hbig > 0, "API generic BRAM create");
    OHL_EQ(ohl_component_n_in(hbig), 38, "API 4x32 BRAM inputs");
    OHL_EQ(ohl_component_n_out(hbig), 32, "API 4x32 BRAM outputs");
    int hfp = ohl_component_create(cid, OHL_K_FPGA, "fp");
    OHL_EQ(ohl_component_kind(hfp), OHL_K_FPGA, "API FPGA kind");
    OHL_EQ(ohl_component_n_in(hfp), 20, "API FPGA inputs");
    OHL_EQ(ohl_component_n_out(hfp), 17, "API FPGA outputs");
    OHL_EQ(ohl_fpga_load_w(hfp, 0x8888), OHL_OK, "API FPGA load LUT");
    OHL_EQ(ohl_fpga_table(hfp), 0x8888, "API FPGA table readback");
    OHL_EQ(ohl_fpga_write(hfp, 4, 0x0003), OHL_OK, "API FPGA write BRAM");
    OHL_EQ(ohl_fpga_exec(hfp, 4), 1, "API FPGA exec result 1");
    OHL_EQ(ohl_fpga_result(hfp), 1, "API FPGA result readback");
    OHL_EQ(ohl_fpga_done(hfp), 1, "API FPGA done");
    OHL_EQ(ohl_fpga_read(hfp, 4), 3, "API FPGA BRAM read");
    OHL_EQ(ohl_fpga_load_a(hfp, 0x0003), OHL_OK, "API FPGA load_a");
    OHL_EQ(ohl_fpga_wr_ptr(hfp), 1, "API FPGA wr ptr");
    OHL_EQ(ohl_fpga_clear(hfp), OHL_OK, "API FPGA clear");
    OHL_EQ(ohl_fpga_reset_config(hfp), OHL_OK, "API FPGA reset config");
    OHL_EQ(ohl_fpga_set_lut_table(hfp, 0, 0x00E8), OHL_OK,
           "API FPGA fabric set LUT");
    OHL_EQ(ohl_fpga_get_lut_table(hfp, 0), 0x00E8, "API FPGA fabric get LUT");
    OHL_EQ(ohl_fpga_set_lut_in(hfp, 0, 0, FPGA_NODE_DATA0), OHL_OK,
           "API FPGA fabric route in0");
    OHL_EQ(ohl_fpga_set_lut_in(hfp, 0, 1, FPGA_NODE_DATA0 + 1), OHL_OK,
           "API FPGA fabric route in1");
    OHL_EQ(ohl_fpga_set_lut_in(hfp, 0, 2, FPGA_NODE_DATA0 + 2), OHL_OK,
           "API FPGA fabric route in2");
    OHL_EQ(ohl_fpga_set_lut_in(hfp, 0, 3, FPGA_NODE_ZERO), OHL_OK,
           "API FPGA fabric route const0");
    OHL_EQ(ohl_fpga_set_out_bit(hfp, 0, FPGA_NODE_LUT0), OHL_OK,
           "API FPGA fabric output select");
    OHL_EQ(ohl_set_input(hfp, 0, SIG_1), OHL_OK, "API FPGA fabric data0");
    OHL_EQ(ohl_set_input(hfp, 1, SIG_1), OHL_OK, "API FPGA fabric data1");
    OHL_EQ(ohl_set_input(hfp, 2, SIG_0), OHL_OK, "API FPGA fabric data2");
    OHL_EQ(ohl_fpga_eval_result(hfp), 1, "API FPGA fabric majority result");
    OHL_EQ(ohl_fpga_set_ff_d(hfp, 0, FPGA_NODE_LUT0), OHL_OK,
           "API FPGA fabric ff_d");
    OHL_EQ(ohl_fpga_set_ff_ce(hfp, 0, FPGA_NODE_ONE), OHL_OK,
           "API FPGA fabric ff_ce");
    OHL_EQ(ohl_fpga_set_ff_clr(hfp, 0, FPGA_NODE_ZERO), OHL_OK,
           "API FPGA fabric ff_clr");
    OHL_EQ(ohl_fpga_force_ff(hfp, 0, SIG_0), OHL_OK, "API FPGA fabric force ff");
    OHL_EQ(ohl_fpga_tick(hfp), OHL_OK, "API FPGA fabric tick");
    OHL_EQ(ohl_fpga_ff_value(hfp, 0), SIG_1, "API FPGA fabric ff captured 1");
    OHL_EQ(ohl_fpga_node_value(hfp, FPGA_NODE_LUT0), SIG_1,
           "API FPGA fabric node value");
    OHL_EQ(ohl_fpga_set_reg(hfp, 0x1234), OHL_OK, "API FPGA fabric set reg");
    OHL_EQ(ohl_fpga_get_reg(hfp), 0x1234, "API FPGA fabric get reg");
    OHL_EQ(ohl_fpga_set_wr_ptr(hfp, 7), OHL_OK, "API FPGA fabric set wr_ptr");
    OHL_EQ(ohl_fpga_set_rd_ptr(hfp, 7), OHL_OK, "API FPGA fabric set rd_ptr");
    OHL_EQ(ohl_fpga_rd_ptr(hfp), 7, "API FPGA fabric get rd_ptr");
    OHL_EQ(ohl_circuit_destroy(cid), OHL_OK, "destroy FPGA API circuit");

    /* Guest command `fpga` programs/uses attached FPGA and prints on SCREEN16 */
    int scid = ohl_circuit_create();
    OHL_EQ(ohl_demo_load(scid, "cpu16_xpus"), OHL_OK,
           "load CPU+FPGA circuit for screen test");
    int scpu = ohl_find_component(scid, "cpu16");
    int sfp = ohl_find_component(scid, "fpga");
    int sscr = ohl_find_component(scid, "screen");
    OHL_EQ(ohl_fpga_reset_config(sfp), OHL_OK, "FPGA reset config for guest");
    OHL_EQ(ohl_fpga_set_lut_table(sfp, 0, 0x6996), OHL_OK, "guest sum LUT");
    OHL_EQ(ohl_fpga_set_lut_table(sfp, 1, 0x00E8), OHL_OK, "guest carry LUT");
    for (int t = 0; t < 2; t++) {
        for (int k = 0; k < 3; k++)
            OHL_EQ(ohl_fpga_set_lut_in(sfp, t, k, k), OHL_OK,
                   "guest route data input");
        OHL_EQ(ohl_fpga_set_lut_in(sfp, t, 3, FPGA_NODE_ZERO), OHL_OK,
               "guest route const0");
    }
    OHL_EQ(ohl_fpga_set_out_bit(sfp, 0, FPGA_NODE_LUT0), OHL_OK,
           "guest out0 sum");
    OHL_EQ(ohl_fpga_set_out_bit(sfp, 1, FPGA_NODE_LUT0 + 1), OHL_OK,
           "guest out1 carry");
    OHL_EQ(ohl_fpga_set_out_bit(sfp, 2, FPGA_NODE_ZERO), OHL_OK,
           "guest out2 zero");
    OHL_EQ(ohl_fpga_set_out_bit(sfp, 3, FPGA_NODE_ZERO), OHL_OK,
           "guest out3 zero");
    OHL_EQ(ohl_cpu16_boot_embedded(scpu), OHL_OK, "boot guest OS for fpga");
    OHL_EQ(ohl_cpu16_set_stdin(scpu, "fpga\nexit\n"), OHL_OK,
           "stdin fpga command");
    OHL_EQ(ohl_cpu16_step(scpu, 1500), OHL_OK, "run fpga guest command");
    char stext[8192];
    int slen = ohl_screen_text(sscr, stext, (int)sizeof(stext));
    OHL_CHECK(slen > 0 && strstr(stext, "FPGA result: 1") != NULL,
              "guest fpga result printed on SCREEN16");
    OHL_EQ(ohl_circuit_destroy(scid), OHL_OK, "destroy guest FPGA screen test");
}
