#ifndef OHL_NPU4_H
#define OHL_NPU4_H

#include "component.h"
#include <stdint.h>

/* NPU4 — 2x2 INT4 systolic MAC accelerator for 4x4 matrix multiplication.
 *
 * Ports:
 *   in[0..15]  = 16-bit data bus from CPU16 (4 packed signed INT4 nibbles,
 *                or row index for READ)
 *   in[16]     = load_w strobe (store row into weight tile W)
 *   in[17]     = load_a strobe (store row into activation tile A)
 *   in[18]     = exec strobe   (compute C = A x B on 2x2 PE tile array)
 *   in[19]     = read strobe   (drive C[row] onto out[0..15])
 *   out[0..15] = 16-bit result bus to CPU16
 *   out[16]    = done (SIG_1 after exec)
 */
Component *npu4_create(const char *name);

void     npu4_load_w(Component *npu, uint16_t word);
void     npu4_load_a(Component *npu, uint16_t word);
void     npu4_exec(Component *npu);
uint16_t npu4_read_row(Component *npu, int row);
void     npu4_read(Component *npu, int row);
int      npu4_done(const Component *npu);
int      npu4_matmul_cycles(const Component *npu);

/* Phase 4 / tiny-transformer tiled GEMM:
 * C[M*N] = A[M*K] (signed INT8) x B[K*N] (signed INT4 in [-8,7]).
 * 4x4 output tiles, row-major output-tile order, int32 K-accumulation,
 * packed rows on the 16-bit load path (A: 2 int8/word, B: 4 INT4/word;
 * C stores 2 words per int32). Dims may be any 1..NPU4_MAX_DIM. */
#define NPU4_TILE_DIM 4
#define NPU4_MAX_DIM  64

typedef struct {
    int  ok, m, n, k, tile_dim, accum_bits;
    int  tiles_m, tiles_n, tiles_k;
    long macs;
    long load_cycles, barrier_cycles, compute_cycles, store_cycles, cycles;
    long global_words, shared_words, barriers;
} Npu4GemmStats;

int  npu4_tiled_matmul(Component *npu, const int8_t *A, const int8_t *B,
                       int m, int n, int k, int32_t *C, Npu4GemmStats *stats);
const Npu4GemmStats *npu4_gemm_stats(const Component *npu);
int  npu4_pack_i4_row(const int8_t *row, int n, uint16_t *words);
int  npu4_unpack_i4_row(const uint16_t *words, int n, int8_t *out);

#endif
