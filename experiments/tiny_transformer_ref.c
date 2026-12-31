#include "tiny_transformer.h"
#include <stdio.h>
#include <string.h>

#define REF_SEED 0x13579BDFu

static const int REF_TOKENS[TINY_SEQ] = { 1, 5, 3, 7, 2, 0, 4, 6 };

static uint32_t fnv_i32(uint32_t h, int32_t v)
{
    uint8_t b[4];
    uint32_t u = (uint32_t)v;
    b[0] = (uint8_t)(u & 0xFFu);
    b[1] = (uint8_t)((u >> 8) & 0xFFu);
    b[2] = (uint8_t)((u >> 16) & 0xFFu);
    b[3] = (uint8_t)((u >> 24) & 0xFFu);
    for (int i = 0; i < 4; i++) {
        h ^= b[i];
        h *= 16777619u;
    }
    return h;
}

static void print_i8_array(const char *indent, const char *name,
                           const int8_t *v, int n, int last)
{
    printf("%s\"%s\": [", indent, name);
    for (int i = 0; i < n; i++) printf("%s%d", i ? ", " : "", (int)v[i]);
    printf("]%s\n", last ? "" : ",");
}

static void print_trace(const TinyTokenTrace *tr)
{
    print_i8_array("      ", "embed", tr->embed, TINY_D, 0);
    for (int l = 0; l < TINY_LAYERS; l++) {
        const char *in = "        ";
        printf("      \"layer_%d\": {\n", l);
        print_i8_array(in, "norm1", tr->layer[l].norm1, TINY_D, 0);
        print_i8_array(in, "q", tr->layer[l].q, TINY_D, 0);
        print_i8_array(in, "k", tr->layer[l].k, TINY_D, 0);
        print_i8_array(in, "v", tr->layer[l].v, TINY_D, 0);
        print_i8_array(in, "attn_ctx", tr->layer[l].attn_ctx, TINY_D, 0);
        print_i8_array(in, "attn_proj", tr->layer[l].attn_proj, TINY_D, 0);
        print_i8_array(in, "resid1", tr->layer[l].resid1, TINY_D, 0);
        print_i8_array(in, "norm2", tr->layer[l].norm2, TINY_D, 0);
        print_i8_array(in, "gate", tr->layer[l].gate, TINY_I, 0);
        print_i8_array(in, "up", tr->layer[l].up, TINY_I, 0);
        print_i8_array(in, "act", tr->layer[l].act, TINY_I, 0);
        print_i8_array(in, "mlp_proj", tr->layer[l].mlp_proj, TINY_D, 0);
        print_i8_array(in, "out", tr->layer[l].out, TINY_D, 1);
        printf("      },\n");
    }
    print_i8_array("      ", "final_norm", tr->final_norm, TINY_D, 1);
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--json") != 0 &&
            strcmp(argv[i], "--help") != 0) {
            fprintf(stderr, "usage: %s [--json]\n", argv[0]);
            return 2;
        }
    }
    TinyModel model;
    TinyTokenTrace trace;
    int32_t logits[TINY_SEQ][TINY_VOCAB];
    tiny_model_init(&model, REF_SEED);
    if (tiny_forward_prefill(&model, REF_TOKENS, TINY_SEQ, logits, &trace) != 0)
        return 1;

    uint32_t lh = 2166136261u;
    for (int t = 0; t < TINY_SEQ; t++)
        for (int v = 0; v < TINY_VOCAB; v++) lh = fnv_i32(lh, logits[t][v]);

    printf("{\n");
    printf("  \"schema\": \"ohl_tiny_transformer_ref/1\",\n");
    printf("  \"seed\": %u,\n", (unsigned)REF_SEED);
    printf("  \"config\": {\"D\": %d, \"H\": %d, \"HD\": %d, \"I\": %d, "
           "\"L\": %d, \"seq\": %d, \"vocab\": %d, \"weight_bits\": %d, "
           "\"act_bits\": %d, \"params\": %d, \"weight_bytes\": %d},\n",
           TINY_D, TINY_HEADS, TINY_HD, TINY_I, TINY_LAYERS, TINY_SEQ,
           TINY_VOCAB, TINY_WEIGHT_BITS, TINY_ACT_BITS,
           tiny_model_param_count(), tiny_model_weight_bytes());
    printf("  \"tokens\": [");
    for (int t = 0; t < TINY_SEQ; t++)
        printf("%s%d", t ? ", " : "", REF_TOKENS[t]);
    printf("],\n");
    printf("  \"logits\": [\n");
    for (int t = 0; t < TINY_SEQ; t++) {
        printf("    [");
        for (int v = 0; v < TINY_VOCAB; v++)
            printf("%s%d", v ? ", " : "", logits[t][v]);
        printf("]%s\n", t + 1 < TINY_SEQ ? "," : "");
    }
    printf("  ],\n");
    printf("  \"last_token_trace\": {\n");
    print_trace(&trace);
    printf("  },\n");
    printf("  \"checksums\": {\"logits_fnv1a32\": %u}\n", (unsigned)lh);
    printf("}\n");
    return 0;
}
