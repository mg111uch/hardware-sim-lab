#include "test.h"
#include "tiny_transformer.h"
#include <string.h>

static const int REF_TOKENS[TINY_SEQ] = { 1, 5, 3, 7, 2, 0, 4, 6 };

static uint32_t fnv_i32(uint32_t h, int32_t v)
{
    uint32_t u = (uint32_t)v;
    for (int i = 0; i < 4; i++) {
        h ^= (uint8_t)((u >> (i * 8)) & 0xFFu);
        h *= 16777619u;
    }
    return h;
}

static void test_ops(void)
{
    OHL_EQ(tiny_sat8(200), 127, "sat8 high");
    OHL_EQ(tiny_sat8(-200), -128, "sat8 low");
    OHL_EQ(tiny_sat4(9), 7, "sat4 high");
    OHL_EQ(tiny_sat4(-9), -8, "sat4 low");

    OHL_EQ(tiny_q_shift(64, 7), 1, "q_shift half up");
    OHL_EQ(tiny_q_shift(-64, 7), -1, "q_shift half away");
    OHL_EQ(tiny_q_shift(63, 7), 0, "q_shift below half");
    OHL_EQ(tiny_q_shift(-63, 7), 0, "q_shift below half neg");
    OHL_EQ(tiny_round_div(5, 2), 3, "round_div half up");
    OHL_EQ(tiny_round_div(-5, 2), -3, "round_div half away");
    OHL_EQ(tiny_isqrt(0), 0, "isqrt 0");
    OHL_EQ(tiny_isqrt(15), 3, "isqrt 15");
    OHL_EQ(tiny_isqrt(16), 4, "isqrt 16");
    OHL_EQ(tiny_isqrt(258064), 508, "isqrt 508^2");

    int8_t x16[TINY_D], y16[TINY_D];
    for (int i = 0; i < TINY_D; i++) x16[i] = 64;
    tiny_rmsnorm(x16, TINY_D, y16);
    OHL_EQ(y16[0], 64, "rmsnorm 64 constant");
    OHL_EQ(y16[15], 64, "rmsnorm 64 constant tail");

    int8_t w[16];
    for (int i = 0; i < 16; i++) w[i] = 7;
    int8_t o1[1];
    tiny_linear(x16, w, 16, 1, o1);
    OHL_EQ(o1[0], 112, "linear 64*7 sum -> 112");

    int8_t gate[2] = { 64, -8 }, up[2] = { 32, 127 }, glu[2];
    tiny_reglu(gate, up, 2, glu);
    OHL_EQ(glu[0], 16, "reglu positive");
    OHL_EQ(glu[1], 0, "reglu relu zero");

    int32_t scores[2] = { 5, 5 };
    int8_t vals[4] = { 10, 20, 30, 40 };
    int8_t mix[2];
    tiny_attention_mix(scores, vals, 2, 2, mix);
    OHL_EQ(mix[0], 20, "softmax mix equal col0");
    OHL_EQ(mix[1], 30, "softmax mix equal col1");
    scores[0] = 0;
    scores[1] = 100;
    tiny_attention_mix(scores, vals, 2, 2, mix);
    OHL_EQ(mix[0], 30, "softmax mix max col0");
    OHL_EQ(mix[1], 40, "softmax mix max col1");
}

