#include "test.h"
#include "cpu16.h"
#include "memory.h"
#include "ohl_api.h"
#include "sram_tiles.h"
#include "tiny_accel.h"
#include "tiny_ops.h"
#include <string.h>

static void test_sram_dma(void)
{
    SramTiles s;
    sram_tiles_init(&s);
    OHL_EQ(sram_tiles_write(&s, 0, 0x1111), 0, "sram write bank0");
    OHL_EQ(sram_tiles_write(&s, 1, 0x2222), 0, "sram write bank1");
    OHL_EQ(sram_tiles_write(&s, 4, 0x3333), 0, "sram write bank0 off1");
    uint16_t w = 0;
    OHL_EQ(sram_tiles_read(&s, 0, &w), 0, "sram read 0");
    OHL_EQ(w, 0x1111, "sram value 0");
    OHL_EQ(s.bank_access[0], 3, "sram bank0 access count");
    OHL_EQ(sram_tiles_read(&s, SRAM_WORDS, &w), -1, "sram OOB read");
    OHL_EQ(sram_tiles_write(&s, SRAM_WORDS, 1), -1, "sram OOB write");
    uint16_t buf[4] = { 1, 2, 3, 4 }, got[4] = { 0 };
    OHL_EQ(sram_tiles_write_block(&s, 20, buf, 4), 0, "sram block write");
    OHL_EQ(sram_tiles_read_block(&s, 20, got, 4), 0, "sram block read");
    OHL_CHECK(memcmp(buf, got, sizeof(buf)) == 0, "sram block roundtrip");
    sram_tiles_clear(&s);
    OHL_EQ(s.writes, 0, "sram clear resets writes");
    OHL_EQ(s.bank_access[0], 0, "sram clear resets bank stats");

    TinyAccel *a = tiny_accel_create();
    OHL_CHECK(a != NULL, "tiny accel create");
    int8_t src8[5] = { -128, 0, 127, -1, 42 };
    int8_t dst8[5] = { 0 };
    OHL_EQ(tiny_accel_pack_i8(a, 10, src8, 5), 3, "pack 5 int8 -> 3 words");
    OHL_EQ(tiny_accel_unpack_i8(a, 10, 5, dst8), 0, "unpack int8");
    OHL_CHECK(memcmp(src8, dst8, 5) == 0, "int8 pack/unpack roundtrip");
    int8_t src4[6] = { 7, -8, 0, -1, 3, 2 };
    int8_t dst4[6] = { 0 };
    OHL_EQ(tiny_accel_pack_i4(a, 20, src4, 6), 2, "pack 6 int4 -> 2 words");
    OHL_EQ(tiny_accel_unpack_i4(a, 20, 6, dst4), 0, "unpack int4");
    OHL_CHECK(memcmp(src4, dst4, 6) == 0, "int4 pack/unpack roundtrip");
    int8_t bad4[1] = { 8 };
    OHL_EQ(tiny_accel_pack_i4(a, 30, bad4, 1), -1, "int4 rejects >7");
    OHL_EQ(tiny_accel_pack_i8(a, SRAM_WORDS, src8, 2), -1, "pack OOB");

    uint16_t disk[OHL_DISK_WORDS];
    memset(disk, 0, sizeof(disk));
    for (int i = 0; i < 4; i++) disk[7 + i] = (uint16_t)(0xA000 + i);
    tiny_accel_clear(a);
    OHL_EQ(tiny_accel_dma_disk_load(a, 40, disk, 7, 4), 0,
           "DMA disk load");
    TinyAccelStats *st = (TinyAccelStats *)tiny_accel_stats(a);
    OHL_EQ(st->dma_ops, 1, "DMA ops count");
    OHL_EQ(st->dma_words, 4, "DMA words count");
    OHL_EQ(st->dma_cycles, 1, "DMA 4-bank burst cycles");
    uint16_t rw = 0;
    OHL_EQ(tiny_accel_sram_read_word(a, 43, &rw), 0, "DMA readback");
    OHL_EQ(rw, 0xA003, "DMA value");
    OHL_EQ(tiny_accel_dma_disk_load(a, 0, disk, OHL_DISK_WORDS - 1, 2), -1,
           "DMA disk OOB rejected");
    tiny_accel_destroy(a);
}

