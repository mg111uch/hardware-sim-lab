#ifndef OHL_TINY_OPS_H
#define OHL_TINY_OPS_H

#include <stdint.h>

/* Tiny-transformer golden arithmetic contract (reference only).
 * Weights: signed INT4 [-8,7]. Activations/KV: signed INT8 [-128,127].
 * Linear/MLP accumulators: int32; requantize with round-half-away >> 6,
 * saturating to INT8. All integer behavior is explicit and portable. */
#define TINY_D 16
#define TINY_HEADS 4
#define TINY_HD (TINY_D / TINY_HEADS)
#define TINY_I 32
#define TINY_LAYERS 2
#define TINY_SEQ 8
#define TINY_VOCAB 32
#define TINY_WEIGHT_BITS 4
#define TINY_ACT_BITS 8
#define TINY_LINEAR_SHIFT 6
#define TINY_ATTN_LOGIT_SHIFT 11

int8_t   tiny_sat8(int32_t v);
int8_t   tiny_sat4(int32_t v);
int32_t  tiny_q_shift(int32_t v, int shift);
int32_t  tiny_round_div(int32_t num, int32_t den);
int32_t  tiny_isqrt(uint32_t n);
void     tiny_rmsnorm(const int8_t *x, int n, int8_t *y);
void     tiny_linear(const int8_t *x, const int8_t *w, int in_dim,
                     int out_dim, int8_t *y);
void     tiny_reglu(const int8_t *gate, const int8_t *up, int n, int8_t *y);
void     tiny_attention_mix(const int32_t *score, const int8_t *v,
                            int n, int dim, int8_t *out);

#endif
