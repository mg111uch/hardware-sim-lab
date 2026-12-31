#include "tiny_accel.h"
#include "memory.h"
#include "npu4.h"
#include "gpu4.h"
#include "sram_tiles.h"
#include "tiny_ops.h"

#include <stdlib.h>
#include <string.h>

#define ACCEL_MAX_ELEMS (NPU4_MAX_DIM * NPU4_MAX_DIM)

struct TinyAccel {
    SramTiles sram;
    Component *xpu;
    int backend;
    TinyAccelDesc desc;
    TinyAccelStats stats;
    int status;
    int double_buffer;
    int8_t a_buf[ACCEL_MAX_ELEMS];
    int8_t b_buf[ACCEL_MAX_ELEMS];
    int8_t h1_buf[ACCEL_MAX_ELEMS];
    int8_t h2_buf[ACCEL_MAX_ELEMS];
    int8_t mlp_gate[ACCEL_MAX_ELEMS];
    int8_t out_buf[ACCEL_MAX_ELEMS];
    int32_t c_buf[ACCEL_MAX_ELEMS];
    int mlp_last_n;
};

TinyAccel *tiny_accel_create_backend(int backend)
{
    if (backend != TINY_ACCEL_BACKEND_NPU && backend != TINY_ACCEL_BACKEND_GPU)
        return NULL;
    TinyAccel *a = calloc(1, sizeof(*a));
    if (!a) return NULL;
    sram_tiles_init(&a->sram);
    a->backend = backend;
    a->xpu = backend == TINY_ACCEL_BACKEND_GPU
               ? gpu4_create("tiny_accel_gpu")
               : npu4_create("tiny_accel_npu");
    if (!a->xpu) { free(a); return NULL; }
    a->double_buffer = 1;
    a->status = TINY_ACCEL_STATUS_IDLE;
    return a;
}

TinyAccel *tiny_accel_create(void)
{
    return tiny_accel_create_backend(TINY_ACCEL_BACKEND_NPU);
}

int tiny_accel_backend(const TinyAccel *a)
{
    return a ? a->backend : -1;
}

int tiny_accel_gpu_configure(TinyAccel *a, int lanes, int blocks)
{
    if (!a || a->backend != TINY_ACCEL_BACKEND_GPU) return -1;
    if (lanes > 0 && gpu4_set_lanes(a->xpu, lanes) != 0) return -1;
    if (blocks > 0 && gpu4_set_thread_blocks(a->xpu, blocks) != 0) return -1;
    return 0;
}

void tiny_accel_destroy(TinyAccel *a)
{
    if (!a) return;
    if (a->xpu) component_destroy(a->xpu);
    free(a);
}

void tiny_accel_clear(TinyAccel *a)
{
    if (!a) return;
    sram_tiles_clear(&a->sram);
    memset(&a->stats, 0, sizeof(a->stats));
    a->stats.status = TINY_ACCEL_STATUS_IDLE;
    a->status = TINY_ACCEL_STATUS_IDLE;
}

void tiny_accel_set_double_buffer(TinyAccel *a, int enabled)
{
    if (a) a->double_buffer = enabled ? 1 : 0;
}

int tiny_accel_sram_write_word(TinyAccel *a, uint16_t addr, uint16_t word)
{
    return a ? sram_tiles_write(&a->sram, addr, word) : -1;
}

int tiny_accel_sram_read_word(const TinyAccel *a, uint16_t addr, uint16_t *out)
{
    return a ? sram_tiles_read((SramTiles *)&a->sram, addr, out) : -1;
}

int tiny_accel_dma_load(TinyAccel *a, uint16_t dst_addr,
                        const uint16_t *src, int words)
{
    if (!a || !src || words < 0 || (int)dst_addr + words > SRAM_WORDS)
        return -1;
    if (words > 0 && sram_tiles_write_block(&a->sram, dst_addr, src, words) != 0)
        return -1;
    a->stats.dma_ops++;
    a->stats.dma_words += words;
    /* Four bank-interleaved words per burst cycle; sequential addresses hit
     * all four banks round-robin. */
    a->stats.dma_cycles += (words + 3) / 4;
    return 0;
}

