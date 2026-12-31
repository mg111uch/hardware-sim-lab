#include "npu4.h"
#include "signal.h"

#include <stdlib.h>
#include <string.h>

#define NPU_DIM 4

typedef struct {
    int8_t  W[NPU_DIM][NPU_DIM];  /* packed INT4 weights, one word = 4 nibbles */
    int8_t  A[NPU_DIM][NPU_DIM];  /* packed INT4 activations */
    int16_t C[NPU_DIM][NPU_DIM];  /* accumulated results */
    int     w_row, a_row;
    int     done;
    int     cycles;               /* compute cycles of the last matmul (4 rows) */
    int     running;              /* between exec strobe and last row */
    int     row;                  /* next output row while running */
    Npu4GemmStats gemm;           /* last tiled GEMM stats */
    int8_t  smem_a[NPU_DIM][NPU_DIM];
    int8_t  smem_b[NPU_DIM][NPU_DIM];
    int32_t smem_c[NPU_DIM][NPU_DIM];
} Npu4State;

static int8_t unpack_nibble(uint16_t w, int k)
{
    int v = (int)((w >> (k * 4)) & 0xFu);
    return (int8_t)(v >= 8 ? v - 16 : v);
}

/* Packed INT4 output uses the same [-8, 7] saturation as rtl/npu4.sv. */
static uint8_t sat4(int v)
{
    if (v > 7) v = 7;
    else if (v < -8) v = -8;
    return (uint8_t)(v & 0xF);
}

static uint16_t pack_word(const int16_t v[4])
{
    uint16_t w = 0;
    for (int k = 0; k < 4; k++)
        w |= (uint16_t)(sat4(v[k]) << (k * 4));
    return w;
}

static void drive16(Component *c, uint32_t base, uint16_t v)
{
    for (int i = 0; i < 16; i++)
        c->out[base + (uint32_t)i] = sig_from_bit((v >> i) & 1u);
}

static uint16_t bus16(const Component *c, uint32_t base)
{
    uint16_t v = 0;
    for (int i = 0; i < 16; i++)
        if (c->in[base + (uint32_t)i] == SIG_1) v |= (uint16_t)(1u << i);
    return v;
}

static void npu4_eval(Component *c)
{
    c->out[16] = sig_from_bit(((Npu4State *)c->data)->done ? 1 : 0);
}

void npu4_load_w(Component *npu, uint16_t word)
{
    Npu4State *st = npu && strcmp(npu->kind, "NPU4") == 0
                    ? (Npu4State *)npu->data : NULL;
    if (!st) return;
    for (int k = 0; k < 4; k++) st->W[st->w_row][k] = unpack_nibble(word, k);
    st->w_row = (st->w_row + 1) % NPU_DIM; /* 2-bit pointer wraps like RTL */
    st->done = 0;
    st->running = 0;
    npu4_eval(npu);
}

void npu4_load_a(Component *npu, uint16_t word)
{
    Npu4State *st = npu && strcmp(npu->kind, "NPU4") == 0
                    ? (Npu4State *)npu->data : NULL;
    if (!st) return;
    for (int k = 0; k < 4; k++) st->A[st->a_row][k] = unpack_nibble(word, k);
    st->a_row = (st->a_row + 1) % NPU_DIM;
    st->done = 0;
    st->running = 0;
    npu4_eval(npu);
}

/* One PE-array row: 4 PEs compute the 4 columns of output row `row` (16 MACs). */
static void npu4_compute_row(Npu4State *st, int row)
{
    for (int col = 0; col < NPU_DIM; col++) {
        int acc = 0;
        for (int k = 0; k < NPU_DIM; k++)
            acc += (int)st->A[row][k] * (int)st->W[k][col];
        st->C[row][col] = (int16_t)acc;
    }
}

/* Synchronous convenience API (host/tests): computes all 4 rows instantly. */
void npu4_exec(Component *npu)
{
    Npu4State *st = npu && strcmp(npu->kind, "NPU4") == 0
                    ? (Npu4State *)npu->data : NULL;
    if (!st) return;
    for (int row = 0; row < NPU_DIM; row++) npu4_compute_row(st, row);
    st->cycles = NPU_DIM;
    st->running = 0;
    st->row = NPU_DIM;
    st->done = 1;
    drive16(npu, 0, pack_word(st->C[0]));
    npu4_eval(npu);
}

