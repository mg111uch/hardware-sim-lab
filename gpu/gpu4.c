#include "gpu4.h"
#include "signal.h"

#include <stdlib.h>
#include <string.h>

#define GPU_DIM  4
#define GPU_LANES 4

typedef struct {
    int8_t  W[GPU_DIM][GPU_DIM];  /* B rows loaded as weight tile */
    int8_t  A[GPU_DIM][GPU_DIM];  /* A rows (activations) */
    int16_t C[GPU_DIM][GPU_DIM];  /* results */
    int16_t lane_acc[GPU4_MAX_LANES]; /* SIMT lane accumulators */
    int8_t  smem_a[GPU4_TILE_DIM][GPU4_TILE_DIM]; /* shared A tile */
    int8_t  smem_b[GPU4_TILE_DIM][GPU4_TILE_DIM]; /* shared B tile */
    int16_t smem_va[GPU4_MAX_DIM], smem_vb[GPU4_MAX_DIM]; /* vector shared */
    Gpu4KernelStats stats;
    Gpu4GemmStats gemm;
    int     lanes;                /* 4 or 8 (default 4) */
    int     thread_blocks;        /* grid blocks launched (1..4, default 1) */
    int     w_row, a_row;
    int     cycles;               /* SIMT cycles of the last matmul */
    int     done;
    int     running;              /* between exec strobe and last row */
    int     row;                  /* next output row while running */
} Gpu4State;

static int rows_per_cycle(const Gpu4State *st)
{
    return st && st->lanes >= 8 ? 2 : 1;
}

static int8_t unpack_nib(uint16_t w, int k)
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

static void gpu4_eval(Component *c)
{
    c->out[16] = sig_from_bit(((Gpu4State *)c->data)->done ? 1 : 0);
}

void gpu4_load_w(Component *gpu, uint16_t word)
{
    Gpu4State *st = gpu && strcmp(gpu->kind, "GPU4") == 0
                    ? (Gpu4State *)gpu->data : NULL;
    if (!st) return;
    for (int k = 0; k < 4; k++) st->W[st->w_row][k] = unpack_nib(word, k);
    st->w_row = (st->w_row + 1) % GPU_DIM;
    st->done = 0;
    st->running = 0;
    gpu4_eval(gpu);
}

void gpu4_load_a(Component *gpu, uint16_t word)
{
    Gpu4State *st = gpu && strcmp(gpu->kind, "GPU4") == 0
                    ? (Gpu4State *)gpu->data : NULL;
    if (!st) return;
    for (int k = 0; k < 4; k++) st->A[st->a_row][k] = unpack_nib(word, k);
    st->a_row = (st->a_row + 1) % GPU_DIM;
    st->done = 0;
    st->running = 0;
    gpu4_eval(gpu);
}

/* One SIMT cycle: `lanes` compute columns of `rows_per_cycle` output rows
 * starting at `base_row` (4 lanes = 1 row/cycle; 8 lanes = 2 rows/cycle). */
static void gpu4_compute_rows(Gpu4State *st, int base_row)
{
    for (int lane = 0; lane < st->lanes; lane++) {
        int r = base_row + lane / GPU_DIM;
        int c = lane % GPU_DIM;
        if (r >= GPU_DIM || c >= GPU_DIM) { st->lane_acc[lane] = 0; continue; }
        int acc = 0;
        for (int k = 0; k < GPU_DIM; k++)
            acc += (int)st->A[r][k] * (int)st->W[k][c];
        st->lane_acc[lane] = (int16_t)acc;
        st->C[r][c] = st->lane_acc[lane];
    }
}

/* Synchronous convenience API (host/tests): executes all rows at once. */
void gpu4_exec(Component *gpu)
{
    Gpu4State *st = gpu && strcmp(gpu->kind, "GPU4") == 0
                    ? (Gpu4State *)gpu->data : NULL;
    if (!st) return;
    int rpc = rows_per_cycle(st);
    int cyc = 0;
    for (int row = 0; row < GPU_DIM; row += rpc) {
        gpu4_compute_rows(st, row);
        cyc++;
    }
    st->cycles = cyc;
    st->running = 0;
    st->row = GPU_DIM;
    st->done = 1;
    drive16(gpu, 0, pack_word(st->C[0]));
    gpu4_eval(gpu);
}

uint16_t gpu4_read_row(Component *gpu, int row)
{
    Gpu4State *st = gpu && strcmp(gpu->kind, "GPU4") == 0
                    ? (Gpu4State *)gpu->data : NULL;
    if (!st || row < 0 || row >= GPU_DIM) return 0;
    return pack_word(st->C[row]);
}

void gpu4_read(Component *gpu, int row)
{
    if (gpu) drive16(gpu, 0, gpu4_read_row(gpu, row));
}

