#include "test.h"
#include "gpu4.h"
#include <string.h>

static int8_t val(int i, int j, int seed)
{
    return (int8_t)(((i * 7 + j * 3 + seed) % 15) - 7);
}

static void ref_tiled(const int8_t *A, const int8_t *B, int n, int *C)
{
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            int acc = 0;
            for (int k = 0; k < n; k++) acc += (int)A[i * n + k] * B[k * n + j];
            C[i * n + j] = acc;
        }
}

void test_gpu_tiled(void)
{
    Component *gpu = gpu4_create("gpu_t");
    OHL_EQ(gpu4_lanes(gpu), 4, "GPU4 default lanes");
    OHL_EQ(gpu4_set_lanes(gpu, 3), -1, "GPU4 rejects invalid lane count");
    int8_t A[256], B[256];
    int16_t C[256];
    int ref[256];
    Gpu4KernelStats st;
    const int dims[3] = { 4, 8, 16 };
    for (int di = 0; di < 3; di++) {
        int n = dims[di];
        for (int i = 0; i < n * n; i++) {
            A[i] = val(i, 0, 1 + di);
            B[i] = val(0, i, 2 + di);
        }
        ref_tiled(A, B, n, ref);
        OHL_EQ(gpu4_set_lanes(gpu, 4), 0, "GPU4 set 4 lanes");
        OHL_EQ(gpu4_tiled_matmul(gpu, A, B, n, C, &st), 0, "GPU4 tiled matmul");
        int ok = (st.ok == 1 && st.macs == (long)n * n * n &&
                  st.n == n && st.lanes == 4);
        for (int i = 0; i < n * n; i++) if (C[i] != ref[i]) ok = 0;
        OHL_CHECK(ok, "GPU4 tiled %dx%d matches reference", n, n);
        long nt = n / 4;
        long tiles = nt * nt * nt;
        long exp_cycles = tiles * 13 + nt * nt * 4;
        OHL_EQ(st.cycles, exp_cycles, "GPU4 tiled 4-lane cycle formula");
        OHL_EQ(st.barriers, tiles, "GPU4 tiled barrier count");
        OHL_EQ(st.global_words, tiles * 8 + nt * nt * 16,
               "GPU4 tiled global words");
        OHL_EQ(st.shared_words, tiles * 28, "GPU4 tiled shared words");

        OHL_EQ(gpu4_set_lanes(gpu, 8), 0, "GPU4 set 8 lanes");
        OHL_EQ(gpu4_tiled_matmul(gpu, A, B, n, C, &st), 0,
               "GPU4 8-lane tiled matmul");
        ok = (st.lanes == 8 && st.macs == (long)n * n * n);
        for (int i = 0; i < n * n; i++) if (C[i] != ref[i]) ok = 0;
        OHL_CHECK(ok, "GPU4 8-lane tiled %dx%d matches reference", n, n);
        long exp8 = tiles * 11 + nt * nt * 2;
        OHL_EQ(st.cycles, exp8, "GPU4 tiled 8-lane cycle formula");
    }
    OHL_EQ(gpu4_tiled_matmul(gpu, A, B, 5, C, &st), -1,
           "GPU4 tiled rejects non-multiple dim");
    OHL_EQ(gpu4_tiled_matmul(gpu, A, B, 20, C, &st), -1,
           "GPU4 tiled rejects oversize dim");

    /* shared-memory + lane peek after a 4x4 tiled run */
    OHL_EQ(gpu4_set_lanes(gpu, 4), 0, "GPU4 reset to 4 lanes");
    for (int i = 0; i < 16; i++) { A[i] = val(i, 1, 3); B[i] = val(1, i, 4); }
    OHL_EQ(gpu4_tiled_matmul(gpu, A, B, 4, C, &st), 0, "GPU4 peek run");
    OHL_EQ(gpu4_shared_peek(gpu, 0, 0, 0), A[0], "shared A peek");
    OHL_EQ(gpu4_shared_peek(gpu, 1, 0, 0), B[0], "shared B peek");
    OHL_CHECK(gpu4_lane_peek(gpu, 0) != 0 || C[0] == 0, "lane peek accessible");
    OHL_CHECK(gpu4_kernel_stats(gpu) != NULL && gpu4_kernel_stats(gpu)->macs == 64,
              "last kernel stats stored");

    /* vector add kernel (shared staging + barrier) */
    int16_t va[16], vb[16], vc[16];
    for (int i = 0; i < 16; i++) { va[i] = (int16_t)(i * 3 - 8); vb[i] = (int16_t)(10 - i); }
    OHL_EQ(gpu4_vector_add(gpu, va, vb, vc, 13, &st), 0, "GPU4 vector add");
    int vok = 1;
    for (int i = 0; i < 13; i++) if (vc[i] != (int16_t)(va[i] + vb[i])) vok = 0;
    OHL_CHECK(vok && st.ok && st.global_words == 3L * 13 && st.barriers == 1,
              "GPU4 vector add result/stats");
    OHL_EQ(st.cycles, 4 * ((13 + st.lanes - 1) / st.lanes) + 1,
           "GPU4 vector add cycle formula");
    OHL_EQ(gpu4_vector_add(gpu, va, vb, vc, 0, &st), -1,
           "GPU4 vector add rejects n=0");

    /* Thread blocks: grid partitions output tiles / vecadd chunks, one
     * barrier per block, sequential waves on a single SIMT engine. */
    OHL_EQ(gpu4_thread_blocks(gpu), 1, "GPU4 default thread blocks");
    OHL_EQ(gpu4_set_thread_blocks(gpu, 0), -1, "GPU4 rejects 0 blocks");
    OHL_EQ(gpu4_set_thread_blocks(gpu, 9), -1, "GPU4 rejects >max blocks");
    OHL_EQ(gpu4_set_thread_blocks(gpu, 2), 0, "GPU4 set 2 thread blocks");
    OHL_EQ(gpu4_set_thread_blocks(gpu, 4), 0, "GPU4 set 4 thread blocks");
    for (int i = 0; i < 64; i++) {
        A[i] = val(i, 0, 5);
        B[i] = val(0, i, 6);
    }
    ref_tiled(A, B, 8, ref);
    OHL_EQ(gpu4_set_lanes(gpu, 4), 0, "GPU4 4 lanes for blocks");
    OHL_EQ(gpu4_tiled_matmul(gpu, A, B, 8, C, &st), 0,
           "GPU4 4-block tiled matmul");
    vok = 1;
    for (int i = 0; i < 64; i++) if (C[i] != ref[i]) vok = 0;
    OHL_CHECK(vok && st.thread_blocks == 4 && st.block_waves == 4 &&
              st.block_dim == 4 && st.cycles == 120,
              "GPU4 4-block tiled correctness/cycles");
    OHL_EQ(st.barriers, 8, "GPU4 4-block barrier total");

    OHL_EQ(gpu4_set_thread_blocks(gpu, 2), 0, "GPU4 2 blocks vecadd");
    int16_t va2[13], vb2[13], vc2[13];
    for (int i = 0; i < 13; i++) { va2[i] = (int16_t)i; vb2[i] = (int16_t)(i * 2); }
    OHL_EQ(gpu4_vector_add(gpu, va2, vb2, vc2, 13, &st), 0,
           "GPU4 2-block vector add");
    vok = 1;
    for (int i = 0; i < 13; i++)
        if (vc2[i] != (int16_t)(va2[i] + vb2[i])) vok = 0;
    OHL_CHECK(vok && st.thread_blocks == 2 && st.block_waves == 2 &&
              st.barriers == 2 && st.cycles == 18,
              "GPU4 2-block vecadd correctness/stats");
    OHL_EQ(gpu4_set_thread_blocks(gpu, 1), 0, "GPU4 reset 1 thread block");

    /* 8-lane bus path: synchronous 4x4 uses 2 cycles */
    Component *g8 = gpu4_create("gpu8_bus");
    OHL_EQ(gpu4_set_lanes(g8, 8), 0, "GPU4 bus 8 lanes");
    OHL_EQ(gpu4_lanes(g8), 8, "GPU4 bus lanes readback");
    for (int r = 0; r < 4; r++) {
        uint16_t aw = 0, bw = 0;
        for (int k = 0; k < 4; k++) {
            int8_t a = (int8_t)((r + k) % 3 - 1);
            int8_t b = (int8_t)((k * 2 + r) % 3 - 1);
            aw |= (uint16_t)(((uint8_t)a & 0xFu) << (k * 4));
            bw |= (uint16_t)(((uint8_t)b & 0xFu) << (k * 4));
        }
        gpu4_load_w(g8, bw);
        gpu4_load_a(g8, aw);
    }
    gpu4_exec(g8);
    OHL_EQ(gpu4_done(g8), 1, "GPU4 8-lane bus done");
    OHL_EQ(gpu4_matmul_cycles(g8), 2, "GPU4 8-lane bus 2 cycles");
    component_destroy(g8);
    component_destroy(gpu);
}
