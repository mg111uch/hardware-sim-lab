#include "tiny_transformer.h"
#include "tiny_transformer_hw.h"
#include "gpu4.h"
#include <stdio.h>
#include <string.h>

static const int TOKENS[TINY_SEQ] = { 1, 5, 3, 7, 2, 0, 4, 6 };

static unsigned fnv_i32(unsigned h, int v)
{
    unsigned u = (unsigned)v;
    for (int i = 0; i < 4; i++) {
        h ^= (u >> (i * 8)) & 0xFFu;
        h *= 16777619u;
    }
    return h;
}

typedef struct {
    int lanes, blocks, ok;
    long cycles, load_cycles, barrier_cycles, compute_cycles, store_cycles;
    long gemm_macs, gemm_words, shared_words, barriers;
    unsigned checksum;
} Gpu4TinyResult;

static int gpu4_tiny_one(Component *gpu, const int8_t *w, int out_dim,
                         int in_dim, int layer, int op, int m,
                         Gpu4TinyResult *res)
{
    int8_t A[GPU4_GEMM_MAX_DIM * GPU4_GEMM_MAX_DIM];
    int8_t B[GPU4_GEMM_MAX_DIM * GPU4_GEMM_MAX_DIM];
    int32_t C[GPU4_GEMM_MAX_DIM * GPU4_GEMM_MAX_DIM];
    int32_t R[GPU4_GEMM_MAX_DIM * GPU4_GEMM_MAX_DIM];
    for (int k = 0; k < in_dim; k++)
        for (int n = 0; n < out_dim; n++)
            B[k * out_dim + n] = w[n * in_dim + k];
    for (int i = 0; i < m * in_dim; i++)
        A[i] = (int8_t)(((i * 37 + (layer * 17 + op * 29) * 31) % 201) - 100);
    for (int i = 0; i < m; i++)
        for (int j = 0; j < out_dim; j++) {
            int32_t acc = 0;
            for (int kk = 0; kk < in_dim; kk++)
                acc += (int32_t)A[i * in_dim + kk] * B[kk * out_dim + j];
            R[i * out_dim + j] = acc;
        }
    Gpu4GemmStats st;
    if (gpu4_tiled_gemm(gpu, A, B, m, out_dim, in_dim, C, &st) != 0 ||
        !st.ok) return -1;
    for (int i = 0; i < m * out_dim; i++) {
        if (C[i] != R[i]) res->ok = 0;
        res->checksum = fnv_i32(res->checksum, C[i]);
    }
    res->cycles += st.cycles;
    res->load_cycles += st.load_cycles;
    res->barrier_cycles += st.barrier_cycles;
    res->compute_cycles += st.compute_cycles;
    res->store_cycles += st.store_cycles;
    res->gemm_macs += st.macs;
    res->gemm_words += st.global_words;
    res->shared_words += st.shared_words;
    res->barriers += st.barriers;
    return 0;
}

static int gpu4_tiny_config(const TinyModel *model, int lanes, int blocks,
                            Gpu4TinyResult *res)
{
    Component *gpu = gpu4_create("tiny_gpu_bench");
    if (!gpu) return -1;
    if (gpu4_set_lanes(gpu, lanes) != 0 ||
        gpu4_set_thread_blocks(gpu, blocks) != 0) {
        component_destroy(gpu);
        return -1;
    }
    memset(res, 0, sizeof(*res));
    res->lanes = lanes;
    res->blocks = blocks;
    res->ok = 1;
    res->checksum = 2166136261u;
    int rc = 0;
    for (int l = 0; l < TINY_LAYERS && rc == 0; l++) {
        rc |= gpu4_tiny_one(gpu, &model->layer[l].wq[0][0], TINY_D, TINY_D,
                            l, 0, TINY_SEQ, res);
        rc |= gpu4_tiny_one(gpu, &model->layer[l].wk[0][0], TINY_D, TINY_D,
                            l, 1, TINY_SEQ, res);
        rc |= gpu4_tiny_one(gpu, &model->layer[l].wv[0][0], TINY_D, TINY_D,
                            l, 2, TINY_SEQ, res);
        rc |= gpu4_tiny_one(gpu, &model->layer[l].wo[0][0], TINY_D, TINY_D,
                            l, 3, TINY_SEQ, res);
        rc |= gpu4_tiny_one(gpu, &model->layer[l].wgate[0][0], TINY_I, TINY_D,
                            l, 4, TINY_SEQ, res);
        rc |= gpu4_tiny_one(gpu, &model->layer[l].wup[0][0], TINY_I, TINY_D,
                            l, 5, TINY_SEQ, res);
        rc |= gpu4_tiny_one(gpu, &model->layer[l].wdown[0][0], TINY_D, TINY_I,
                            l, 6, TINY_SEQ, res);
    }
    component_destroy(gpu);
    return rc ? -1 : 0;
}

