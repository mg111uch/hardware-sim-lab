#include "qpu.h"
#include "signal.h"

#include <stdlib.h>
#include <string.h>

#define QINV_SQRT2 11585 /* 1/sqrt(2) in Q14 */

typedef struct {
    int32_t re[QPU_STATES], im[QPU_STATES]; /* Q14 amplitudes */
    uint32_t seed, rng;
    int noise_permille;
    int measured;
    int done;
    int cycles;
} QpuState;

static const int16_t QCOS[16] = {
    16384, 15137, 11585, 6270, 0, -6270, -11585, -15137,
    -16384, -15137, -11585, -6270, 0, 6270, 11585, 15137
};
static const int16_t QSIN[16] = {
    0, 6270, 11585, 15137, 16384, 15137, 11585, 6270,
    0, -6270, -11585, -15137, -16384, -15137, -11585, -6270
};

static QpuState *state_of(Component *q)
{
    return q && strcmp(q->kind, "QPU") == 0 ? (QpuState *)q->data : NULL;
}

static const QpuState *cstate_of(const Component *q)
{
    return q && strcmp(q->kind, "QPU") == 0
           ? (const QpuState *)q->data : NULL;
}

static int32_t mulq(int32_t a, int32_t b)
{
    return (int32_t)(((int64_t)a * b) / QPU_SCALE);
}

static uint32_t rng_next(QpuState *st)
{
    uint32_t x = st->rng ? st->rng : 1u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    st->rng = x ? x : 1u;
    return st->rng;
}

static void drive16(Component *q, uint16_t v)
{
    for (int i = 0; i < 16; i++)
        q->out[i] = sig_from_bit((v >> i) & 1u);
}

static void qpu_eval(Component *q)
{
    QpuState *st = (QpuState *)q->data;
    q->out[16] = sig_from_bit(st && st->done ? 1 : 0);
}

void qpu_reset(Component *qpu)
{
    QpuState *st = state_of(qpu);
    if (!st) return;
    memset(st->re, 0, sizeof(st->re));
    memset(st->im, 0, sizeof(st->im));
    st->re[0] = QPU_SCALE;
    st->measured = 0;
    st->done = 0;
    st->cycles = 0;
    drive16(qpu, 0);
    qpu_eval(qpu);
}

void qpu_set_seed(Component *qpu, uint32_t seed)
{
    QpuState *st = state_of(qpu);
    if (!st) return;
    st->seed = seed;
    st->rng = seed ? seed : 1u;
}

void qpu_set_noise(Component *qpu, int permille)
{
    QpuState *st = state_of(qpu);
    if (!st) return;
    if (permille < 0) permille = 0;
    if (permille > 1000) permille = 1000;
    st->noise_permille = permille;
}

void qpu_gate_h(Component *qpu, int qubit)
{
    QpuState *st = state_of(qpu);
    if (!st || qubit < 0 || qubit >= QPU_QUBITS) return;
    int bit = 1 << qubit;
    for (int i = 0; i < QPU_STATES; i++) {
        if (i & bit) continue;
        int j = i | bit;
        int32_t r0 = st->re[i], i0 = st->im[i];
        int32_t r1 = st->re[j], i1 = st->im[j];
        st->re[i] = mulq(r0 + r1, QINV_SQRT2);
        st->im[i] = mulq(i0 + i1, QINV_SQRT2);
        st->re[j] = mulq(r0 - r1, QINV_SQRT2);
        st->im[j] = mulq(i0 - i1, QINV_SQRT2);
    }
}

void qpu_gate_x(Component *qpu, int qubit)
{
    QpuState *st = state_of(qpu);
    if (!st || qubit < 0 || qubit >= QPU_QUBITS) return;
    int bit = 1 << qubit;
    for (int i = 0; i < QPU_STATES; i++) {
        if (i & bit) continue;
        int j = i | bit;
        int32_t r = st->re[i], im = st->im[i];
        st->re[i] = st->re[j]; st->im[i] = st->im[j];
        st->re[j] = r; st->im[j] = im;
    }
}

void qpu_gate_z(Component *qpu, int qubit)
{
    QpuState *st = state_of(qpu);
    if (!st || qubit < 0 || qubit >= QPU_QUBITS) return;
    int bit = 1 << qubit;
    for (int i = 0; i < QPU_STATES; i++)
        if (i & bit) { st->re[i] = -st->re[i]; st->im[i] = -st->im[i]; }
}

