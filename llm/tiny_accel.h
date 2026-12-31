#ifndef OHL_TINY_ACCEL_H
#define OHL_TINY_ACCEL_H

#include <stdint.h>

/* Tiny-LLM tile accelerator: banked 4 KiB SRAM, DMA loader, NPU4 tiled GEMM,
 * fused ReLU/ReGLU requantization, and CPU16 descriptor/status path. */
#define TINY_ACCEL_STATUS_IDLE  0
#define TINY_ACCEL_STATUS_DONE  1
#define TINY_ACCEL_STATUS_ERROR (-1)
#define TINY_ACCEL_BACKEND_NPU  0
#define TINY_ACCEL_BACKEND_GPU  1

typedef enum {
    TINY_ACCEL_OP_LINEAR = 0,   /* C = A(m x k, int8) * W(k x n, int4) */
    TINY_ACCEL_OP_MLP_REGLU = 1 /* gate/up + ReGLU + down, fused */
} TinyAccelOp;

typedef enum {
    TINY_ACCEL_ACT_NONE = 0,
    TINY_ACCEL_ACT_RELU = 1,
    TINY_ACCEL_ACT_REGLU = 2
} TinyAccelAct;

typedef struct {
    int op;
    int act;
    int m, n, k;
    uint16_t a_addr;    /* int8 input, 2 elements/word */
    uint16_t w_addr;    /* int4 W(k*n), or MLP gate; 4 elements/word */
    uint16_t w2_addr;   /* MLP up W(k*n), 4 elements/word */
    uint16_t w3_addr;   /* MLP down W(n*k), 4 elements/word */
    uint16_t out_addr;  /* int8 output, 2 elements/word */
} TinyAccelDesc;

typedef struct {
    int ok, status, op, act, m, n, k;
    int backend, double_buffer;
    long macs;
    long dma_ops, dma_words, dma_cycles;
    long gemm_cycles, gemm_load_cycles, gemm_compute_cycles;
    long gemm_global_words;
    long fusion_cycles;
    long overlap_cycles;
    long total_cycles;
    uint32_t sram_reads, sram_writes;
} TinyAccelStats;

typedef struct TinyAccel TinyAccel; /* opaque */

TinyAccel *tiny_accel_create(void);
TinyAccel *tiny_accel_create_backend(int backend);
int  tiny_accel_backend(const TinyAccel *a);
int  tiny_accel_gpu_configure(TinyAccel *a, int lanes, int blocks);
void tiny_accel_destroy(TinyAccel *a);
void tiny_accel_clear(TinyAccel *a);
void tiny_accel_set_double_buffer(TinyAccel *a, int enabled);

int  tiny_accel_sram_write_word(TinyAccel *a, uint16_t addr, uint16_t word);
int  tiny_accel_sram_read_word(const TinyAccel *a, uint16_t addr,
                               uint16_t *out);
int  tiny_accel_dma_load(TinyAccel *a, uint16_t dst_addr,
                         const uint16_t *src, int words);
int  tiny_accel_dma_disk_load(TinyAccel *a, uint16_t dst_addr,
                              const uint16_t *disk_words, uint16_t disk_index,
                              int words);

/* Packed-buffer helpers: int8 = low/high byte per word; int4 = low nibble
 * first, 4 elements/word, value range [-8,7]. */
int  tiny_accel_pack_i8(TinyAccel *a, uint16_t addr, const int8_t *src, int n);
int  tiny_accel_unpack_i8(const TinyAccel *a, uint16_t addr, int n, int8_t *dst);
int  tiny_accel_pack_i4(TinyAccel *a, uint16_t addr, const int8_t *src, int n);
int  tiny_accel_unpack_i4(const TinyAccel *a, uint16_t addr, int n,
                          int8_t *dst);

int  tiny_accel_set_desc(TinyAccel *a, const TinyAccelDesc *desc);
int  tiny_accel_run_desc(TinyAccel *a);
int  tiny_accel_run(TinyAccel *a, const TinyAccelDesc *desc);
int  tiny_accel_status(const TinyAccel *a);
const TinyAccelStats *tiny_accel_stats(const TinyAccel *a);
int  tiny_accel_last_mlp(const TinyAccel *a, int8_t *gate, int8_t *up,
                         int8_t *act, int n);
uint32_t tiny_accel_sram_reads(const TinyAccel *a);
uint32_t tiny_accel_sram_writes(const TinyAccel *a);

/* Deterministic 1x4x8 fused ReGLU MLP demo (screen/trap 29 + tests). */
#define TINY_ACCEL_DEMO_OUT 4
int  tiny_accel_demo_run(TinyAccel *a, int8_t out[TINY_ACCEL_DEMO_OUT],
                         TinyAccelStats *stats);

#endif