static void test_linear_mlp(void)
{
    TinyAccel *a = tiny_accel_create();
    /* Linear m=3, n=5, k=7 with fused ReLU vs arithmetic reference. */
    enum { M = 3, N = 5, K = 7 };
    int8_t A[M * K], W[K * N], out[M * N], ref[M * N];
    for (int i = 0; i < M * K; i++) A[i] = (int8_t)((i * 31) % 201 - 100);
    for (int i = 0; i < K * N; i++) W[i] = (int8_t)((i * 5) % 16 - 8);
    for (int i = 0; i < M; i++)
        for (int j = 0; j < N; j++) {
            int32_t acc = 0;
            for (int kk = 0; kk < K; kk++)
                acc += (int32_t)A[i * K + kk] * (int32_t)W[kk * N + j];
            int8_t q = tiny_sat8(tiny_q_shift(acc, TINY_LINEAR_SHIFT));
            if (q < 0) q = 0;
            ref[i * N + j] = q;
        }
    tiny_accel_clear(a);
    OHL_EQ(tiny_accel_pack_i8(a, 0, A, M * K), (M * K + 1) / 2,
           "pack linear A");
    OHL_EQ(tiny_accel_pack_i4(a, 32, W, K * N), (K * N + 3) / 4,
           "pack linear W");
    TinyAccelDesc d;
    memset(&d, 0, sizeof(d));
    d.op = TINY_ACCEL_OP_LINEAR;
    d.act = TINY_ACCEL_ACT_RELU;
    d.m = M; d.n = N; d.k = K;
    d.a_addr = 0; d.w_addr = 32; d.out_addr = 100;
    OHL_EQ(tiny_accel_run(a, &d), 0, "linear fused ReLU run");
    OHL_EQ(tiny_accel_unpack_i8(a, 100, M * N, out), 0, "unpack linear out");
    OHL_CHECK(memcmp(out, ref, sizeof(out)) == 0, "linear matches reference");
    const TinyAccelStats *st = tiny_accel_stats(a);
    OHL_CHECK(st && st->ok && st->status == TINY_ACCEL_STATUS_DONE,
              "linear status done");
    OHL_EQ(st->macs, (long)M * N * K, "linear macs");
    OHL_EQ(st->fusion_cycles, M * N, "linear fusion cycles");
    OHL_CHECK(st->gemm_cycles > 0 && st->overlap_cycles > 0,
              "linear double-buffer overlap modeled");
    long total = st->dma_cycles + st->gemm_cycles + st->fusion_cycles -
                 st->overlap_cycles;
    OHL_EQ(st->total_cycles, total, "linear total cycle formula");

    /* MLP ReGLU m=2, n=4, k=3 vs reference, double buffer off. */
    enum { MM = 2, NN = 4, KK = 3 };
    int8_t Am[MM * KK], G[KK * NN], U[KK * NN], D[NN * KK];
    int8_t om[MM * KK], rm[MM * KK], g8[MM * NN], u8[MM * NN], h8[MM * NN];
    for (int i = 0; i < MM * KK; i++) Am[i] = (int8_t)((i * 43) % 180 - 90);
    for (int i = 0; i < KK * NN; i++) {
        G[i] = (int8_t)((i * 7) % 16 - 8);
        U[i] = (int8_t)((i * 3 + 2) % 16 - 8);
    }
    for (int i = 0; i < NN * KK; i++) D[i] = (int8_t)((i * 9 + 1) % 16 - 8);
    for (int i = 0; i < MM; i++)
        for (int j = 0; j < NN; j++) {
            int32_t ag = 0, au = 0;
            for (int kk = 0; kk < KK; kk++) {
                ag += (int32_t)Am[i * KK + kk] * (int32_t)G[kk * NN + j];
                au += (int32_t)Am[i * KK + kk] * (int32_t)U[kk * NN + j];
            }
            g8[i * NN + j] = tiny_sat8(tiny_q_shift(ag, TINY_LINEAR_SHIFT));
            u8[i * NN + j] = tiny_sat8(tiny_q_shift(au, TINY_LINEAR_SHIFT));
        }
    tiny_reglu(g8, u8, MM * NN, h8);
    for (int i = 0; i < MM; i++)
        for (int j = 0; j < KK; j++) {
            int32_t ad = 0;
            for (int kk = 0; kk < NN; kk++)
                ad += (int32_t)h8[i * NN + kk] * (int32_t)D[kk * KK + j];
            rm[i * KK + j] =
                tiny_sat8(tiny_q_shift(ad, TINY_LINEAR_SHIFT));
        }
    tiny_accel_clear(a);
    tiny_accel_set_double_buffer(a, 1);
    OHL_EQ(tiny_accel_pack_i8(a, 0, Am, MM * KK), (MM * KK + 1) / 2,
           "pack MLP A");
    OHL_EQ(tiny_accel_pack_i4(a, 20, G, KK * NN), (KK * NN + 3) / 4,
           "pack MLP gate");
    OHL_EQ(tiny_accel_pack_i4(a, 40, U, KK * NN), (KK * NN + 3) / 4,
           "pack MLP up");
    OHL_EQ(tiny_accel_pack_i4(a, 60, D, NN * KK), (NN * KK + 3) / 4,
           "pack MLP down");
    memset(&d, 0, sizeof(d));
    d.op = TINY_ACCEL_OP_MLP_REGLU;
    d.act = TINY_ACCEL_ACT_REGLU;
    d.m = MM; d.n = NN; d.k = KK;
    d.a_addr = 0; d.w_addr = 20; d.w2_addr = 40; d.w3_addr = 60;
    d.out_addr = 100;
    OHL_EQ(tiny_accel_run(a, &d), 0, "MLP ReGLU run");
    OHL_EQ(tiny_accel_unpack_i8(a, 100, MM * KK, om), 0, "unpack MLP out");
    OHL_CHECK(memcmp(om, rm, sizeof(om)) == 0, "MLP matches reference");
    st = tiny_accel_stats(a);
    OHL_EQ(st->macs, 3L * MM * NN * KK, "MLP macs");
    OHL_EQ(st->fusion_cycles, 2 * MM * NN + MM * KK, "MLP fusion cycles");
    long ov1 = st->overlap_cycles;
    OHL_CHECK(ov1 > 0, "MLP overlap with double buffer");
    const TinyAccelDesc saved = d;

    /* Same descriptor, double buffer disabled -> no overlap cycles. */
    tiny_accel_clear(a);
    tiny_accel_set_double_buffer(a, 0);
    OHL_EQ(tiny_accel_pack_i8(a, 0, Am, MM * KK), (MM * KK + 1) / 2,
           "repack A");
    OHL_EQ(tiny_accel_pack_i4(a, 20, G, KK * NN), (KK * NN + 3) / 4,
           "repack G");
    OHL_EQ(tiny_accel_pack_i4(a, 40, U, KK * NN), (KK * NN + 3) / 4,
           "repack U");
    OHL_EQ(tiny_accel_pack_i4(a, 60, D, NN * KK), (NN * KK + 3) / 4,
           "repack D");
    OHL_EQ(tiny_accel_set_desc(a, &saved), 0, "set desc");
    OHL_EQ(tiny_accel_status(a), TINY_ACCEL_STATUS_IDLE, "desc status idle");
    OHL_EQ(tiny_accel_run_desc(a), 0, "run stored desc");
    OHL_EQ(tiny_accel_status(a), TINY_ACCEL_STATUS_DONE, "status done");
    OHL_EQ(tiny_accel_stats(a)->overlap_cycles, 0,
           "double-buffer disabled overlap 0");

    /* Validation failures set error status. */
    d.k = 0;
    OHL_EQ(tiny_accel_run(a, &d), -1, "reject k=0");
    OHL_EQ(tiny_accel_status(a), TINY_ACCEL_STATUS_ERROR, "error status");
    d.k = KK;
    d.act = TINY_ACCEL_ACT_NONE;
    OHL_EQ(tiny_accel_run(a, &d), -1, "MLP rejects non-ReGLU act");
    d.act = TINY_ACCEL_ACT_REGLU;
    d.out_addr = (uint16_t)(SRAM_WORDS - 1);
    OHL_EQ(tiny_accel_run(a, &d), -1, "reject output OOB");
    tiny_accel_destroy(a);
}

