#include "tiny_transformer_hw.h"
#include "tiny_accel.h"
#include "sram_tiles.h"

#include <string.h>

#define EMBED_ADDR      0
#define W_BASE          128
#define W_LAYER_WORDS   640
#define LW_Q            0
#define LW_K            64
#define LW_V            128
#define LW_O            192
#define LW_GATE         256
#define LW_UP           384
#define LW_DOWN         512
#define KV_BASE         1408
#define KV_LAYER_WORDS  128
#ifdef TINY_HW_LEGACY_LAYOUT
#define X_ADDR          1664
#define N1_ADDR         1672
#define Q_ADDR          1680
#define K_ADDR          1688
#define V_ADDR          1696
#define CTX_ADDR        1704
#define PROJ_ADDR       1712
#define RESID_ADDR      1720
#define N2_ADDR         1728
#define OUT_ADDR        1736
#else
/* Batched token working set: six 64-word buffers (seq=8 x D=16 int8). */
#define X_ADDR          1664
#define NORM_ADDR       1728
#define Q_ADDR          1792
#define K_ADDR          1856
#define V_ADDR          1920
#define TEMP_ADDR       1984
#endif
#define MAX_MLP_ELEMS   (TINY_SEQ * TINY_I)

typedef struct {
    long gemm_cycles, gemm_words, fusion_cycles, overlap_cycles, macs;
} Agg;

static int pack_i4_plain(const int8_t *src, int n, uint16_t *dst)
{
    for (int i = 0; i < n; i++)
        if (src[i] < -8 || src[i] > 7) return -1;
    int nw = (n + 3) / 4;
    for (int w = 0; w < nw; w++) {
        uint16_t v = 0;
        for (int k = 0; k < 4; k++) {
            int idx = w * 4 + k;
            if (idx >= n) break;
            v |= (uint16_t)(((uint8_t)src[idx] & 0xFu) << (k * 4));
        }
        dst[w] = v;
    }
    return nw;
}

static int pack_i4_transposed(const int8_t *src, int out_dim, int in_dim,
                              uint16_t *dst)
{
    int n = out_dim * in_dim;
    int nw = (n + 3) / 4;
    for (int w = 0; w < nw; w++) dst[w] = 0;
    int idx = 0;
    for (int k = 0; k < in_dim; k++)
        for (int o = 0; o < out_dim; o++) {
            int v = src[o * in_dim + k];
            if (v < -8 || v > 7) return -1;
            dst[idx / 4] |=
                (uint16_t)(((uint8_t)v & 0xFu) << ((idx % 4) * 4));
            idx++;
        }
    return nw;
}

static int put_vec(TinyAccel *a, uint16_t addr, const int8_t *v, int n)
{
    return tiny_accel_pack_i8(a, addr, v, n) < 0 ? -1 : 0;
}

static int get_vec(TinyAccel *a, uint16_t addr, int n, int8_t *v)
{
    return tiny_accel_unpack_i8(a, addr, n, v);
}

static int load_model_weights(TinyAccel *a, const TinyModel *m)
{
    uint16_t buf[128];
    int nw = pack_i4_plain(&m->embed[0][0], TINY_VOCAB * TINY_D, buf);
    if (nw < 0 || tiny_accel_dma_load(a, EMBED_ADDR, buf, nw) != 0)
        return -1;
    for (int l = 0; l < TINY_LAYERS; l++) {
        uint16_t base = (uint16_t)(W_BASE + l * W_LAYER_WORDS);
        nw = pack_i4_transposed(&m->layer[l].wq[0][0], TINY_D, TINY_D, buf);
        if (nw < 0 || tiny_accel_dma_load(a, (uint16_t)(base + LW_Q),
                                          buf, nw) != 0) return -1;
        nw = pack_i4_transposed(&m->layer[l].wk[0][0], TINY_D, TINY_D, buf);
        if (nw < 0 || tiny_accel_dma_load(a, (uint16_t)(base + LW_K),
                                          buf, nw) != 0) return -1;
        nw = pack_i4_transposed(&m->layer[l].wv[0][0], TINY_D, TINY_D, buf);
        if (nw < 0 || tiny_accel_dma_load(a, (uint16_t)(base + LW_V),
                                          buf, nw) != 0) return -1;
        nw = pack_i4_transposed(&m->layer[l].wo[0][0], TINY_D, TINY_D, buf);
        if (nw < 0 || tiny_accel_dma_load(a, (uint16_t)(base + LW_O),
                                          buf, nw) != 0) return -1;
        nw = pack_i4_transposed(&m->layer[l].wgate[0][0], TINY_I, TINY_D, buf);
        if (nw < 0 || tiny_accel_dma_load(a, (uint16_t)(base + LW_GATE),
                                          buf, nw) != 0) return -1;
        nw = pack_i4_transposed(&m->layer[l].wup[0][0], TINY_I, TINY_D, buf);
        if (nw < 0 || tiny_accel_dma_load(a, (uint16_t)(base + LW_UP),
                                          buf, nw) != 0) return -1;
        nw = pack_i4_transposed(&m->layer[l].wdown[0][0], TINY_D, TINY_I, buf);
        if (nw < 0 || tiny_accel_dma_load(a, (uint16_t)(base + LW_DOWN),
                                          buf, nw) != 0) return -1;
    }
    return 0;
}