uint16_t npu4_read_row(Component *npu, int row)
{
    Npu4State *st = npu && strcmp(npu->kind, "NPU4") == 0
                    ? (Npu4State *)npu->data : NULL;
    if (!st || row < 0 || row >= NPU_DIM) return 0;
    return pack_word(st->C[row]);
}

void npu4_read(Component *npu, int row)
{
    if (npu) drive16(npu, 0, npu4_read_row(npu, row));
}

int npu4_done(const Component *npu)
{
    Npu4State *st = npu && strcmp(npu->kind, "NPU4") == 0
                    ? (Npu4State *)npu->data : NULL;
    return st ? st->done : 0;
}

int npu4_matmul_cycles(const Component *npu)
{
    Npu4State *st = npu && strcmp(npu->kind, "NPU4") == 0
                    ? (Npu4State *)npu->data : NULL;
    return st ? st->cycles : 0;
}

static void npu4_destroy(void *data) { free(data); }

/* Clocked path: exec strobe starts a 4-row run; each following clock computes
 * one output row (1-cycle PE array), matching rtl/npu4.sv. */
static void npu4_clock(Component *c)
{
    Npu4State *st = (Npu4State *)c->data;
    uint16_t data = bus16(c, 0);
    if (c->in[16] == SIG_1) { npu4_load_w(c, data); return; }
    if (c->in[17] == SIG_1) { npu4_load_a(c, data); return; }
    if (c->in[18] == SIG_1) {
        st->running = 1;
        st->row = 0;
        st->cycles = 0;
        st->done = 0;
        npu4_eval(c);
        return;
    }
    if (st->running) {
        npu4_compute_row(st, st->row);
        st->row++;
        st->cycles++;
        if (st->row >= NPU_DIM) {
            st->running = 0;
            st->done = 1;
            drive16(c, 0, pack_word(st->C[0]));
        }
        npu4_eval(c);
        return;
    }
    if (c->in[19] == SIG_1) drive16(c, 0, npu4_read_row(c, (int)(data & 3u)));
}

int npu4_pack_i4_row(const int8_t *row, int n, uint16_t *words)
{
    if (!row || !words || n <= 0) return -1;
    int nw = (n + 3) / 4;
    for (int w = 0; w < nw; w++) words[w] = 0;
    for (int i = 0; i < n; i++) {
        if (row[i] < -8 || row[i] > 7) return -1;
        words[i / 4] |= (uint16_t)(((uint8_t)row[i] & 0xFu) << ((i % 4) * 4));
    }
    return nw;
}

int npu4_unpack_i4_row(const uint16_t *words, int n, int8_t *out)
{
    if (!words || !out || n <= 0) return -1;
    for (int i = 0; i < n; i++) {
        int v = (int)((words[i / 4] >> ((i % 4) * 4)) & 0xFu);
        out[i] = (int8_t)(v >= 8 ? v - 16 : v);
    }
    return 0;
}

