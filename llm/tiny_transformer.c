#include "tiny_transformer.h"
#include <string.h>

static uint32_t rng_next(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

static void fill_w(int8_t *dst, int n, uint32_t *s)
{
    for (int i = 0; i < n; i++)
        dst[i] = (int8_t)((int32_t)(rng_next(s) & 15u) - 8);
}

void tiny_model_init(TinyModel *m, uint32_t seed)
{
    uint32_t s = seed ? seed : 1u;
    fill_w(&m->embed[0][0], TINY_VOCAB * TINY_D, &s);
    for (int l = 0; l < TINY_LAYERS; l++) {
        fill_w(&m->layer[l].wq[0][0], TINY_D * TINY_D, &s);
        fill_w(&m->layer[l].wk[0][0], TINY_D * TINY_D, &s);
        fill_w(&m->layer[l].wv[0][0], TINY_D * TINY_D, &s);
        fill_w(&m->layer[l].wo[0][0], TINY_D * TINY_D, &s);
        fill_w(&m->layer[l].wgate[0][0], TINY_I * TINY_D, &s);
        fill_w(&m->layer[l].wup[0][0], TINY_I * TINY_D, &s);
        fill_w(&m->layer[l].wdown[0][0], TINY_D * TINY_I, &s);
    }
}

int tiny_model_param_count(void)
{
    return TINY_VOCAB * TINY_D +
           TINY_LAYERS * (4 * TINY_D * TINY_D + 3 * TINY_D * TINY_I);
}

int tiny_model_weight_bytes(void)
{
    return (tiny_model_param_count() * TINY_WEIGHT_BITS + 7) / 8;
}

void tiny_kv_reset(TinyKVCache *kv)
{
    if (kv) memset(kv, 0, sizeof(*kv));
}

static void copy16(int8_t *dst, const int8_t *src)
{
    memcpy(dst, src, TINY_D);
}

int tiny_forward_token(const TinyModel *m, TinyKVCache *kv, int token, int pos,
                       int32_t logits[TINY_VOCAB], TinyTokenTrace *trace,
                       int8_t hidden_out[TINY_D])
{
    if (!m || !kv || !logits || token < 0 || token >= TINY_VOCAB ||
        pos < 0 || pos >= TINY_SEQ || kv->len != pos)
        return -1;

    int8_t x[TINY_D], n1[TINY_D], n2[TINY_D];
    int8_t q[TINY_D], k[TINY_D], v[TINY_D], ctx[TINY_D], proj[TINY_D];
    int8_t resid[TINY_D], gate[TINY_I], up[TINY_I], act[TINY_I];
    int8_t mlp[TINY_D], out[TINY_D], fnorm[TINY_D];

    for (int i = 0; i < TINY_D; i++)
        x[i] = tiny_sat8((int32_t)m->embed[token][i] * 16);
    if (trace) copy16(trace->embed, x);

    for (int l = 0; l < TINY_LAYERS; l++) {
        const int8_t *wq = &m->layer[l].wq[0][0];
        const int8_t *wk = &m->layer[l].wk[0][0];
        const int8_t *wv = &m->layer[l].wv[0][0];
        const int8_t *wo = &m->layer[l].wo[0][0];
        const int8_t *wg = &m->layer[l].wgate[0][0];
        const int8_t *wu = &m->layer[l].wup[0][0];
        const int8_t *wd = &m->layer[l].wdown[0][0];

        tiny_rmsnorm(x, TINY_D, n1);
        tiny_linear(n1, wq, TINY_D, TINY_D, q);
        tiny_linear(n1, wk, TINY_D, TINY_D, k);
        tiny_linear(n1, wv, TINY_D, TINY_D, v);
        copy16(kv->k[l][pos], k);
        copy16(kv->v[l][pos], v);

        for (int h = 0; h < TINY_HEADS; h++) {
            int32_t score[TINY_SEQ];
            int8_t vh[TINY_SEQ][TINY_HD];
            int base = h * TINY_HD;
            for (int s = 0; s <= pos; s++) {
                int32_t dot = 0;
                for (int d = 0; d < TINY_HD; d++) {
                    dot += (int32_t)q[base + d] *
                           (int32_t)kv->k[l][s][base + d];
                    vh[s][d] = kv->v[l][s][base + d];
                }
                score[s] = tiny_q_shift(dot, TINY_ATTN_LOGIT_SHIFT);
            }
            tiny_attention_mix(score, &vh[0][0], pos + 1,
                               TINY_HD, ctx + base);
        }
        tiny_linear(ctx, wo, TINY_D, TINY_D, proj);
        for (int i = 0; i < TINY_D; i++)
            resid[i] = tiny_sat8((int32_t)x[i] + proj[i]);

        tiny_rmsnorm(resid, TINY_D, n2);
        tiny_linear(n2, wg, TINY_D, TINY_I, gate);
        tiny_linear(n2, wu, TINY_D, TINY_I, up);
        tiny_reglu(gate, up, TINY_I, act);
        tiny_linear(act, wd, TINY_I, TINY_D, mlp);
        for (int i = 0; i < TINY_D; i++)
            out[i] = tiny_sat8((int32_t)resid[i] + mlp[i]);

        if (trace) {
            copy16(trace->layer[l].norm1, n1);
            copy16(trace->layer[l].q, q);
            copy16(trace->layer[l].k, k);
            copy16(trace->layer[l].v, v);
            copy16(trace->layer[l].attn_ctx, ctx);
            copy16(trace->layer[l].attn_proj, proj);
            copy16(trace->layer[l].resid1, resid);
            copy16(trace->layer[l].norm2, n2);
            memcpy(trace->layer[l].gate, gate, TINY_I);
            memcpy(trace->layer[l].up, up, TINY_I);
            memcpy(trace->layer[l].act, act, TINY_I);
            copy16(trace->layer[l].mlp_proj, mlp);
            copy16(trace->layer[l].out, out);
        }
        copy16(x, out);
    }
    kv->len = pos + 1;

    tiny_rmsnorm(x, TINY_D, fnorm);
    for (int vv = 0; vv < TINY_VOCAB; vv++) {
        int32_t acc = 0;
        for (int kk = 0; kk < TINY_D; kk++)
            acc += (int32_t)fnorm[kk] *
                   ((int32_t)m->embed[vv][kk] * 16);
        logits[vv] = tiny_q_shift(acc, TINY_LINEAR_SHIFT);
    }
    if (trace) copy16(trace->final_norm, fnorm);
    if (hidden_out) copy16(hidden_out, x);
    return 0;
}

int tiny_forward_prefill(const TinyModel *m, const int *tokens, int n,
                         int32_t logits[TINY_SEQ][TINY_VOCAB],
                         TinyTokenTrace *last_trace)
{
    if (!m || !tokens || !logits || n <= 0 || n > TINY_SEQ) return -1;
    TinyKVCache kv;
    tiny_kv_reset(&kv);
    for (int t = 0; t < n; t++) {
        int32_t row[TINY_VOCAB];
        int rc = tiny_forward_token(m, &kv, tokens[t], t, row,
                                    (t == n - 1) ? last_trace : NULL, NULL);
        if (rc != 0) return rc;
        memcpy(logits[t], row, sizeof(row));
    }
    return 0;
}