int gpu4_done(const Component *gpu)
{
    Gpu4State *st = gpu && strcmp(gpu->kind, "GPU4") == 0
                    ? (Gpu4State *)gpu->data : NULL;
    return st ? st->done : 0;
}

int gpu4_matmul_cycles(const Component *gpu)
{
    Gpu4State *st = gpu && strcmp(gpu->kind, "GPU4") == 0
                    ? (Gpu4State *)gpu->data : NULL;
    return st ? st->cycles : 0;
}

static void gpu4_destroy(void *data) { free(data); }

/* Clocked path: exec starts a 4-SIMT-cycle kernel, one output row per clock. */
static void gpu4_clock(Component *c)
{
    Gpu4State *st = (Gpu4State *)c->data;
    uint16_t data = bus16(c, 0);
    if (c->in[16] == SIG_1) { gpu4_load_w(c, data); return; }
    if (c->in[17] == SIG_1) { gpu4_load_a(c, data); return; }
    if (c->in[18] == SIG_1) {
        st->running = 1;
        st->row = 0;
        st->cycles = 0;
        st->done = 0;
        gpu4_eval(c);
        return;
    }
    if (st->running) {
        int rpc = rows_per_cycle(st);
        gpu4_compute_rows(st, st->row);
        st->row += rpc;
        st->cycles++;
        if (st->row >= GPU_DIM) {
            st->running = 0;
            st->done = 1;
            drive16(c, 0, pack_word(st->C[0]));
        }
        gpu4_eval(c);
        return;
    }
    if (c->in[19] == SIG_1) drive16(c, 0, gpu4_read_row(c, (int)(data & 3u)));
}

int gpu4_set_lanes(Component *gpu, int lanes)
{
    Gpu4State *st = gpu && strcmp(gpu->kind, "GPU4") == 0
                    ? (Gpu4State *)gpu->data : NULL;
    if (!st || (lanes != 4 && lanes != 8)) return -1;
    st->lanes = lanes;
    st->running = 0;
    st->done = 0;
    st->cycles = 0;
    for (int i = 0; i < GPU4_MAX_LANES; i++) st->lane_acc[i] = 0;
    gpu4_eval(gpu);
    return 0;
}

int gpu4_lanes(const Component *gpu)
{
    const Gpu4State *st = gpu && strcmp(gpu->kind, "GPU4") == 0
                          ? (const Gpu4State *)gpu->data : NULL;
    return st ? st->lanes : 0;
}

int gpu4_set_thread_blocks(Component *gpu, int blocks)
{
    Gpu4State *st = gpu && strcmp(gpu->kind, "GPU4") == 0
                    ? (Gpu4State *)gpu->data : NULL;
    if (!st || blocks < 1 || blocks > GPU4_MAX_THREAD_BLOCKS) return -1;
    st->thread_blocks = blocks;
    st->running = 0;
    st->done = 0;
    st->cycles = 0;
    gpu4_eval(gpu);
    return 0;
}

int gpu4_thread_blocks(const Component *gpu)
{
    const Gpu4State *st = gpu && strcmp(gpu->kind, "GPU4") == 0
                          ? (const Gpu4State *)gpu->data : NULL;
    return st ? st->thread_blocks : 0;
}

static Gpu4State *state_of(Component *gpu)
{
    return gpu && strcmp(gpu->kind, "GPU4") == 0 ? (Gpu4State *)gpu->data : NULL;
}

