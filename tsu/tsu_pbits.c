#include "tsu_pbits.h"
#include "signal.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int8_t   J[TSU_PBITS][TSU_PBITS];
    int8_t   h[TSU_PBITS];
    int      wr_w, wr_a;
    uint32_t seed, rng;
    int      state;              /* bit i = spin s_i (+1 if set, else -1) */
    int      done, running, sweep, sweep_total;
    int      beta_start_q4, beta_end_q4;
    int      cycles;
    TsuKernelStats stats;
} TsuState;

static TsuState *state_of(Component *tsu)
{
    return tsu && strcmp(tsu->kind, "TSU") == 0
           ? (TsuState *)tsu->data : NULL;
}

static const TsuState *cstate_of(const Component *tsu)
{
    return tsu && strcmp(tsu->kind, "TSU") == 0
           ? (const TsuState *)tsu->data : NULL;
}

static int8_t unpack_nib(uint16_t w, int k)
{
    int v = (int)((w >> (k * 4)) & 0xFu);
    return (int8_t)(v >= 8 ? v - 16 : v);
}

static int spin(const TsuState *st, int i)
{
    return (st->state & (1 << i)) ? 1 : -1;
}

static int local_field(const TsuState *st, int i)
{
    int f = st->h[i];
    for (int j = 0; j < TSU_PBITS; j++)
        f += (int)st->J[i][j] * spin(st, j);
    return f;
}

static int energy_x2(const TsuState *st)
{
    int e2 = 0;
    for (int i = 0; i < TSU_PBITS; i++) {
        int si = spin(st, i);
        e2 -= 2 * (int)st->h[i] * si;
        for (int j = 0; j < TSU_PBITS; j++)
            e2 -= (int)st->J[i][j] * si * spin(st, j);
    }
    return e2;
}

static uint32_t rng_next(TsuState *st)
{
    uint32_t x = st->rng ? st->rng : 1u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    st->rng = x ? x : 1u;
    return st->rng;
}

/* Compact fixed-point logistic approximation: p(+1) in 0..256, with
 * f = clamp(field*beta_q4/16, -64..64). Strong fields (|f|>=8) saturate to
 * deterministic 0/256; lower fields use p = 128 +/- 128*|f|/(|f|+2). */
static int prob_plus(int field, int beta_q4)
{
    int f = (field * beta_q4) / 16;
    if (f > 64) f = 64;
    if (f < -64) f = -64;
    int a = f < 0 ? -f : f;
    if (a >= 8) return f > 0 ? 256 : 0;
    int delta = (128 * a) / (a + 2);
    return f >= 0 ? 128 + delta : 128 - delta;
}

static void update_sweep(TsuState *st, int beta_q4, TsuKernelStats *stats)
{
    int new_state = st->state;
    for (int i = 0; i < TSU_PBITS; i++) {
        int prob = prob_plus(local_field(st, i), beta_q4);
        uint32_t r = rng_next(st);
        if (stats) { stats->rng_draws++; stats->updates++; }
        if ((int)(r & 0xFFu) < prob) new_state |= (1 << i);
        else new_state &= ~(1 << i);
    }
    st->state = new_state;
}

static void tsu_eval(Component *c)
{
    TsuState *st = (TsuState *)c->data;
    c->out[16] = sig_from_bit(st->done ? 1 : 0);
}

static void drive16(Component *c, uint16_t v)
{
    for (int i = 0; i < 16; i++)
        c->out[i] = sig_from_bit((v >> i) & 1u);
}

static uint16_t bus16(const Component *c)
{
    uint16_t v = 0;
    for (int i = 0; i < 16; i++)
        if (c->in[i] == SIG_1) v |= (uint16_t)(1u << i);
    return v;
}

void tsu_load_w(Component *tsu, uint16_t word)
{
    TsuState *st = state_of(tsu);
    if (!st) return;
    for (int k = 0; k < 4; k++) {
        int flat = st->wr_w * 4 + k;
        st->J[flat / TSU_PBITS][flat % TSU_PBITS] = unpack_nib(word, k);
    }
    st->wr_w = (st->wr_w + 1) % 16;
    st->done = 0; st->running = 0;
    tsu_eval(tsu);
}

