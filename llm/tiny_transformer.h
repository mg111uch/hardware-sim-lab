#ifndef OHL_TINY_TRANSFORMER_H
#define OHL_TINY_TRANSFORMER_H

#include "tiny_ops.h"
#include <stdint.h>

/* Fixed tiny decoder-only transformer golden reference.
 * Shapes match docs/hardware_lab/TINY_TRANSFORMER.md: D=16, H=4, HD=4,
 * I=32, L=2, seq=8, vocab=32; INT4 weights, INT8 activations/KV.
 * Token embedding is INT4 scaled <<4 into INT8. LM head is tied to embed. */
typedef struct {
    int8_t embed[TINY_VOCAB][TINY_D];
    struct {
        int8_t wq[TINY_D][TINY_D];
        int8_t wk[TINY_D][TINY_D];
        int8_t wv[TINY_D][TINY_D];
        int8_t wo[TINY_D][TINY_D];
        int8_t wgate[TINY_I][TINY_D];
        int8_t wup[TINY_I][TINY_D];
        int8_t wdown[TINY_D][TINY_I];
    } layer[TINY_LAYERS];
} TinyModel;

typedef struct {
    int8_t k[TINY_LAYERS][TINY_SEQ][TINY_D];
    int8_t v[TINY_LAYERS][TINY_SEQ][TINY_D];
    int len;
} TinyKVCache;

/* Optional per-token intermediate trace for layer-by-layer hardware diff. */
typedef struct {
    int8_t embed[TINY_D];
    struct {
        int8_t norm1[TINY_D];
        int8_t q[TINY_D];
        int8_t k[TINY_D];
        int8_t v[TINY_D];
        int8_t attn_ctx[TINY_D];
        int8_t attn_proj[TINY_D];
        int8_t resid1[TINY_D];
        int8_t norm2[TINY_D];
        int8_t gate[TINY_I];
        int8_t up[TINY_I];
        int8_t act[TINY_I];
        int8_t mlp_proj[TINY_D];
        int8_t out[TINY_D];
    } layer[TINY_LAYERS];
    int8_t final_norm[TINY_D];
} TinyTokenTrace;

void tiny_model_init(TinyModel *m, uint32_t seed);
int  tiny_model_param_count(void);
int  tiny_model_weight_bytes(void);
void tiny_kv_reset(TinyKVCache *kv);

/* Run one token at position pos == kv->len, updating cache and logits.
 * Returns 0 on success, -1 on invalid token/position/cache length. */
int tiny_forward_token(const TinyModel *m, TinyKVCache *kv, int token, int pos,
                       int32_t logits[TINY_VOCAB], TinyTokenTrace *trace,
                       int8_t hidden_out[TINY_D]);

/* Causal prefill over tokens[0..n-1]; last_trace (if non-NULL) gets token n-1. */
int tiny_forward_prefill(const TinyModel *m, const int *tokens, int n,
                         int32_t logits[TINY_SEQ][TINY_VOCAB],
                         TinyTokenTrace *last_trace);

#endif
