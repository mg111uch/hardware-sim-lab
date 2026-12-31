#include "test.h"
#include "circuit.h"
#include "cpu16.h"
#include "ohl_api.h"
#include "signal.h"
#include "tsu_pbits.h"

#include <stdlib.h>
#include <string.h>

static int popcount8(int v)
{
    int c = 0;
    for (int i = 0; i < 8; i++) c += (v >> i) & 1;
    return c;
}

static void load_all_ones(Component *tsu)
{
    for (int i = 0; i < 16; i++) tsu_load_w(tsu, 0x1111);
    tsu_load_a(tsu, 0x0000);
    tsu_load_a(tsu, 0x0000);
}

static void wire_cpu_tsu(Circuit *c, Component *cpu, Component *tsu)
{
    for (int i = 0; i < 16; i++) {
        if (circuit_connect(c, cpu, (uint32_t)(79 + i), tsu, (uint32_t)i) != 0) abort();
        if (circuit_connect(c, tsu, (uint32_t)i, cpu, (uint32_t)(68 + i)) != 0) abort();
    }
    for (int s = 0; s < 4; s++)
        if (circuit_connect(c, cpu, (uint32_t)(95 + s), tsu, (uint32_t)(16 + s)) != 0) abort();
    if (circuit_connect(c, tsu, 16, cpu, 84) != 0) abort();
}