typedef struct {
    int lanes, blocks, ok;
    TinyTransformerHwStats pre, dec;
    unsigned checksum;
} Gpu4FullResult;

static int gpu4_full_config(const TinyModel *model, int lanes, int blocks,
                            Gpu4FullResult *res)
{
    static const int tokens[TINY_SEQ] = { 1, 5, 3, 7, 2, 0, 4, 6 };
    int32_t logits[TINY_SEQ][TINY_VOCAB], dlog[TINY_SEQ][TINY_VOCAB];
    TinyTokenTrace tr;
    memset(&tr, 0, sizeof(tr));
    memset(res, 0, sizeof(*res));
    res->lanes = lanes;
    res->blocks = blocks;
    if (tiny_transformer_gpu_prefill_cfg(model, tokens, TINY_SEQ, logits, &tr,
                                         &res->pre, lanes, blocks) != 0)
        return -1;
    if (tiny_transformer_gpu_prefill_cfg(model, &tokens[TINY_SEQ - 1], 1,
                                         dlog, NULL, &res->dec, lanes,
                                         blocks) != 0)
        return -1;
    res->checksum = 2166136261u;
    for (int t = 0; t < TINY_SEQ; t++)
        for (int v = 0; v < TINY_VOCAB; v++)
            res->checksum = fnv_i32(res->checksum, logits[t][v]);
    res->ok = (res->checksum == 3233332867u);
    return 0;
}

