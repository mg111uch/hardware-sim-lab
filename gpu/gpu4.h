#ifndef OHL_GPU4_H
#define OHL_GPU4_H

#include "component.h"
#include <stdint.h>

/* GPU4 — 4-lane SIMT INT4 matrix engine for 4x4 matmul.
 * Same bus port map as NPU4 so CPU16 can share one XPU bus:
 *   in[0..15]  = 16-bit data (4 packed signed INT4 nibbles, or row index for read)
 *   in[16]     = load_w, in[17] = load_a, in[18] = exec, in[19] = read
 *   out[0..15] = 16-bit packed result row, out[16] = done
 * Four SIMT lanes compute the four columns of one output row in parallel
 * (4 cycles for a 4x4 matmul = 64 INT4 MACs). */
Component *gpu4_create(const char *name);

void     gpu4_load_w(Component *gpu, uint16_t word);
void     gpu4_load_a(Component *gpu, uint16_t word);
void     gpu4_exec(Component *gpu);
uint16_t gpu4_read_row(Component *gpu, int row);
void     gpu4_read(Component *gpu, int row);
int      gpu4_done(const Component *gpu);
int      gpu4_matmul_cycles(const Component *gpu);

/* Phase 3 SIMT extensions: shared/global memory, thread blocks + barrier,
 * configurable 4/8 lanes and tiled matmul / vector-addition kernels.
 * Thread blocks are grid work units scheduled in waves on the single SIMT
 * engine (resident = 1): tiled matmul partitions output tiles across blocks,
 * vector add partitions elements across blocks (one barrier per block). */
#define GPU4_MAX_DIM   16
#define GPU4_TILE_DIM  4
#define GPU4_MAX_LANES 8
#define GPU4_MAX_THREAD_BLOCKS 4

typedef struct {
    int  n, lanes, tile_dim, ok;
    int  thread_blocks, block_waves, block_dim;
    long cycles, load_cycles, barrier_cycles, compute_cycles, store_cycles;
    long global_words, shared_words, barriers, macs;
} Gpu4KernelStats;

int  gpu4_set_lanes(Component *gpu, int lanes); /* 4 or 8 (default 4) */
int  gpu4_lanes(const Component *gpu);
int  gpu4_set_thread_blocks(Component *gpu, int blocks); /* 1..4 (default 1) */
int  gpu4_thread_blocks(const Component *gpu);
int  gpu4_tiled_matmul(Component *gpu, const int8_t *A, const int8_t *B,
                       int n, int16_t *C, Gpu4KernelStats *stats);
int  gpu4_vector_add(Component *gpu, const int16_t *A, const int16_t *B,
                     int16_t *C, int n, Gpu4KernelStats *stats);
const Gpu4KernelStats *gpu4_kernel_stats(const Component *gpu);

/* Arbitrary-dimension tiled GEMM comparator (int8 A x int8/int4 B -> int32 C),
 * 4x4 tiles, 4/8 lanes, 1..4 thread blocks, same shapes as tiny-transformer
 * projections/MLP. Independent of the legacy square int4 API above. */
#define GPU4_GEMM_MAX_DIM 64
typedef struct {
    int ok, m, n, k, tile_dim, lanes;
    int thread_blocks, block_waves, block_dim;
    int tiles_m, tiles_n, tiles_k;
    long cycles, load_cycles, barrier_cycles, compute_cycles, store_cycles;
    long global_words, shared_words, barriers, macs;
} Gpu4GemmStats;

int gpu4_tiled_gemm(Component *gpu, const int8_t *A, const int8_t *B,
                    int m, int n, int k, int32_t *C, Gpu4GemmStats *stats);
int  gpu4_shared_peek(const Component *gpu, int which, int r, int c);
int  gpu4_lane_peek(const Component *gpu, int lane);

#endif
