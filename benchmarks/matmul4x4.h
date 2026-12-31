#ifndef OHL_BENCH_MATMUL4X4_H
#define OHL_BENCH_MATMUL4X4_H

#include <stdint.h>

/* Canonical 4x4 signed INT4 matmul workload shared by CPU16, NPU4, GPU4, TSU,
 * SystemVerilog RTL and VSE. One 16-bit word packs 4 nibbles (element j in
 * bits 4*j). Matches basics-OS/disk.img block 15 and tests/golden. */
static const uint16_t OHL_BENCH_A_WORDS[4] = { 0x0101, 0x1010, 0x0011, 0x1100 };
static const uint16_t OHL_BENCH_B_WORDS[4] = { 0x1001, 0x0110, 0x0101, 0x1010 };
static const uint16_t OHL_BENCH_C_WORDS[4] = { 0x1102, 0x1120, 0x1111, 0x1111 };

static inline int8_t ohl_bench_nib(uint16_t w, int k)
{
    int v = (int)((w >> (k * 4)) & 0xFu);
    return (int8_t)(v >= 8 ? v - 16 : v);
}

static inline uint16_t ohl_bench_pack(const int v[4])
{
    uint16_t w = 0;
    for (int k = 0; k < 4; k++)
        w |= (uint16_t)(((uint8_t)v[k] & 0xFu) << (k * 4));
    return w;
}

/* Pure C reference: C = A x B over signed INT4 inputs. */
static inline int ohl_bench_verify(void)
{
    int8_t a[4][4], b[4][4];
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 4; k++) {
            a[i][k] = ohl_bench_nib(OHL_BENCH_A_WORDS[i], k);
            b[i][k] = ohl_bench_nib(OHL_BENCH_B_WORDS[i], k);
        }
    for (int i = 0; i < 4; i++) {
        int row[4] = {0, 0, 0, 0};
        for (int j = 0; j < 4; j++)
            for (int k = 0; k < 4; k++)
                row[j] += (int)a[i][k] * (int)b[k][j];
        if (ohl_bench_pack(row) != OHL_BENCH_C_WORDS[i]) return -1;
    }
    return 0;
}

#endif
