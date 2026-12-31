/* XPU benchmark suite: canonical 4x4 INT4 matmul plus batched-tile throughput
 * workloads on OHL NPU4 / GPU4 (C sim), with cycle breakdown, VSE-calibrated
 * dynamic energy and batched wall-clock timing. */
#define _POSIX_C_SOURCE 199309L
#include "gpu4.h"
#include "matmul4x4.h"
#include "npu4.h"
#include "signal.h"
#include "tsu_pbits.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* VSE DEFAULT 7nm dynamic energy constants (virtual_silicon/vse/silicon/process.py):
 * mac_energy_pj = 1.0, sram_energy_pj_per_bit = 0.005. */
#define VSE_MAC_ENERGY_PJ 1.0
#define VSE_SRAM_ENERGY_PJ_PER_BIT 0.005

#define TILE_MACS 64
#define TILE_MEM_WORDS 12 /* 4 weight + 4 activation + 4 result reads */

static double vse_energy_pj(long macs, long mem_words)
{
    return macs * VSE_MAC_ENERGY_PJ +
           (double)mem_words * 16.0 * VSE_SRAM_ENERGY_PJ_PER_BIT;
}

static double elapsed_ms(struct timespec t0, struct timespec t1)
{
    return (t1.tv_sec - t0.tv_sec) * 1000.0 +
           (t1.tv_nsec - t0.tv_nsec) / 1e6;
}

static void write_result(const char *file_key, const char *xpu,
                         const char *workload, int ok,
                         long total_cycles, long load_c, long exec_c,
                         long compute_c, long read_c, long macs, long mem_words,
                         double wall_ms, const char *note)
{
    char path[256];
    snprintf(path, sizeof(path), "benchmarks/results/%s.json", file_key);
    FILE *f = fopen(path, "w");
    if (!f) return;
    double energy = vse_energy_pj(macs, mem_words);
    fprintf(f,
            "{\"xpu\":\"%s\",\"workload\":\"%s\",\"ok\":%s,"
            "\"simulated_cycles\":%ld,\"load_cycles\":%ld,\"exec_cycles\":%ld,"
            "\"compute_cycles\":%ld,\"read_cycles\":%ld,"
            "\"macs\":%ld,\"mem_accesses\":%ld,\"memory_bytes\":%ld,"
            "\"macs_per_cycle\":%.3f,\"estimated_energy_pj\":%.1f,"
            "\"energy_pj_per_mac\":%.3f,\"wall_ms\":%.3f,\"note\":\"%s\"}\n",
            xpu, workload, ok ? "true" : "false", total_cycles,
            load_c, exec_c, compute_c, read_c, macs, mem_words, mem_words * 2,
            total_cycles > 0 ? (double)macs / (double)total_cycles : 0.0,
            energy, macs > 0 ? energy / (double)macs : 0.0, wall_ms, note);
    fclose(f);
}

static void drive_word(Component *c, uint16_t w)
{
    for (int i = 0; i < 16; i++)
        component_set_in(c, (uint32_t)i, sig_from_bit((w >> i) & 1u));
}

static uint16_t read_out16(Component *c, uint32_t base)
{
    uint16_t v = 0;
    for (int i = 0; i < 16; i++)
        if (c->out[base + (uint32_t)i] == SIG_1) v |= (uint16_t)(1u << i);
    return v;
}

/* Generic one-tile driver: NPU4 and GPU4 share the same 20-in/17-out port map.
 * Counts actual clocks: load 8, exec 1, compute 4 rows, read 4 rows = 17. */
static int run_tile(Component *c, const uint16_t A[4], const uint16_t B[4],
                    const uint16_t C[4])
{
    int ok = 1;
    for (int i = 0; i < 4; i++) {
        drive_word(c, B[i]);
        component_set_in(c, 16, SIG_1); c->clock(c);
        component_set_in(c, 16, SIG_0);
        drive_word(c, A[i]);
        component_set_in(c, 17, SIG_1); c->clock(c);
        component_set_in(c, 17, SIG_0);
    }
    component_set_in(c, 18, SIG_1); c->clock(c);
    component_set_in(c, 18, SIG_0);
    for (int r = 0; r < 4; r++) c->clock(c); /* 4 PE/SIMT rows */
    if (c->out[16] != SIG_1) ok = 0;
    for (int r = 0; r < 4; r++) {
        drive_word(c, (uint16_t)r);
        component_set_in(c, 19, SIG_1); c->clock(c);
        component_set_in(c, 19, SIG_0);
        if (read_out16(c, 0) != C[r]) ok = 0;
    }
    return ok;
}