int main(void)
{
    TinyModel model;
    int32_t logits[TINY_SEQ][TINY_VOCAB];
    TinyTokenTrace tr;
    TinyTransformerHwStats st;
    memset(&tr, 0, sizeof(tr));
    tiny_model_init(&model, 0x13579BDFu);
    if (tiny_transformer_hw_prefill(&model, TOKENS, TINY_SEQ, logits, &tr,
                                    &st) != 0)
        return 1;

    /* Decode slice: one-token m=1 engine call (same ops as a cached decode
     * token); context=8 attention/KV words are accounted separately. */
    int32_t dlog[TINY_SEQ][TINY_VOCAB];
    TinyTransformerHwStats dst;
    if (tiny_transformer_hw_prefill(&model, &TOKENS[TINY_SEQ - 1], 1,
                                    dlog, NULL, &dst) != 0)
        return 1;
    long decode_attn_macs = (long)TINY_LAYERS * 2L * TINY_HEADS * TINY_HD *
                            TINY_SEQ;
    long decode_token_cycles = dst.gemm_cycles + dst.fusion_cycles -
                               dst.overlap_cycles;
    long decode_cycles = dst.dma_cycles + decode_token_cycles;
    long prefill_words = st.dma_words + st.gemm_words +
                         (long)st.sram_reads + (long)st.sram_writes;
    long kv_words = (long)TINY_LAYERS * TINY_SEQ * TINY_D;
    long decode_words = dst.dma_words + dst.gemm_words +
                        (long)dst.sram_reads + (long)dst.sram_writes +
                        kv_words;

    unsigned h = 2166136261u;
    for (int t = 0; t < TINY_SEQ; t++)
        for (int v = 0; v < TINY_VOCAB; v++) h = fnv_i32(h, logits[t][v]);

    static const int gpu_cfg[4][2] = {
        { 4, 1 }, { 4, 4 }, { 8, 1 }, { 8, 4 }
    };
    Gpu4TinyResult gpu_res[4];
    Gpu4FullResult gpu_full[4];
    for (int c = 0; c < 4; c++) {
        if (gpu4_tiny_config(&model, gpu_cfg[c][0], gpu_cfg[c][1],
                             &gpu_res[c]) != 0)
            return 1;
        if (gpu4_full_config(&model, gpu_cfg[c][0], gpu_cfg[c][1],
                             &gpu_full[c]) != 0)
            return 1;
    }

    printf("{\n");
    printf("  \"schema\": \"ohl_tiny_transformer_hw_bench/1\",\n");
    printf("  \"model\": {\"D\": %d, \"H\": %d, \"HD\": %d, \"I\": %d, "
           "\"L\": %d, \"seq\": %d, \"vocab\": %d, \"weight_bits\": %d, "
           "\"act_bits\": %d},\n",
           TINY_D, TINY_HEADS, TINY_HD, TINY_I, TINY_LAYERS, TINY_SEQ,
           TINY_VOCAB, TINY_WEIGHT_BITS, TINY_ACT_BITS);
    printf("  \"logits_fnv1a32\": %u,\n", h);
    printf("  \"prefill\": {\n");
    printf("    \"tokens\": %d,\n", TINY_SEQ);
    printf("    \"cycles\": %ld,\n", st.total_cycles);
    printf("    \"gemm_cycles\": %ld,\n", st.gemm_cycles);
    printf("    \"fusion_cycles\": %ld,\n", st.fusion_cycles);
    printf("    \"overlap_cycles\": %ld,\n", st.overlap_cycles);
    printf("    \"dma_cycles\": %ld,\n", st.dma_cycles);
    printf("    \"gemm_macs\": %ld,\n", st.macs);
    printf("    \"attention_macs\": %ld,\n", st.attention_macs);
    printf("    \"total_macs\": %ld,\n", st.macs + st.attention_macs);
    printf("    \"dma_words\": %ld,\n", st.dma_words);
    printf("    \"gemm_words\": %ld,\n", st.gemm_words);
    printf("    \"sram_reads\": %u,\n", st.sram_reads);
    printf("    \"sram_writes\": %u,\n", st.sram_writes);
    printf("    \"memory_words\": %ld,\n", prefill_words);
    printf("    \"memory_bytes\": %ld\n", prefill_words * 2);
    printf("  },\n");
    printf("  \"decode\": {\n");
    printf("    \"tokens\": 1,\n");
    printf("    \"context\": %d,\n", TINY_SEQ);
    printf("    \"token_cycles\": %ld,\n", decode_token_cycles);
    printf("    \"cycles\": %ld,\n", decode_cycles);
    printf("    \"gemm_cycles\": %ld,\n", dst.gemm_cycles);
    printf("    \"fusion_cycles\": %ld,\n", dst.fusion_cycles);
    printf("    \"overlap_cycles\": %ld,\n", dst.overlap_cycles);
    printf("    \"dma_cycles\": %ld,\n", dst.dma_cycles);
    printf("    \"gemm_macs\": %ld,\n", dst.macs);
    printf("    \"attention_macs\": %ld,\n", decode_attn_macs);
    printf("    \"total_macs\": %ld,\n", dst.macs + decode_attn_macs);
    printf("    \"dma_words\": %ld,\n", dst.dma_words);
    printf("    \"gemm_words\": %ld,\n", dst.gemm_words);
    printf("    \"sram_reads\": %u,\n", dst.sram_reads);
    printf("    \"sram_writes\": %u,\n", dst.sram_writes);
    printf("    \"kv_words\": %ld,\n", kv_words);
    printf("    \"memory_words\": %ld,\n", decode_words);
    printf("    \"memory_bytes\": %ld\n", decode_words * 2);
    printf("  },\n");
    printf("  \"gpu4\": [\n");
    for (int c = 0; c < 4; c++) {
        Gpu4TinyResult *r = &gpu_res[c];
        printf("    {\"mode\": \"gemm_only\", \"lanes\": %d, "
               "\"thread_blocks\": %d, \"ok\": %d, \"cycles\": %ld, "
               "\"load_cycles\": %ld, \"barrier_cycles\": %ld, "
               "\"compute_cycles\": %ld, \"store_cycles\": %ld, "
               "\"gemm_macs\": %ld, \"gemm_words\": %ld, "
               "\"shared_words\": %ld, \"barriers\": %ld, "
               "\"checksum\": %u}%s\n",
               r->lanes, r->blocks, r->ok, r->cycles, r->load_cycles,
               r->barrier_cycles, r->compute_cycles, r->store_cycles,
               r->gemm_macs, r->gemm_words, r->shared_words, r->barriers,
               r->checksum, c == 3 ? "" : ",");
    }
    printf("  ],\n");
    printf("  \"gpu4_full\": [\n");
    for (int c = 0; c < 4; c++) {
        Gpu4FullResult *r = &gpu_full[c];
        long pre_words = r->pre.dma_words + r->pre.gemm_words +
                         (long)r->pre.sram_reads + (long)r->pre.sram_writes;
        long dec_token = r->dec.gemm_cycles + r->dec.fusion_cycles -
                         r->dec.overlap_cycles;
        long dec_cycles = r->dec.dma_cycles + dec_token;
        long dec_words = r->dec.dma_words + r->dec.gemm_words +
                         (long)r->dec.sram_reads + (long)r->dec.sram_writes +
                         kv_words;
        long dec_attn_macs = (long)TINY_LAYERS * 2L * TINY_HEADS * TINY_HD *
                             TINY_SEQ;
        printf("    {\"lanes\": %d, \"thread_blocks\": %d, \"ok\": %d, "
               "\"checksum\": %u, \"prefill_cycles\": %ld, "
               "\"prefill_gemm_cycles\": %ld, \"prefill_gemm_words\": %ld, "
               "\"prefill_fusion_cycles\": %ld, \"prefill_overlap_cycles\": %ld, "
               "\"prefill_dma_words\": %ld, \"prefill_dma_cycles\": %ld, "
               "\"prefill_sram_reads\": %u, \"prefill_sram_writes\": %u, "
               "\"prefill_macs\": %ld, \"prefill_attention_macs\": %ld, "
               "\"prefill_total_macs\": %ld, \"prefill_memory_words\": %ld, "
               "\"prefill_memory_bytes\": %ld, \"decode_token_cycles\": %ld, "
               "\"decode_cycles\": %ld, \"decode_gemm_cycles\": %ld, "
               "\"decode_macs\": %ld, \"decode_attention_macs\": %ld, "
               "\"decode_memory_words\": %ld, \"decode_memory_bytes\": %ld}%s\n",
               r->lanes, r->blocks, r->ok, r->checksum,
               r->pre.total_cycles, r->pre.gemm_cycles, r->pre.gemm_words,
               r->pre.fusion_cycles, r->pre.overlap_cycles,
               r->pre.dma_words, r->pre.dma_cycles,
               r->pre.sram_reads, r->pre.sram_writes,
               r->pre.macs, r->pre.attention_macs,
               r->pre.macs + r->pre.attention_macs,
               pre_words, pre_words * 2,
               dec_token, dec_cycles, r->dec.gemm_cycles,
               r->dec.macs + dec_attn_macs, dec_attn_macs,
               dec_words, dec_words * 2, c == 3 ? "" : ",");
    }
    printf("  ]\n");
    printf("}\n");
    return 0;
}