void test_tsu(void)
{
    Component *tsu = tsu_create("tsu0");
    OHL_EQ((int)tsu->n_in, 20, "TSU input count");
    OHL_EQ((int)tsu->n_out, 17, "TSU output count");
    OHL_EQ(tsu_seed(tsu), (int)TSU_DEFAULT_SEED, "TSU default seed");
    OHL_EQ(tsu_state(tsu), 0, "TSU initial all -1 spins");
    OHL_EQ(tsu_energy(tsu), 0, "TSU initial zero energy");

    /* Ferromagnetic all-to-all Ising anneal reaches ground state */
    load_all_ones(tsu);
    tsu_set_seed(tsu, 0x1234u);
    TsuKernelStats st;
    OHL_EQ(tsu_run(tsu, 64, 4, 64, &st), 0, "TSU anneal run");
    OHL_CHECK(tsu_state(tsu) == 0 || tsu_state(tsu) == 0xFF,
              "TSU anneal aligns all 8 p-bits");
    OHL_EQ(tsu_energy(tsu), -32, "TSU aligned ferromagnet energy -32");
    OHL_EQ(st.updates, 64L * 8, "TSU update count");
    OHL_EQ(st.cycles, 64, "TSU sweep cycles");
    OHL_EQ(st.rng_draws, 64L * 8, "TSU RNG draws");
    OHL_EQ(tsu_done(tsu), 1, "TSU done after run");
    OHL_EQ(tsu_cycles(tsu), 64, "TSU cycles readback");

    /* Seeded reproducibility across independent components */
    Component *a = tsu_create("a"), *b = tsu_create("b");
    load_all_ones(a); load_all_ones(b);
    tsu_load_a(a, 0x7777); tsu_load_a(a, 0x7777);
    tsu_load_a(b, 0x7777); tsu_load_a(b, 0x7777);
    tsu_set_seed(a, 0xBEEFu); tsu_set_seed(b, 0xBEEFu);
    OHL_EQ(tsu_run(a, 32, 8, 8, NULL), 0, "TSU run a");
    OHL_EQ(tsu_run(b, 32, 8, 8, NULL), 0, "TSU run b");
    OHL_EQ(tsu_state(a), tsu_state(b), "TSU seeded runs identical state");
    OHL_EQ(tsu_energy(a), tsu_energy(b), "TSU seeded runs identical energy");

    /* Positive biases drive all p-bits to +1 */
    tsu_clear(tsu);
    tsu_set_seed(tsu, 0x2222u);
    tsu_load_a(tsu, 0x7777);
    tsu_load_a(tsu, 0x7777);
    OHL_EQ(tsu_run(tsu, 64, 255, 255, &st), 0, "TSU bias anneal");
    OHL_CHECK(popcount8(tsu_state(tsu)) >= 6,
              "TSU positive bias drives p-bits +1");
    OHL_CHECK(tsu_energy(tsu) < 0, "TSU positive bias negative energy");

    /* Stochastic matmul mapping: exact when all inputs are -8 (P(+1)=0) */
    int8_t Am[16], Bm[16];
    int16_t Cm[16];
    for (int i = 0; i < 16; i++) { Am[i] = -8; Bm[i] = -8; }
    OHL_EQ(tsu_stochastic_matmul(tsu, Am, Bm, 4, Cm, 16, &st), 0,
           "TSU stochastic matmul mapping");
    int ok = 1;
    for (int i = 0; i < 16; i++) if (Cm[i] != 256) ok = 0;
    OHL_CHECK(ok, "TSU stochastic mapping exact for deterministic -8 inputs");
    OHL_EQ(st.cycles, 16L * 16, "TSU stochastic mapping cycle count");
    OHL_EQ(st.rng_draws, 16L * 16 * 8, "TSU stochastic mapping draws");
    OHL_EQ(tsu_stochastic_matmul(tsu, Am, Bm, 5, Cm, 16, &st), -1,
           "TSU stochastic mapping rejects n != 4");
    OHL_EQ(tsu_run(tsu, 0, 1, 1, NULL), -1, "TSU rejects zero sweeps");
    OHL_EQ(tsu_run(tsu, 256, 1, 1, NULL), -1, "TSU rejects oversize sweeps");
    OHL_EQ(tsu_run(tsu, 8, 0, 1, NULL), -1, "TSU rejects invalid beta");
    component_destroy(a); component_destroy(b); component_destroy(tsu);

    /* CPU16 fourth XPU bus attachment: program selects TSU via TRAP 27 and
     * runs XPU_EXEC (TRAP 20) + XPU_READ (TRAP 21). */
    Circuit *c = circuit_create();
    Component *cpu = cpu16_create("cpu_tsu");
    Component *f_tsu = tsu_create("f_tsu");
    OHL_EQ((int)cpu->n_in, 102, "CPU16 includes TSU input bus ports");
    OHL_EQ((int)cpu->n_out, 119, "CPU16 includes TSU output bus ports");
    if (!circuit_add(c, cpu) || !circuit_add(c, f_tsu)) abort();
    wire_cpu_tsu(c, cpu, f_tsu);
    OHL_EQ(circuit_schedule(c), 0, "CPU+TSU circuit schedules");
    const uint16_t prog[] = {
        0x1003, /* LOAD R0, 3 -> TSU target */
        0x801B, /* TRAP 27 XPU_SET_MODE */
        0x1200, /* LOAD R2, 0 */
        0x8014, /* TRAP 20 XPU_EXEC */
        0x1300, /* LOAD R3, 0 */
        0x8015, /* TRAP 21 XPU_READ */
        0x2000, /* PRINT R0 (spin mask) */
        0x2100, /* PRINT R1 (0 = present/ok) */
        0x0000  /* HALT */
    };
    for (int i = 0; i < (int)(sizeof(prog) / sizeof(prog[0])); i++)
        OHL_EQ(cpu16_write_mem(cpu, (uint16_t)i, prog[i]), 0, "write CPU+TSU program");
    OHL_CHECK(cpu16_run(cpu, 100, NULL) > 0, "CPU+TSU program ran");
    OHL_EQ(cpu16_halted(cpu), 1, "CPU+TSU program halted");
    char out[512];
    OHL_CHECK(cpu16_console(cpu, out, sizeof(out)) > 0, "CPU+TSU console");
    OHL_CHECK(strstr(out, "R0 = ") != NULL && strstr(out, "R1 = 0") != NULL,
              "CPU TSU exec/read over wired bus");
    circuit_destroy(c);

    /* Unified cpu16_xpus demo contains TSU and all 6 components */
    int cid = ohl_circuit_create();
    OHL_EQ(ohl_demo_load(cid, "cpu16_xpus"), OHL_OK, "load all-XPU circuit with TSU");
    OHL_EQ(ohl_circuit_count(cid), 7, "CPU16 + SCREEN + NPU4 + GPU4 + FPGA + TSU + QPU");
    OHL_EQ(ohl_circuit_wire_count(cid), 202, "all-XPU circuit wire count with QPU");
    int htsu = ohl_find_component(cid, "tsu");
    OHL_CHECK(htsu > 0 && ohl_component_kind(htsu) == OHL_K_TSU,
              "API finds TSU component");
    OHL_EQ(ohl_component_n_in(htsu), 20, "API TSU input count");
    OHL_EQ(ohl_component_n_out(htsu), 17, "API TSU output count");
    OHL_EQ(ohl_tsu_set_seed(htsu, 0x1234), OHL_OK, "API TSU seed");
    OHL_EQ(ohl_tsu_load_a(htsu, 0x7777), OHL_OK, "API TSU load bias 0");
    OHL_EQ(ohl_tsu_load_a(htsu, 0x7777), OHL_OK, "API TSU load bias 1");
    int state = ohl_tsu_run(htsu, 64, 255, 255);
    OHL_CHECK(state >= 0 && popcount8(state) >= 6, "API TSU run state");
    OHL_EQ(ohl_tsu_state(htsu), state, "API TSU state readback");
    OHL_CHECK(ohl_tsu_energy(htsu) < 0, "API TSU energy readback");
    OHL_EQ(ohl_tsu_done(htsu), 1, "API TSU done");
    OHL_EQ(ohl_tsu_cycles(htsu), 64, "API TSU cycles");
    OHL_EQ(ohl_tsu_clear(htsu), OHL_OK, "API TSU clear");
    OHL_EQ(ohl_tsu_state(htsu), 0, "API TSU cleared state");
    OHL_EQ(ohl_circuit_destroy(cid), OHL_OK, "destroy all-XPU TSU circuit");
}
