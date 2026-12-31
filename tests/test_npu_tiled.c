#include "test.h"
#include "npu4.h"
#include <string.h>

static int8_t act_val(int i, int j, int seed)
{
    return (int8_t)(((i * 37 + j * 17 + seed * 29) % 255) - 127);
}

static int8_t wt_val(int i, int j, int seed)
{
    return (int8_t)(((i * 11 + j * 5 + seed * 7) % 16) - 8);
}

static void ref_gemm(const int8_t *A, const int8_t *B, int m, int n, int k,
                     int32_t *C)
{
    for (int i = 0; i < m; i++)
        for (int j = 0; j < n; j++) {
            int32_t acc = 0;
            for (int kk = 0; kk < k; kk++)
                acc += (int32_t)A[i * k + kk] * (int32_t)B[kk * n + j];
            C[i * n + j] = acc;
        }
}

static int run_case(Component *npu, int m, int n, int k, int seed)
{
    int8_t A[64 * 64], B[64 * 64];
    int32_t C[64 * 64], R[64 * 64];
    for (int i = 0; i < m * k; i++) A[i] = act_val(i, 0, seed);
    for (int i = 0; i < k * n; i++) B[i] = wt_val(0, i, seed);
    ref_gemm(A, B, m, n, k, R);
    Npu4GemmStats st;
    memset(&st, 0, sizeof(st));
    if (npu4_tiled_matmul(npu, A, B, m, n, k, C, &st) != 0) return 0;
    if (!st.ok || st.m != m || st.n != n || st.k != k) return 0;
    if (st.accum_bits != 32 || st.tile_dim != 4) return 0;
    for (int i = 0; i < m * n; i++)
        if (C[i] != R[i]) return 0;
    return 1;
}

