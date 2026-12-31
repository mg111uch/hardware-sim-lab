#include "test.h"
#include "circuit.h"
#include "cpu16.h"
#include "ohl_api.h"
#include "qpu.h"
#include "signal.h"

#include <stdlib.h>
#include <string.h>

static int near(int a, int b, int tol) { return a >= b - tol && a <= b + tol; }

static void wire_cpu_qpu(Circuit *c, Component *cpu, Component *q)
{
    for (int i = 0; i < 16; i++) {
        if (circuit_connect(c, cpu, (uint32_t)(99 + i), q, (uint32_t)i) != 0) abort();
        if (circuit_connect(c, q, (uint32_t)i, cpu, (uint32_t)(85 + i)) != 0) abort();
    }
    for (int s = 0; s < 4; s++)
        if (circuit_connect(c, cpu, (uint32_t)(115 + s), q, (uint32_t)(16 + s)) != 0) abort();
    if (circuit_connect(c, q, 16, cpu, 101) != 0) abort();
}

void test_qpu(void)
{
    Component *q = qpu_create("q0");
    OHL_EQ((int)q->n_in, 20, "QPU input count");
    OHL_EQ((int)q->n_out, 17, "QPU output count");
    OHL_EQ(qpu_probability_q16(q, 0), 65536, "QPU reset |00> probability");
    OHL_EQ(qpu_bloch_z_q14(q, 0), 16384, "QPU |00> bloch z +1");

    qpu_gate_h(q, 0);
    OHL_CHECK(near(qpu_probability_q16(q, 0), 32768, 4) &&
              near(qpu_probability_q16(q, 1), 32768, 4),
              "QPU H creates 50/50 superposition");
    OHL_CHECK(near(qpu_bloch_z_q14(q, 0), 0, 4), "QPU H bloch z ~0");

    /* Bell state: H(q0), CNOT(q0,q1) -> |00> + |11> */
    OHL_EQ(qpu_bell(q), 0, "QPU Bell prepare");
    OHL_CHECK(near(qpu_probability_q16(q, 0), 32768, 8) &&
              near(qpu_probability_q16(q, 3), 32768, 8) &&
              qpu_probability_q16(q, 1) == 0 && qpu_probability_q16(q, 2) == 0,
              "QPU Bell probabilities |00>+|11>");

    qpu_set_seed(q, 0x1234u);
    int m1 = qpu_measure(q);
    OHL_CHECK(m1 == 0 || m1 == 3, "QPU Bell measurement 00/11");
    OHL_EQ(qpu_probability_q16(q, m1), 65536, "QPU measurement collapses state");
    qpu_bell(q);
    qpu_set_seed(q, 0x1234u);
    OHL_EQ(qpu_measure(q), m1, "QPU seeded measurement reproducible");

    /* X, Z, RZ, CNOT gates */
    qpu_reset(q);
    qpu_gate_x(q, 0);
    OHL_EQ(qpu_probability_q16(q, 1), 65536, "QPU X flips q0");
    qpu_reset(q);
    qpu_gate_x(q, 0); /* |01> */
    qpu_gate_rz(q, 0, 4); /* phase on |01> by 2π*4/16 = π/2 -> i */
    OHL_CHECK(near(qpu_amplitude(q, 1, 1), 16384, 4) &&
              qpu_amplitude(q, 1, 0) == 0, "QPU RZ adds i on |01>");
    qpu_reset(q);
    qpu_gate_h(q, 0);
    qpu_gate_z(q, 0);
    OHL_CHECK(near(qpu_probability_q16(q, 0), 32768, 4) &&
              near(qpu_probability_q16(q, 1), 32768, 4),
              "QPU Z preserves probabilities");

    /* Deutsch-Jozsa and Grover 2-qubit algorithms */
    OHL_EQ(qpu_deutsch_jozsa(q, 0), 0, "QPU Deutsch-Jozsa constant -> 0");
    OHL_EQ(qpu_deutsch_jozsa(q, 1), 1, "QPU Deutsch-Jozsa balanced -> 1");
    for (int marked = 0; marked < 4; marked++) {
        qpu_set_seed(q, 0x2222u + (uint32_t)marked);
        int got = qpu_grover2(q, marked);
        OHL_CHECK(near(qpu_probability_q16(q, got), 65536, 8),
                  "QPU Grover collapse");
        OHL_EQ(got, marked, "QPU Grover finds marked state");
    }

    /* Bus encoded gates + exec/read */
    qpu_reset(q);
    qpu_load_w(q, QPU_WORD(QPU_G_H, 0, 0, 0));
    qpu_load_w(q, QPU_WORD(QPU_G_CNOT, 0, 1, 0));
    qpu_set_seed(q, 0x777u);
    qpu_exec(q);
    OHL_EQ(qpu_done(q), 1, "QPU bus exec done");
    int st = qpu_measured(q);
    OHL_CHECK(st == 0 || st == 3, "QPU bus Bell measurement");
    qpu_read(q, 0);
    OHL_EQ(q->out[0] == sig_from_bit(st & 1), 1, "QPU bus read bit0");
    component_destroy(q);

    /* CPU16 fifth XPU bus attachment: TRAP 27 mode4 + TRAP 20 exec + 21 read */
    Circuit *c = circuit_create();
    Component *cpu = cpu16_create("cpu_q");
    Component *fq = qpu_create("f_q");
    OHL_EQ((int)cpu->n_in, 102, "CPU16 has QPU bus inputs");
    OHL_EQ((int)cpu->n_out, 119, "CPU16 has QPU bus outputs");
    if (!circuit_add(c, cpu) || !circuit_add(c, fq)) abort();
    wire_cpu_qpu(c, cpu, fq);
    OHL_EQ(circuit_schedule(c), 0, "CPU+QPU schedule");
    qpu_reset(fq);
    qpu_gate_x(fq, 1); /* deterministic |10> state index 2 */
    const uint16_t prog[] = {
        0x1004, /* LOAD R0, 4 (QPU target) */
        0x801B, /* TRAP 27 */
        0x8014, /* TRAP 20 XPU_EXEC (measure) */
        0x1300, /* LOAD R3, 0 */
        0x8015, /* TRAP 21 XPU_READ */
        0x2000, /* PRINT R0 */
        0x0000  /* HALT */
    };
    for (int i = 0; i < (int)(sizeof(prog) / sizeof(prog[0])); i++)
        OHL_EQ(cpu16_write_mem(cpu, (uint16_t)i, prog[i]), 0, "write CPU+QPU prog");
    OHL_CHECK(cpu16_run(cpu, 100, NULL) > 0, "CPU+QPU program ran");
    char out[512];
    OHL_CHECK(cpu16_console(cpu, out, sizeof(out)) > 0, "CPU+QPU console");
    OHL_CHECK(strstr(out, "R0 = 2") != NULL, "CPU reads measured QPU state 2");
    circuit_destroy(c);

    /* Unified cpu16_xpus includes QPU */
    int cid = ohl_api_init() == OHL_OK ? ohl_circuit_create() : -1;
    OHL_EQ(cid >= 0 ? ohl_demo_load(cid, "cpu16_xpus") : -1, OHL_OK,
           "load circuit with QPU");
    OHL_EQ(ohl_circuit_count(cid), 7, "7 components incl QPU");
    OHL_EQ(ohl_circuit_wire_count(cid), 202, "202 wires incl QPU");
    int hq = ohl_find_component(cid, "qpu");
    OHL_CHECK(hq > 0 && ohl_component_kind(hq) == OHL_K_QPU, "find QPU");
    OHL_EQ(ohl_qpu_reset(hq), OHL_OK, "API QPU reset");
    OHL_EQ(ohl_qpu_bell(hq), OHL_OK, "API QPU Bell");
    OHL_CHECK(near(ohl_qpu_probability_q16(hq, 0), 32768, 8),
              "API QPU probability");
    OHL_EQ(ohl_qpu_deutsch_jozsa(hq, 1), 1, "API QPU DJ balanced");
    OHL_EQ(ohl_qpu_grover2(hq, 2), 2, "API QPU Grover 2");
    OHL_EQ(ohl_circuit_destroy(cid), OHL_OK, "destroy QPU API circuit");
}