static void test_demo_and_cpu_screen(void)
{
    TinyAccel *a = tiny_accel_create();
    int8_t out[TINY_ACCEL_DEMO_OUT] = { 0 };
    TinyAccelStats st;
    OHL_EQ(tiny_accel_demo_run(a, out, &st), 0, "demo run");
    OHL_CHECK(st.ok && st.status == TINY_ACCEL_STATUS_DONE, "demo ok");
    OHL_EQ(out[0], 11, "demo out0");
    OHL_EQ(out[1], 15, "demo out1");
    OHL_EQ(out[2], 13, "demo out2");
    OHL_EQ(out[3], 11, "demo out3");
    OHL_EQ(st.macs, 96, "demo macs");
    OHL_EQ(st.dma_words, 26, "demo DMA words");
    OHL_EQ(st.dma_cycles, 7, "demo DMA burst cycles");
    OHL_EQ(st.gemm_cycles, 82, "demo GEMM cycles");
    OHL_EQ(st.fusion_cycles, 20, "demo fusion cycles");
    OHL_EQ(st.overlap_cycles, 6, "demo overlap cycles");
    OHL_EQ(st.total_cycles, 103, "demo total cycles");
    tiny_accel_destroy(a);

    Component *cpu = cpu16_create("cpu_tiny");
    OHL_CHECK(cpu != NULL, "CPU16 for tiny descriptor path");
    OHL_EQ(cpu16_boot_embedded(cpu), 0, "boot embedded disk for tiny dma");
    uint16_t diskw = 0, rw = 0;
    OHL_EQ(cpu16_disk_word(cpu, 3, &diskw), 0, "read disk word");
    OHL_EQ(cpu16_tiny_dma_disk(cpu, 300, 3, 1), 0, "CPU tiny disk DMA");
    OHL_EQ(cpu16_tiny_sram_read(cpu, 300, &rw), 0, "CPU tiny SRAM read");
    OHL_EQ(rw, diskw, "CPU tiny DMA readback");

    /* Linear 1x2x4 descriptor through CPU16 register/status path. */
    OHL_EQ(cpu16_tiny_sram_write(cpu, 0, 0xE040), 0, "write A word0");
    OHL_EQ(cpu16_tiny_sram_write(cpu, 1, 0x4060), 0, "write A word1");
    OHL_EQ(cpu16_tiny_sram_write(cpu, 2, 0x11F2), 0, "write W word0");
    OHL_EQ(cpu16_tiny_sram_write(cpu, 3, 0x013E), 0, "write W word1");
    TinyAccelDesc d;
    memset(&d, 0, sizeof(d));
    d.op = TINY_ACCEL_OP_LINEAR;
    d.act = TINY_ACCEL_ACT_RELU;
    d.m = 1; d.n = 2; d.k = 4;
    d.a_addr = 0; d.w_addr = 2; d.out_addr = 4;
    OHL_EQ(cpu16_tiny_set_desc(cpu, &d), 0, "CPU set tiny desc");
    OHL_EQ(cpu16_tiny_run_desc(cpu), 0, "CPU run tiny desc");
    OHL_EQ(cpu16_tiny_status(cpu), TINY_ACCEL_STATUS_DONE, "CPU tiny done");
    OHL_EQ(cpu16_tiny_sram_read(cpu, 4, &rw), 0, "CPU read tiny out");
    OHL_EQ(rw, 0x0300, "CPU tiny linear out word");
    OHL_CHECK(cpu16_tiny_stats(cpu) != NULL &&
              cpu16_tiny_stats(cpu)->macs == 8, "CPU tiny stats");
    component_destroy(cpu);

    /* Guest `tiny` command prints accelerator output on SCREEN16. */
    int cid = ohl_circuit_create();
    OHL_EQ(ohl_demo_load(cid, "cpu16_xpus"), OHL_OK,
           "load CPU+SCREEN circuit for tiny");
    int scpu = ohl_find_component(cid, "cpu16");
    int sscr = ohl_find_component(cid, "screen");
    OHL_EQ(ohl_cpu16_boot_embedded(scpu), OHL_OK, "boot guest OS");
    OHL_EQ(ohl_cpu16_set_stdin(scpu, "tiny\nexit\n"), OHL_OK, "stdin tiny");
    OHL_EQ(ohl_cpu16_step(scpu, 2000), OHL_OK, "run tiny guest command");
    char text[8192];
    int len = ohl_screen_text(sscr, text, (int)sizeof(text));
    OHL_CHECK(len > 0 && strstr(text, "TINY ACCEL OK") != NULL,
              "tiny screen status line");
    OHL_CHECK(strstr(text, "OUT: 11 15 13 11") != NULL,
              "tiny screen output line");
    OHL_CHECK(strstr(text, "TINY LAYER OK: L2 S8") != NULL,
              "tiny transformer layer status line");
    OHL_CHECK(strstr(text, "L0 OUT: -63 60 -127 -76") != NULL,
              "tiny transformer layer0 out");
    OHL_CHECK(strstr(text, "L1 OUT: -62 59 -128 -73") != NULL,
              "tiny transformer layer1 out");
    OHL_CHECK(strstr(text, "ARGMAX: 6 1196") != NULL,
              "tiny transformer argmax logit");
    OHL_EQ(ohl_circuit_destroy(cid), OHL_OK, "destroy tiny screen circuit");
}

void test_tiny_accel(void)
{
    test_sram_dma();
    test_linear_mlp();
    test_demo_and_cpu_screen();
}