void tsu_load_a(Component *tsu, uint16_t word)
{
    TsuState *st = state_of(tsu);
    if (!st) return;
    for (int k = 0; k < 4; k++)
        st->h[st->wr_a * 4 + k] = unpack_nib(word, k);
    st->wr_a = (st->wr_a + 1) % 2;
    st->done = 0; st->running = 0;
    tsu_eval(tsu);
}

void tsu_set_seed(Component *tsu, uint32_t seed)
{
    TsuState *st = state_of(tsu);
    if (!st) return;
    st->seed = seed;
    st->rng = seed ? seed : 1u;
}

uint32_t tsu_seed(const Component *tsu)
{
    const TsuState *st = cstate_of(tsu);
    return st ? st->seed : 0;
}

void tsu_clear(Component *tsu)
{
    TsuState *st = state_of(tsu);
    if (!st) return;
    memset(st->J, 0, sizeof(st->J));
    memset(st->h, 0, sizeof(st->h));
    st->wr_w = 0; st->wr_a = 0;
    st->state = 0;
    st->done = 0; st->running = 0;
    st->sweep = 0; st->sweep_total = 0;
    st->cycles = 0;
    memset(&st->stats, 0, sizeof(st->stats));
    tsu_set_seed(tsu, TSU_DEFAULT_SEED);
    tsu_eval(tsu);
}

int tsu_state(const Component *tsu)
{
    const TsuState *st = cstate_of(tsu);
    return st ? st->state : 0;
}

int tsu_energy(const Component *tsu)
{
    const TsuState *st = cstate_of(tsu);
    return st ? energy_x2(st) / 2 : 0;
}

int tsu_done(const Component *tsu)
{
    const TsuState *st = cstate_of(tsu);
    return st ? st->done : 0;
}

int tsu_cycles(const Component *tsu)
{
    const TsuState *st = cstate_of(tsu);
    return st ? st->cycles : 0;
}

void tsu_read(Component *tsu, int addr)
{
    TsuState *st = state_of(tsu);
    if (!st) return;
    (void)addr;
    drive16(tsu, (uint16_t)(st->state & 0xFF));
}

int tsu_run(Component *tsu, int sweeps, int beta_start_q4,
            int beta_end_q4, TsuKernelStats *stats)
{
    TsuState *st = state_of(tsu);
    if (!st || sweeps < 1 || sweeps > 255 ||
        beta_start_q4 < 1 || beta_start_q4 > 255 ||
        beta_end_q4 < 1 || beta_end_q4 > 255)
        return -1;
    TsuKernelStats tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.pbits = TSU_PBITS;
    tmp.sweeps = sweeps;
    tmp.beta_start_q4 = beta_start_q4;
    tmp.beta_end_q4 = beta_end_q4;
    tmp.best_energy = INT_MAX;
    for (int s = 0; s < sweeps; s++) {
        int beta = (sweeps > 1)
                   ? beta_start_q4 + ((beta_end_q4 - beta_start_q4) * s) /
                                     (sweeps - 1)
                   : beta_start_q4;
        update_sweep(st, beta, &tmp);
        tmp.cycles++;
        int e = energy_x2(st) / 2;
        if (e < tmp.best_energy) tmp.best_energy = e;
    }
    tmp.final_state = st->state;
    tmp.final_energy = energy_x2(st) / 2;
    tmp.ok = 1;
    st->stats = tmp;
    st->cycles = (int)tmp.cycles;
    st->done = 1;
    drive16(tsu, (uint16_t)(st->state & 0xFF));
    tsu_eval(tsu);
    if (stats) *stats = tmp;
    return 0;
}

void tsu_exec(Component *tsu)
{
    TsuKernelStats tmp;
    (void)tsu_run(tsu, TSU_DEFAULT_SWEEPS, 4, 64, &tmp);
}

const TsuKernelStats *tsu_kernel_stats(const Component *tsu)
{
    const TsuState *st = cstate_of(tsu);
    return st ? &st->stats : NULL;
}

/* Declared approximate p-bit stochastic matmul mapping (n == 4): each
 * output element samples bipolar p-bit pairs for A[i][k], B[k][j] with
 * P(+1)=(val+8)/16, accumulates E[s_a*s_b]=(a/8)*(b/8), and rescales by 64.
 * This is a stochastic/Ising mapping, not an exact dense GEMM engine. */