int tiny_accel_dma_disk_load(TinyAccel *a, uint16_t dst_addr,
                             const uint16_t *disk_words, uint16_t disk_index,
                             int words)
{
    if (!a || !disk_words || words < 0 ||
        (int)disk_index + words > OHL_DISK_WORDS)
        return -1;
    return tiny_accel_dma_load(a, dst_addr, disk_words + disk_index, words);
}

int tiny_accel_pack_i8(TinyAccel *a, uint16_t addr, const int8_t *src, int n)
{
    if (!a || !src || n < 0) return -1;
    int nw = (n + 1) / 2;
    if ((int)addr + nw > SRAM_WORDS) return -1;
    for (int w = 0; w < nw; w++) {
        uint16_t word = (uint8_t)src[2 * w];
        if (2 * w + 1 < n)
            word |= (uint16_t)((uint8_t)src[2 * w + 1] << 8);
        if (sram_tiles_write(&a->sram, (uint16_t)(addr + w), word) != 0)
            return -1;
    }
    return nw;
}

int tiny_accel_unpack_i8(const TinyAccel *a, uint16_t addr, int n,
                         int8_t *dst)
{
    if (!a || !dst || n < 0) return -1;
    int nw = (n + 1) / 2;
    if ((int)addr + nw > SRAM_WORDS) return -1;
    SramTiles *s = (SramTiles *)&a->sram;
    for (int w = 0; w < nw; w++) {
        uint16_t word = 0;
        if (sram_tiles_read(s, (uint16_t)(addr + w), &word) != 0)
            return -1;
        dst[2 * w] = (int8_t)(word & 0xFF);
        if (2 * w + 1 < n) dst[2 * w + 1] = (int8_t)(word >> 8);
    }
    return 0;
}

int tiny_accel_pack_i4(TinyAccel *a, uint16_t addr, const int8_t *src, int n)
{
    if (!a || !src || n < 0) return -1;
    for (int i = 0; i < n; i++)
        if (src[i] < -8 || src[i] > 7) return -1;
    int nw = (n + 3) / 4;
    if ((int)addr + nw > SRAM_WORDS) return -1;
    for (int w = 0; w < nw; w++) {
        uint16_t word = 0;
        for (int k = 0; k < 4; k++) {
            int idx = w * 4 + k;
            if (idx >= n) break;
            word |= (uint16_t)(((uint8_t)src[idx] & 0xFu) << (k * 4));
        }
        if (sram_tiles_write(&a->sram, (uint16_t)(addr + w), word) != 0)
            return -1;
    }
    return nw;
}

int tiny_accel_unpack_i4(const TinyAccel *a, uint16_t addr, int n,
                         int8_t *dst)
{
    if (!a || !dst || n < 0) return -1;
    int nw = (n + 3) / 4;
    if ((int)addr + nw > SRAM_WORDS) return -1;
    SramTiles *s = (SramTiles *)&a->sram;
    for (int w = 0; w < nw; w++) {
        uint16_t word = 0;
        if (sram_tiles_read(s, (uint16_t)(addr + w), &word) != 0) return -1;
        for (int k = 0; k < 4; k++) {
            int idx = w * 4 + k;
            if (idx >= n) break;
            int v = (int)((word >> (k * 4)) & 0xFu);
            dst[idx] = (int8_t)(v >= 8 ? v - 16 : v);
        }
    }
    return 0;
}

static int addr_fits(uint16_t addr, int words)
{
    return words >= 0 && (int)addr + words <= SRAM_WORDS;
}