void test_npu_tiled(void)
{
    Component *npu = npu4_create("npu_tiled");
    OHL_CHECK(npu != NULL, "NPU tiled component created");

    /* Packed INT4 row helper (4 nibbles per word, low nibble first). */
    int8_t row[5] = { 1, -1, 7, -8, 3 };
    uint16_t words[2] = { 0, 0 };
    int8_t back[5] = { 0 };
    OHL_EQ(npu4_pack_i4_row(row, 5, words), 2, "pack 5 INT4 -> 2 words");
    OHL_CHECK(words[0] == 0x87F1u, "pack low word: %04x", words[0]);
    OHL_CHECK(words[1] == 0x0003u, "pack high word: %04x", words[1]);
    OHL_EQ(npu4_unpack_i4_row(words, 5, back), 0, "unpack INT4 row");
    OHL_CHECK(memcmp(row, back, 5) == 0, "pack/unpack roundtrip");
    int8_t bad[2] = { 8, 0 };
    OHL_EQ(npu4_pack_i4_row(bad, 2, words), -1, "pack rejects >7");
    OHL_EQ(npu4_pack_i4_row(row, 0, words), -1, "pack rejects n=0");

    /* Arbitrary dims including partial tiles; A is INT8, B is INT4. */
    static const int dims[][3] = {
        { 4, 4, 4 }, { 8, 8, 8 }, { 1, 5, 3 }, { 3, 7, 5 }, { 8, 16, 32 }
    };
    int nd = (int)(sizeof(dims) / sizeof(dims[0]));
    for (int d = 0; d < nd; d++) {
        int m = dims[d][0], n = dims[d][1], k = dims[d][2];
        OHL_CHECK(run_case(npu, m, n, k, d + 1),
                  "NPU tiled %dx%dx%d matches reference", m, n, k);
    }

    /* Exact full-tile 4x4x4 stats. */
    int8_t A4[16], B4[16];
    int32_t C4[16];
    for (int i = 0; i < 16; i++) {
        A4[i] = act_val(i, 0, 1);
        B4[i] = wt_val(0, i, 1);
    }
    Npu4GemmStats st;
    OHL_EQ(npu4_tiled_matmul(npu, A4, B4, 4, 4, 4, C4, &st), 0,
           "4x4x4 tiled");
    OHL_EQ(st.tiles_m, 1, "4x4x4 tiles_m");
    OHL_EQ(st.tiles_n, 1, "4x4x4 tiles_n");
    OHL_EQ(st.tiles_k, 1, "4x4x4 tiles_k");
    OHL_EQ(st.macs, 64, "4x4x4 macs");
    OHL_EQ(st.load_cycles, 12, "4x4x4 load cycles (A 8 + B 4)");
    OHL_EQ(st.barrier_cycles, 1, "4x4x4 barrier cycles");
    OHL_EQ(st.compute_cycles, 4, "4x4x4 compute cycles");
    OHL_EQ(st.store_cycles, 32, "4x4x4 store cycles (16 int32=32 words)");
    OHL_EQ(st.cycles, 49, "4x4x4 total cycles");
    OHL_EQ(st.global_words, 44, "4x4x4 global words");
    OHL_EQ(st.barriers, 1, "4x4x4 barriers");
    const Npu4GemmStats *stored = npu4_gemm_stats(npu);
    OHL_CHECK(stored != NULL && stored->cycles == 49 &&
              stored->macs == 64 && stored->ok, "stored GEMM stats");

    /* Partial-tile stats: M=1, N=5, K=3. */
    for (int i = 0; i < 3; i++) { A4[i] = (int8_t)(i + 1); }
    for (int i = 0; i < 15; i++) { B4[i] = (int8_t)((i % 7) - 3); }
    OHL_EQ(npu4_tiled_matmul(npu, A4, B4, 1, 5, 3, C4, &st), 0,
           "partial 1x5x3 tiled");
    OHL_EQ(st.tiles_m, 1, "partial tiles_m");
    OHL_EQ(st.tiles_n, 2, "partial tiles_n");
    OHL_EQ(st.tiles_k, 1, "partial tiles_k");
    OHL_EQ(st.macs, 15, "partial macs");
    OHL_EQ(st.load_cycles, 8, "partial load cycles (K-slice staging)");
    OHL_EQ(st.barrier_cycles, 1, "partial barrier cycles");
    OHL_EQ(st.compute_cycles, 2, "partial compute cycles");
    OHL_EQ(st.store_cycles, 10, "partial store cycles");
    OHL_EQ(st.cycles, 21, "partial total cycles");
    OHL_EQ(st.global_words, 18, "partial global words");

    /* Rectangular K accumulation: 8x16x32. */
    OHL_EQ(run_case(npu, 8, 16, 32, 9), 1, "8x16x32 tiled");
    stored = npu4_gemm_stats(npu);
    OHL_EQ(stored->tiles_m, 2, "8x16x32 tiles_m");
    OHL_EQ(stored->tiles_n, 4, "8x16x32 tiles_n");
    OHL_EQ(stored->tiles_k, 8, "8x16x32 tiles_k");
    OHL_EQ(stored->macs, 4096, "8x16x32 macs");
    OHL_EQ(stored->load_cycles, 256, "8x16x32 load cycles (K-slice reuse)");
    OHL_EQ(stored->barrier_cycles, 8, "8x16x32 barrier cycles");
    OHL_EQ(stored->compute_cycles, 256, "8x16x32 compute cycles");
    OHL_EQ(stored->store_cycles, 256, "8x16x32 store cycles");
    OHL_EQ(stored->cycles, 776, "8x16x32 total cycles");
    OHL_EQ(stored->global_words, 512, "8x16x32 global words");

    /* Stats pointer optional; validation errors leave C untouched. */
    OHL_EQ(npu4_tiled_matmul(npu, A4, B4, 1, 5, 3, C4, NULL), 0,
           "tiled accepts NULL stats");
    int8_t Bbad[3] = { 1, 8, -1 };
    int32_t sentinel[4] = { 111, 222, 333, 444 };
    int32_t Cin[4] = { 111, 222, 333, 444 };
    OHL_EQ(npu4_tiled_matmul(npu, A4, Bbad, 1, 1, 3, Cin, &st), -1,
           "reject non-INT4 weight");
    OHL_CHECK(memcmp(Cin, sentinel, sizeof(Cin)) == 0,
              "invalid weights do not write C");
    OHL_EQ(npu4_tiled_matmul(npu, A4, B4, 0, 1, 1, Cin, &st), -1,
           "reject m=0");
    OHL_EQ(npu4_tiled_matmul(npu, A4, B4, 1, 1, NPU4_MAX_DIM + 1, Cin, &st),
           -1, "reject oversize k");

    component_destroy(npu);
}