int gpu4_tiled_matmul(Component *gpu, const int8_t *A, const int8_t *B,
                      int n, int16_t *C, Gpu4KernelStats *stats)
{
    Gpu4State *st = state_of(gpu);
    if (!st || !A || !B || !C || n < 4 || n > GPU4_MAX_DIM || (n % 4) != 0)
        return -1;
    memset(stats, 0, sizeof(*stats));
    stats->n = n;
    stats->lanes = st->lanes;
    stats->tile_dim = GPU4_TILE_DIM;
    stats->ok = 1;
    int nt = n / GPU4_TILE_DIM;
    int rpc = rows_per_cycle(st);
    int out_tiles = nt * nt;
    int blocks = st->thread_blocks;
    if (blocks > out_tiles) blocks = out_tiles;
    stats->thread_blocks = blocks;
    stats->block_waves = blocks;
    stats->block_dim = st->lanes;
    for (int b = 0; b < blocks; b++) {
        for (int ti = 0; ti < nt; ti++) {
            for (int tj = 0; tj < nt; tj++) {
                if ((ti * nt + tj) % blocks != b) continue;
                int16_t tile[GPU4_TILE_DIM][GPU4_TILE_DIM] = {{0}};
                for (int tk = 0; tk < nt; tk++) {
                    /* stage A/B 4x4 tiles from global -> shared (one word/cycle) */
                    for (int r = 0; r < 4; r++) {
                        for (int c = 0; c < 4; c++)
                            st->smem_a[r][c] = A[(ti * 4 + r) * n + tk * 4 + c];
                        stats->global_words++; stats->shared_words++;
                        stats->load_cycles++;
                    }
                    for (int r = 0; r < 4; r++) {
                        for (int c = 0; c < 4; c++)
                            st->smem_b[r][c] = B[(tk * 4 + r) * n + tj * 4 + c];
                        stats->global_words++; stats->shared_words++;
                        stats->load_cycles++;
                    }
                    stats->barriers++; stats->barrier_cycles++;
                    /* compute tile row-panel from shared memory */
                    for (int base = 0; base < 4; base += rpc) {
                        int rows = (4 - base < rpc) ? (4 - base) : rpc;
                        for (int lane = 0; lane < st->lanes; lane++) {
                            int r = base + lane / 4, c = lane % 4;
                            if (r >= 4) { st->lane_acc[lane] = 0; continue; }
                            int acc = 0;
                            for (int k = 0; k < 4; k++)
                                acc += (int)st->smem_a[r][k] * (int)st->smem_b[k][c];
                            tile[r][c] += (int16_t)acc;
                            st->lane_acc[lane] = (int16_t)acc;
                        }
                        stats->macs += (long)rows * 16;
                        stats->compute_cycles++;
                        stats->shared_words += rows * 5; /* 1 A + 4 B reads/row */
                    }
                }
                /* store output tile to global C (16 int16 words) */
                for (int r = 0; r < 4; r++)
                    for (int c = 0; c < 4; c++)
                        C[(ti * 4 + r) * n + tj * 4 + c] = tile[r][c];
                stats->global_words += 16;
                stats->store_cycles += (16 + st->lanes - 1) / st->lanes;
            }
        }
    }
    stats->cycles = stats->load_cycles + stats->barrier_cycles
                  + stats->compute_cycles + stats->store_cycles;
    st->stats = *stats;
    st->done = 1;
    st->cycles = (int)stats->cycles;
    return 0;
}

int gpu4_tiled_gemm(Component *gpu, const int8_t *A, const int8_t *B,
                    int m, int n, int k, int32_t *C, Gpu4GemmStats *stats)
{
    Gpu4State *st = state_of(gpu);
    if (!st || !A || !B || !C || m < 1 || n < 1 || k < 1 ||
        m > GPU4_GEMM_MAX_DIM || n > GPU4_GEMM_MAX_DIM ||
        k > GPU4_GEMM_MAX_DIM)
        return -1;
    Gpu4GemmStats local;
    if (!stats) stats = &local;
    memset(stats, 0, sizeof(*stats));
    stats->ok = 1;
    stats->m = m; stats->n = n; stats->k = k;
    stats->tile_dim = GPU4_TILE_DIM;
    stats->lanes = st->lanes;
    stats->tiles_m = (m + GPU4_TILE_DIM - 1) / GPU4_TILE_DIM;
    stats->tiles_n = (n + GPU4_TILE_DIM - 1) / GPU4_TILE_DIM;
    stats->tiles_k = (k + GPU4_TILE_DIM - 1) / GPU4_TILE_DIM;
    int out_tiles = stats->tiles_m * stats->tiles_n;
    int blocks = st->thread_blocks;
    if (blocks > out_tiles) blocks = out_tiles;
    stats->thread_blocks = blocks;
    stats->block_waves = blocks;
    stats->block_dim = st->lanes;
    int rpc = rows_per_cycle(st);
    for (int i = 0; i < m * n; i++) C[i] = 0;
    for (int b = 0; b < blocks; b++) {
        for (int ti = 0; ti < stats->tiles_m; ti++) {
            int am = m - ti * 4;
            if (am > 4) am = 4;
            for (int tj = 0; tj < stats->tiles_n; tj++) {
                if ((ti * stats->tiles_n + tj) % blocks != b) continue;
                int bn = n - tj * 4;
                if (bn > 4) bn = 4;
                for (int tk = 0; tk < stats->tiles_k; tk++) {
                    int bk = k - tk * 4;
                    if (bk > 4) bk = 4;
                    memset(st->smem_a, 0, sizeof(st->smem_a));
                    memset(st->smem_b, 0, sizeof(st->smem_b));
                    for (int r = 0; r < am; r++) {
                        for (int c = 0; c < bk; c++)
                            st->smem_a[r][c] =
                                A[(ti * 4 + r) * k + tk * 4 + c];
                        stats->global_words++;
                        stats->shared_words++;
                        stats->load_cycles++;
                    }
                    for (int r = 0; r < bk; r++) {
                        for (int c = 0; c < bn; c++)
                            st->smem_b[r][c] =
                                B[(tk * 4 + r) * n + tj * 4 + c];
                        stats->global_words++;
                        stats->shared_words++;
                        stats->load_cycles++;
                    }
                    stats->barriers++;
                    stats->barrier_cycles++;
                    for (int base = 0; base < am; base += rpc) {
                        int rows = am - base < rpc ? am - base : rpc;
                        for (int lane = 0; lane < st->lanes; lane++) {
                            int r = base + lane / 4, c = lane % 4;
                            if (r >= am || c >= bn) { st->lane_acc[lane] = 0; continue; }
                            int64_t acc = 0;
                            for (int kk = 0; kk < bk; kk++)
                                acc += (int64_t)st->smem_a[r][kk] *
                                       (int64_t)st->smem_b[kk][c];
                            C[(ti * 4 + r) * n + tj * 4 + c] += (int32_t)acc;
                            st->lane_acc[lane] = (int16_t)acc;
                        }
                        stats->macs += (long)rows * bn * bk;
                        stats->compute_cycles++;
                        stats->shared_words += rows * 5;
                    }
                }
                long elems = (long)am * bn;
                stats->global_words += elems;
                stats->store_cycles += (elems + st->lanes - 1) / st->lanes;
            }
        }
    }
    stats->cycles = stats->load_cycles + stats->barrier_cycles +
                    stats->compute_cycles + stats->store_cycles;
    st->gemm = *stats;
    st->done = 1;
    st->cycles = (int)stats->cycles;
    return 0;
}