static void run_xpu_workload(Component *c, const char *xpu,
                             const char *file_key, const char *workload,
                             int batch, int iters, const char *note)
{
    int ok = 1;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int it = 0; it < iters; it++)
        for (int t = 0; t < batch; t++)
            if (!run_tile(c, OHL_BENCH_A_WORDS, OHL_BENCH_B_WORDS,
                          OHL_BENCH_C_WORDS)) ok = 0;
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double wall_ms = elapsed_ms(t0, t1) / (double)iters;
    long b = batch;
    write_result(file_key, xpu, workload, ok, 17 * b, 8 * b, 1 * b, 4 * b,
                 4 * b, 64 * b, 12 * b, wall_ms, note);
}

static void run_xpu_suite(Component *c, const char *name)
{
    char key[64], note[160];
    const char *base_note = (strcmp(name, "npu4") == 0)
        ? "4-PE INT4 array, per-cycle C sim" : "4-lane INT4 SIMT, per-cycle C sim";
    /* canonical single tile */
    snprintf(key, sizeof(key), "%s", name);
    run_xpu_workload(c, name, key, "matmul4x4_int4", 1, 500, base_note);
    /* 8x8 / 16x16 MAC-equivalent batched tiles */
    snprintf(key, sizeof(key), "%s_batch8", name);
    snprintf(note, sizeof(note), "%s; 8 independent 4x4 tiles (512 MACs)",
             base_note);
    run_xpu_workload(c, name, key, "matmul4x4_batch8", 8, 100, note);
    snprintf(key, sizeof(key), "%s_batch64", name);
    snprintf(note, sizeof(note), "%s; 64 independent 4x4 tiles (4096 MACs)",
             base_note);
    run_xpu_workload(c, name, key, "matmul4x4_batch64", 64, 20, note);
}

static void cpu_reference_once(long *macs, int *ok)
{
    int m = 0, good = 1;
    for (int i = 0; i < 4; i++) {
        int row[4] = {0, 0, 0, 0};
        for (int k = 0; k < 4; k++) {
            int8_t a = ohl_bench_nib(OHL_BENCH_A_WORDS[i], k);
            for (int j = 0; j < 4; j++) {
                int8_t b = ohl_bench_nib(OHL_BENCH_B_WORDS[k], j);
                row[j] += (int)a * (int)b;
                m++;
            }
        }
        if (ohl_bench_pack(row) != OHL_BENCH_C_WORDS[i]) good = 0;
    }
    *macs = m;
    *ok = good;
}

static void run_cpu_workload(const char *key, const char *workload, int batch,
                             int iters)
{
    int ok = 1;
    long m = 0;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int it = 0; it < iters; it++) {
        for (int t = 0; t < batch; t++) {
            long mm = 0;
            int good = 1;
            cpu_reference_once(&mm, &good);
            m = mm;
            if (!good) ok = 0;
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double wall_ms = elapsed_ms(t0, t1) / (double)iters;
    long macs = 64 * (long)batch;
    long total = 8 + macs * 5 + 16; /* modeled reference loop */
    long comp = macs * 5;
    write_result(key, "cpu16_sw", workload, ok, total, 8, 0, comp, 16, macs,
                 24L * batch, wall_ms,
                 "software reference loop; 5 instr/MAC model, pending LOAD_MEM");
    (void)m;
}

static void fill_tiled_inputs(int n, int8_t *A, int8_t *B)
{
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            A[i * n + j] = (int8_t)(((i * 7 + j * 3 + 1) % 15) - 7);
            B[i * n + j] = (int8_t)(((i * 5 + j * 11 + 2) % 15) - 7);
        }
}