int tsu_stochastic_matmul(Component *tsu, const int8_t *A, const int8_t *B,
                          int n, int16_t *C, int sweeps, TsuKernelStats *stats)
{
    TsuState *st = state_of(tsu);
    if (!st || !A || !B || !C || n != 4 || sweeps < 1 || sweeps > 255)
        return -1;
    TsuKernelStats tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.pbits = TSU_PBITS;
    tmp.sweeps = sweeps;
    tmp.ok = 1;
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            int acc = 0;
            for (int s = 0; s < sweeps; s++) {
                int prod = 0;
                for (int k = 0; k < 4; k++) {
                    int av = (int)A[i * 4 + k];
                    int bv = (int)B[k * 4 + j];
                    av = av < -8 ? -8 : (av > 7 ? 7 : av);
                    bv = bv < -8 ? -8 : (bv > 7 ? 7 : bv);
                    int pa = (av + 8) * 16;
                    int pb = (bv + 8) * 16;
                    uint32_t ra = rng_next(st);
                    uint32_t rb = rng_next(st);
                    tmp.rng_draws += 2;
                    tmp.updates += 2;
                    int sa = ((int)(ra & 0xFFu) < pa) ? 1 : -1;
                    int sb = ((int)(rb & 0xFFu) < pb) ? 1 : -1;
                    prod += sa * sb;
                }
                acc += prod;
            }
            int num = acc * 64;
            int val = (num >= 0) ? (num + sweeps / 2) / sweeps
                                 : (num - sweeps / 2) / sweeps;
            if (val > 32767) val = 32767;
            if (val < -32768) val = -32768;
            C[i * 4 + j] = (int16_t)val;
        }
    }
    tmp.cycles = 16L * sweeps;
    tmp.final_state = st->state;
    tmp.final_energy = energy_x2(st) / 2;
    tmp.best_energy = tmp.final_energy;
    st->stats = tmp;
    st->cycles = (int)tmp.cycles;
    if (stats) *stats = tmp;
    return 0;
}

static void tsu_clock(Component *c)
{
    TsuState *st = (TsuState *)c->data;
    uint16_t data = bus16(c);
    if (c->in[16] == SIG_1) { tsu_load_w(c, data); return; }
    if (c->in[17] == SIG_1) { tsu_load_a(c, data); return; }
    if (c->in[18] == SIG_1) {
        st->running = 1;
        st->done = 0;
        st->sweep = 0;
        st->sweep_total = TSU_DEFAULT_SWEEPS;
        st->beta_start_q4 = 4;
        st->beta_end_q4 = 64;
        st->cycles = 0;
        memset(&st->stats, 0, sizeof(st->stats));
        st->stats.pbits = TSU_PBITS;
        st->stats.sweeps = st->sweep_total;
        st->stats.beta_start_q4 = st->beta_start_q4;
        st->stats.beta_end_q4 = st->beta_end_q4;
        st->stats.best_energy = INT_MAX;
        tsu_eval(c);
        return;
    }
    if (st->running) {
        int beta = (st->sweep_total > 1)
                   ? st->beta_start_q4 +
                     ((st->beta_end_q4 - st->beta_start_q4) * st->sweep) /
                     (st->sweep_total - 1)
                   : st->beta_start_q4;
        update_sweep(st, beta, &st->stats);
        st->stats.cycles++;
        st->sweep++;
        st->cycles = (int)st->stats.cycles;
        int e = energy_x2(st) / 2;
        if (e < st->stats.best_energy) st->stats.best_energy = e;
        if (st->sweep >= st->sweep_total) {
            st->running = 0;
            st->done = 1;
            st->stats.final_state = st->state;
            st->stats.final_energy = e;
            st->stats.ok = 1;
            drive16(c, (uint16_t)(st->state & 0xFF));
        }
        tsu_eval(c);
        return;
    }
    if (c->in[19] == SIG_1) drive16(c, (uint16_t)(st->state & 0xFF));
}

static void tsu_destroy(void *data) { free(data); }

Component *tsu_create(const char *name)
{
    TsuState *st = calloc(1, sizeof(*st));
    if (!st) abort();
    st->seed = TSU_DEFAULT_SEED;
    st->rng = TSU_DEFAULT_SEED;
    Component *c = component_create(name, "TSU", 20, 17,
                                    tsu_eval, tsu_clock, st, tsu_destroy);
    if (!c) abort();
    drive16(c, 0);
    c->out[16] = SIG_0;
    return c;
}