static int validate_desc(const TinyAccelDesc *d)
{
    if (!d || d->m < 1 || d->n < 1 || d->k < 1 ||
        d->m > NPU4_MAX_DIM || d->n > NPU4_MAX_DIM || d->k > NPU4_MAX_DIM)
        return -1;
    if (d->op == TINY_ACCEL_OP_LINEAR) {
        if (d->act != TINY_ACCEL_ACT_NONE && d->act != TINY_ACCEL_ACT_RELU)
            return -1;
        return addr_fits(d->a_addr, (d->m * d->k + 1) / 2) &&
               addr_fits(d->w_addr, (d->k * d->n + 3) / 4) &&
               addr_fits(d->out_addr, (d->m * d->n + 1) / 2) ? 0 : -1;
    }
    if (d->op == TINY_ACCEL_OP_MLP_REGLU) {
        if (d->act != TINY_ACCEL_ACT_REGLU) return -1;
        return addr_fits(d->a_addr, (d->m * d->k + 1) / 2) &&
               addr_fits(d->w_addr, (d->k * d->n + 3) / 4) &&
               addr_fits(d->w2_addr, (d->k * d->n + 3) / 4) &&
               addr_fits(d->w3_addr, (d->n * d->k + 3) / 4) &&
               addr_fits(d->out_addr, (d->m * d->k + 1) / 2) ? 0 : -1;
    }
    return -1;
}

typedef struct {
    long cycles, load_cycles, compute_cycles, global_words, macs;
} AccGemm;

static int accel_gemm(TinyAccel *a, const int8_t *A, const int8_t *B,
                      int m, int n, int k, int32_t *C, AccGemm *out)
{
    if (a->backend == TINY_ACCEL_BACKEND_GPU) {
        Gpu4GemmStats gs;
        if (gpu4_tiled_gemm(a->xpu, A, B, m, n, k, C, &gs) != 0) return -1;
        out->cycles = gs.cycles;
        out->load_cycles = gs.load_cycles;
        out->compute_cycles = gs.compute_cycles;
        out->global_words = gs.global_words;
        out->macs = gs.macs;
        return 0;
    }
    Npu4GemmStats gs;
    if (npu4_tiled_matmul(a->xpu, A, B, m, n, k, C, &gs) != 0) return -1;
    out->cycles = gs.cycles;
    out->load_cycles = gs.load_cycles;
    out->compute_cycles = gs.compute_cycles;
    out->global_words = gs.global_words;
    out->macs = gs.macs;
    return 0;
}

static void acc_gemm_stats(TinyAccel *a, const AccGemm *gs)
{
    a->stats.gemm_cycles += gs->cycles;
    a->stats.gemm_load_cycles += gs->load_cycles;
    a->stats.gemm_compute_cycles += gs->compute_cycles;
    a->stats.gemm_global_words += gs->global_words;
    a->stats.macs += gs->macs;
    if (a->double_buffer) {
        long ov = gs->load_cycles < gs->compute_cycles
                    ? gs->load_cycles : gs->compute_cycles;
        a->stats.overlap_cycles += ov;
    }
}

static int pack_out(TinyAccel *a, const TinyAccelDesc *d)
{
    int n = d->op == TINY_ACCEL_OP_LINEAR ? d->m * d->n : d->m * d->k;
    return tiny_accel_pack_i8(a, d->out_addr, a->out_buf, n) < 0 ? -1 : 0;
}

int tiny_accel_set_desc(TinyAccel *a, const TinyAccelDesc *desc)
{
    if (!a || !desc) return -1;
    a->desc = *desc;
    if (validate_desc(desc) != 0) {
        a->status = TINY_ACCEL_STATUS_ERROR;
        return -1;
    }
    a->status = TINY_ACCEL_STATUS_IDLE;
    return 0;
}

int tiny_accel_run_desc(TinyAccel *a)
{
    if (!a) return -1;
    return tiny_accel_run(a, &a->desc);
}