void qpu_gate_rz(Component *qpu, int qubit, int angle_index)
{
    QpuState *st = state_of(qpu);
    if (!st || qubit < 0 || qubit >= QPU_QUBITS) return;
    int a = angle_index & 15;
    int32_t c = QCOS[a], s = QSIN[a];
    int bit = 1 << qubit;
    for (int i = 0; i < QPU_STATES; i++) {
        if (!(i & bit)) continue;
        int32_t r = st->re[i], im = st->im[i];
        st->re[i] = (int32_t)(((int64_t)r * c - (int64_t)im * s) / QPU_SCALE);
        st->im[i] = (int32_t)(((int64_t)r * s + (int64_t)im * c) / QPU_SCALE);
    }
}

void qpu_gate_cnot(Component *qpu, int control, int target)
{
    QpuState *st = state_of(qpu);
    if (!st || control < 0 || control >= QPU_QUBITS ||
        target < 0 || target >= QPU_QUBITS || control == target) return;
    int cbit = 1 << control, tbit = 1 << target;
    for (int i = 0; i < QPU_STATES; i++) {
        if (!(i & cbit) || (i & tbit)) continue;
        int j = i | tbit;
        int32_t r = st->re[i], im = st->im[i];
        st->re[i] = st->re[j]; st->im[i] = st->im[j];
        st->re[j] = r; st->im[j] = im;
    }
}

int qpu_measure(Component *qpu)
{
    QpuState *st = state_of(qpu);
    if (!st) return 0;
    uint64_t mag[QPU_STATES], total = 0;
    for (int i = 0; i < QPU_STATES; i++) {
        mag[i] = (uint64_t)((int64_t)st->re[i] * st->re[i] +
                            (int64_t)st->im[i] * st->im[i]);
        total += mag[i];
    }
    int chosen = 0;
    if (total > 0) {
        uint64_t pick = rng_next(st) % total;
        uint64_t acc = 0;
        for (int i = 0; i < QPU_STATES; i++) {
            acc += mag[i];
            if (pick < acc) { chosen = i; break; }
        }
    }
    if (st->noise_permille > 0 &&
        (int)(rng_next(st) % 1000u) < st->noise_permille) {
        int q = (int)(rng_next(st) & 1u);
        chosen ^= (1 << q);
    }
    memset(st->re, 0, sizeof(st->re));
    memset(st->im, 0, sizeof(st->im));
    st->re[chosen] = QPU_SCALE;
    st->measured = chosen;
    return chosen;
}

void qpu_apply_encoded(Component *qpu, uint16_t word)
{
    int g = word & 0xFu;
    int q1 = (word >> 4) & 1;
    int q2 = (word >> 5) & 1;
    int angle = (word >> 8) & 0xFu;
    switch (g) {
    case QPU_G_H: qpu_gate_h(qpu, q1); break;
    case QPU_G_X: qpu_gate_x(qpu, q1); break;
    case QPU_G_Z: qpu_gate_z(qpu, q1); break;
    case QPU_G_RZ: qpu_gate_rz(qpu, q1, angle); break;
    case QPU_G_CNOT: qpu_gate_cnot(qpu, q1, q2); break;
    case QPU_G_RESET: qpu_reset(qpu); break;
    default: break;
    }
}

void qpu_load_w(Component *qpu, uint16_t word)
{
    QpuState *st = state_of(qpu);
    if (!st) return;
    qpu_apply_encoded(qpu, word);
    st->done = 0;
    qpu_eval(qpu);
}

void qpu_load_a(Component *qpu, uint16_t word)
{
    (void)word;
    qpu_reset(qpu);
}

void qpu_exec(Component *qpu)
{
    QpuState *st = state_of(qpu);
    if (!st) return;
    int m = qpu_measure(qpu);
    st->cycles++;
    st->done = 1;
    drive16(qpu, (uint16_t)m);
    qpu_eval(qpu);
}

void qpu_read(Component *qpu, int addr)
{
    QpuState *st = state_of(qpu);
    if (!st) return;
    (void)addr;
    drive16(qpu, (uint16_t)(st->measured & 3));
}