int gpu4_vector_add(Component *gpu, const int16_t *A, const int16_t *B,
                    int16_t *C, int n, Gpu4KernelStats *stats)
{
    Gpu4State *st = state_of(gpu);
    if (!st || !A || !B || !C || n < 1 || n > GPU4_MAX_DIM) return -1;
    memset(stats, 0, sizeof(*stats));
    stats->n = n;
    stats->lanes = st->lanes;
    stats->ok = 1;
    int lanes = st->lanes;
    int blocks = st->thread_blocks;
    if (blocks > n) blocks = n;
    stats->thread_blocks = blocks;
    stats->block_waves = blocks;
    stats->block_dim = lanes;
    for (int b = 0; b < blocks; b++) {
        int cnt = 0;
        for (int i = b; i < n; i += blocks) cnt++;
        int waves = (cnt + lanes - 1) / lanes;
        for (int i = b; i < n; i += blocks) {
            st->smem_va[i] = A[i];
            st->smem_vb[i] = B[i];
        }
        stats->load_cycles += 2 * waves;
        stats->global_words += 2L * cnt;
        stats->shared_words += 2L * cnt;
        stats->barriers += 1;
        stats->barrier_cycles += 1;
        int k = 0;
        for (int i = b; i < n; i += blocks, k++) {
            C[i] = (int16_t)(st->smem_va[i] + st->smem_vb[i]);
            st->lane_acc[k % lanes] = C[i];
        }
        stats->compute_cycles += waves;
        stats->shared_words += 2L * cnt;
        stats->global_words += cnt;
        stats->store_cycles += waves;
    }
    stats->cycles = stats->load_cycles + stats->barrier_cycles
                  + stats->compute_cycles + stats->store_cycles;
    st->stats = *stats;
    return 0;
}

const Gpu4KernelStats *gpu4_kernel_stats(const Component *gpu)
{
    const Gpu4State *st = gpu && strcmp(gpu->kind, "GPU4") == 0
                          ? (const Gpu4State *)gpu->data : NULL;
    return st ? &st->stats : NULL;
}

int gpu4_shared_peek(const Component *gpu, int which, int r, int c)
{
    const Gpu4State *st = gpu && strcmp(gpu->kind, "GPU4") == 0
                          ? (const Gpu4State *)gpu->data : NULL;
    if (!st || r < 0 || r >= 4 || c < 0 || c >= 4) return 0;
    if (which == 0) return st->smem_a[r][c];
    if (which == 1) return st->smem_b[r][c];
    if (which == 2) return r < GPU4_MAX_DIM ? st->smem_va[r] : 0;
    return r < GPU4_MAX_DIM ? st->smem_vb[r] : 0;
}

int gpu4_lane_peek(const Component *gpu, int lane)
{
    const Gpu4State *st = gpu && strcmp(gpu->kind, "GPU4") == 0
                          ? (const Gpu4State *)gpu->data : NULL;
    if (!st || lane < 0 || lane >= GPU4_MAX_LANES) return 0;
    return st->lane_acc[lane];
}

Component *gpu4_create(const char *name)
{
    Gpu4State *st = calloc(1, sizeof(*st));
    if (!st) abort();
    st->lanes = 4;
    st->thread_blocks = 1;
    Component *c = component_create(name, "GPU4", 20, 17,
                                    gpu4_eval, gpu4_clock, st, gpu4_destroy);
    if (!c) abort();
    drive16(c, 0, 0);
    c->out[16] = SIG_0;
    return c;
}
