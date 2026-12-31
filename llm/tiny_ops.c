#include "tiny_ops.h"
#include <stddef.h>

int8_t tiny_sat8(int32_t v)
{
    if (v > 127) return 127;
    if (v < -128) return -128;
    return (int8_t)v;
}

int8_t tiny_sat4(int32_t v)
{
    if (v > 7) return 7;
    if (v < -8) return -8;
    return (int8_t)v;
}

/* Arithmetic right shift with round-half-away-from-zero, no UB. */
int32_t tiny_q_shift(int32_t v, int shift)
{
    if (shift <= 0) return v;
    int64_t bias = (int64_t)1 << (shift - 1);
    int64_t x = v;
    if (x >= 0) return (int32_t)((x + bias) >> shift);
    return (int32_t)(-(((-x) + bias) >> shift));
}

int32_t tiny_round_div(int32_t num, int32_t den)
{
    if (den <= 0) return 0;
    int64_t n = num, d = den;
    int64_t half = d / 2;
    if (n >= 0) return (int32_t)((n + half) / d);
    return (int32_t)(-(((-n) + half) / d));
}

int32_t tiny_isqrt(uint32_t n)
{
    uint32_t x = 0, bit = (uint32_t)1 << 30;
    while (bit > n) bit >>= 2;
    while (bit != 0) {
        if (n >= x + bit) {
            n -= x + bit;
            x = (x >> 1) + bit;
        } else {
            x >>= 1;
        }
        bit >>= 2;
    }
    return (int32_t)x;
}

/* Parameter-free RMSNorm: y = round(x * 64 / max(1, floor(sqrt(mean(x^2))))). */
void tiny_rmsnorm(const int8_t *x, int n, int8_t *y)
{
    int32_t sum = 0;
    for (int i = 0; i < n; i++) sum += (int32_t)x[i] * (int32_t)x[i];
    int32_t mean = n > 0 ? sum / n : 0;
    int32_t rms = tiny_isqrt((uint32_t)mean);
    if (rms < 1) rms = 1;
    for (int i = 0; i < n; i++)
        y[i] = tiny_sat8(tiny_round_div((int32_t)x[i] * 64, rms));
}

void tiny_linear(const int8_t *x, const int8_t *w, int in_dim,
                 int out_dim, int8_t *y)
{
    for (int o = 0; o < out_dim; o++) {
        int32_t acc = 0;
        const int8_t *row = w + (size_t)o * (size_t)in_dim;
        for (int k = 0; k < in_dim; k++)
            acc += (int32_t)x[k] * (int32_t)row[k];
        y[o] = tiny_sat8(tiny_q_shift(acc, TINY_LINEAR_SHIFT));
    }
}

/* ReGLU: relu(gate) * up / 128, rounded and saturated to INT8. */
void tiny_reglu(const int8_t *gate, const int8_t *up, int n, int8_t *y)
{
    for (int i = 0; i < n; i++) {
        int32_t g = gate[i] > 0 ? gate[i] : 0;
        y[i] = tiny_sat8(tiny_q_shift(g * (int32_t)up[i], 7));
    }
}

/* Softmax(QK logits) * V in integer Q8 with LUT exp(-d/4). */
void tiny_attention_mix(const int32_t *score, const int8_t *v,
                        int n, int dim, int8_t *out)
{
    static const uint16_t exp_lut[32] = {
        256, 199, 155, 121, 94, 73, 57, 44,
         35,  27,  21,  16, 13, 10,  8,  6,
          5,   4,   3,   2,  2,  1,  1,  1,
          1,   0,   0,   0,  0,  0,  0,  0
    };
    if (n <= 0 || dim <= 0) return;
    int32_t mx = score[0];
    for (int s = 1; s < n; s++) if (score[s] > mx) mx = score[s];
    int32_t sw = 0;
    uint16_t w[64];
    for (int s = 0; s < n; s++) {
        int32_t d = mx - score[s];
        if (d < 0) d = 0;
        if (d > 31) d = 31;
        w[s] = exp_lut[d];
        sw += w[s];
    }
    if (sw <= 0) sw = 1;
    for (int k = 0; k < dim; k++) {
        int32_t acc = 0;
        for (int s = 0; s < n; s++)
            acc += (int32_t)w[s] * (int32_t)v[s * dim + k];
        out[k] = tiny_sat8(tiny_round_div(acc, sw));
    }
}