int qpu_done(const Component *qpu)
{
    const QpuState *st = cstate_of(qpu);
    return st ? st->done : 0;
}

int qpu_measured(const Component *qpu)
{
    const QpuState *st = cstate_of(qpu);
    return st ? st->measured : 0;
}

int qpu_cycles(const Component *qpu)
{
    const QpuState *st = cstate_of(qpu);
    return st ? st->cycles : 0;
}

int qpu_probability_q16(const Component *qpu, int state)
{
    const QpuState *st = cstate_of(qpu);
    if (!st || state < 0 || state >= QPU_STATES) return 0;
    int64_t mag2 = (int64_t)st->re[state] * st->re[state] +
                   (int64_t)st->im[state] * st->im[state];
    int64_t p = mag2 / 4096; /* Q28 -> Q16 */
    if (p < 0) return 0;
    if (p > 65536) return 65536;
    return (int)p;
}

int qpu_bloch_z_q14(const Component *qpu, int qubit)
{
    const QpuState *st = cstate_of(qpu);
    if (!st || qubit < 0 || qubit >= QPU_QUBITS) return 0;
    int bit = 1 << qubit;
    int64_t m0 = 0, m1 = 0;
    for (int s = 0; s < QPU_STATES; s++) {
        int64_t m = (int64_t)st->re[s] * st->re[s] +
                    (int64_t)st->im[s] * st->im[s];
        if (s & bit) m1 += m; else m0 += m;
    }
    int64_t total = m0 + m1;
    if (total <= 0) return 0;
    return (int)(((m0 - m1) * QPU_SCALE) / total);
}

int qpu_amplitude(const Component *qpu, int state, int imag)
{
    const QpuState *st = cstate_of(qpu);
    if (!st || state < 0 || state >= QPU_STATES) return 0;
    return imag ? st->im[state] : st->re[state];
}

int qpu_bell(Component *qpu)
{
    qpu_reset(qpu);
    qpu_gate_h(qpu, 0);
    qpu_gate_cnot(qpu, 0, 1);
    return 0;
}

int qpu_deutsch_jozsa(Component *qpu, int balanced)
{
    qpu_reset(qpu);
    qpu_gate_x(qpu, 1);
    qpu_gate_h(qpu, 0);
    qpu_gate_h(qpu, 1);
    if (balanced) qpu_gate_cnot(qpu, 0, 1);
    qpu_gate_h(qpu, 0);
    return qpu_measure(qpu) & 1;
}

static void qpu_cz(Component *qpu)
{
    qpu_gate_h(qpu, 1);
    qpu_gate_cnot(qpu, 0, 1);
    qpu_gate_h(qpu, 1);
}

int qpu_grover2(Component *qpu, int marked_state)
{
    int m = marked_state & 3;
    qpu_reset(qpu);
    qpu_gate_h(qpu, 0);
    qpu_gate_h(qpu, 1);
    /* Phase oracle: |m> -> -|m> via CZ with X conjugation */
    for (int q = 0; q < 2; q++)
        if (!((m >> q) & 1)) qpu_gate_x(qpu, q);
    qpu_cz(qpu);
    for (int q = 0; q < 2; q++)
        if (!((m >> q) & 1)) qpu_gate_x(qpu, q);
    /* Diffusion: H^2 X^2 CZ X^2 H^2 (global-phase equivalent) */
    qpu_gate_h(qpu, 0); qpu_gate_h(qpu, 1);
    qpu_gate_x(qpu, 0); qpu_gate_x(qpu, 1);
    qpu_cz(qpu);
    qpu_gate_x(qpu, 0); qpu_gate_x(qpu, 1);
    qpu_gate_h(qpu, 0); qpu_gate_h(qpu, 1);
    return qpu_measure(qpu);
}

static void qpu_destroy(void *data) { free(data); }

Component *qpu_create(const char *name)
{
    QpuState *st = calloc(1, sizeof(*st));
    if (!st) abort();
    st->seed = 0x51F15EEDu;
    st->rng = st->seed;
    Component *q = component_create(name, "QPU", 20, 17,
                                    qpu_eval, NULL, st, qpu_destroy);
    if (!q) abort();
    qpu_reset(q);
    return q;
}
