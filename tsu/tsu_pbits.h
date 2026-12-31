#ifndef OHL_TSU_PBITS_H
#define OHL_TSU_PBITS_H

#include "component.h"
#include <stdint.h>

/* TSU — 8-p-bit Ising / Boltzmann sampling unit (seeded, deterministic).
 * Bus map matches the other XPUs (20 in / 17 out):
 *   in[0..15]  = 16-bit data word (4 packed signed INT4 nibbles)
 *   in[16]     = load_w (next 4 J couplings; 16 words fill 8x8 J)
 *   in[17]     = load_a (next 4 h biases; 2 words fill 8 biases)
 *   in[18]     = exec (8-sweep anneal at beta 4..64 q4)
 *   in[19]     = read (drive 8-bit spin mask onto out[0..7])
 *   out[0..15] = spin mask (bit i=1 -> s_i=+1, 0 -> s_i=-1)
 *   out[16]    = done
 * Native workloads: Ising annealing / Boltzmann sampling. Also provides a
 * declared approximate p-bit stochastic matmul mapping (not exact GEMM). */

#define TSU_PBITS        8
#define TSU_DEFAULT_SEED 0x5EED1234u
#define TSU_DEFAULT_SWEEPS 8

typedef struct {
    int  pbits, sweeps, beta_start_q4, beta_end_q4;
    long updates, cycles, rng_draws;
    int  final_state, final_energy, best_energy;
    int  ok;
} TsuKernelStats;

Component *tsu_create(const char *name);
void      tsu_load_w(Component *tsu, uint16_t word);
void      tsu_load_a(Component *tsu, uint16_t word);
void      tsu_set_seed(Component *tsu, uint32_t seed);
uint32_t  tsu_seed(const Component *tsu);
void      tsu_clear(Component *tsu);
void      tsu_exec(Component *tsu);
void      tsu_read(Component *tsu, int addr);
int       tsu_done(const Component *tsu);
int       tsu_cycles(const Component *tsu);
int       tsu_state(const Component *tsu);
int       tsu_energy(const Component *tsu);
int       tsu_run(Component *tsu, int sweeps, int beta_start_q4,
                  int beta_end_q4, TsuKernelStats *stats);
int       tsu_stochastic_matmul(Component *tsu, const int8_t *A,
                                const int8_t *B, int n, int16_t *C,
                                int sweeps, TsuKernelStats *stats);
const TsuKernelStats *tsu_kernel_stats(const Component *tsu);

#endif
