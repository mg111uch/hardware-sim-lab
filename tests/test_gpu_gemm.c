#include "test.h"
#include "gpu4.h"
#include <string.h>

static int8_t a_val(int i, int j, int seed)
{
    return (int8_t)(((i * 37 + j * 17 + seed * 29) % 201) - 100);
}

static int8_t b_val(int i, int j, int seed)
{
    return (int8_t)(((i * 11 + j * 5 + seed * 7) % 16) - 8);
}

static int run_gpu_case(Component *gpu, int m, int n, int k, int seed,
                        Gpu4GemmStats *out)
{
    int8_t A[64 * 64], B[64 * 64];
    int32_t C[64 * 64], R[64 * 64];
    for (int i = 0; i < m * k; i++) A[i] = a_val(i, 0, seed);
    for (int i = 0; i < k * n; i++) B[i] = b_val(0, i, seed);
    for (int i = 0; i < m; i++)
        for (int j = 0; j < n; j++) {
            int32_t acc = 0;
            for (int kk = 0; kk < k; kk++)
                acc += (int32_t)A[i * k + kk] * B[kk * n + j];
            R[i * n + j] = acc;
        }
    Gpu4GemmStats st;
    if (gpu4_tiled_gemm(gpu, A, B, m, n, k, C, &st) != 0) return 0;
    if (!st.ok || st.m != m || st.n != n || st.k != k) return 0;
    for (int i = 0; i < m * n; i++)
        if (C[i] != R[i]) return 0;
    if (out) *out = st;
    return 1;
}

void test_gpu_gemm(void)
{
    Component *gpu = gpu4_create("gpu_gemm");
    OHL_CHECK(gpu != NULL, "GPU4 GEMM component created");
    static const int dims[][3] = {
        { 4, 4, 4 }, { 8, 16, 16 }, { 8, 32, 16 },
        { 8, 16, 32 }, { 3, 7, 5 }
    };
    int nd = (int)(sizeof(dims) / sizeof(dims[0]));
    for (int d = 0; d < nd; d++)
        OHL_CHECK(run_gpu_case(gpu, dims[d][0], dims[d][1], dims[d][2],
                               d + 1, NULL),
                  "GPU4 GEMM %dx%dx%d matches reference",
                  dims[d][0], dims[d][1], dims[d][2]);

    OHL_EQ(gpu4_set_lanes(gpu, 4), 0, "GPU4 GEMM 4 lanes");
    Gpu4GemmStats st4;
    OHL_CHECK(run_gpu_case(gpu, 8, 16, 16, 1, &st4), "GPU4 8x16x16 4-lane");
    OHL_EQ(st4.macs, 2048, "GPU4 GEMM macs");
    OHL_EQ(st4.load_cycles, 256, "GPU4 GEMM load cycles");
    OHL_EQ(st4.barrier_cycles, 32, "GPU4 GEMM barrier cycles");
    OHL_EQ(st4.compute_cycles, 128, "GPU4 GEMM 4-lane compute cycles");
    OHL_EQ(st4.store_cycles, 32, "GPU4 GEMM 4-lane store cycles");
    OHL_EQ(st4.cycles, 448, "GPU4 GEMM 4-lane total cycles");
    OHL_EQ(st4.global_words, 384, "GPU4 GEMM global words");
    OHL_EQ(st4.thread_blocks, 1, "GPU4 GEMM default 1 block");

    OHL_EQ(gpu4_set_lanes(gpu, 8), 0, "GPU4 GEMM 8 lanes");
    Gpu4GemmStats st8;
    OHL_CHECK(run_gpu_case(gpu, 8, 16, 16, 1, &st8), "GPU4 8x16x16 8-lane");
    OHL_EQ(st8.compute_cycles, 64, "GPU4 GEMM 8-lane compute cycles");
    OHL_EQ(st8.store_cycles, 16, "GPU4 GEMM 8-lane store cycles");
    OHL_EQ(st8.cycles, 368, "GPU4 GEMM 8-lane total cycles");

    OHL_EQ(gpu4_set_thread_blocks(gpu, 4), 0, "GPU4 GEMM set 4 blocks");
    Gpu4GemmStats stb;
    OHL_CHECK(run_gpu_case(gpu, 8, 16, 16, 1, &stb), "GPU4 4-block GEMM");
    OHL_EQ(stb.thread_blocks, 4, "GPU4 GEMM block count");
    OHL_EQ(stb.block_waves, 4, "GPU4 GEMM block waves");
    OHL_EQ(stb.cycles, 368, "GPU4 GEMM block cycles unchanged");
    OHL_EQ(gpu4_set_thread_blocks(gpu, 1), 0, "GPU4 GEMM reset block");

    OHL_EQ(gpu4_set_lanes(gpu, 4), 0, "GPU4 GEMM reset lanes");
    Gpu4GemmStats pst;
    OHL_CHECK(run_gpu_case(gpu, 3, 7, 5, 2, &pst), "GPU4 partial GEMM");
    OHL_EQ(pst.load_cycles, 22, "GPU4 partial load cycles");
    OHL_EQ(pst.barrier_cycles, 4, "GPU4 partial barrier cycles");
    OHL_EQ(pst.compute_cycles, 12, "GPU4 partial compute cycles");
    OHL_EQ(pst.store_cycles, 6, "GPU4 partial store cycles");
    OHL_EQ(pst.cycles, 44, "GPU4 partial total cycles");
    OHL_EQ(pst.macs, 105, "GPU4 partial macs");
    OHL_EQ(pst.global_words, 43, "GPU4 partial global words");

    int8_t A4[4] = { 1, 2, 3, 4 }, B4[3] = { 1, 2, 3 };
    int32_t C4[4];
    OHL_EQ(gpu4_tiled_gemm(gpu, A4, B4, 0, 1, 1, C4, &pst), -1,
           "GPU4 GEMM rejects m=0");
    OHL_EQ(gpu4_tiled_gemm(gpu, A4, B4, 1, 1, 1, C4, NULL), 0,
           "GPU4 GEMM accepts NULL stats");
    component_destroy(gpu);
}