int tiny_accel_run(TinyAccel *a, const TinyAccelDesc *desc)
{
    if (!a) return -1;
    TinyAccelStats *st = &a->stats;
    st->ok = 0;
    st->status = TINY_ACCEL_STATUS_ERROR;
    a->status = TINY_ACCEL_STATUS_ERROR;
    if (validate_desc(desc) != 0) return -1;
    a->desc = *desc;
    st->op = desc->op;
    st->act = desc->act;
    st->m = desc->m;
    st->n = desc->n;
    st->k = desc->k;
    st->backend = a->backend;
    st->double_buffer = a->double_buffer;
    st->gemm_cycles = 0;
    st->gemm_load_cycles = 0;
    st->gemm_compute_cycles = 0;
    st->gemm_global_words = 0;
    st->fusion_cycles = 0;
    st->overlap_cycles = 0;
    st->macs = 0;
    a->mlp_last_n = 0;

    if (desc->op == TINY_ACCEL_OP_LINEAR) {
        int elems = desc->m * desc->k;
        if (tiny_accel_unpack_i8(a, desc->a_addr, elems, a->a_buf) != 0)
            return -1;
        int welems = desc->k * desc->n;
        if (tiny_accel_unpack_i4(a, desc->w_addr, welems, a->b_buf) != 0)
            return -1;
        AccGemm gs;
        if (accel_gemm(a, a->a_buf, a->b_buf, desc->m, desc->n,
                       desc->k, a->c_buf, &gs) != 0)
            return -1;
        acc_gemm_stats(a, &gs);
        int outn = desc->m * desc->n;
        for (int i = 0; i < outn; i++) {
            int32_t v = tiny_q_shift(a->c_buf[i], TINY_LINEAR_SHIFT);
            int8_t q = tiny_sat8(v);
            if (desc->act == TINY_ACCEL_ACT_RELU && q < 0) q = 0;
            a->out_buf[i] = q;
        }
        st->fusion_cycles += outn;
        if (pack_out(a, desc) != 0) return -1;
    } else if (desc->op == TINY_ACCEL_OP_MLP_REGLU) {
        int ae = desc->m * desc->k;
        int we = desc->k * desc->n;
        int ge = desc->m * desc->n;
        if (tiny_accel_unpack_i8(a, desc->a_addr, ae, a->a_buf) != 0)
            return -1;
        if (tiny_accel_unpack_i4(a, desc->w_addr, we, a->b_buf) != 0)
            return -1;
        AccGemm gs;
        if (accel_gemm(a, a->a_buf, a->b_buf, desc->m, desc->n,
                       desc->k, a->c_buf, &gs) != 0)
            return -1;
        acc_gemm_stats(a, &gs);
        for (int i = 0; i < ge; i++)
            a->h1_buf[i] = tiny_sat8(tiny_q_shift(a->c_buf[i], TINY_LINEAR_SHIFT));
        if (tiny_accel_unpack_i4(a, desc->w2_addr, we, a->b_buf) != 0)
            return -1;
        if (accel_gemm(a, a->a_buf, a->b_buf, desc->m, desc->n,
                       desc->k, a->c_buf, &gs) != 0)
            return -1;
        acc_gemm_stats(a, &gs);
        for (int i = 0; i < ge; i++)
            a->h2_buf[i] = tiny_sat8(tiny_q_shift(a->c_buf[i], TINY_LINEAR_SHIFT));
        memcpy(a->mlp_gate, a->h1_buf, (size_t)ge);
        a->mlp_last_n = ge;
        tiny_reglu(a->h1_buf, a->h2_buf, ge, a->h1_buf);
        st->fusion_cycles += 2L * ge;
        if (tiny_accel_unpack_i4(a, desc->w3_addr, desc->n * desc->k,
                                 a->b_buf) != 0)
            return -1;
        if (accel_gemm(a, a->h1_buf, a->b_buf, desc->m, desc->k,
                       desc->n, a->c_buf, &gs) != 0)
            return -1;
        acc_gemm_stats(a, &gs);
        int oe = desc->m * desc->k;
        for (int i = 0; i < oe; i++)
            a->out_buf[i] = tiny_sat8(tiny_q_shift(a->c_buf[i], TINY_LINEAR_SHIFT));
        st->fusion_cycles += oe;
        if (pack_out(a, desc) != 0) return -1;
    }
    st->sram_reads = a->sram.reads;
    st->sram_writes = a->sram.writes;
    st->total_cycles = st->dma_cycles + st->gemm_cycles +
                       st->fusion_cycles - st->overlap_cycles;
    if (st->total_cycles < 0) st->total_cycles = 0;
    st->ok = 1;
    st->status = TINY_ACCEL_STATUS_DONE;
    a->status = TINY_ACCEL_STATUS_DONE;
    return 0;
}

static int demo_pack_i8(const int8_t *src, int n, uint16_t *dst)
{
    for (int w = 0; w < (n + 1) / 2; w++) {
        uint16_t v = (uint8_t)src[2 * w];
        if (2 * w + 1 < n) v |= (uint16_t)((uint8_t)src[2 * w + 1] << 8);
        dst[w] = v;
    }
    return (n + 1) / 2;
}