static void run_gpu_tiled_workload(const char *xpu, const char *file_key,
                                   const char *workload, int n, int lanes,
                                   int iters, const char *note)
{
    int8_t A[GPU4_MAX_DIM * GPU4_MAX_DIM], B[GPU4_MAX_DIM * GPU4_MAX_DIM];
    int16_t C[GPU4_MAX_DIM * GPU4_MAX_DIM];
    int ref[GPU4_MAX_DIM * GPU4_MAX_DIM];
    fill_tiled_inputs(n, A, B);
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            int acc = 0;
            for (int k = 0; k < n; k++)
                acc += (int)A[i * n + k] * (int)B[k * n + j];
            ref[i * n + j] = acc;
        }
    Component *gpu = gpu4_create("gpu_tiled");
    if (gpu4_set_lanes(gpu, lanes) != 0) { component_destroy(gpu); return; }
    Gpu4KernelStats st;
    int ok = 1;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int it = 0; it < iters; it++) {
        if (gpu4_tiled_matmul(gpu, A, B, n, C, &st) != 0) ok = 0;
        else for (int i = 0; i < n * n; i++)
            if (C[i] != ref[i]) ok = 0;
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double wall_ms = elapsed_ms(t0, t1) / (double)iters;
    char full_note[320];
    snprintf(full_note, sizeof(full_note),
             "%s; tile=4 lanes=%d global_words=%ld shared_words=%ld barriers=%ld",
             note, lanes, st.global_words, st.shared_words, st.barriers);
    write_result(file_key, xpu, workload, ok, st.cycles, st.load_cycles,
                 st.barrier_cycles, st.compute_cycles, st.store_cycles,
                 st.macs, st.global_words + st.shared_words, wall_ms, full_note);
    component_destroy(gpu);
}

static void run_gpu_vecadd_workload(void)
{
    int16_t A[16], B[16], C[16];
    for (int i = 0; i < 16; i++) { A[i] = (int16_t)(i * 3 - 8); B[i] = (int16_t)(10 - i); }
    Component *gpu = gpu4_create("gpu_vec");
    Gpu4KernelStats st;
    int ok = 1;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int it = 0; it < 500; it++) {
        if (gpu4_vector_add(gpu, A, B, C, 16, &st) != 0) ok = 0;
        else for (int i = 0; i < 16; i++)
            if (C[i] != (int16_t)(A[i] + B[i])) ok = 0;
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double wall_ms = elapsed_ms(t0, t1) / 500.0;
    char note[200];
    snprintf(note, sizeof(note),
             "4-lane INT16 vecadd16; global_words=%ld shared_words=%ld barriers=%ld",
             st.global_words, st.shared_words, st.barriers);
    write_result("gpu4_vecadd16", "gpu4", "vecadd16_int16", ok, st.cycles,
                 st.load_cycles, st.barrier_cycles, st.compute_cycles,
                 st.store_cycles, 0, st.global_words + st.shared_words,
                 wall_ms, note);
    component_destroy(gpu);
}

/* TSU native Boltzmann/annealing benchmark: 8-p-bit all-to-all ferromagnet,
 * 64 anneal sweeps (beta 4..64 q4); setup loads 16 J words + 2 h words. */
static void run_tsu_native_workload(void)
{
    Component *tsu = tsu_create("tsu_native");
    for (int i = 0; i < 16; i++) tsu_load_w(tsu, 0x1111);
    tsu_load_a(tsu, 0);
    tsu_load_a(tsu, 0);
    tsu_set_seed(tsu, TSU_DEFAULT_SEED);
    TsuKernelStats st;
    int ok = 1;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int it = 0; it < 200; it++) {
        if (tsu_run(tsu, 64, 4, 64, &st) != 0) ok = 0;
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double wall_ms = elapsed_ms(t0, t1) / 200.0;
    int state = tsu_state(tsu);
    ok = ok && (state == 0 || state == 0xFF) && tsu_energy(tsu) == -32;
    char note[256];
    snprintf(note, sizeof(note),
             "8 p-bits all-to-all J=+1, anneal 64 sweeps beta 4..64 q4; "
             "state=0x%02X energy=%d updates=%ld; p-bit/TSU area/energy "
             "not in VSE proxy", state, tsu_energy(tsu), st.updates);
    write_result("tsu_boltzmann8", "tsu", "boltzmann8_anneal64", ok,
                 st.cycles + 18, 18, 0, st.cycles, 0, 0, 18, wall_ms, note);
    component_destroy(tsu);
}