static void test_forward(void)
{
    TinyModel m1, m2;
    memset(&m1, 0, sizeof(m1));
    memset(&m2, 0, sizeof(m2));
    tiny_model_init(&m1, 0x13579BDFu);
    tiny_model_init(&m2, 0x13579BDFu);
    OHL_EQ(sizeof(TinyModel), tiny_model_param_count(), "TinyModel packed size");
    OHL_EQ((int)sizeof(TinyModel), 5632, "tiny params 5632");
    OHL_EQ(tiny_model_weight_bytes(), 2816, "tiny weight bytes 2816");
    OHL_CHECK(memcmp(&m1, &m2, sizeof(m1)) == 0, "model init deterministic");
    const int8_t *wp = (const int8_t *)&m1;
    int w_ok = 1;
    for (int i = 0; i < tiny_model_param_count(); i++)
        if (wp[i] < -8 || wp[i] > 7) w_ok = 0;
    OHL_CHECK(w_ok, "all INT4 weights in [-8,7]");

    int32_t logits[TINY_SEQ][TINY_VOCAB];
    int32_t logits2[TINY_SEQ][TINY_VOCAB];
    TinyTokenTrace tr, tr2;
    memset(&tr, 0, sizeof(tr));
    memset(&tr2, 0, sizeof(tr2));
    OHL_EQ(tiny_forward_prefill(&m1, REF_TOKENS, TINY_SEQ, logits, &tr), 0,
           "prefill fixed tokens");
    OHL_EQ(tiny_forward_prefill(&m1, REF_TOKENS, TINY_SEQ, logits2, &tr2), 0,
           "prefill repeat");
    OHL_CHECK(memcmp(logits, logits2, sizeof(logits)) == 0,
              "prefill logits deterministic");
    OHL_CHECK(memcmp(&tr, &tr2, sizeof(tr)) == 0,
              "prefill trace deterministic");

    uint32_t h = 2166136261u;
    for (int t = 0; t < TINY_SEQ; t++)
        for (int v = 0; v < TINY_VOCAB; v++) h = fnv_i32(h, logits[t][v]);
    OHL_CHECK(h == 3233332867u, "golden logits checksum: %u", (unsigned)h);
    OHL_EQ(logits[0][0], 147, "golden logits row0 col0");
    OHL_EQ(logits[0][1], 958, "golden logits row0 col1");
    OHL_EQ(logits[7][6], 1196, "golden last token col6");
    OHL_EQ(logits[7][0], -453, "golden last token col0");
    OHL_EQ(tr.layer[0].q[0], -17, "trace layer0 q0");
    OHL_EQ(tr.layer[0].out[2], -127, "trace layer0 out2");
    OHL_EQ(tr.layer[0].act[1], -7, "trace layer0 act1");
    OHL_EQ(tr.final_norm[0], -54, "trace final_norm0");

    /* Incremental decode path must equal prefill exactly. */
    TinyKVCache kv;
    tiny_kv_reset(&kv);
    int ok = 1;
    for (int t = 0; t < TINY_SEQ; t++) {
        int32_t row[TINY_VOCAB];
        if (tiny_forward_token(&m1, &kv, REF_TOKENS[t], t, row, NULL, NULL) != 0)
            ok = 0;
        if (memcmp(row, logits[t], sizeof(row)) != 0) ok = 0;
    }
    OHL_CHECK(ok && kv.len == TINY_SEQ, "incremental decode equals prefill");

    /* Causal property: token 0 logits do not depend on later tokens. */
    int32_t one[TINY_SEQ][TINY_VOCAB];
    OHL_EQ(tiny_forward_prefill(&m1, REF_TOKENS, 1, one, NULL), 0,
           "prefill n=1");
    OHL_CHECK(memcmp(one[0], logits[0], sizeof(one[0])) == 0,
              "causal token0 independent of later tokens");

    /* Validation errors. */
    OHL_EQ(tiny_forward_prefill(&m1, REF_TOKENS, 0, logits, NULL), -1,
           "reject n=0");
    OHL_EQ(tiny_forward_prefill(&m1, REF_TOKENS, TINY_SEQ + 1, logits, NULL), -1,
           "reject oversize n");
    tiny_kv_reset(&kv);
    int32_t row[TINY_VOCAB];
    OHL_EQ(tiny_forward_token(&m1, &kv, TINY_VOCAB, 0, row, NULL, NULL), -1,
           "reject invalid token");
    OHL_EQ(tiny_forward_token(&m1, &kv, 0, 1, row, NULL, NULL), -1,
           "reject wrong pos");
}

void test_tiny(void)
{
    test_ops();
    test_forward();
}