static int demo_pack_i4(const int8_t *src, int n, uint16_t *dst)
{
    for (int i = 0; i < n; i++)
        if (src[i] < -8 || src[i] > 7) return -1;
    for (int w = 0; w < (n + 3) / 4; w++) {
        uint16_t v = 0;
        for (int k = 0; k < 4 && w * 4 + k < n; k++)
            v |= (uint16_t)(((uint8_t)src[w * 4 + k] & 0xFu) << (k * 4));
        dst[w] = v;
    }
    return (n + 3) / 4;
}

int tiny_accel_demo_run(TinyAccel *a, int8_t out[TINY_ACCEL_DEMO_OUT],
                        TinyAccelStats *stats)
{
    if (!a || !out) return -1;
    static const int8_t A[4] = { 127, 127, 127, 127 };
    static const int8_t WG[32] = {
         5, 7, 6, 5, 7, 6, 5, 7,
         5, 7, 6, 5, 7, 6, 5, 7,
         5, 7, 6, 5, 7, 6, 5, 7,
         5, 7, 6, 5, 7, 6, 5, 7
    };
    static const int8_t WU[32] = {
         5, 5, 5, 5, 5, 5, 5, 5,
         7, 7, 7, 7, 7, 7, 7, 7,
         6, 6, 6, 6, 6, 6, 6, 6,
         5, 5, 5, 5, 5, 5, 5, 5
    };
    static const int8_t WD[32] = {
         5, 7, 6, 5,
         5, 7, 6, 5,
         5, 7, 6, 5,
         5, 7, 6, 5,
         5, 7, 6, 5,
         5, 7, 6, 5,
         5, 7, 6, 5,
         5, 7, 6, 5
    };
    uint16_t aw[2], gw[8], uw[8], dw[8];
    if (demo_pack_i8(A, 4, aw) != 2 ||
        demo_pack_i4(WG, 32, gw) != 8 ||
        demo_pack_i4(WU, 32, uw) != 8 ||
        demo_pack_i4(WD, 32, dw) != 8)
        return -1;
    tiny_accel_clear(a);
    if (tiny_accel_dma_load(a, 0, aw, 2) != 0 ||
        tiny_accel_dma_load(a, 8, gw, 8) != 0 ||
        tiny_accel_dma_load(a, 16, uw, 8) != 0 ||
        tiny_accel_dma_load(a, 24, dw, 8) != 0)
        return -1;
    TinyAccelDesc d;
    memset(&d, 0, sizeof(d));
    d.op = TINY_ACCEL_OP_MLP_REGLU;
    d.act = TINY_ACCEL_ACT_REGLU;
    d.m = 1; d.n = 8; d.k = 4;
    d.a_addr = 0; d.w_addr = 8; d.w2_addr = 16; d.w3_addr = 24;
    d.out_addr = 32;
    if (tiny_accel_run(a, &d) != 0) return -1;
    if (stats) *stats = *tiny_accel_stats(a);
    return tiny_accel_unpack_i8(a, 32, TINY_ACCEL_DEMO_OUT, out);
}

int tiny_accel_last_mlp(const TinyAccel *a, int8_t *gate, int8_t *up,
                        int8_t *act, int n)
{
    if (!a || !gate || !up || !act || n < 0 || n > a->mlp_last_n) return -1;
    memcpy(gate, a->mlp_gate, (size_t)n);
    memcpy(up, a->h2_buf, (size_t)n);
    memcpy(act, a->h1_buf, (size_t)n);
    return 0;
}

uint32_t tiny_accel_sram_reads(const TinyAccel *a)
{
    return a ? a->sram.reads : 0;
}

uint32_t tiny_accel_sram_writes(const TinyAccel *a)
{
    return a ? a->sram.writes : 0;
}

int tiny_accel_status(const TinyAccel *a)
{
    return a ? a->status : TINY_ACCEL_STATUS_ERROR;
}

const TinyAccelStats *tiny_accel_stats(const TinyAccel *a)
{
    return a ? &a->stats : NULL;
}