static void add_run_stats(TinyAccel *a, Agg *agg)
{
    const TinyAccelStats *s = tiny_accel_stats(a);
    if (!s) return;
    agg->gemm_cycles += s->gemm_cycles;
    agg->gemm_words += s->gemm_global_words;
    agg->fusion_cycles += s->fusion_cycles;
    agg->overlap_cycles += s->overlap_cycles;
    agg->macs += s->macs;
}

static int run_linear(TinyAccel *a, uint16_t a_addr, uint16_t w_addr,
                      int m, int n, int k, uint16_t out_addr, Agg *agg)
{
    TinyAccelDesc d;
    memset(&d, 0, sizeof(d));
    d.op = TINY_ACCEL_OP_LINEAR;
    d.act = TINY_ACCEL_ACT_NONE;
    d.m = m; d.n = n; d.k = k;
    d.a_addr = a_addr; d.w_addr = w_addr; d.out_addr = out_addr;
    if (tiny_accel_run(a, &d) != 0) return -1;
    add_run_stats(a, agg);
    return 0;
}

static int run_mlp(TinyAccel *a, uint16_t a_addr, uint16_t base, int m,
                   int8_t *gate, int8_t *up, int8_t *act, int8_t *out,
                   Agg *agg)
{
    TinyAccelDesc d;
    memset(&d, 0, sizeof(d));
    d.op = TINY_ACCEL_OP_MLP_REGLU;
    d.act = TINY_ACCEL_ACT_REGLU;
    d.m = m; d.n = TINY_I; d.k = TINY_D;
    d.a_addr = a_addr;
    d.w_addr = (uint16_t)(base + LW_GATE);
    d.w2_addr = (uint16_t)(base + LW_UP);
    d.w3_addr = (uint16_t)(base + LW_DOWN);
    d.out_addr = TEMP_ADDR;
    if (tiny_accel_run(a, &d) != 0) return -1;
    add_run_stats(a, agg);
    if (tiny_accel_last_mlp(a, gate, up, act, m * TINY_I) != 0) return -1;
    return get_vec(a, TEMP_ADDR, m * TINY_D, out);
}

