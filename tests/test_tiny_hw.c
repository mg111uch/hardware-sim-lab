#include "test.h"
#include "tiny_transformer.h"
#include "tiny_transformer_hw.h"
#include <string.h>

static const int REF_TOKENS[TINY_SEQ] = { 1, 5, 3, 7, 2, 0, 4, 6 };

void test_tiny_hw(void)
{
    TinyModel m;
    tiny_model_init(&m, 0x13579BDFu);
    int32_t glog[TINY_SEQ][TINY_VOCAB], hlog[TINY_SEQ][TINY_VOCAB];
    TinyTokenTrace gtr, htr;
    memset(&gtr, 0, sizeof(gtr));
    memset(&htr, 0, sizeof(htr));
    OHL_EQ(tiny_forward_prefill(&m, REF_TOKENS, TINY_SEQ, glog, &gtr), 0,
           "golden prefill");
    TinyTransformerHwStats st;
    OHL_EQ(tiny_transformer_hw_prefill(&m, REF_TOKENS, TINY_SEQ, hlog,
                                       &htr, &st), 0, "hardware prefill");
    OHL_CHECK(st.ok && st.layers == TINY_LAYERS && st.seq == TINY_SEQ,
              "hardware stats header");
    OHL_CHECK(memcmp(glog, hlog, sizeof(glog)) == 0,
              "hardware logits equal golden");
    OHL_CHECK(memcmp(&gtr, &htr, sizeof(gtr)) == 0,
              "hardware trace equals golden");
    OHL_EQ(st.dma_words, 1408, "hardware DMA weight words");
    OHL_EQ(st.dma_cycles, 352, "hardware 4-bank DMA burst cycles");
    OHL_EQ(st.macs, 40960, "hardware NPU GEMM MACs");
    OHL_EQ(st.attention_macs, 2304, "hardware causal attention MACs");
    OHL_EQ(st.gemm_cycles, 9536, "batched hardware GEMM cycles");
    OHL_EQ(st.gemm_words, 6912, "batched hardware GEMM bus words");
    OHL_EQ(st.sram_reads, 2880, "batched hardware SRAM reads");
    OHL_EQ(st.sram_writes, 2880, "batched hardware SRAM writes");
    OHL_EQ(st.total_cycles, 9888, "batched hardware total cycles");
    OHL_CHECK(st.gemm_cycles > 0 && st.fusion_cycles > 0 &&
              st.overlap_cycles > 0, "hardware cycle fields populated");
    long total = st.dma_cycles + st.gemm_cycles + st.fusion_cycles -
                 st.overlap_cycles;
    OHL_EQ(st.total_cycles, total, "hardware total cycle formula");

    /* Shorter sequence still matches golden, proving no fixed seq8-only path. */
    int32_t glog3[TINY_SEQ][TINY_VOCAB], hlog3[TINY_SEQ][TINY_VOCAB];
    TinyTokenTrace gtr3, htr3;
    memset(&gtr3, 0, sizeof(gtr3));
    memset(&htr3, 0, sizeof(htr3));
    OHL_EQ(tiny_forward_prefill(&m, REF_TOKENS, 3, glog3, &gtr3), 0,
           "golden prefill n=3");
    OHL_EQ(tiny_transformer_hw_prefill(&m, REF_TOKENS, 3, hlog3, &htr3,
                                       &st), 0, "hardware prefill n=3");
    OHL_CHECK(memcmp(glog3, hlog3, sizeof(glog3)) == 0,
              "hardware n=3 logits equal golden");
    OHL_CHECK(memcmp(&gtr3, &htr3, sizeof(gtr3)) == 0,
              "hardware n=3 trace equals golden");

    OHL_EQ(tiny_transformer_hw_prefill(&m, REF_TOKENS, 0, hlog3, &htr3,
                                       &st), -1, "hardware rejects n=0");
    OHL_EQ(tiny_transformer_hw_prefill(&m, REF_TOKENS, TINY_SEQ + 1,
                                       hlog3, &htr3, &st), -1,
           "hardware rejects oversize n");
    int badtok[TINY_SEQ] = { 1, 99 };
    OHL_EQ(tiny_transformer_hw_prefill(&m, badtok, 2, hlog3, &htr3, &st),
           -1, "hardware rejects bad token");
}
