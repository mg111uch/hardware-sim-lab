#include "test.h"
#include "tiny_accel.h"
#include "tiny_transformer.h"
#include "tiny_transformer_hw.h"
#include <string.h>

static const int REF_TOKENS[TINY_SEQ] = { 1, 5, 3, 7, 2, 0, 4, 6 };

void test_tiny_gpu_hw(void)
{
    TinyModel m;
    tiny_model_init(&m, 0x13579BDFu);
    int32_t glog[TINY_SEQ][TINY_VOCAB], hlog[TINY_SEQ][TINY_VOCAB];
    TinyTokenTrace gtr, htr;
    memset(&gtr, 0, sizeof(gtr));
    memset(&htr, 0, sizeof(htr));
    OHL_EQ(tiny_forward_prefill(&m, REF_TOKENS, TINY_SEQ, glog, &gtr), 0,
           "golden prefill for GPU path");

    TinyTransformerHwStats st;
    OHL_EQ(tiny_transformer_gpu_prefill(&m, REF_TOKENS, TINY_SEQ, hlog,
                                        &htr, &st), 0, "GPU4 full prefill");
    OHL_CHECK(memcmp(glog, hlog, sizeof(glog)) == 0,
              "GPU4 full logits equal golden");
    OHL_CHECK(memcmp(&gtr, &htr, sizeof(gtr)) == 0,
              "GPU4 full trace equals golden");
    OHL_CHECK(st.ok && st.backend == TINY_ACCEL_BACKEND_GPU,
              "GPU4 full stats backend");
    OHL_EQ(st.dma_words, 1408, "GPU4 full DMA words");
    OHL_EQ(st.dma_cycles, 352, "GPU4 full DMA 4-bank burst cycles");
    OHL_EQ(st.gemm_cycles, 8896, "GPU4 4-lane full GEMM cycles");
    OHL_EQ(st.gemm_words, 7424, "GPU4 full GEMM words");
    OHL_EQ(st.fusion_cycles, 2304, "GPU4 full fusion cycles");
    OHL_EQ(st.overlap_cycles, 2560, "GPU4 4-lane overlap cycles");
    OHL_EQ(st.total_cycles, 8992, "GPU4 4-lane full total cycles");
    OHL_EQ(st.macs, 40960, "GPU4 full GEMM MACs");
    OHL_EQ(st.attention_macs, 2304, "GPU4 full attention MACs");
    OHL_EQ(st.sram_reads, 2880, "GPU4 full SRAM reads");
    OHL_EQ(st.sram_writes, 2880, "GPU4 full SRAM writes");

    TinyTransformerHwStats st8;
    memset(&htr, 0, sizeof(htr));
    OHL_EQ(tiny_transformer_gpu_prefill_cfg(&m, REF_TOKENS, TINY_SEQ, hlog,
                                            &htr, &st8, 8, 4), 0,
           "GPU4 8-lane 4-block full prefill");
    OHL_CHECK(memcmp(&gtr, &htr, sizeof(gtr)) == 0,
              "GPU4 8-lane trace equals golden");
    OHL_CHECK(memcmp(glog, hlog, sizeof(glog)) == 0,
              "GPU4 8-lane logits equal golden");
    OHL_EQ(st8.gemm_cycles, 7328, "GPU4 8-lane full GEMM cycles");
    OHL_EQ(st8.overlap_cycles, 1280, "GPU4 8-lane overlap cycles");
    OHL_EQ(st8.total_cycles, 8704, "GPU4 8-lane full total cycles");

    /* Shorter sequence and validation on the GPU path. */
    int32_t glog3[TINY_SEQ][TINY_VOCAB], hlog3[TINY_SEQ][TINY_VOCAB];
    TinyTokenTrace gtr3, htr3;
    memset(&gtr3, 0, sizeof(gtr3));
    memset(&htr3, 0, sizeof(htr3));
    OHL_EQ(tiny_forward_prefill(&m, REF_TOKENS, 3, glog3, &gtr3), 0,
           "golden n=3");
    OHL_EQ(tiny_transformer_gpu_prefill(&m, REF_TOKENS, 3, hlog3, &htr3,
                                        &st), 0, "GPU4 n=3");
    OHL_CHECK(memcmp(glog3, hlog3, sizeof(glog3)) == 0 &&
              memcmp(&gtr3, &htr3, sizeof(gtr3)) == 0,
              "GPU4 n=3 golden parity");
    OHL_EQ(tiny_transformer_gpu_prefill(&m, REF_TOKENS, 0, hlog3, &htr3,
                                        &st), -1, "GPU4 rejects n=0");
    OHL_EQ(tiny_transformer_gpu_prefill_cfg(&m, REF_TOKENS, 2, hlog3, &htr3,
                                            &st, 3, 1), -1,
           "GPU4 rejects bad lanes");

    TinyAccel *acc = tiny_accel_create_backend(TINY_ACCEL_BACKEND_GPU);
    OHL_CHECK(acc != NULL && tiny_accel_backend(acc) == TINY_ACCEL_BACKEND_GPU,
              "TinyAccel GPU backend create");
    OHL_EQ(tiny_accel_gpu_configure(acc, 8, 2), 0, "TinyAccel GPU configure");
    OHL_EQ(tiny_accel_gpu_configure(acc, 9, 1), -1,
           "TinyAccel GPU rejects bad lanes");
    tiny_accel_destroy(acc);
    TinyAccel *nacc = tiny_accel_create();
    OHL_EQ(tiny_accel_gpu_configure(nacc, 4, 1), -1,
           "NPU backend rejects GPU configure");
    tiny_accel_destroy(nacc);
}