static int prefill_impl(const TinyModel *m, const int *tokens, int n,
                        int32_t logits[TINY_SEQ][TINY_VOCAB],
                        TinyTokenTrace *last_trace,
                        TinyTransformerHwStats *stats, int backend,
                        int lanes, int blocks)
{
    TinyTransformerHwStats local;
    if (!stats) stats = &local;
    memset(stats, 0, sizeof(*stats));
    if (!m || !tokens || !logits || n <= 0 || n > TINY_SEQ) return -1;
    for (int t = 0; t < n; t++)
        if (tokens[t] < 0 || tokens[t] >= TINY_VOCAB) return -1;
    TinyAccel *a = tiny_accel_create_backend(backend);
    if (!a) return -1;
    if (backend == TINY_ACCEL_BACKEND_GPU &&
        tiny_accel_gpu_configure(a, lanes, blocks) != 0) {
        tiny_accel_destroy(a);
        return -1;
    }

    Agg agg;
    memset(&agg, 0, sizeof(agg));
    int8_t embed4[TINY_VOCAB * TINY_D];
    int8_t x[TINY_SEQ][TINY_D], nrm[TINY_SEQ][TINY_D], fnorm[TINY_SEQ][TINY_D];
    int8_t qall[TINY_SEQ][TINY_D], kall[TINY_SEQ][TINY_D];
    int8_t vall[TINY_SEQ][TINY_D], ctxall[TINY_SEQ][TINY_D];
    int8_t projall[TINY_SEQ][TINY_D], residall[TINY_SEQ][TINY_D];
    int8_t mlpall[TINY_SEQ][TINY_D];
    int8_t gate_all[MAX_MLP_ELEMS], up_all[MAX_MLP_ELEMS];
    int8_t act_all[MAX_MLP_ELEMS];
    TinyTokenTrace tr;
    int ok = 0;

    tiny_accel_clear(a);
    if (load_model_weights(a, m) != 0) goto done;
    if (tiny_accel_unpack_i4(a, EMBED_ADDR, TINY_VOCAB * TINY_D,
                             embed4) != 0) goto done;

    memset(&tr, 0, sizeof(tr));
    for (int t = 0; t < n; t++)
        for (int i = 0; i < TINY_D; i++)
            x[t][i] = tiny_sat8((int32_t)embed4[tokens[t] * TINY_D + i] * 16);
    memcpy(tr.embed, x[n - 1], TINY_D);
    if (put_vec(a, X_ADDR, &x[0][0], n * TINY_D) != 0) goto done;

    for (int l = 0; l < TINY_LAYERS; l++) {
        uint16_t base = (uint16_t)(W_BASE + l * W_LAYER_WORDS);
        if (get_vec(a, X_ADDR, n * TINY_D, &x[0][0]) != 0) goto done;
        for (int t = 0; t < n; t++) tiny_rmsnorm(x[t], TINY_D, nrm[t]);
        memcpy(tr.layer[l].norm1, nrm[n - 1], TINY_D);
        if (put_vec(a, NORM_ADDR, &nrm[0][0], n * TINY_D) != 0) goto done;

        if (run_linear(a, NORM_ADDR, (uint16_t)(base + LW_Q), n, TINY_D,
                       TINY_D, Q_ADDR, &agg) != 0) goto done;
        if (run_linear(a, NORM_ADDR, (uint16_t)(base + LW_K), n, TINY_D,
                       TINY_D, K_ADDR, &agg) != 0) goto done;
        if (run_linear(a, NORM_ADDR, (uint16_t)(base + LW_V), n, TINY_D,
                       TINY_D, V_ADDR, &agg) != 0) goto done;
        if (get_vec(a, Q_ADDR, n * TINY_D, &qall[0][0]) != 0 ||
            get_vec(a, K_ADDR, n * TINY_D, &kall[0][0]) != 0 ||
            get_vec(a, V_ADDR, n * TINY_D, &vall[0][0]) != 0) goto done;
        memcpy(tr.layer[l].q, qall[n - 1], TINY_D);
        memcpy(tr.layer[l].k, kall[n - 1], TINY_D);
        memcpy(tr.layer[l].v, vall[n - 1], TINY_D);

        for (int t = 0; t < n; t++) {
            uint16_t kbase = (uint16_t)(KV_BASE + l * KV_LAYER_WORDS + t * 8);
            if (put_vec(a, kbase, kall[t], TINY_D) != 0 ||
                put_vec(a, (uint16_t)(kbase + 64), vall[t], TINY_D) != 0)
                goto done;
        }
        for (int t = 0; t < n; t++) {
            for (int h = 0; h < TINY_HEADS; h++) {
                int32_t score[TINY_SEQ];
                int8_t vh[TINY_SEQ][TINY_HD];
                int hb = h * TINY_HD;
                for (int s = 0; s <= t; s++) {
                    int32_t dot = 0;
                    for (int d = 0; d < TINY_HD; d++) {
                        dot += (int32_t)qall[t][hb + d] *
                               (int32_t)kall[s][hb + d];
                        vh[s][d] = vall[s][hb + d];
                    }
                    score[s] = tiny_q_shift(dot, TINY_ATTN_LOGIT_SHIFT);
                }
                tiny_attention_mix(score, &vh[0][0], t + 1, TINY_HD,
                                   ctxall[t] + hb);
            }
        }
        memcpy(tr.layer[l].attn_ctx, ctxall[n - 1], TINY_D);
        if (put_vec(a, TEMP_ADDR, &ctxall[0][0], n * TINY_D) != 0) goto done;
        if (run_linear(a, TEMP_ADDR, (uint16_t)(base + LW_O), n, TINY_D,
                       TINY_D, NORM_ADDR, &agg) != 0) goto done;
        if (get_vec(a, NORM_ADDR, n * TINY_D, &projall[0][0]) != 0) goto done;
        memcpy(tr.layer[l].attn_proj, projall[n - 1], TINY_D);
        for (int t = 0; t < n; t++)
            for (int i = 0; i < TINY_D; i++)
                residall[t][i] = tiny_sat8((int32_t)x[t][i] +
                                           projall[t][i]);
        memcpy(tr.layer[l].resid1, residall[n - 1], TINY_D);
        for (int t = 0; t < n; t++)
            tiny_rmsnorm(residall[t], TINY_D, nrm[t]);
        memcpy(tr.layer[l].norm2, nrm[n - 1], TINY_D);
        if (put_vec(a, NORM_ADDR, &nrm[0][0], n * TINY_D) != 0) goto done;
        if (run_mlp(a, NORM_ADDR, base, n, gate_all, up_all, act_all,
                    &mlpall[0][0], &agg) != 0) goto done;
        memcpy(tr.layer[l].gate, gate_all + (n - 1) * TINY_I, TINY_I);
        memcpy(tr.layer[l].up, up_all + (n - 1) * TINY_I, TINY_I);
        memcpy(tr.layer[l].act, act_all + (n - 1) * TINY_I, TINY_I);
        memcpy(tr.layer[l].mlp_proj, mlpall[n - 1], TINY_D);
        for (int t = 0; t < n; t++)
            for (int i = 0; i < TINY_D; i++)
                x[t][i] = tiny_sat8((int32_t)residall[t][i] +
                                    mlpall[t][i]);
        memcpy(tr.layer[l].out, x[n - 1], TINY_D);
        if (put_vec(a, X_ADDR, &x[0][0], n * TINY_D) != 0) goto done;
    }

    if (get_vec(a, X_ADDR, n * TINY_D, &x[0][0]) != 0) goto done;
    for (int t = 0; t < n; t++) {
        tiny_rmsnorm(x[t], TINY_D, fnorm[t]);
        for (int vv = 0; vv < TINY_VOCAB; vv++) {
            int32_t acc = 0;
            for (int kk = 0; kk < TINY_D; kk++)
                acc += (int32_t)fnorm[t][kk] *
                       ((int32_t)embed4[vv * TINY_D + kk] * 16);
            logits[t][vv] = tiny_q_shift(acc, TINY_LINEAR_SHIFT);
        }
    }
    memcpy(tr.final_norm, fnorm[n - 1], TINY_D);
    if (last_trace) memcpy(last_trace, &tr, sizeof(tr));

    const TinyAccelStats *as = tiny_accel_stats(a);
    stats->ok = 1;
    stats->backend = backend;
    stats->layers = TINY_LAYERS;
    stats->seq = n;
    stats->macs = agg.macs;
    stats->attention_macs = (long)TINY_LAYERS * 2L * TINY_HEADS * TINY_HD *
                            ((long)n * (n + 1) / 2);
    stats->dma_words = as->dma_words;
    stats->dma_cycles = as->dma_cycles;
    stats->gemm_cycles = agg.gemm_cycles;
    stats->gemm_words = agg.gemm_words;
    stats->fusion_cycles = agg.fusion_cycles;
    stats->overlap_cycles = agg.overlap_cycles;
    stats->total_cycles = stats->dma_cycles + stats->gemm_cycles +
                          stats->fusion_cycles - stats->overlap_cycles;
    stats->sram_reads = tiny_accel_sram_reads(a);
    stats->sram_writes = tiny_accel_sram_writes(a);
    ok = 1;

done:
    if (!ok) {
        stats->ok = 0;
        stats->total_cycles = 0;
    }
    tiny_accel_destroy(a);
    return ok ? 0 : -1;
}

