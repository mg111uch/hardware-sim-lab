#include "fpga_prims.h"
#include "signal.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ LUT4 */

typedef struct {
    uint16_t table;
} Lut4State;

static void lut4_destroy(void *data) { free(data); }

static Signal lut4_eval_signal(uint16_t table, const Signal in[4])
{
    int fixed = 0;
    int unknowns[4];
    int n_unknown = 0;
    for (int i = 0; i < 4; i++) {
        if (in[i] == SIG_1) fixed |= (1 << i);
        else if (in[i] == SIG_0) { /* bit stays 0 */ }
        else unknowns[n_unknown++] = i; /* X or Z treated as unknown */
    }
    if (n_unknown == 0)
        return sig_from_bit((table >> fixed) & 1u);
    int seen0 = 0, seen1 = 0;
    for (int mask = 0; mask < (1 << n_unknown); mask++) {
        int idx = fixed;
        for (int u = 0; u < n_unknown; u++)
            if ((mask >> u) & 1) idx |= (1 << unknowns[u]);
        if ((table >> idx) & 1u) seen1 = 1;
        else seen0 = 1;
    }
    if (seen0 && seen1) return SIG_X;
    return seen1 ? SIG_1 : (seen0 ? SIG_0 : SIG_X);
}

static void lut4_eval(Component *c)
{
    const Signal in[4] = { c->in[0], c->in[1], c->in[2], c->in[3] };
    Lut4State *st = (Lut4State *)c->data;
    c->out[0] = lut4_eval_signal(st ? st->table : 0u, in);
}

Component *lut4_create(const char *name, uint16_t table)
{
    Lut4State *st = calloc(1, sizeof(*st));
    if (!st) abort();
    st->table = table;
    Component *c = component_create(name, "LUT4", 4, 1, lut4_eval, NULL,
                                    st, lut4_destroy);
    if (!c) abort();
    return c;
}

int lut4_set_table(Component *lut, uint16_t table)
{
    if (!lut || strcmp(lut->kind, "LUT4") != 0) return -1;
    ((Lut4State *)lut->data)->table = table;
    if (lut->eval) lut->eval(lut);
    return 0;
}

uint16_t lut4_get_table(const Component *lut)
{
    if (!lut || strcmp(lut->kind, "LUT4") != 0) return 0;
    return ((const Lut4State *)lut->data)->table;
}

/* ------------------------------------------------------------------ FDCE */

typedef struct {
    Signal q;
} FdceState;

static void fdce_destroy(void *data) { free(data); }

static void fdce_clock(Component *c)
{
    FdceState *st = (FdceState *)c->data;
    if (!st) return;
    if (c->in[2] == SIG_1) st->q = SIG_0;          /* sync clear */
    else if (c->in[1] == SIG_1) st->q = c->in[0]; /* clock enable */
    c->out[0] = st->q;
}

Component *fdce_create(const char *name)
{
    FdceState *st = calloc(1, sizeof(*st));
    if (!st) abort();
    st->q = SIG_X;
    Component *c = component_create(name, "FDCE", 3, 1, NULL, fdce_clock,
                                    st, fdce_destroy);
    if (!c) abort();
    c->out[0] = SIG_X;
    return c;
}

void fdce_force(Component *ff, Signal q)
{
    if (!ff || strcmp(ff->kind, "FDCE") != 0 || !ff->data) return;
    if ((unsigned)q > SIG_X) return;
    FdceState *st = (FdceState *)ff->data;
    st->q = q;
    ff->out[0] = q;
}

Signal fdce_value(const Component *ff)
{
    if (!ff || strcmp(ff->kind, "FDCE") != 0 || !ff->data) return SIG_X;
    return ((FdceState *)ff->data)->q;
}

/* ------------------------------------------------------------------ BRAM */

typedef struct {
    uint32_t addr_bits;
    uint32_t width;
    uint32_t words;
    uint32_t *mem;
} BramState;

static void bram_destroy(void *data)
{
    BramState *st = (BramState *)data;
    if (!st) return;
    free(st->mem);
    free(st);
}

static int read_bits_known(const Component *c, uint32_t base, uint32_t n,
                           uint32_t *out)
{
    uint32_t v = 0;
    for (uint32_t i = 0; i < n; i++) {
        Signal s = c->in[base + i];
        if (s == SIG_1) v |= (1u << i);
        else if (s != SIG_0) return 0; /* X/Z on address/data bus */
    }
    *out = v;
    return 1;
}

static void drive_bits(Component *c, uint32_t base, uint32_t n, uint32_t v)
{
    for (uint32_t i = 0; i < n; i++)
        c->out[base + i] = sig_from_bit((int)((v >> i) & 1u));
}

static void bram_clock(Component *c)
{
    BramState *st = (BramState *)c->data;
    if (!st) return;
    uint32_t ce_port = st->addr_bits + st->width + 1;
    if (c->in[ce_port] != SIG_1) return;
    uint32_t addr = 0;
    if (!read_bits_known(c, 0, st->addr_bits, &addr)) return;
    if (addr >= st->words) return;
    uint32_t old = st->mem[addr];
    uint32_t we_port = st->addr_bits + st->width;
    if (c->in[we_port] == SIG_1) {
        uint32_t din = 0;
        if (read_bits_known(c, st->addr_bits, st->width, &din))
            st->mem[addr] = din;
    }
    drive_bits(c, 0, st->width, old); /* read-first */
}

Component *bram_create(const char *name, uint32_t addr_bits, uint32_t width)
{
    if (addr_bits < 1 || addr_bits > 16 || width < 1 || width > 32) return NULL;
    BramState *st = calloc(1, sizeof(*st));
    if (!st) abort();
    st->addr_bits = addr_bits;
    st->width = width;
    st->words = 1u << addr_bits;
    st->mem = calloc(st->words, sizeof(uint32_t));
    if (!st->mem) { free(st); abort(); }
    uint32_t n_in = addr_bits + width + 2;
    Component *c = component_create(name, "BRAM", n_in, width,
                                    NULL, bram_clock, st, bram_destroy);
    if (!c) abort();
    return c;
}

Component *bram16_create(const char *name)
{
    Component *c = bram_create(name, 8, 16);
    if (!c) abort();
    return c;
}

static int bram_check(const Component *bram, BramState **out)
{
    if (!bram || strcmp(bram->kind, "BRAM") != 0 || !bram->data) return -1;
    if (out) *out = (BramState *)bram->data;
    return 0;
}

int bram_write_word(Component *bram, uint32_t addr, uint32_t value)
{
    BramState *st = NULL;
    if (bram_check(bram, &st) != 0 || addr >= st->words) return -1;
    uint32_t mask = st->width >= 32 ? 0xFFFFFFFFu : ((1u << st->width) - 1u);
    st->mem[addr] = value & mask;
    return 0;
}

int bram_read_word(const Component *bram, uint32_t addr, uint32_t *out)
{
    BramState *st = NULL;
    if (bram_check(bram, &st) != 0 || addr >= st->words || !out) return -1;
    *out = st->mem[addr];
    return 0;
}

uint32_t bram_width(const Component *bram)
{
    BramState *st = NULL;
    return bram_check(bram, &st) == 0 ? st->width : 0;
}

uint32_t bram_words(const Component *bram)
{
    BramState *st = NULL;
    return bram_check(bram, &st) == 0 ? st->words : 0;
}