int npu4_tiled_matmul(Component *npu, const int8_t *A, const int8_t *B,
                      int m, int n, int k, int32_t *C, Npu4GemmStats *stats)
{
    Npu4State *st = npu && strcmp(npu->kind, "NPU4") == 0
                    ? (Npu4State *)npu->data : NULL;
    if (!st || !A || !B || !C || m < 1 || n < 1 || k < 1 ||
        m > NPU4_MAX_DIM || n > NPU4_MAX_DIM || k > NPU4_MAX_DIM)
        return -1;
    for (int i = 0; i < k * n; i++)
        if (B[i] < -8 || B[i] > 7) return -1;

    Npu4GemmStats local;
    if (!stats) stats = &local;
    memset(stats, 0, sizeof(*stats));
    stats->ok = 1;
    stats->m = m;
    stats->n = n;
    stats->k = k;
    stats->tile_dim = NPU4_TILE_DIM;
    stats->accum_bits = 32;
    stats->tiles_m = (m + NPU4_TILE_DIM - 1) / NPU4_TILE_DIM;
    stats->tiles_n = (n + NPU4_TILE_DIM - 1) / NPU4_TILE_DIM;
    stats->tiles_k = (k + NPU4_TILE_DIM - 1) / NPU4_TILE_DIM;

    for (int i = 0; i < m * n; i++) C[i] = 0;
    /* Full K-slice staging: for each tk, load the complete M x bk A slice and
     * bk x N B slice once (B-tile reuse across M, A-tile reuse across N) then
     * compute all output tiles; one barrier per K slice. */
    int8_t a_slice[NPU4_MAX_DIM][NPU4_TILE_DIM];
    int8_t b_slice[NPU4_TILE_DIM][NPU4_MAX_DIM];
    for (int tk = 0; tk < stats->tiles_k; tk++) {
        int bk = k - tk * NPU4_TILE_DIM;
        if (bk > NPU4_TILE_DIM) bk = NPU4_TILE_DIM;
        int a_words = (bk + 1) / 2; /* INT8: 2 activations per word */
        for (int i = 0; i < m; i++)
            for (int c = 0; c < bk; c++)
                a_slice[i][c] = A[i * k + tk * NPU4_TILE_DIM + c];
        stats->load_cycles += (long)m * a_words;
        stats->global_words += (long)m * a_words;
        stats->shared_words += (long)m * a_words;

        for (int r = 0; r < bk; r++) {
            for (int nj = 0; nj < stats->tiles_n; nj++) {
                int8_t row[4] = { 0, 0, 0, 0 };
                uint16_t word = 0;
                for (int c = 0; c < 4 && nj * 4 + c < n; c++)
                    row[c] = B[(tk * NPU4_TILE_DIM + r) * n + nj * 4 + c];
                if (npu4_pack_i4_row(row, 4, &word) != 1) return -1;
                if (npu4_unpack_i4_row(&word, 4, b_slice[r] + nj * 4) != 0)
                    return -1;
            }
        }
        stats->load_cycles += (long)bk * stats->tiles_n;
        stats->global_words += (long)bk * stats->tiles_n;
        stats->shared_words += (long)bk * stats->tiles_n;
        stats->barriers++;
        stats->barrier_cycles++;

        for (int mi = 0; mi < stats->tiles_m; mi++) {
            int am = m - mi * NPU4_TILE_DIM;
            if (am > NPU4_TILE_DIM) am = NPU4_TILE_DIM;
            for (int nj = 0; nj < stats->tiles_n; nj++) {
                int bn = n - nj * NPU4_TILE_DIM;
                if (bn > NPU4_TILE_DIM) bn = NPU4_TILE_DIM;
                for (int r = 0; r < am; r++) {
                    for (int c = 0; c < bn; c++) {
                        int32_t dot = 0;
                        for (int kk = 0; kk < bk; kk++)
                            dot += (int32_t)a_slice[mi * 4 + r][kk] *
                                   (int32_t)b_slice[kk][nj * 4 + c];
                        C[(mi * NPU4_TILE_DIM + r) * n +
                          nj * NPU4_TILE_DIM + c] += dot;
                    }
                    stats->compute_cycles++;
                }
                stats->macs += (long)am * bn * bk;
            }
        }
    }
    long store_words = (long)m * n * 2; /* int32 = 2 x 16-bit words */
    stats->store_cycles = store_words;
    stats->global_words += store_words;
    stats->shared_words += store_words;
    stats->cycles = stats->load_cycles + stats->barrier_cycles +
                    stats->compute_cycles + stats->store_cycles;
    st->gemm = *stats;
    st->done = 1;
    return 0;
}

const Npu4GemmStats *npu4_gemm_stats(const Component *npu)
{
    const Npu4State *st = npu && strcmp(npu->kind, "NPU4") == 0
                          ? (const Npu4State *)npu->data : NULL;
    return st ? &st->gemm : NULL;
}

Component *npu4_create(const char *name)
{
    Npu4State *st = calloc(1, sizeof(*st));
    if (!st) abort();
    Component *c = component_create(name, "NPU4", 20, 17,
                                    npu4_eval, npu4_clock, st, npu4_destroy);
    if (!c) abort();
    drive16(c, 0, 0);
    c->out[16] = SIG_0;
    return c;
}