int tiny_transformer_hw_prefill(const TinyModel *m, const int *tokens, int n,
                                int32_t logits[TINY_SEQ][TINY_VOCAB],
                                TinyTokenTrace *last_trace,
                                TinyTransformerHwStats *stats)
{
    return prefill_impl(m, tokens, n, logits, last_trace, stats,
                        TINY_ACCEL_BACKEND_NPU, 0, 0);
}

int tiny_transformer_gpu_prefill_cfg(const TinyModel *m, const int *tokens,
                                     int n,
                                     int32_t logits[TINY_SEQ][TINY_VOCAB],
                                     TinyTokenTrace *last_trace,
                                     TinyTransformerHwStats *stats,
                                     int lanes, int blocks)
{
    return prefill_impl(m, tokens, n, logits, last_trace, stats,
                        TINY_ACCEL_BACKEND_GPU, lanes, blocks);
}

int tiny_transformer_gpu_prefill(const TinyModel *m, const int *tokens, int n,
                                 int32_t logits[TINY_SEQ][TINY_VOCAB],
                                 TinyTokenTrace *last_trace,
                                 TinyTransformerHwStats *stats)
{
    return prefill_impl(m, tokens, n, logits, last_trace, stats,
                        TINY_ACCEL_BACKEND_GPU, 4, 1);
}
