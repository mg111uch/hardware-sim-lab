#ifndef OHL_TINY_TRANSFORMER_HW_H
#define OHL_TINY_TRANSFORMER_HW_H

#include "tiny_transformer.h"

typedef struct {
    int ok, layers, seq, backend;
    long macs, attention_macs;
    long dma_words, dma_cycles;
    long gemm_cycles, gemm_words;
    long fusion_cycles, overlap_cycles, total_cycles;
    uint32_t sram_reads, sram_writes;
} TinyTransformerHwStats;

/* Execute the fixed tiny transformer through the SRAM/DMA/NPU accelerator
 * path (weights resident in banked SRAM, NPU tiled projections, fused ReGLU
 * MLP, SRAM KV cache) and return golden-compatible logits and last trace. */
int tiny_transformer_hw_prefill(const TinyModel *m, const int *tokens, int n,
                                int32_t logits[TINY_SEQ][TINY_VOCAB],
                                TinyTokenTrace *last_trace,
                                TinyTransformerHwStats *stats);

/* GPU4-backed full transformer engine (same SRAM/DMA/fused ReGLU/attention
 * pipeline, GPU4 tiled GEMMs). 4-lane/1-block default or explicit config. */
int tiny_transformer_gpu_prefill(const TinyModel *m, const int *tokens, int n,
                                 int32_t logits[TINY_SEQ][TINY_VOCAB],
                                 TinyTokenTrace *last_trace,
                                 TinyTransformerHwStats *stats);
int tiny_transformer_gpu_prefill_cfg(const TinyModel *m, const int *tokens,
                                     int n,
                                     int32_t logits[TINY_SEQ][TINY_VOCAB],
                                     TinyTokenTrace *last_trace,
                                     TinyTransformerHwStats *stats,
                                     int lanes, int blocks);

#endif