/* Declared approximate p-bit stochastic matmul mapping (4x4 canonical A/B):
 * 256 sweeps per output element, fixed seed; reports error vs reference. */
static void run_tsu_stochastic_matmul(void)
{
    int8_t A[16], B[16];
    int ref[16];
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 4; k++) {
            A[i * 4 + k] = ohl_bench_nib(OHL_BENCH_A_WORDS[i], k);
            B[i * 4 + k] = ohl_bench_nib(OHL_BENCH_B_WORDS[i], k);
        }
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            int acc = 0;
            for (int k = 0; k < 4; k++)
                acc += (int)A[i * 4 + k] * (int)B[k * 4 + j];
            ref[i * 4 + j] = acc;
        }
    Component *tsu = tsu_create("tsu_smatmul");
    tsu_set_seed(tsu, TSU_DEFAULT_SEED);
    int16_t C[16];
    TsuKernelStats st;
    int ok = 1, err_sum = 0, err_max = 0;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int it = 0; it < 20; it++) {
        if (tsu_stochastic_matmul(tsu, A, B, 4, C, 255, &st) != 0) ok = 0;
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double wall_ms = elapsed_ms(t0, t1) / 20.0;
    for (int i = 0; i < 16; i++) {
        int e = (int)C[i] - ref[i];
        if (e < 0) e = -e;
        err_sum += e;
        if (e > err_max) err_max = e;
    }
    char note[256];
    snprintf(note, sizeof(note),
             "declared approximate p-bit stochastic mapping (255 sweeps, "
             "bipolar bitstreams; not exact GEMM); mean_abs_err=%.2f "
             "max_abs_err=%d vs canonical C", err_sum / 16.0, err_max);
    write_result("tsu_matmul4x4_stochastic", "tsu",
                 "matmul4x4_int4_stochastic", ok, st.cycles,
                 0, 0, st.cycles, 0, 64, 24, wall_ms, note);
    component_destroy(tsu);
}

int main(void)
{
    if (ohl_bench_verify() != 0) {
        fprintf(stderr, "canonical matmul4x4 golden inconsistent\n");
        return 1;
    }
    run_cpu_workload("cpu16_sw", "matmul4x4_int4", 1, 20000);
    run_cpu_workload("cpu16_sw_batch8", "matmul4x4_batch8", 8, 2000);
    run_cpu_workload("cpu16_sw_batch64", "matmul4x4_batch64", 64, 200);

    Component *npu = npu4_create("npu0");
    run_xpu_suite(npu, "npu4");
    component_destroy(npu);

    Component *gpu = gpu4_create("gpu0");
    run_xpu_suite(gpu, "gpu4");
    component_destroy(gpu);

    /* Phase 3 GPU tiled kernels: true 8x8 / 16x16 with K accumulation,
     * shared/global memory + barriers, 4-lane and 8-lane variants. */
    run_gpu_tiled_workload("gpu4", "gpu4_tiled8", "matmul8x8_int4_tiled",
                           8, 4, 50, "4-lane tiled SIMT K-accumulation");
    run_gpu_tiled_workload("gpu4", "gpu4_tiled16", "matmul16x16_int4_tiled",
                           16, 4, 20, "4-lane tiled SIMT K-accumulation");
    run_gpu_tiled_workload("gpu8", "gpu8_tiled8", "matmul8x8_int4_tiled",
                           8, 8, 50, "8-lane tiled SIMT K-accumulation");
    run_gpu_tiled_workload("gpu8", "gpu8_tiled16", "matmul16x16_int4_tiled",
                           16, 8, 20, "8-lane tiled SIMT K-accumulation");
    run_gpu_vecadd_workload();

    /* TSU p-bit native Boltzmann/annealing + declared stochastic matmul map */
    run_tsu_native_workload();
    run_tsu_stochastic_matmul();

    printf("[xpu_bench] wrote cpu16_sw/npu4/gpu4/gpu8/tsu suites (+ batch8/batch64/vecadd)\n");
    return 0;
}
